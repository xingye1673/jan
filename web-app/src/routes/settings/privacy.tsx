import { createFileRoute, redirect } from '@tanstack/react-router'
import { route } from '@/constants/routes'
export const Route = createFileRoute('/settings/privacy')({
  beforeLoad: () => { throw redirect({ to: route.settings.general }) },
})
