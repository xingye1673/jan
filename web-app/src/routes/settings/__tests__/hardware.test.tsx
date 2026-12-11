import { describe, expect, it, vi } from 'vitest'
import { Route } from '../hardware'
vi.mock('@tanstack/react-router', () => ({
  createFileRoute: () => (config: unknown) => config,
  redirect: (options: unknown) => options,
}))
describe('Retired hardware route', () => {
  it('redirects old bookmarks to General settings', () => {
    const config = Route as unknown as { beforeLoad: () => never }
    let destination: unknown
    try { config.beforeLoad() } catch (error) { destination = error }
    expect(destination).toEqual({ to: '/settings/general' })
  })
})
