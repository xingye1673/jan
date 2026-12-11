import { useCallback, useRef, useState } from 'react'
import { useServiceHub } from '@/hooks/useServiceHub'
import { useMCPServers } from '@/hooks/useMCPServers'
import { toast } from 'sonner'
import { useTranslation } from '@/i18n/react-i18next-compat'

const NAME = 'playwright'

export function usePlaywrightBrowser() {
  const serviceHub = useServiceHub()
  const { t } = useTranslation()
  const { mcpServers, editServer, syncServers } = useMCPServers()
  const config = mcpServers[NAME]
  const [isLoading, setIsLoading] = useState(false)
  const busy = useRef(false)

  const toggleBrowser = useCallback(async () => {
    if (busy.current || !config) return
    busy.current = true
    setIsLoading(true)
    const active = !config.active
    try {
      if (active) {
        await serviceHub.mcp().activateMCPServer(NAME, { ...config, active })
      } else {
        await serviceHub.mcp().deactivateMCPServer(NAME)
      }
      editServer(NAME, { ...config, active })
      await syncServers()
      toast.success(t(active ? 'mcp-servers:playwright.enabled' : 'mcp-servers:playwright.disabled'))
    } catch {
      toast.error(t('mcp-servers:playwright.updateFailed'))
    } finally {
      busy.current = false
      setIsLoading(false)
    }
  }, [config, serviceHub, editServer, syncServers, t])

  return { hasConfig: !!config, isActive: !!config?.active, isLoading, toggleBrowser }
}
