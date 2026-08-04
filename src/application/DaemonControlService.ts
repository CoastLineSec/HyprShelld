import Gio from "gi://Gio?version=2.0"
import GLib from "gi://GLib?version=2.0"

import type { StatusResponse } from "./status.ts"
import {
  CONTROL_ACCEPTED,
  CONTROL_INTROSPECTION_XML,
  CONTROL_OBJECT_PATH,
  CONTROL_PROTOCOL_VERSION,
  STATUS_SCHEMA_VERSION,
  type ControlOperationResult,
} from "./controlProtocol.ts"

export interface DaemonControlHandlers {
  getStatus(): Promise<StatusResponse>
  reload(): void
  restartComponent(componentId: string): Promise<ControlOperationResult>
  quit(): void
  failed(operation: string, error: unknown): void
}

function operationVariant(result: ControlOperationResult): GLib.Variant {
  return new GLib.Variant("(ubss)", [
    CONTROL_PROTOCOL_VERSION,
    result.accepted,
    result.code,
    result.message,
  ])
}

/** The daemon-owned, versioned session-bus control surface. */
export class DaemonControlService {
  private readonly handlers: DaemonControlHandlers
  private exported: Gio.DBusExportedObject | null = null

  constructor(handlers: DaemonControlHandlers) {
    this.handlers = handlers
  }

  export(connection: Gio.DBusConnection): void {
    if (this.exported) {
      throw new Error("The daemon control object is already exported")
    }

    const implementation = {
      PingAsync: (
        _parameters: readonly unknown[],
        invocation: Gio.DBusMethodInvocation,
      ): void => {
        invocation.return_value(
          new GLib.Variant("(us)", [CONTROL_PROTOCOL_VERSION, "pong"]),
        )
      },
      GetStatusAsync: (
        _parameters: readonly unknown[],
        invocation: Gio.DBusMethodInvocation,
      ): void => {
        void this.handlers.getStatus().then(
          (status) => {
            invocation.return_value(
              new GLib.Variant("(uus)", [
                CONTROL_PROTOCOL_VERSION,
                STATUS_SCHEMA_VERSION,
                JSON.stringify(status),
              ]),
            )
          },
          (error) => {
            this.handlers.failed("status", error)
            invocation.return_dbus_error(
              "io.github.coastlinesec.hyprshelld.Error.StatusUnavailable",
              "Daemon status is temporarily unavailable",
            )
          },
        )
      },
      ReloadAsync: (
        _parameters: readonly unknown[],
        invocation: Gio.DBusMethodInvocation,
      ): void => {
        try {
          this.handlers.reload()
          invocation.return_value(operationVariant(CONTROL_ACCEPTED))
        } catch (error) {
          this.handlers.failed("reload", error)
          invocation.return_value(
            operationVariant({
              accepted: false,
              code: "reload-request-failed",
              message: "Configuration reload could not be requested",
            }),
          )
        }
      },
      RestartComponentAsync: (
        parameters: readonly [string],
        invocation: Gio.DBusMethodInvocation,
      ): void => {
        const componentId = parameters[0]
        void this.handlers.restartComponent(componentId).then(
          (result) => invocation.return_value(operationVariant(result)),
          (error) => {
            this.handlers.failed("restart-component", error)
            invocation.return_value(
              operationVariant({
                accepted: false,
                code: "component-restart-failed",
                message: `Component ${componentId} could not be restarted`,
              }),
            )
          },
        )
      },
      QuitAsync: (
        _parameters: readonly unknown[],
        invocation: Gio.DBusMethodInvocation,
      ): void => {
        invocation.return_value(operationVariant(CONTROL_ACCEPTED))
        this.handlers.quit()
      },
    }

    const exported = Gio.DBusExportedObject.wrapJSObject(
      CONTROL_INTROSPECTION_XML,
      implementation,
    )
    exported.export(connection, CONTROL_OBJECT_PATH)
    this.exported = exported
  }

  unexport(): void {
    this.exported?.unexport()
    this.exported = null
  }
}
