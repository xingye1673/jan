import { describe, expect, it, vi } from 'vitest'
import { render, screen, fireEvent } from '@testing-library/react'
import SetupScreen from '../SetupScreen'
const { navigate } = vi.hoisted(() => ({ navigate: vi.fn() }))
vi.mock('@tanstack/react-router', () => ({ useNavigate: () => navigate }))
vi.mock('@/i18n/react-i18next-compat', () => ({
  useTranslation: () => ({ t: (key: string) => key }),
}))
vi.mock('../HeaderPage', () => ({ default: () => <div data-testid="header" /> }))
describe('Client-only setup', () => {
  it('offers only external provider configuration', () => {
    render(<SetupScreen />)
    expect(screen.getByText('setup:externalProviderTitle')).toBeInTheDocument()
    fireEvent.click(screen.getByText('setup:configureProvider'))
    expect(navigate).toHaveBeenCalledWith({ to: '/settings/providers' })
    expect(screen.queryByTestId('setup-model-card')).not.toBeInTheDocument()
    expect(screen.queryByTestId('analytic-consent')).not.toBeInTheDocument()
  })
})
