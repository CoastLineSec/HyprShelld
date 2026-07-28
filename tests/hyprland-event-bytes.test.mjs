import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import test from "node:test"
import { fileURLToPath } from "node:url"

import {
  HyprlandEventByteDecoder,
} from "../src/services/hyprland/EventByteDecoder.ts"
import { HyprlandEventStream } from "../src/services/hyprland/EventStream.ts"

const projectRoot = dirname(dirname(fileURLToPath(import.meta.url)))

test("preserves split multibyte window titles without losing later events", () => {
  const bytes = new TextEncoder().encode(
    "windowtitlev2>>abc,⠇ HyprGlassShell\nworkspace>>2\n",
  )
  const decoder = new HyprlandEventByteDecoder()
  const stream = new HyprlandEventStream()
  const notifications = []

  for (const byte of bytes) {
    notifications.push(...stream.push(decoder.push(Uint8Array.of(byte))))
  }

  assert.deepEqual(notifications, [
    {
      kind: "workspace",
      signal: "workspace-changed",
    },
    {
      kind: "attachment",
      eventName: "workspace",
    },
  ])
})

test("malformed title bytes cannot disconnect or poison a later workspace event", () => {
  const decoder = new HyprlandEventByteDecoder()
  const stream = new HyprlandEventStream()
  const first = new Uint8Array([
    ...new TextEncoder().encode("windowtitle>>"),
    0xff,
    0x0a,
  ])

  assert.deepEqual(stream.push(decoder.push(first)), [])
  assert.deepEqual(
    stream.push(decoder.push(new TextEncoder().encode("workspace>>2\n"))),
    [
      {
        kind: "workspace",
        signal: "workspace-changed",
      },
      {
        kind: "attachment",
        eventName: "workspace",
      },
    ],
  )
})

test("the GIO connector uses the replacement-safe incremental decoder", () => {
  const source = readFileSync(
    join(
      projectRoot,
      "src",
      "services",
      "hyprland",
      "GioEventConnector.ts",
    ),
    "utf8",
  )
  assert.match(source, /new HyprlandEventByteDecoder\(\)/)
  assert.match(source, /decoder\.push\(data\)/)
  assert.doesNotMatch(source, /fatal:\s*true/)
  assert.doesNotMatch(source, /stream:\s*true/)
})
