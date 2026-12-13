import { useModelProvider } from '@/hooks/useModelProvider'

import { useServiceHub } from '@/hooks/useServiceHub'
import { useEffect, useRef } from 'react'
import { useMCPServers, DEFAULT_MCP_SETTINGS } from '@/hooks/useMCPServers'
import { useAssistant } from '@/hooks/useAssistant'
import { useNavigate } from '@tanstack/react-router'
import { route } from '@/constants/routes'
import { useThreads } from '@/hooks/useThreads'
import { ExtensionManager } from '@/lib/extension'
import { AppEvent, events } from '@janhq/core'
import { SystemEvent } from '@/types/events'
import { sweepThreadWorkspaces } from '@/lib/agentTools'
import { invoke } from '@tauri-apps/api/core'
import { providerHasRemoteApiKeys, providerRemoteApiKeyChain } from '@/lib/provider-api-keys'
import { isUnusedRetiredProviderPreset } from '@/lib/retired-provider-presets'

type ProviderCustomHeader = {
  header: string
  value: string
}

type RegisterProviderRequest = {
  provider: string
  api_key?: string
  api_keys?: string[]
  base_url?: string
  custom_headers: ProviderCustomHeader[]
  models: string[]
}

async function registerRemoteProvider(provider: ModelProvider) {
  // Skip llamacpp - those are local models
  if (provider.provider === 'llamacpp') return

  const chain = providerRemoteApiKeyChain(provider)
  if (chain.length === 0) {
    console.log(`Provider ${provider.provider} has no API key, skipping registration`)
    return
  }

  const request: RegisterProviderRequest = {
    provider: provider.provider,
    api_key: chain[0],
    api_keys: chain.slice(1),
    base_url: provider.base_url,
    custom_headers: (provider.custom_header || []).map((h) => ({
      header: h.header,
      value: h.value,
    })),
    models: provider.models.map(e => e.id)
  }

  try {
    await invoke('register_provider_config', { request })
    console.debug(`Registered remote provider: ${provider.provider}`)
  } catch (error) {
    console.error(`Failed to register provider ${provider.provider}:`, error)
  }
}

// Re-seed in-memory provider keys from the OS keyring. Keys are no longer
// persisted to settings storage (stripped by useModelProvider.partialize), so
// after a reload the store has none; synchronous consumers (model-factory,
// presence checks) read provider.api_key, so we repopulate the runtime objects.
async function seedProviderKeysFromKeyring(
  providers: ModelProvider[],
  onEmptyKeyring?: (provider: string) => void
): Promise<ModelProvider[]> {
  return Promise.all(
    providers.map(async (provider) => {
      if (provider.provider === 'llamacpp') return provider
      try {
        const keys = await invoke<string[]>('get_provider_keys', {
          provider: provider.provider,
        })
        if (!keys || keys.length === 0) {
          if (Array.isArray(keys)) onEmptyKeyring?.(provider.provider)
          return provider
        }
        return {
          ...provider,
          api_key: keys[0],
          api_key_fallbacks: keys.slice(1),
        }
      } catch (error) {
        console.warn(
          `Failed to load keyring keys for ${provider.provider}:`,
          error
        )
        return provider
      }
    })
  )
}

// Re-seed keyring keys into the store for EVERY provider, including
// user-added custom ones (getProviders() only returns predefined + engine
// providers, so custom providers would otherwise stay keyless after a reload).
// Applies via updateProvider so it merges over the already-hydrated state.
async function applyKeyringKeys(): Promise<void> {
  const store = useModelProvider.getState()
  const emptyKeyrings = new Set<string>()
  const seeded = await seedProviderKeysFromKeyring(store.providers, (name) => emptyKeyrings.add(name))
  for (const p of seeded) {
    const current = store.providers.find((x) => x.provider === p.provider)
    if (p.api_key && p.api_key !== current?.api_key) {
      store.updateProvider(p.provider, {
        api_key: p.api_key,
        api_key_fallbacks: p.api_key_fallbacks,
      })
    }
  }
  // Never remove credentials or configured providers. Prune obsolete default
  // entries only after a successful keyring read confirms no saved API keys.
  for (const name of emptyKeyrings) {
    const current = useModelProvider.getState()
    const provider = current.providers.find((p) => p.provider === name)
    if (provider && current.selectedProvider !== name && isUnusedRetiredProviderPreset(provider)) {
      current.deleteProvider(name)
    }
  }
}

// Track which providers have been registered so we can unregister stale ones
let registeredProviderNames = new Set<string>()

// Effect to sync remote providers when providers change
const syncRemoteProviders = () => {
  const providers = useModelProvider.getState().providers
  const currentActive = new Set<string>()

  providers.forEach((provider) => {
    if (
      provider.active &&
      provider.provider !== 'llamacpp' &&
      providerHasRemoteApiKeys(provider)
    ) {
      registerRemoteProvider(provider)
      currentActive.add(provider.provider)
    }
  })

  // Unregister providers that were previously registered but are now inactive/removed
  for (const name of registeredProviderNames) {
    if (!currentActive.has(name)) {
      invoke('unregister_provider_config', { provider: name }).catch(() => {})
    }
  }

  registeredProviderNames = currentActive
}

