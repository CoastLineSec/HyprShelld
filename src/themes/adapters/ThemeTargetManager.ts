import type { ThemeTargetStatus } from "../types.ts"
import type { ThemeTargetAdapter, ThemeTargetRequest } from "./types.ts"

export class ThemeTargetManager {
  private readonly adapters: readonly ThemeTargetAdapter[]

  constructor(adapters: readonly ThemeTargetAdapter[]) {
    this.adapters = adapters
  }

  async apply(
    requests: ReadonlyMap<ThemeTargetStatus["id"], ThemeTargetRequest>,
  ): Promise<readonly ThemeTargetStatus[]> {
    const statuses = await Promise.all(this.adapters.map(async (adapter) => {
      const request = requests.get(adapter.id)
      if (!request) {
        return Object.freeze({
          id: adapter.id,
          requestedMode: "default" as const,
          effectiveMode: "default" as const,
          state: "failed" as const,
          detected: false,
          generationFingerprint: null,
          reload: "not-requested" as const,
          fallbackReason: "read-failed" as const,
        })
      }
      try {
        return await adapter.apply(request)
      } catch {
        return Object.freeze({
          id: adapter.id,
          requestedMode: request.requestedMode,
          effectiveMode: "default" as const,
          state: "failed" as const,
          detected: false,
          generationFingerprint: null,
          reload: "not-requested" as const,
          fallbackReason: "write-failed" as const,
        })
      }
    }))
    return Object.freeze([...statuses].sort((left, right) =>
      left.id.localeCompare(right.id)
    ))
  }
}
