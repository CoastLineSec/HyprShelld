const MAX_OUTPUT_ID_LENGTH = 64

export function normalizeOutputId(
  connector: string | null,
  fallbackIndex: number,
): string {
  const normalized = (connector ?? "")
    .trim()
    .replace(/[^A-Za-z0-9._-]+/g, "-")
    .replace(/^-+|-+$/g, "")
    .slice(0, MAX_OUTPUT_ID_LENGTH)

  return normalized || `monitor-${Math.max(0, fallbackIndex)}`
}
