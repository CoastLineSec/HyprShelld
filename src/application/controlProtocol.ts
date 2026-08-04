export const CONTROL_BUS_NAME = "io.github.coastlinesec.hyprshelld"
export const CONTROL_OBJECT_PATH = "/io/github/coastlinesec/hyprshelld/Control"
export const CONTROL_INTERFACE_NAME =
  "io.github.coastlinesec.hyprshelld.Control1"
export const CONTROL_PROTOCOL_VERSION = 1
export const STATUS_SCHEMA_VERSION = 1

export const CONTROL_INTROSPECTION_XML = `
<node>
  <interface name="${CONTROL_INTERFACE_NAME}">
    <method name="Ping">
      <arg name="protocol_version" type="u" direction="out"/>
      <arg name="reply" type="s" direction="out"/>
    </method>
    <method name="GetStatus">
      <arg name="protocol_version" type="u" direction="out"/>
      <arg name="status_schema_version" type="u" direction="out"/>
      <arg name="status_json" type="s" direction="out"/>
    </method>
    <method name="Reload">
      <arg name="protocol_version" type="u" direction="out"/>
      <arg name="accepted" type="b" direction="out"/>
      <arg name="code" type="s" direction="out"/>
      <arg name="message" type="s" direction="out"/>
    </method>
    <method name="RestartComponent">
      <arg name="component_id" type="s" direction="in"/>
      <arg name="protocol_version" type="u" direction="out"/>
      <arg name="accepted" type="b" direction="out"/>
      <arg name="code" type="s" direction="out"/>
      <arg name="message" type="s" direction="out"/>
    </method>
    <method name="Quit">
      <arg name="protocol_version" type="u" direction="out"/>
      <arg name="accepted" type="b" direction="out"/>
      <arg name="code" type="s" direction="out"/>
      <arg name="message" type="s" direction="out"/>
    </method>
  </interface>
</node>
`

export interface ControlOperationResult {
  readonly accepted: boolean
  readonly code: string
  readonly message: string
}

export const CONTROL_ACCEPTED: ControlOperationResult = Object.freeze({
  accepted: true,
  code: "accepted",
  message: "",
})

export type ControlCommand =
  | Readonly<{ kind: "ping" }>
  | Readonly<{ kind: "status" }>
  | Readonly<{ kind: "reload" }>
  | Readonly<{ kind: "quit" }>
  | Readonly<{ kind: "settings" }>
  | Readonly<{ kind: "restart-component"; componentId: string }>

type SimpleControlCommandKind = Exclude<
  ControlCommand["kind"],
  "restart-component"
>

export type ControlCommandParseResult =
  | Readonly<{ ok: true; command: ControlCommand }>
  | Readonly<{ ok: false; code: string; message: string }>

/** Parses the public CLI grammar without contacting or activating the daemon. */
export function parseControlCommand(
  args: readonly string[],
): ControlCommandParseResult {
  const name = args[0] ?? "status"
  if (["ping", "status", "reload", "quit", "settings"].includes(name)) {
    if (args.length !== 1 && !(name === "status" && args.length === 0)) {
      return {
        ok: false,
        code: "invalid-command",
        message: `Usage: hyprshelld ${name}`,
      }
    }
    return {
      ok: true,
      command: { kind: name as SimpleControlCommandKind },
    }
  }
  if (name === "component") {
    if (args[1] !== "restart" || !args[2] || args.length !== 3) {
      return {
        ok: false,
        code: "invalid-component-command",
        message: "Usage: hyprshelld component restart <component-id>",
      }
    }
    return {
      ok: true,
      command: { kind: "restart-component", componentId: args[2] },
    }
  }
  return {
    ok: false,
    code: "unknown-command",
    message: `Unknown command: ${name}`,
  }
}
