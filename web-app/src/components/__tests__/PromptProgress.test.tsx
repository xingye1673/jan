import { describe, it, expect, vi, beforeEach } from 'vitest'
import { render, screen } from '@testing-library/react'
import { PromptProgress } from '../PromptProgress'
import { useAppState } from '@/hooks/useAppState'
import { TranslationContext } from '@/i18n/context'
import i18n from '@/i18n/setup'

// Mock the useAppState hook
vi.mock('@/hooks/useAppState', () => ({
  useAppState: vi.fn(),
}))

vi.mock('@/hooks/useCoworkRun', () => ({
  useCoworkRun: (selector: (state: { loadingModels: object; modelLoadProgress: object }) => unknown) =>
    selector({ loadingModels: {}, modelLoadProgress: {} }),
}))

vi.mock('@tanstack/react-router', () => ({
  useParams: () => undefined,
}))

const mockUseAppState = useAppState as ReturnType<typeof vi.fn>
const renderProgress = () => render(<TranslationContext.Provider value={{ t: i18n.t, i18n }}><PromptProgress /></TranslationContext.Provider>)

describe('PromptProgress', () => {
  beforeEach(() => {
    vi.clearAllMocks()
    i18n.changeLanguage('en')
  })

  it('should calculate percentage correctly', () => {
    const mockProgress = {
      cache: 0,
      processed: 75,
      time_ms: 1500,
      total: 150,
    }

    mockUseAppState.mockImplementation((selector) =>
      selector({ promptProgress: mockProgress, loadingModel: false })
    )

    renderProgress()

    expect(screen.getByText('Reading: 50%')).toBeInTheDocument()
  })

  it('should show prefill speed and ETA while reading', () => {
    const mockProgress = {
      cache: 0,
      processed: 1200,
      time_ms: 3000,
      total: 2600,
    }

    mockUseAppState.mockImplementation((selector) =>
      selector({ promptProgress: mockProgress, loadingModel: false })
    )

    renderProgress()

    expect(screen.getByText('Reading: 46%')).toBeInTheDocument()
    // 1200/2600 tokens, ETA = (3000/1200)*1400 = 3500ms -> 4s
    expect(
      screen.getByText('400 t/s · ~4s left')
    ).toBeInTheDocument()
  })

  it('excludes cached tokens from prefill speed and ETA', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: { cache: 800, processed: 1200, time_ms: 2000, total: 2600 },
        loadingModel: false,
      })
    )
    renderProgress()
    expect(screen.getByText('200 t/s · ~7s left')).toBeInTheDocument()
  })

  it('does not estimate speed when only cached tokens have been processed', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: { cache: 800, processed: 800, time_ms: 10, total: 2600 },
        loadingModel: false,
      })
    )
    renderProgress()
    expect(screen.queryByText(/t\/s/)).toBeNull()
    expect(screen.getByRole('progressbar')).toBeInTheDocument()
  })

  it('renders cached tokens in blue separately from new work', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: { cache: 6000, processed: 8000, time_ms: 2000, total: 10000 },
        loadingModel: false,
      })
    )
    const { container } = renderProgress()
    const cached = container.querySelector<HTMLElement>('[data-slot="progress-cache"]')
    const fresh = container.querySelector<HTMLElement>('[data-slot="progress-indicator"]')
    expect(cached).toHaveClass('bg-blue-500')
    expect(cached?.style.width).toBe('60%')
    expect(fresh?.style.width).toBe('20%')
    expect(screen.getByRole('progressbar')).toHaveAttribute('aria-valuenow', '80')
  })

  it('clamps an oversized cache count to processed tokens', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: { cache: 900, processed: 500, time_ms: 100, total: 1000 },
        loadingModel: false,
      })
    )
    const { container } = renderProgress()
    expect(container.querySelector<HTMLElement>('[data-slot="progress-cache"]')?.style.width).toBe('50%')
    expect(container.querySelector<HTMLElement>('[data-slot="progress-indicator"]')?.style.width).toBe('0%')
  })

  it('should show load percentage while loading model', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: undefined,
        loadingModel: true,
        modelLoadProgress: { modelId: 'model-1', value: 0.42 },
      })
    )

    renderProgress()

    expect(screen.getByText('Loading model: 42%')).toBeInTheDocument()
  })

  it('should not render a progress bar while loading a model', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: undefined,
        loadingModel: true,
        modelLoadProgress: { modelId: 'model-1', value: 0.42 },
      })
    )

    const { container } = renderProgress()

    expect(screen.getByText('Loading model: 42%')).toBeInTheDocument()
    expect(container.querySelector('[data-slot="progress"]')).toBeNull()
  })

  it('should still render the progress bar while reading (unaffected by the load-bar removal)', () => {
    const mockProgress = { cache: 0, processed: 50, time_ms: 500, total: 100 }
    mockUseAppState.mockImplementation((selector) =>
      selector({ promptProgress: mockProgress, loadingModel: false })
    )

    const { container } = renderProgress()

    expect(container.querySelector('[data-slot="progress"]')).not.toBeNull()
  })

  it('should name the stage when a load has more than one (vision model)', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: undefined,
        loadingModel: true,
        modelLoadProgress: {
          modelId: 'model-1',
          value: 0.8,
          stage: 'mmproj_model',
          stages: ['text_model', 'mmproj_model'],
        },
      })
    )

    renderProgress()

    expect(screen.getByText('Loading encoder: 80%')).toBeInTheDocument()
  })

  it('should not name the stage for a plain single-stage text-only load', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: undefined,
        loadingModel: true,
        modelLoadProgress: {
          modelId: 'model-1',
          value: 0.5,
          stage: 'text_model',
          stages: ['text_model'],
        },
      })
    )

    renderProgress()

    expect(screen.getByText('Loading model: 50%')).toBeInTheDocument()
  })

  it('should fall back to generic loading label when no progress event has arrived yet', () => {
    mockUseAppState.mockImplementation((selector) =>
      selector({
        promptProgress: undefined,
        loadingModel: true,
        modelLoadProgress: undefined,
      })
    )

    renderProgress()

    expect(screen.getByText('Loading model…')).toBeInTheDocument()
  })

  it('should handle zero total gracefully', () => {
    const mockProgress = {
      cache: 0,
      processed: 0,
      time_ms: 0,
      total: 0,
    }

    mockUseAppState.mockImplementation((selector) =>
      selector({ promptProgress: mockProgress, loadingModel: false })
    )

    const { container } = renderProgress()

    // Component should render Loader when total is 0
    const loader = container.querySelector('svg.animate-spin')
    expect(loader).not.toBeNull()
    expect(loader?.classList.contains('animate-spin')).toBe(true)
  })
})
