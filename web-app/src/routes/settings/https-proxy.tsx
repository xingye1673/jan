import { createFileRoute, redirect } from '@tanstack/react-router'
import { route } from '@/constants/routes'
export const Route = createFileRoute('/settings/https-proxy')({
  beforeLoad: () => { throw redirect({ to: route.settings.general }) },
})
