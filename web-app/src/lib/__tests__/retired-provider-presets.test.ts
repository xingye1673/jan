import { describe, expect, it } from 'vitest'
import { predefinedProviders } from '@/constants/providers'
import { isUnusedRetiredProviderPreset } from '../retired-provider-presets'

const legacy: ModelProvider = {
  provider: 'gemini',
  active: true,
  base_url: "https://generativelanguage.googleapis.com/v1beta/openai",
  explore_models_url: "https://ai.google.dev/gemini-api/docs/models/gemini",
  settings: [],
  models: [{ id: 'gemini-2.5-pro' }],
}

describe('retired provider presets', () => {
  it('ships only the three retained presets', () => {
    expect(predefinedProviders.map((p) => p.provider)).toEqual(['openai', 'anthropic', 'openrouter'])
  })
  it('identifies only an unused legacy preset', () => {
    expect(isUnusedRetiredProviderPreset(legacy)).toBe(true)
    expect(isUnusedRetiredProviderPreset({ ...legacy, api_key: 'configured' })).toBe(false)
    expect(isUnusedRetiredProviderPreset({ ...legacy, models: [{ id: 'custom-model' }] })).toBe(false)
    expect(isUnusedRetiredProviderPreset({ ...legacy, base_url: 'http://localhost:8000/v1' })).toBe(false)
    expect(isUnusedRetiredProviderPreset({ ...legacy, explore_models_url: undefined })).toBe(false)
    expect(isUnusedRetiredProviderPreset({ ...legacy, models: [{ id: 'gemini-2.5-pro', displayName: 'My Gemini' }] })).toBe(false)
    expect(isUnusedRetiredProviderPreset({ ...legacy, provider: 'omlx' })).toBe(false)
  })
})
