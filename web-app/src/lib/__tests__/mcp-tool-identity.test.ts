import { describe, expect, it } from 'vitest'
import { mcpToolAlias, resolveMcpTool } from '../mcp-tool-identity'

describe('MCP tool identity', () => {
  it('routes identical tools to distinct original servers', () => {
    const a = { server: 'playwright', name: 'browser_click' }
    const b = { server: 'playwright-work', name: 'browser_click' }
    expect(mcpToolAlias(a)).not.toBe(mcpToolAlias(b))
    expect(resolveMcpTool(mcpToolAlias(a))).toEqual(a)
    expect(resolveMcpTool(mcpToolAlias(b))).toEqual(b)
    expect(resolveMcpTool('browser_click')).toBeUndefined()
  })
  it('normalizes long and non-ASCII identifiers without merging them', () => {
    const a = { server: '测试'.repeat(50), name: 'fetch'.repeat(30) }
    const b = { ...a, server: a.server + '!' }
    const alias = mcpToolAlias(a)
    expect(alias.length).toBeLessThanOrEqual(64)
    expect(alias).toMatch(/^[a-zA-Z0-9_-]+$/)
    expect(alias).not.toBe(mcpToolAlias(b))
    expect(mcpToolAlias(a)).toBe(alias)
  })
})
