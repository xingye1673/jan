import { useNavigate } from '@tanstack/react-router'
import { route } from '@/constants/routes'
import { useTranslation } from '@/i18n/react-i18next-compat'
import { Button } from '@/components/ui/button'
import HeaderPage from './HeaderPage'

export default function SetupScreen() {
  const { t } = useTranslation()
  const navigate = useNavigate()
  return (
    <div className="flex h-full flex-col">
      <HeaderPage />
      <div className="flex flex-1 flex-col items-center justify-center gap-4 px-6 text-center">
        <h1 className="font-studio text-xl font-medium">
          {t('setup:externalProviderTitle', { defaultValue: 'Connect a model provider' })}
        </h1>
        <p className="max-w-md text-sm text-muted-foreground">
          {t('setup:externalProviderDescription', { defaultValue: 'Connect oMLX, an OpenAI-compatible endpoint, or a cloud provider to start chatting.' })}
        </p>
        <Button onClick={() => navigate({ to: route.settings.model_providers })}>
          {t('setup:configureProvider', { defaultValue: 'Configure model provider' })}
        </Button>
      </div>
    </div>
  )
}
