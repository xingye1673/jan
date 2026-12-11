/** Built-in inference engines are not exposed as chat providers. */
export function isBuiltInInferenceProvider(name: string): boolean {
  return ['llamacpp', 'llama.cpp', 'mlx'].includes(name.toLowerCase())
}
