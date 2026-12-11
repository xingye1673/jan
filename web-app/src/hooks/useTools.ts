import { useEffect } from 'react'
import { mcpToolAlias } from '@/lib/mcp-tool-identity'
import { getServiceHub } from '@/hooks/useServiceHub'
import { SystemEvent } from '@/types/events'
import { useAppState } from './useAppState'
import { useToolAvailable } from './useToolAvailable'
import { ExtensionManager } from '@/lib/extension'
import { ExtensionTypeEnum, MCPExtension } from '@janhq/core'
import { mcpOrchestrator } from '@/lib/mcp-orchestrator/mcp-orchestrator'

export const useTools = () => {
  const updateTools = useAppState((state) => state.updateTools)
  const updateRagToolNames = useAppState((state) => state.updateRagToolNames)
  const updateMcpToolNames = useAppState((state) => state.updateMcpToolNames)
  const { isDefaultsInitialized, setDisabledTools, markDefaultsAsInitialized } = useToolAvailable()

  useEffect(() => {
    let generation = 0
    let disposed = false
    async function setTools() {
      const current = ++generation
      try {
        // A server connect/disconnect/tools-refresh fired this (mcp-update);
        // the orchestrator's per-request tool cache would otherwise only
        // notice via its own TTL, serving stale/reordered tools in the
        // meantime and destabilizing the KV-cache prefix Jan sends.
        mcpOrchestrator.invalidateCache()

        // Get MCP extension first
        const mcpExtension = ExtensionManager.getInstance().get<MCPExtension>(
          ExtensionTypeEnum.MCP
        )

        // Fetch tools and tool names in parallel
        const [mcpTools, ragToolNames] = await Promise.all([
          getServiceHub().mcp().getTools(),
          getServiceHub().rag().getToolNames?.() ?? Promise.resolve([]),
        ])

        if (disposed || current !== generation) return
        // Update MCP tools (raw names for UI; aliases for model calls).
        updateTools(mcpTools)

        updateMcpToolNames(mcpTools.filter((t) => !!t.server).map(mcpToolAlias))
        updateRagToolNames(ragToolNames)

        // Initialize default disabled tools for new users (only once)
        if (!isDefaultsInitialized() && mcpTools.length > 0 && mcpExtension?.getDefaultDisabledTools) {
          const defaultDisabled = await mcpExtension.getDefaultDisabledTools()
          if (disposed || current !== generation) return
          if (defaultDisabled.length > 0) {
            setDisabledTools(defaultDisabled)
            markDefaultsAsInitialized()
          }
        }
      } catch (error) {
        console.error('Failed to fetch MCP tools:', error)
      }
    }
    setTools()

    let unsubscribe = () => {}
    getServiceHub().events().listen(SystemEvent.MCP_UPDATE, setTools).then((unsub) => {
      // Unsubscribe from the event when the component unmounts
      if (disposed) unsub()
      else unsubscribe = unsub
    }).catch((error) => {
      console.error('Failed to set up MCP update listener:', error)
    })
    return () => {
      disposed = true
      unsubscribe()
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [])
}
