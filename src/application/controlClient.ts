import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

import {
  CONTROL_BUS_NAME,
  CONTROL_INTERFACE_NAME,
  CONTROL_OBJECT_PATH,
  CONTROL_PROTOCOL_VERSION,
  STATUS_SCHEMA_VERSION,
  parseControlCommand,
} from "./controlProtocol.ts"

const DEFAULT_TIMEOUT_MS = 2_500

export type ShellCommandOutcome =
  | Readonly<{ kind: "ok"; result: Record<string, unknown> }>
  | Readonly<{ kind: "not-running" }>
  | Readonly<{
      kind: "error"
      code: string
      reason: string
      exitCode: number
    }>

export interface ControlClientOptions {
  readonly cancellable?: Gio.Cancellable | null
  readonly timeoutMs?: number
}

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : String(error)
}

function nameHasNoOwner(error: unknown): boolean {
  return error instanceof GLib.Error &&
    (error.matches(Gio.DBusError, Gio.DBusError.SERVICE_UNKNOWN) ||
      error.matches(Gio.DBusError, Gio.DBusError.NAME_HAS_NO_OWNER))
}

function sessionBus(
  cancellable: Gio.Cancellable | null,
): Promise<Gio.DBusConnection> {
  return new Promise((resolve, reject) => {
    Gio.bus_get(Gio.BusType.SESSION, cancellable, (_source, result) => {
      try {
        resolve(Gio.bus_get_finish(result))
      } catch (error) {
        reject(error)
      }
    })
  })
}

async function call(
  method: string,
  parameters: GLib.Variant | null,
  replySignature: string,
  options: ControlClientOptions,
): Promise<GLib.Variant> {
  const cancellable = options.cancellable ?? null
  const bus = await sessionBus(cancellable)
  return new Promise((resolve, reject) => {
    bus.call(
      CONTROL_BUS_NAME,
      CONTROL_OBJECT_PATH,
      CONTROL_INTERFACE_NAME,
      method,
      parameters,
      new GLib.VariantType(replySignature),
      Gio.DBusCallFlags.NO_AUTO_START,
      options.timeoutMs ?? DEFAULT_TIMEOUT_MS,
      cancellable,
      (_source, result) => {
        try {
          resolve(bus.call_finish(result))
        } catch (error) {
          reject(error)
        }
      },
    )
  })
}

function requireProtocolVersion(version: number): void {
  if (version !== CONTROL_PROTOCOL_VERSION) {
    throw new Error(
      `unsupported daemon control protocol ${version}; expected ${CONTROL_PROTOCOL_VERSION}`,
    )
  }
}

function success(result: Record<string, unknown>): ShellCommandOutcome {
  return { kind: "ok", result }
}

function localError(
  code: string,
  reason: string,
  exitCode = 2,
): ShellCommandOutcome {
  return { kind: "error", code, reason, exitCode }
}

async function operation(
  method: "Reload" | "RestartComponent" | "Quit",
  parameters: GLib.Variant | null,
  successResult: Record<string, unknown>,
  options: ControlClientOptions,
): Promise<ShellCommandOutcome> {
  const response = await call(method, parameters, "(ubss)", options)
  const [version, accepted, code, message] =
    response.deepUnpack<[number, boolean, string, string]>()
  requireProtocolVersion(version)
  return accepted
    ? success(successResult)
    : localError(
        code || "request-rejected",
        message || code || "the daemon rejected the request",
        code === "unknown-component" ? 2 : 1,
      )
}

async function runCommand(
  args: readonly string[],
  options: ControlClientOptions,
): Promise<ShellCommandOutcome> {
  const parsedCommand = parseControlCommand(args)
  if (!parsedCommand.ok) {
    return localError(parsedCommand.code, parsedCommand.message)
  }
  const command = parsedCommand.command
  switch (command.kind) {
    case "ping": {
      const response = await call("Ping", null, "(us)", options)
      const [version, reply] = response.deepUnpack<[number, string]>()
      requireProtocolVersion(version)
      return success({ reply })
    }
    case "status": {
      const response = await call("GetStatus", null, "(uus)", options)
      const [version, schemaVersion, encoded] =
        response.deepUnpack<[number, number, string]>()
      requireProtocolVersion(version)
      if (schemaVersion !== STATUS_SCHEMA_VERSION) {
        return localError(
          "incompatible-status-schema",
          `unsupported daemon status schema ${schemaVersion}; expected ${STATUS_SCHEMA_VERSION}`,
        )
      }
      const parsed = JSON.parse(encoded)
      if (!parsed || typeof parsed !== "object" || Array.isArray(parsed)) {
        return localError(
          "invalid-status",
          "the daemon returned an invalid status snapshot",
          1,
        )
      }
      return success(parsed as Record<string, unknown>)
    }
    case "reload":
      return operation("Reload", null, { reloading: true }, options)
    case "quit":
      return operation("Quit", null, { quitting: true }, options)
    case "restart-component": {
      return operation(
        "RestartComponent",
        new GLib.Variant("(s)", [command.componentId]),
        { component: command.componentId, restarting: true },
        options,
      )
    }
    case "settings":
      return localError(
        "settings-launch-local",
        "Settings must be launched by the local command",
        1,
      )
  }
}

/** Calls the running daemon without allowing D-Bus activation. */
export async function runDaemonCommand(
  args: readonly string[],
  options: ControlClientOptions = {},
): Promise<ShellCommandOutcome> {
  try {
    return await runCommand(args, options)
  } catch (error) {
    if (nameHasNoOwner(error)) return { kind: "not-running" }
    return {
      kind: "error",
      code: "daemon-unavailable",
      reason: errorMessage(error),
      exitCode: 1,
    }
  }
}
