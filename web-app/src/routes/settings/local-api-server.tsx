import { createFileRoute, redirect } from '@tanstack/react-router'
import { route } from '@/constants/routes'
export const Route = createFileRoute('/settings/local-api-server')({
  beforeLoad: () => { throw redirect({ to: route.settings.general }) },
})
