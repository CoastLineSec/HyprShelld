import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

import {
  CONTROL_BUS_NAME,
  CONTROL_INTERFACE_NAME,
  CONTROL_INTROSPECTION_XML,
  CONTROL_OBJECT_PATH,
  CONTROL_PROTOCOL_VERSION,
  STATUS_SCHEMA_VERSION,
  parseControlCommand,
} from "../src/application/controlProtocol.ts"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))
const read = (...parts) => readFileSync(join(projectRoot, ...parts), "utf8")

test("the daemon control interface has one stable versioned identity", () => {
  assert.equal(CONTROL_BUS_NAME, "io.github.coastlinesec.hyprshelld")
  assert.equal(
    CONTROL_INTERFACE_NAME,
    "io.github.coastlinesec.hyprshelld.Control1",
  )
  assert.equal(
    CONTROL_OBJECT_PATH,
    "/io/github/coastlinesec/hyprshelld/Control",
  )
  assert.equal(CONTROL_PROTOCOL_VERSION, 1)
  assert.equal(STATUS_SCHEMA_VERSION, 1)
})

test("the control interface exports bounded typed operations", () => {
  for (const method of [
    "Ping",
    "GetStatus",
    "Reload",
    "RestartComponent",
    "Quit",
  ]) {
    assert.match(CONTROL_INTROSPECTION_XML, new RegExp(`<method name="${method}">`))
  }
  assert.match(CONTROL_INTROSPECTION_XML, /status_schema_version.*type="u"/s)
  assert.match(CONTROL_INTROSPECTION_XML, /component_id.*type="s".*direction="in"/s)
  assert.doesNotMatch(CONTROL_INTROSPECTION_XML, /Execute|CommandLine|argv/)
})

test("CLI and Settings calls cannot activate a stopped daemon", () => {
  const client = read("src", "application", "controlClient.ts")
  const settings = read("src", "settings", "shellClient.ts")
  const main = read("src", "main.tsx")
  const application = read("src", "application", "HyprShelldApplication.ts")

  assert.match(client, /Gio\.DBusCallFlags\.NO_AUTO_START/)
  assert.match(settings, /runDaemonCommand/)
  assert.doesNotMatch(settings, /Gio\.Subprocess|shellExecutable/)
  assert.match(main, /programArgs\.length > 0[\s\S]*runDaemonCommand/)
  assert.doesNotMatch(application, /vfunc_command_line|HANDLES_COMMAND_LINE/)
})

test("status schema negotiation is independent from control protocol", () => {
  const client = read("src", "application", "controlClient.ts")
  const server = read("src", "application", "DaemonControlService.ts")

  assert.match(client, /schemaVersion !== STATUS_SCHEMA_VERSION/)
  assert.match(server, /new GLib\.Variant\("\(uus\)"/)
  assert.match(server, /STATUS_SCHEMA_VERSION/)
})

test("the public command grammar rejects malformed requests locally", () => {
  assert.deepEqual(parseControlCommand([]), {
    ok: true,
    command: { kind: "status" },
  })
  assert.deepEqual(parseControlCommand(["component", "restart", "dash"]), {
    ok: true,
    command: { kind: "restart-component", componentId: "dash" },
  })
  assert.equal(parseControlCommand(["component", "dash"]).ok, false)
  assert.deepEqual(parseControlCommand(["unknown"]), {
    ok: false,
    code: "unknown-command",
    message: "Unknown command: unknown",
  })
})
