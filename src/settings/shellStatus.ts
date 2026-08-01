import { runShellCommand } from "./shellClient.ts"

export type ShellStatus =
  | { readonly kind: "running"; readonly status: Record<string, unknown> }
  | { readonly kind: "not-running" }
  | { readonly kind: "unavailable"; readonly reason: string }

export async function readShellStatus(): Promise<ShellStatus> {
  const outcome = await runShellCommand(["status"])
  if (outcome.kind === "ok") {
    return { kind: "running", status: outcome.result }
  }
  if (outcome.kind === "not-running") return { kind: "not-running" }
  return { kind: "unavailable", reason: outcome.reason }
}
