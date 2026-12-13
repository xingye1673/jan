import { describe, expect, it } from 'vitest'
import { buildReasoningProviderOptions, buildCompatibleReasoningParams, getReasoningControlMode } from '../reasoningProviderOptions'

const modelWith = (settings: Record<string, unknown>, id?: string) =>
  ({ id, settings }) as unknown as Model

const reasoning = (value: string) => ({
  reasoning: { controller_props: { value } },
})
const budget = (value: string) => ({
  thinking_budget_tokens: { controller_props: { value } },
})

describe('buildReasoningProviderOptions', () => {
  it('returns undefined for unknown/local providers', () => {
    expect(
      buildReasoningProviderOptions('llamacpp', modelWith(reasoning('on')))
    ).toBeUndefined()
    expect(buildReasoningProviderOptions('mlx', null)).toBeUndefined()
  })

  describe('google', () => {
    it('maps reasoning off to a zero thinking budget', () => {
      expect(
        buildReasoningProviderOptions('google', modelWith(reasoning('off')))
      ).toEqual({ google: { thinkingConfig: { thinkingBudget: 0 } } })
    })

    it('maps reasoning on to a dynamic budget with thought summaries', () => {
      expect(
        buildReasoningProviderOptions('google', modelWith(reasoning('on')))
      ).toEqual({
        google: { thinkingConfig: { thinkingBudget: -1, includeThoughts: true } },
      })
    })

    it('enables dynamic thinking when only a budget level is set', () => {
      expect(
        buildReasoningProviderOptions('google', modelWith(budget('high')))
      ).toEqual({
        google: { thinkingConfig: { thinkingBudget: -1, includeThoughts: true } },
      })
    })

    it('returns undefined when reasoning is auto with no level', () => {
      expect(
        buildReasoningProviderOptions('google', modelWith(reasoning('auto')))
      ).toBeUndefined()
    })

    it('matches the real gemini provider id too', () => {
      expect(
        buildReasoningProviderOptions('gemini', modelWith(reasoning('on')))
      ).toEqual({
        google: { thinkingConfig: { thinkingBudget: -1, includeThoughts: true } },
      })
    })
  })

  describe('anthropic', () => {
    it('maps reasoning off to disabled thinking', () => {
      expect(
        buildReasoningProviderOptions('anthropic', modelWith(reasoning('off')))
      ).toEqual({ anthropic: { thinking: { type: 'disabled' } } })
    })

    it('maps reasoning on to adaptive thinking (no token guess)', () => {
      expect(
        buildReasoningProviderOptions('anthropic', modelWith(reasoning('on')))
      ).toEqual({
        anthropic: { thinking: { type: 'adaptive', display: 'summarized' } },
      })
    })

    it('returns undefined at provider default', () => {
      expect(
        buildReasoningProviderOptions('anthropic', modelWith({}))
      ).toBeUndefined()
    })

    it('sends adaptive thinking with summarized display on 4.7+ models', () => {
      expect(
        buildReasoningProviderOptions(
          'anthropic',
          modelWith(reasoning('on'), 'claude-opus-4-8')
        )
      ).toEqual({
        anthropic: { thinking: { type: 'adaptive', display: 'summarized' } },
      })
    })

    it('omits display on 4.6 models (display shipped with 4.7)', () => {
      expect(
        buildReasoningProviderOptions(
          'anthropic',
          modelWith(reasoning('on'), 'claude-sonnet-4-6')
        )
      ).toEqual({ anthropic: { thinking: { type: 'adaptive' } } })
    })

    it('uses enabled + budget_tokens on pre-4.6 models (adaptive 400s there)', () => {
      expect(
        buildReasoningProviderOptions(
          'anthropic',
          modelWith(reasoning('on'), 'claude-sonnet-4-5')
        )
      ).toEqual({
        anthropic: { thinking: { type: 'enabled', budgetTokens: 8192 } },
      })
      expect(
        buildReasoningProviderOptions(
          'anthropic',
          modelWith({ ...budget('high') }, 'claude-haiku-4-5-20251001')
        )
      ).toEqual({
        anthropic: { thinking: { type: 'enabled', budgetTokens: 16384 } },
      })
    })
  })

  describe('openai', () => {
    it('maps each concrete budget level to a reasoning effort', () => {
      const cases: Array<[string, string]> = [
        ['low', 'low'],
        ['medium', 'medium'],
        ['high', 'high'],
        ['xhigh', 'xhigh'],
      ]
      for (const [level, effort] of cases) {
        expect(
          buildReasoningProviderOptions('openai', modelWith(budget(level)))
        ).toEqual({
          openai: { reasoningEffort: effort, reasoningSummary: 'auto' },
        })
      }
    })

    it('treats unlimited as no explicit effort (model default)', () => {
      expect(
        buildReasoningProviderOptions('openai', modelWith(budget('unlimited')))
      ).toBeUndefined()
    })

    it('returns undefined when no level is chosen (reasoning off has no effort)', () => {
      expect(
        buildReasoningProviderOptions('openai', modelWith(reasoning('off')))
      ).toBeUndefined()
      expect(buildReasoningProviderOptions('openai', modelWith({}))).toBeUndefined()
    })
  })
})

describe('compatible reasoning control', () => {
  it('shows effort for custom OpenAI-compatible providers and OpenRouter', () => {
    for (const provider of ['omlx', 'my-proxy', 'openrouter', 'openai', 'azure']) {
      expect(getReasoningControlMode({ provider })).toBe('effort')
    }
  })

  it('preserves native controls and follows the Anthropic wire format', () => {
    expect(getReasoningControlMode({ provider: 'my-proxy', api_type: 'anthropic' })).toBe('toggle')
    expect(getReasoningControlMode({ provider: 'anthropic' })).toBe('toggle')
    expect(getReasoningControlMode({ provider: 'gemini' })).toBe('toggle')
    expect(getReasoningControlMode({ provider: 'llamacpp' })).toBe('local')
    expect(getReasoningControlMode(undefined)).toBeUndefined()
    expect(getReasoningControlMode({ provider: 'mlx' })).toBeUndefined()
  })

  it('omits any reasoning field at default or for unknown levels', () => {
    expect(buildCompatibleReasoningParams(null)).toEqual({})
    expect(buildCompatibleReasoningParams(modelWith({}))).toEqual({})
    for (const value of ['auto', 'unlimited', 'unsupported']) {
      expect(buildCompatibleReasoningParams(modelWith(budget(value)))).toEqual({})
    }
  })

  it('requests disabled reasoning on compatible and official OpenAI endpoints', () => {
    expect(buildCompatibleReasoningParams(modelWith(budget('none')))).toEqual({
      reasoning_effort: 'none',
    })
    expect(buildReasoningProviderOptions('openai', modelWith(budget('none')))).toEqual({
      openai: { reasoningEffort: 'none' },
    })
  })

  it('uses OpenRouter unified reasoning and leaves auto untouched', () => {
    expect(buildCompatibleReasoningParams(modelWith(budget('none')), 'openrouter')).toEqual({
      reasoning: { effort: 'none' },
    })
    expect(buildCompatibleReasoningParams(modelWith(budget('high')), 'openrouter')).toEqual({
      reasoning: { effort: 'high' },
    })
    expect(buildCompatibleReasoningParams(modelWith({}), 'openrouter')).toEqual({})
  })

  it('sends only the explicitly selected effort', () => {
    for (const value of ['low', 'medium', 'high', 'xhigh']) {
      expect(buildCompatibleReasoningParams(modelWith(budget(value)))).toEqual({
        reasoning_effort: value,
      })
    }
  })
})
