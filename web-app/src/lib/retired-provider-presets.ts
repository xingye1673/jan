import { providerModels } from '@/constants/models'
import { providerHasRemoteApiKeys } from './provider-api-keys'

// Recognize only unconfigured copies of the removed built-in presets.
// Existing user-added providers and configured legacy providers remain usable.
const retiredPresets: Record<string, {
  base_url: string
  explore_models_url: string
  modelIds: string[]
}> = {
  "azure": {
    "base_url": "https://YOUR-RESOURCE-NAME.openai.azure.com/openai/v1",
    "explore_models_url": "https://oai.azure.com/deployments",
    "modelIds": []
  },
  "mistral": {
    "base_url": "https://api.mistral.ai/v1",
    "explore_models_url": "https://docs.mistral.ai/getting-started/models/models_overview/",
    "modelIds": []
  },
  "groq": {
    "base_url": "https://api.groq.com/openai/v1",
    "explore_models_url": "https://console.groq.com/docs/models",
    "modelIds": []
  },
  "xai": {
    "base_url": "https://api.x.ai/v1",
    "explore_models_url": "https://docs.x.ai/overview",
    "modelIds": []
  },
  "gemini": {
    "base_url": "https://generativelanguage.googleapis.com/v1beta/openai",
    "explore_models_url": "https://ai.google.dev/gemini-api/docs/models/gemini",
    "modelIds": []
  },
  "minimax": {
    "base_url": "https://api.minimax.io/v1",
    "explore_models_url": "https://platform.minimax.io/docs/api-reference/text-openai-api",
    "modelIds": [
      "MiniMax-M2.7",
      "MiniMax-M2.7-highspeed",
      "MiniMax-M2.5",
      "MiniMax-M2.5-highspeed"
    ]
  },
  "huggingface": {
    "base_url": "https://router.huggingface.co/v1",
    "explore_models_url": "https://huggingface.co/models?pipeline_tag=text-generation&inference_provider=all",
    "modelIds": [
      "moonshotai/Kimi-K2-Instruct:groq",
      "deepseek-ai/DeepSeek-R1-0528",
      "deepseek-ai/DeepSeek-V3-0324"
    ]
  },
  "nvidia": {
    "base_url": "https://integrate.api.nvidia.com/v1",
    "explore_models_url": "https://build.nvidia.com/models",
    "modelIds": []
  }
}

export function isUnusedRetiredProviderPreset(provider: ModelProvider): boolean {
  const preset = retiredPresets[provider.provider]
  if (!preset ||
      provider.base_url !== preset.base_url ||
      provider.explore_models_url !== preset.explore_models_url ||
      providerHasRemoteApiKeys(provider) ||
      provider.custom_header?.length ||
      provider.supports_prompt_progress ||
      provider.api_type === 'anthropic') return false

  // Keep any custom settings or model additions/edits. Built-in model IDs
  // include both old manifest entries and the seeded capabilities catalog.
  if (provider.settings?.some((setting) =>
    (setting.key !== 'api-key' && setting.key !== 'base-url') ||
    (setting.key === 'api-key' && !!setting.controller_props?.value) ||
    (setting.key === 'base-url' && setting.controller_props?.value !== preset.base_url)
  )) return false
  const catalog = providerModels[provider.provider as keyof typeof providerModels]?.models
  const seedIds = new Set<string>([
    ...preset.modelIds,
    ...(Array.isArray(catalog) ? catalog : []),
  ])
  return (provider.models ?? []).every((model) =>
    seedIds.has(model.id) &&
    !model.displayName &&
    !Object.keys(model.settings ?? {}).length &&
    !(model as Model & { _userConfiguredCapabilities?: boolean })._userConfiguredCapabilities
  )
}
