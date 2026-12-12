// Model-facing names use Claude Code's readable server namespace by default.
// Only ambiguous, invalid, or overlong names use the deterministic legacy hash.
// Keep the mapping separate from the name: never split an alias to dispatch.
export type McpToolOrigin = { server: string; name: string }

const origins = new Map<string, McpToolOrigin>()
const MAX_NAME_LENGTH = 64
const validPart = /^[a-zA-Z0-9_-]+$/

function legacyAlias(tool: McpToolOrigin): string {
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
  return alias
}

function readableAlias(tool: McpToolOrigin): string | undefined {
  const { server, name } = tool
  const alias = `mcp__${server}__${name}`
  // Reserve the hashed namespace and prevent ambiguous boundaries, e.g.
  // ["a_", "b"] and ["a", "_b"] both otherwise produce mcp__a___b.
  // These rules depend only on the original identity, not registration order.
  if (
    !validPart.test(server) ||
    !validPart.test(name) ||
    server.includes('__') ||
    name.includes('__') ||
    server.endsWith('_') ||
    name.startsWith('_') ||
    alias.length > MAX_NAME_LENGTH
  ) {
    return undefined
  }
  return alias
}

function registerOrigin(alias: string, tool: McpToolOrigin): void {
  const existing = origins.get(alias)
  if (existing && (existing.server !== tool.server || existing.name !== tool.name)) {
    throw new Error('MCP tool identifier collision: ' + alias)
  }
  origins.set(alias, { server: tool.server, name: tool.name })
}

export function mcpToolAlias(tool: McpToolOrigin): string {
  const legacy = legacyAlias(tool)
  const alias = readableAlias(tool) ?? legacy
  registerOrigin(alias, tool)
  // Old stored tool calls may use the previous always-hashed name. Resolve it
  // for known origins, but do not advertise it as a second tool to the model.
  if (legacy !== alias) registerOrigin(legacy, tool)
  return alias
}

export function resolveMcpTool(alias: string): McpToolOrigin | undefined {
  return origins.get(alias)
}