export function DataProvider() {
  const { setProviders } = useModelProvider()
  const { setServers, setSettings } = useMCPServers()
  const { setAssistants } = useAssistant()
  const { setThreads } = useThreads()
  const setThreadsLoading = useThreads((s) => s.setThreadsLoading)
  // The thread fetch re-runs on extension re-registration; the sandbox sweep
  // should not.
  const sweptWorkspaces = useRef(false)
  const navigate = useNavigate()
  const serviceHub = useServiceHub()

  useEffect(() => {
    console.log('Initializing DataProvider...')
    serviceHub.providers().getProviders().then(async (fetched) => {
      setProviders(fetched)
      // Seed keyring keys into the merged store (predefined + engine + custom).
      await applyKeyringKeys()
      // Register active remote providers with the backend, keys now in place.
      useModelProvider.getState().providers.forEach((provider) => {
        if (provider.active) {
          registerRemoteProvider(provider)
          registeredProviderNames.add(provider.provider)
        }
      })
    })
    serviceHub
      .mcp()
      .getMCPConfig()
      .then((data) => {
        setServers(data.mcpServers ?? {})
        setSettings(data.mcpSettings ?? DEFAULT_MCP_SETTINGS)
      })
    serviceHub
      .assistants()
      .getAssistants()
      .then((data) => {
        // Only update assistants if we have valid data
        if (data && Array.isArray(data) && data.length > 0) {
          setAssistants(data as unknown as Assistant[])
        } else {
          setAssistants(null)
        }
      })
      .catch((error) => {
        console.warn('Failed to load assistants, keeping default:', error)
      })
    serviceHub.deeplink().getCurrent().then(handleDeepLink)

    let unsubscribeOpenUrl = () => {}
    serviceHub
      .deeplink()
      .onOpenUrl(handleDeepLink)
      .then((unsub) => {
        unsubscribeOpenUrl = unsub
      })

    // Listen for deep link events
    let unsubscribe = () => {}
    serviceHub
      .events()
      .listen(SystemEvent.DEEP_LINK, (event) => {
        const deep_link = event.payload as string
        handleDeepLink([deep_link])
      })
      .then((unsub) => {
        unsubscribe = unsub
      })
    return () => {
      unsubscribeOpenUrl()
      unsubscribe()
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [serviceHub])

  useEffect(() => {
    // fetchThreads throws while the Conversational extension is still loading
    // (startup race, e.g. reload mid-stream). Retry with backoff instead of
    // letting a single failed fetch leave the thread list permanently empty.
    let cancelled = false
    let attempt = 0
    let timer: ReturnType<typeof setTimeout> | undefined
    const load = () => {
      serviceHub
        .threads()
        .fetchThreads()
        .then((threads) => {
          if (cancelled) return
          // Never overwrite a populated list with an empty fetch result: an
          // empty array here is more likely a transient not-ready state than
          // the user having zero threads.
          if (
            threads.length === 0 &&
            Object.keys(useThreads.getState().threads).length > 0
          ) {
            return
          }
          setThreads(threads)
          setThreadsLoading(false)
          // Collect agent sandboxes whose thread is gone (crash, or a thread
          // deleted while the app was closed). Once per session, and only on a
          // non-empty result: sweeping against an empty list would delete live
          // sandboxes if this fetch were still a transient not-ready state.
          // Leftovers then wait for the next startup that does see threads.
          if (!sweptWorkspaces.current && threads.length > 0) {
            sweptWorkspaces.current = true
            sweepThreadWorkspaces(threads.map((t) => t.id))
          }
        })
        .catch(() => {
          if (cancelled) return
          if (attempt >= 20) {
            setThreadsLoading(false)
            return
          }
          attempt += 1
          timer = setTimeout(load, Math.min(1000, 150 * attempt))
        })
    }
    // A late (or re-)registration re-arms the fetch even after the bounded
    // retries above are exhausted, e.g. when extension setup itself failed
    // and only recovers later.
    const unsubscribe = ExtensionManager.getInstance().onRegistrationChange(
      () => {
        if (cancelled) return
        attempt = 0
        clearTimeout(timer)
        load()
      }
    )
    load()
    return () => {
      cancelled = true
      clearTimeout(timer)
      unsubscribe()
    }
  }, [serviceHub, setThreads, setThreadsLoading])

  // Sync remote providers with backend when providers change
  const providers = useModelProvider((s) => s.providers)
  useEffect(() => {
    syncRemoteProviders()
  }, [providers])

  useEffect(() => {
    const handler = () => {
      serviceHub.providers().getProviders().then(async (fetched) => {
        setProviders(fetched)
        await applyKeyringKeys()
        syncRemoteProviders()
      })
    }
    events.on(AppEvent.onModelImported, handler)
    return () => {
      events.off(AppEvent.onModelImported, handler)
    }
  }, [serviceHub, setProviders])

  const handleDeepLink = (urls: string[] | null) => {
    if (!urls) return
    console.log('Received deeplink:', urls)
    const deeplink = urls[0]
    if (deeplink) {
      const url = new URL(deeplink)
      const params = url.pathname.split('/').filter((str) => str.length > 0)

      if (params.length < 3) return undefined
      // const action = params[0]
      // const provider = params[1]
      navigate({ to: route.settings.model_providers })
    }
  }

  return null
}
