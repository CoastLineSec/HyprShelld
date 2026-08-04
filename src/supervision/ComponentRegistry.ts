import type { ComponentHealth } from "./Component.ts"

export interface RegisteredComponent {
  readonly id: string
  readonly health: ComponentHealth
  restart(): Promise<void>
}

/** Named lifecycle controls shared by every supervised component. */
export class ComponentRegistry {
  private readonly components = new Map<string, RegisteredComponent>()

  register(component: RegisteredComponent): void {
    if (this.components.has(component.id)) {
      throw new Error(`Component ${component.id} is already registered`)
    }
    this.components.set(component.id, component)
  }

  unregister(componentId: string): void {
    this.components.delete(componentId)
  }

  has(componentId: string): boolean {
    return this.components.has(componentId)
  }

  get health(): readonly ComponentHealth[] {
    return [...this.components.values()]
      .sort((left, right) => left.id.localeCompare(right.id))
      .map((component) => component.health)
  }

  async restart(componentId: string): Promise<boolean> {
    const component = this.components.get(componentId)
    if (!component) return false
    await component.restart()
    return true
  }
}
