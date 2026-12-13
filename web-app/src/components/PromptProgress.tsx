import { useAppState } from '@/hooks/useAppState'
import { useCoworkRun } from '@/hooks/useCoworkRun'
import { Loader } from 'lucide-react'
import { useParams } from '@tanstack/react-router'
import { cn } from '@/lib/utils'
import { useTranslation } from '@/i18n/react-i18next-compat'

type Translate = ReturnType<typeof useTranslation>['t']

export function PromptProgress({
  hideIdle = false,
  stateKey,
}: {
  hideIdle?: boolean
  /**
   * Identifies a caller outside the `/threads/:threadId` route — Cowork, keyed
   * by its own session id — overriding the auto-detected route param, and
   * switching the loading/progress read from useAppState's thread-keyed
   * Records to useCoworkRun's session-keyed mirror of the same shape. Prompt
   * progress has no Cowork equivalent, so it keeps the global fallback;
   * harmless, since Cowork never writes there.
   */
  stateKey?: string
}) {
  const { t } = useTranslation()
  const params = useParams({ strict: false })
  const threadId = stateKey ?? (params as { threadId?: string })?.threadId
  const promptProgress = useAppState((state) =>
    (threadId ? state.promptProgresses[threadId] : undefined) ??
    state.promptProgress
  )
  // Cowork keeps its load state in useCoworkRun's session-keyed mirror (fed by
  // CoworkChatTransport and the load-progress listener), so a cowork surface
  // reads only that. A chat surface reads useAppState's thread slot, falling
  // back to the global slot for an off-thread stream.
  const chatLoadingModel = useAppState((state) =>
    (threadId ? state.loadingModels[threadId] : undefined) ?? state.loadingModel
  )
  const coworkLoadingModel = useCoworkRun((state) =>
    stateKey ? state.loadingModels[stateKey] : undefined
  )
  const loadingModel = stateKey ? coworkLoadingModel : chatLoadingModel
  const chatLoadProgress = useAppState((state) =>
    (threadId ? state.modelLoadProgressByThread[threadId] : undefined) ??
    state.modelLoadProgress
  )
  const coworkLoadProgress = useCoworkRun((state) =>
    stateKey ? state.modelLoadProgress[stateKey] : undefined
  )
  const loadProgress = stateKey ? coworkLoadProgress : chatLoadProgress

  const percentage =
    promptProgress && promptProgress.total > 0
      ? Math.max(0, Math.min(100, Math.floor((promptProgress.processed / promptProgress.total) * 100)))
      : 0

  // processed includes cache hits; clamp the cache segment to completed work.
  const processedPercentage = promptProgress && promptProgress.total > 0
    ? Math.max(0, Math.min(100, (promptProgress.processed / promptProgress.total) * 100))
    : 0
  const cachedPercentage = promptProgress && promptProgress.total > 0
    ? Math.max(0, Math.min(processedPercentage, ((promptProgress.cache || 0) / promptProgress.total) * 100))
    : 0
  const freshPercentage = processedPercentage - cachedPercentage

  const showReading =
    promptProgress &&
    promptProgress.total > 0 &&
    percentage < 100

  // Nothing concrete to report (no model load, no prompt-reading progress).
  // Callers driving their own activity label (e.g. tool-call traces) pass
  // hideIdle to suppress the redundant generic "Working…" fallback.
  if (hideIdle && !loadingModel && !showReading) {
    return null
  }

  const loadPercentage =
    loadingModel && loadProgress ? Math.round(loadProgress.value * 100) : undefined

  // Only worth naming the stage when the load actually has more than one
  // (multimodal encoder and/or speculative-decoding draft model on top of the
  // main weights) - a plain text-only load is always a single "text_model"
  // stage for its entire duration, so calling that out would be noise.
  const stageLabel =
    loadingModel && loadProgress && (loadProgress.stages?.length ?? 0) > 1
      ? describeLoadStage(loadProgress.stage, t)
      : undefined

  const label = loadingModel
    ? loadPercentage !== undefined
      ? t('chat:prefill.loadPercentage', { stage: stageLabel ?? t('chat:prefill.model'), percentage: loadPercentage })
      : t('chat:prefill.loading')
    : showReading
      ? t('chat:prefill.reading', { percentage })
      : t('chat:prefill.working')

  const detail =
    showReading && !loadingModel ? buildDetail(promptProgress, t) : undefined

  // The floor keeps the box from resizing as the percentage and ETA change; a
  // bare "Working…" has nothing to stabilise, so it shrink-wraps instead of
  // sitting in a mostly-empty rectangle.
  const sized = loadingModel || showReading

  return (
    <div
      className={cn(
        'inline-flex flex-col gap-1.5',
        sized && 'w-72 max-w-full',
        loadingModel && 'rounded-lg border border-border/40 bg-muted/30 px-3 py-2'
      )}
    >
      <div className="flex items-center gap-2 text-sm">
        <Loader className="animate-spin w-3.5 h-3.5 text-primary shrink-0" />
        <span className="font-medium text-foreground shrink-0">{label}</span>
        {detail && (
          <span className="ml-auto text-xs text-muted-foreground tabular-nums whitespace-nowrap">
            {detail}
          </span>
        )}
      </div>
      {showReading && !loadingModel && (
        <div
          role="progressbar"
          aria-label={label}
          aria-valuemin={0}
          aria-valuemax={100}
          aria-valuenow={percentage}
          data-slot="progress"
          className="flex h-1 w-full overflow-hidden rounded-full bg-secondary/60"
        >
          <div
            data-slot="progress-cache"
            className="h-full shrink-0 bg-blue-500"
            style={{ width: `${cachedPercentage}%` }}
            title={t('chat:prefill.cached', { percentage: Math.floor(cachedPercentage) })}
          />
          <div
            data-slot="progress-indicator"
            className="h-full shrink-0 bg-primary"
            style={{ width: `${freshPercentage}%` }}
            title={t('chat:prefill.fresh', { percentage: Math.floor(freshPercentage) })}
          />
        </div>
      )}
    </div>
  )
}

function describeLoadStage(stage: string | undefined, t: Translate): string | undefined {
  switch (stage) {
    case 'text_model':
      return t('chat:prefill.textModel')
    case 'mmproj_model':
      return t('chat:prefill.encoder')
    case 'spec_model':
      return t('chat:prefill.draftModel')
    default:
      return undefined
  }
}

function buildDetail(progress: {
  processed: number
  total: number
  cache: number
  time_ms: number
}, t: Translate): string | undefined {
  const fresh = progress.processed - Math.max(0, progress.cache)
  const remaining = progress.total - progress.processed
  if (progress.time_ms <= 0 || fresh <= 0 || remaining <= 0) return undefined
  const tps = fresh * 1000 / progress.time_ms
  if (!Number.isFinite(tps) || tps <= 0) return undefined
  return t('chat:prefill.eta', { speed: Math.round(tps).toLocaleString(), eta: formatEta(remaining / tps * 1000, t) })
}

function formatEta(ms: number, t: Translate): string {
  const seconds = Math.ceil(ms / 1000)
  if (seconds < 60) return t('chat:prefill.seconds', { seconds })
  const minutes = Math.floor(seconds / 60)
  const rem = seconds % 60
  return rem > 0 ? t('chat:prefill.minutesSeconds', { minutes, seconds: rem }) : t('chat:prefill.minutes', { minutes })
}
