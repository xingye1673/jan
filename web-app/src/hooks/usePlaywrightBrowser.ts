import { useCallback, useRef, useState } from 'react'
import { useServiceHub } from '@/hooks/useServiceHub'
import { useMCPServers } from '@/hooks/useMCPServers'
import { toast } from 'sonner'

const NAME = 'playwright'

export function usePlaywrightBrowser() {
  const serviceHub = useServiceHub()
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
      toast.success(active ? 'Playwright MCP enabled' : 'Playwright MCP disabled')
    } catch {
      toast.error('Could not update Playwright MCP. Check MCP settings.')
    } finally {
      busy.current = false
      setIsLoading(false)
    }
  }, [config, serviceHub, editServer, syncServers])

  return { hasConfig: !!config, isActive: !!config?.active, isLoading, toggleBrowser }
}
