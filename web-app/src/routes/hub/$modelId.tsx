import { createFileRoute, redirect } from '@tanstack/react-router'
import { route } from '@/constants/routes'
export const Route = createFileRoute('/hub/$modelId')({
  validateSearch: (search: Record<string, unknown>): { repo: string } => ({ repo: search.repo as string }),
  beforeLoad: () => { throw redirect({ to: route.settings.model_providers }) },
})
