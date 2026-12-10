import { beforeEach, describe, expect, it, vi } from 'vitest'
import { act, renderHook } from '@testing-library/react'
import { usePlaywrightBrowser } from '../usePlaywrightBrowser'

const mocks = vi.hoisted(() => ({
  config: undefined as Record<string, unknown> | undefined,
  activate: vi.fn(),
  deactivate: vi.fn(),
  edit: vi.fn(),
  sync: vi.fn(),
  error: vi.fn(),
}))
vi.mock('@/hooks/useServiceHub', () => ({
  useServiceHub: () => ({ mcp: () => ({
    activateMCPServer: mocks.activate, deactivateMCPServer: mocks.deactivate,
  }) }),
}))
vi.mock('@/hooks/useMCPServers', () => ({
  useMCPServers: () => ({
    mcpServers: mocks.config ? { playwright: mocks.config } : {},
    editServer: mocks.edit, syncServers: mocks.sync,
  }),
}))
vi.mock('sonner', () => ({ toast: { success: vi.fn(), error: mocks.error } }))

describe('Playwright browser shortcut', () => {
  beforeEach(() => {
    vi.resetAllMocks()
    mocks.config = { command: 'npx', args: ['@playwright/mcp@latest', '--extension'],
      env: { PLAYWRIGHT_MCP_EXTENSION_TOKEN: 'test-placeholder' }, active: false, official: true }
  })
  it('starts the configured server and preserves its credentials', async () => {
    const { result } = renderHook(() => usePlaywrightBrowser())
    await act(async () => { await result.current.toggleBrowser() })
    const expected = { ...mocks.config, active: true }
    expect(mocks.activate).toHaveBeenCalledWith('playwright', expected)
    expect(mocks.edit).toHaveBeenCalledWith('playwright', expected)
    expect(mocks.sync).toHaveBeenCalledOnce()
  })
  it('stops an active server', async () => {
    mocks.config = { ...mocks.config, active: true }
    const { result } = renderHook(() => usePlaywrightBrowser())
    await act(async () => { await result.current.toggleBrowser() })
    expect(mocks.deactivate).toHaveBeenCalledWith('playwright')
    expect(mocks.edit).toHaveBeenCalledWith('playwright', { ...mocks.config, active: false })
  })
  it('does not persist an activation that fails', async () => {
    mocks.activate.mockRejectedValueOnce(new Error('failed'))
    const { result } = renderHook(() => usePlaywrightBrowser())
    await act(async () => { await result.current.toggleBrowser() })
    expect(mocks.edit).not.toHaveBeenCalled()
    expect(mocks.error).toHaveBeenCalledOnce()
    expect(result.current.isLoading).toBe(false)
  })
  it('does not start anything when unconfigured', async () => {
    mocks.config = undefined
    const { result } = renderHook(() => usePlaywrightBrowser())
    expect(result.current.hasConfig).toBe(false)
    await act(async () => { await result.current.toggleBrowser() })
    expect(mocks.activate).not.toHaveBeenCalled()
  })
})
