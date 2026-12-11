import { createFileRoute, redirect } from '@tanstack/react-router'
import { route } from '@/constants/routes'
export const Route = createFileRoute('/settings/claude-code')({
  beforeLoad: () => { throw redirect({ to: route.settings.general }) },
})
