export type ComponentState =
  | "starting"
  | "configuring"
  | "operational"
  | "restarting"
  | "failed"
  | "stopped"

export type ComponentKind = "presentation" | "service" | "application"

export interface ComponentHealth {
  readonly id: string
  readonly kind: ComponentKind
  readonly state: ComponentState
  readonly restarts: number
  readonly lastExitStatus: number | null
  readonly lastFailureCode: string | null
  readonly desiredConfigurationGeneration: number
  readonly appliedConfigurationGeneration: number
  readonly protocolVersion: number | null
  readonly nextRestartDelayMs: number | null
}

export type ComponentApplyResult = "applied" | "queued"

/**
 * A process supervised by the HyprShelld control plane.
 *
 * Configuration and status remain component-specific. Lifecycle and health do
 * not, so every worker can be observed and recovered through one contract.
 */
export interface SupervisedComponent<Configuration, Status> {
  readonly id: string
  readonly health: ComponentHealth
  start(configuration: Configuration): Promise<void>
  apply(configuration: Configuration): Promise<ComponentApplyResult>
  restart(): Promise<void>
  stop(): Promise<void>
  getStatus(): Promise<Status | null>
}
