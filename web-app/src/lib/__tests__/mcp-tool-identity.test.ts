import { describe, expect, it } from 'vitest'
import { mcpToolAlias, resolveMcpTool } from '../mcp-tool-identity'

describe('MCP tool identity', () => {
  it('uses readable names without hashes for ordinary MCP tools', () => {
    const a = { server: 'playwright', name: 'browser_click' }
    const b = { server: 'playwright-work', name: 'browser_click' }
    const alias = mcpToolAlias(a)
    expect(alias).toBe('mcp__playwright__browser_click')
    expect(mcpToolAlias(b)).toBe('mcp__playwright-work__browser_click')
    expect(mcpToolAlias(a)).toBe(alias)
    expect(resolveMcpTool(alias)).toEqual(a)
    expect(resolveMcpTool(mcpToolAlias(b))).toEqual(b)
    expect(resolveMcpTool('browser_click')).toBeUndefined()
  })

  it('recognizes the legacy alias without exposing it as a second tool', () => {
    const origin = { server: 'playwright', name: 'browser_click' }
    expect(mcpToolAlias(origin)).toBe('mcp__playwright__browser_click')
    expect(resolveMcpTool('mcp__playwright__browser_click__5a3862a11cb880ad')).toEqual(origin)
  })

  it('allows readable names up to the API length limit', () => {
    const origin = { server: 'a'.repeat(30), name: 'b'.repeat(27) }
    const alias = mcpToolAlias(origin)
    expect(alias).toBe(`mcp__${origin.server}__${origin.name}`)
    expect(alias.length).toBe(64)
    expect(resolveMcpTool(alias)).toEqual(origin)
    const longer = { ...origin, name: origin.name + 'b' }
    const shortened = mcpToolAlias(longer)
    expect(shortened.length).toBeLessThanOrEqual(64)
    expect(shortened).not.toBe(alias)
    expect(resolveMcpTool(shortened)).toEqual(longer)
  })

  it('disambiguates separators without depending on registration order', () => {
    for (const [a, b] of [
      [{ server: 'a_', name: 'b' }, { server: 'a', name: '_b' }],
      [{ server: 'a__b', name: 'c' }, { server: 'a', name: 'b__c' }],
      [{ server: 'space name', name: 'read' }, { server: 'space_name', name: 'read' }],
    ]) {
      const first = mcpToolAlias(a)
      const second = mcpToolAlias(b)
      expect(first).not.toBe(second)
      expect(resolveMcpTool(first)).toEqual(a)
      expect(resolveMcpTool(second)).toEqual(b)
      expect(mcpToolAlias(b)).toBe(second)
      expect(mcpToolAlias(a)).toBe(first)
    }
    expect(mcpToolAlias({ server: 'space_name', name: 'read' })).toBe('mcp__space_name__read')
  })

  it('normalizes long and non-ASCII identifiers without merging them', () => {
    const a = { server: '测试'.repeat(50), name: 'fetch'.repeat(30) }
    const b = { ...a, server: a.server + '!' }
    const alias = mcpToolAlias(a)
    expect(alias.length).toBeLessThanOrEqual(64)
    expect(alias).toMatch(/^[a-zA-Z0-9_-]+$/)
    expect(alias).not.toBe(mcpToolAlias(b))
    expect(mcpToolAlias(a)).toBe(alias)
    expect(resolveMcpTool(alias)).toEqual(a)
    expect(resolveMcpTool(mcpToolAlias(b))).toEqual(b)
  })
})
