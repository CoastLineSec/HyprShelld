import type { StatusResponse } from "../application/status.ts"
import { runShellCommand } from "./shellClient.ts"

export type ShellStatus =
  | { readonly kind: "running"; readonly status: StatusResponse }
  | { readonly kind: "not-running" }
  | { readonly kind: "unavailable"; readonly reason: string }

export async function readShellStatus(): Promise<ShellStatus> {
  const outcome = await runShellCommand(["status"])
  if (outcome.kind === "ok") {
    // The shell is the sole producer of this JSON and its serializer
    // implements StatusResponse, so the parse is trusted to that shape here —
    // the one boundary where the wire becomes typed again.
    return {
      kind: "running",
      status: outcome.result as unknown as StatusResponse,
    }
  }
  if (outcome.kind === "not-running") return { kind: "not-running" }
  return { kind: "unavailable", reason: outcome.reason }
}
