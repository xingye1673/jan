// Model-facing MCP identifiers are separate from server-native names.
// Keep them stable across toggles, within the 64-character function-name limit,
// and distinct even when punctuation, truncation, or separators collide.
export type McpToolOrigin = { server: string; name: string }

const origins = new Map<string, McpToolOrigin>()
export function mcpToolAlias(tool: McpToolOrigin): string {
  const identity = JSON.stringify([tool.server, tool.name])
  let a = 2166136261
  let b = 0x9e3779b9
  for (let i = 0; i < identity.length; i++) {
    const c = identity.charCodeAt(i)
    a = Math.imul(a ^ c, 16777619)
    b = Math.imul(b ^ c, 2246822519)
  }
  const hash = (a >>> 0).toString(16).padStart(8, '0') +
    (b >>> 0).toString(16).padStart(8, '0')
  const clean = (s: string) => s.replace(/[^a-zA-Z0-9_-]/g, '_')
  const stem = 'mcp__' + clean(tool.server).slice(0, 20) + '__' + clean(tool.name)
  const alias = stem.slice(0, 46) + '__' + hash
  const existing = origins.get(alias)
  if (existing && (existing.server !== tool.server || existing.name !== tool.name)) {
    throw new Error('MCP tool identifier collision: ' + alias)
  }
  origins.set(alias, { server: tool.server, name: tool.name })
  return alias
}

export function resolveMcpTool(alias: string): McpToolOrigin | undefined {
  return origins.get(alias)
}
