import type { AnimationsConfig } from "../../config/types.ts"
import type { DiagnosticService } from "../../diagnostics/DiagnosticService.ts"
import type { CommandRunner } from "../process/CommandRunner.ts"

const DASH_NAMESPACES = "^hyprshelld:dash:.*"
const COMMAND_TIMEOUT_MS = 3_000

/** The layer animation trees the speed control drives. */
const LAYER_TREES = ["layers", "layersIn", "layersOut"] as const

interface AnimationTreeNode {
  readonly name: string
  readonly enabled: boolean
  readonly bezier: string
  readonly style: string
}

/**
 * Applies the Dash Panel animation profile to the running compositor.
 *
 * The compositor owns two of the panel's motions — the fullscreen
 * hide/reveal slide and the deep-reveal open — so the animation toggle and
 * speed have to reach Hyprland itself. Nothing here touches a config file:
 * the profile is pushed as runtime state on start, on every configuration
 * apply, and again when Hyprland reloads its config (a reload re-asserts
 * the file state, wiping runtime rules).
 *
 * Two dialects, one authority. On the Lua config engine (`hyprctl eval`)
 * the full profile applies: a layer rule scoped to `hyprshelld:dash` namespaces
 * plus the layer animation trees re-emitted at the configured speed with
 * their existing curves preserved. On the legacy parser (`hyprctl keyword`)
 * only the namespace-scoped layer rule is pushed — deliberately: pushing
 * `animation layers,1,…` would force-enable layer animations on an instance
 * that globally disabled them, which is exactly the determinism the nested
 * test compositors rely on.
 *
 * Failures are reported and swallowed: a compositor that accepts neither
 * dialect costs animation control, never the shell.
 */
export class DashLayerAnimations {
  private parser: "lua" | "legacy" | "unknown" = "unknown"
  private readonly runner: CommandRunner
  private readonly instance: string
  private readonly diagnostics: Pick<DiagnosticService, "warning">

  constructor(
    runner: CommandRunner,
    instance: string,
    diagnostics: Pick<DiagnosticService, "warning">,
  ) {
    this.runner = runner
    this.instance = instance
    this.diagnostics = diagnostics
  }

  async apply(config: AnimationsConfig): Promise<void> {
    try {
      if (this.parser === "unknown") {
        this.parser = await this.detectParser()
      }
      if (this.parser === "lua") {
        await this.applyLua(config)
      } else {
        await this.applyKeywords(config)
      }
    } catch (error) {
      this.diagnostics.warning(
        "dash-animation-profile-failed",
        "The Dash Panel animation profile could not be applied",
        { message: error instanceof Error ? error.message : String(error) },
      )
    }
  }

  private async detectParser(): Promise<"lua" | "legacy"> {
    const probe = await this.hyprctl(["eval", "return true"])
    return probe !== null ? "lua" : "legacy"
  }

  private async applyLua(config: AnimationsConfig): Promise<void> {
    if (!config.enabled) {
      await this.evalOrThrow(
        `hl.layer_rule({ match = { namespace = "${DASH_NAMESPACES}" }, ` +
          "no_anim = true })",
      )
      return
    }
    const statements = [
      `hl.layer_rule({ match = { namespace = "${DASH_NAMESPACES}" }, ` +
        'no_anim = false, animation = "slide" })',
    ]
    const trees = await this.readAnimationTrees()
    for (const leaf of LAYER_TREES) {
      const node = trees.get(leaf)
      // A leaf we cannot read keeps its current curve and speed; the rule
      // above still applies, so enable/disable always works.
      if (!node || !node.enabled) continue
      const speed = this.speedFor(leaf, config.durationMs)
      const style = node.style.length > 0
        ? `, style = "${node.style}"`
        : ""
      statements.push(
        `hl.animation({ leaf = "${leaf}", enabled = true, ` +
          `speed = ${speed}, bezier = "${node.bezier}"${style} })`,
      )
    }
    const program = statements.join("; ")
    if (await this.hyprctl(["eval", program]) !== null) return
    // A curve name that was defined as a spring cannot be re-emitted as a
    // bezier; retry the whole profile on the default curve rather than
    // losing speed control.
    const fallback = statements
      .map((statement) => statement.replace(/bezier = "[^"]+"/, 'bezier = "default"'))
      .join("; ")
    await this.evalOrThrow(fallback)
  }

  private async applyKeywords(config: AnimationsConfig): Promise<void> {
    // Older instances reject `unset`; the rules below still express the
    // desired end state on a fresh instance, so the failure is ignored.
    await this.hyprctl(["keyword", "layerrule", `unset,${DASH_NAMESPACES}$`])
    const rule = config.enabled
      ? `animation slide,${DASH_NAMESPACES}$`
      : `noanim,${DASH_NAMESPACES}$`
    const result = await this.hyprctl(["keyword", "layerrule", rule])
    if (result === null) {
      throw new Error("the compositor accepted neither eval nor keyword")
    }
  }

  private speedFor(
    leaf: (typeof LAYER_TREES)[number],
    durationMs: number,
  ): number {
    // Hyprland speeds are deciseconds. Exits run at 40% so a leaving panel
    // never lingers, mirroring the stock layersOut-to-layers ratio.
    const base = durationMs / 100
    const value = leaf === "layersOut" ? Math.max(1, base * 0.4) : base
    return Math.round(value * 100) / 100
  }

  private async readAnimationTrees(): Promise<Map<string, AnimationTreeNode>> {
    const output = await this.hyprctl(["-j", "animations"])
    const trees = new Map<string, AnimationTreeNode>()
    if (output === null) return trees
    try {
      const parsed: unknown = JSON.parse(output)
      const nodes = Array.isArray(parsed) && Array.isArray(parsed[0])
        ? (parsed[0] as unknown[])
        : []
      for (const node of nodes) {
        if (typeof node !== "object" || node === null) continue
        const record = node as Record<string, unknown>
        if (typeof record.name !== "string") continue
        trees.set(record.name, {
          name: record.name,
          enabled: record.enabled === true,
          bezier: typeof record.bezier === "string" && record.bezier.length > 0
            ? record.bezier
            : "default",
          style: typeof record.style === "string" ? record.style : "",
        })
      }
    } catch {
      // Unreadable trees fall back to rule-only application.
    }
    return trees
  }

  private async evalOrThrow(program: string): Promise<void> {
    if (await this.hyprctl(["eval", program]) === null) {
      throw new Error("hyprctl eval rejected the animation profile")
    }
  }

  /** Runs hyprctl; answers stdout on success and null on any failure. */
  private async hyprctl(argv: readonly string[]): Promise<string | null> {
    const result = await this.runner.run(
      ["hyprctl", "--instance", this.instance, ...argv],
      { timeoutMs: COMMAND_TIMEOUT_MS },
    )
    if (!result.ok) return null
    const body = result.stdout.trim()
    if (/^error[: ]/i.test(body) || /can't work with/i.test(body)) return null
    return result.stdout
  }
}
