export const COMPONENT_RESTART_BASE_DELAY_MS = 1_000
export const COMPONENT_RESTART_MAX_DELAY_MS = 8_000
export const COMPONENT_RESTART_BURST_LIMIT = 5
export const COMPONENT_RESTART_BURST_WINDOW_MS = 30_000

export function componentRestartDelayMs(consecutiveFailures: number): number {
  if (consecutiveFailures <= 0) return 0
  const scaled =
    COMPONENT_RESTART_BASE_DELAY_MS * 2 ** (consecutiveFailures - 1)
  return Math.min(scaled, COMPONENT_RESTART_MAX_DELAY_MS)
}

export interface ComponentRestartDecision {
  readonly action: "restart" | "give-up"
  readonly delayMs: number
  /** Failure times still inside the burst window, for the next decision. */
  readonly recentFailures: readonly number[]
}

/**
 * Applies bounded restart backoff to one supervised component.
 *
 * Only failures inside the burst window count, so a component that runs for a
 * while between failures remains recoverable while an immediate crash loop is
 * stopped and exposed for manual recovery.
 */
export function decideComponentRestart(
  previousFailures: readonly number[],
  failedAt: number,
): ComponentRestartDecision {
  const recentFailures = [
    ...previousFailures.filter(
      (at) => failedAt - at < COMPONENT_RESTART_BURST_WINDOW_MS,
    ),
    failedAt,
  ]
  if (recentFailures.length > COMPONENT_RESTART_BURST_LIMIT) {
    return { action: "give-up", delayMs: 0, recentFailures }
  }
  return {
    action: "restart",
    delayMs: componentRestartDelayMs(recentFailures.length - 1),
    recentFailures,
  }
}
