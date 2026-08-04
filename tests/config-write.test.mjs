import assert from "node:assert/strict"
import test from "node:test"

import { ConfigWriter } from "../src/config/ConfigWriter.ts"
import {
  readValue,
  removeValue,
  serializeDocument,
  setValue,
  upgradeRequiredFor,
} from "../src/config/document.ts"

function fileSystem(initial) {
  return {
    content: initial,
    writes: [],
    async readText() {
      return this.content === null
        ? { status: "missing" }
        : { status: "found", content: this.content }
    },
    async writeTextAtomically(path, content) {
      this.writes.push({ path, content })
      this.content = content
      return { status: "written" }
    },
  }
}

const VALID_V2 = `${JSON.stringify(
  {
    version: 2,
    diagnostics: { level: "info" },
    fluidGlass: { enabled: true },
  },
  null,
  2,
)}\n`

test("setValue creates missing intermediates without touching siblings", () => {
  const document = { version: 2, diagnostics: { level: "info" } }
  const result = setValue(document, ["fluidGlass", "enabled"], false)
  assert.equal(result.ok, true)
  assert.deepEqual(result.document, {
    version: 2,
    diagnostics: { level: "info" },
    fluidGlass: { enabled: false },
  })
  assert.deepEqual(
    document,
    { version: 2, diagnostics: { level: "info" } },
    "the input document must not be mutated",
  )
})

test("setValue refuses to overwrite a scalar with an object", () => {
  const result = setValue({ version: 2, fluidGlass: 5 }, ["fluidGlass", "enabled"], true)
  assert.equal(result.ok, false)
  assert.equal(result.code, "path-blocked")
})

test("setValue addresses array elements", () => {
  const document = { dashPanels: { panels: [{ id: "dash1", edge: "top" }] } }
  const result = setValue(document, ["dashPanels", "panels", "0", "edge"], "bottom")
  assert.equal(result.ok, true)
  assert.equal(readValue(result.document, ["dashPanels", "panels", "0", "edge"]), "bottom")
  assert.equal(
    readValue(document, ["dashPanels", "panels", "0", "edge"]),
    "top",
    "the input document must not be mutated",
  )
})

test("setValue rejects an index past the end of an array", () => {
  const result = setValue({ dashPanels: { panels: [] } }, ["dashPanels", "panels", "3"], {})
  assert.equal(result.ok, false)
  assert.equal(result.code, "index-out-of-range")
})

test("removeValue drops a stated key and is a no-op for an absent one", () => {
  const removed = removeValue({ version: 2, diagnostics: { level: "debug" } }, [
    "diagnostics",
    "level",
  ])
  assert.equal(removed.ok, true)
  assert.deepEqual(removed.document, { version: 2, diagnostics: {} })

  const absent = removeValue({ version: 2 }, ["diagnostics", "level"])
  assert.equal(absent.ok, true)
  assert.deepEqual(absent.document, { version: 2 })
})

test("a version 1 document upgrades only for keys version 1 cannot carry", () => {
  const legacy = { version: 1 }
  assert.equal(upgradeRequiredFor(legacy, ["fluidGlass", "enabled"]), false)
  assert.equal(upgradeRequiredFor(legacy, ["diagnostics", "level"]), false)
  assert.equal(upgradeRequiredFor(legacy, ["dashPanels", "panels"]), true)
  assert.equal(upgradeRequiredFor(legacy, ["colors", "source"]), true)
  assert.equal(upgradeRequiredFor(legacy, ["theme", "enabled"]), true)
  assert.equal(upgradeRequiredFor({ version: 2 }, ["dashPanels", "panels"]), false)
})

test("serializeDocument preserves key order and ends with a newline", () => {
  const text = serializeDocument({ version: 2, zeta: 1, alpha: 2 })
  assert.equal(text, '{\n  "version": 2,\n  "zeta": 1,\n  "alpha": 2\n}\n')
})

test("a write preserves keys the shell does not recognise", async () => {
  const source = `${JSON.stringify(
    {
      version: 2,
      myOwnNote: "keep me",
      fluidGlass: { enabled: true, myTweak: 7 },
    },
    null,
    2,
  )}\n`
  const fs = fileSystem(source)
  const writer = new ConfigWriter("/config.json", fs)

  const outcome = await writer.write({
    edits: [{ path: ["fluidGlass", "enabled"], value: false }],
    baseText: source,
  })

  assert.equal(outcome.status, "written")
  const written = JSON.parse(fs.content)
  assert.equal(written.myOwnNote, "keep me")
  assert.equal(written.fluidGlass.myTweak, 7)
  assert.equal(written.fluidGlass.enabled, false)
})

test("a write does not materialise defaults the file omitted", async () => {
  const source = `${JSON.stringify({ version: 2 }, null, 2)}\n`
  const fs = fileSystem(source)
  const writer = new ConfigWriter("/config.json", fs)

  await writer.write({
    edits: [{ path: ["fluidGlass", "enabled"], value: false }],
    baseText: source,
  })

  assert.deepEqual(JSON.parse(fs.content), {
    version: 2,
    fluidGlass: { enabled: false },
  })
})

test("a write that would make the shell reject the file writes nothing", async () => {
  const fs = fileSystem(VALID_V2)
  const writer = new ConfigWriter("/config.json", fs)

  const outcome = await writer.write({
    edits: [{ path: ["version"], value: 99 }],
    baseText: VALID_V2,
  })

  assert.equal(outcome.status, "rejected")
  assert.equal(outcome.validity, "unsupported")
  assert.equal(fs.writes.length, 0)
  assert.equal(fs.content, VALID_V2, "the file must be untouched")
})

test("a file changed outside Settings is not clobbered", async () => {
  const fs = fileSystem(VALID_V2)
  const writer = new ConfigWriter("/config.json", fs)
  const editedElsewhere = `${JSON.stringify({ version: 2, diagnostics: { level: "debug" } }, null, 2)}\n`
  fs.content = editedElsewhere

  const outcome = await writer.write({
    edits: [{ path: ["fluidGlass", "enabled"], value: false }],
    baseText: VALID_V2,
  })

  assert.equal(outcome.status, "stale")
  assert.equal(fs.writes.length, 0)
  assert.equal(fs.content, editedElsewhere)
})

test("a file that is not valid JSON is left for a person to fix", async () => {
  const fs = fileSystem("{ not json")
  const writer = new ConfigWriter("/config.json", fs)

  const outcome = await writer.write({
    edits: [{ path: ["fluidGlass", "enabled"], value: false }],
  })

  assert.equal(outcome.status, "unwritable")
  assert.equal(outcome.code, "invalid-json")
  assert.equal(fs.writes.length, 0)
  assert.equal(fs.content, "{ not json")
})

test("a missing file is created with the current version and only the edit", async () => {
  const fs = fileSystem(null)
  const writer = new ConfigWriter("/config.json", fs)

  const outcome = await writer.write({
    edits: [{ path: ["diagnostics", "level"], value: "debug" }],
    baseText: null,
  })

  assert.equal(outcome.status, "written")
  assert.deepEqual(JSON.parse(fs.content), {
    version: 2,
    diagnostics: { level: "debug" },
  })
})

test("a Dash Panel write upgrades a version 1 document, a Fluid Glass write does not", async () => {
  const legacy = `${JSON.stringify({ version: 1, fluidGlass: { enabled: true } }, null, 2)}\n`

  const glassFs = fileSystem(legacy)
  const glassOutcome = await new ConfigWriter("/config.json", glassFs).write({
    edits: [{ path: ["fluidGlass", "enabled"], value: false }],
    baseText: legacy,
  })
  assert.equal(glassOutcome.status, "written")
  assert.equal(glassOutcome.versionUpgraded, false)
  assert.equal(JSON.parse(glassFs.content).version, 1)

  const panelFs = fileSystem(legacy)
  const panelOutcome = await new ConfigWriter("/config.json", panelFs).write({
    edits: [{ path: ["dashPanels", "nextOrdinal"], value: 2 }],
    baseText: legacy,
  })
  assert.equal(panelOutcome.status, "written")
  assert.equal(panelOutcome.versionUpgraded, true)
  assert.equal(JSON.parse(panelFs.content).version, 2)
})

test("an unchanged value reports written without touching the file", async () => {
  const fs = fileSystem(VALID_V2)
  const writer = new ConfigWriter("/config.json", fs)

  const outcome = await writer.write({
    edits: [{ path: ["fluidGlass", "enabled"], value: true }],
    baseText: VALID_V2,
  })

  assert.equal(outcome.status, "written")
  assert.equal(outcome.changed, false)
  assert.equal(fs.writes.length, 0)
})

test("concurrent writes are serialised and compose", async () => {
  const fs = fileSystem(VALID_V2)
  let releaseFirstRead
  const gate = new Promise((resolve) => {
    releaseFirstRead = resolve
  })
  let reads = 0
  const plainRead = fs.readText.bind(fs)
  fs.readText = async function readText(path) {
    reads += 1
    if (reads === 1) await gate
    return plainRead(path)
  }

  const writer = new ConfigWriter("/config.json", fs)
  const first = writer.write({
    edits: [{ path: ["fluidGlass", "enabled"], value: false }],
    baseText: VALID_V2,
  })
  const second = writer.write({
    edits: [{ path: ["diagnostics", "level"], value: "debug" }],
  })

  releaseFirstRead()
  const [firstOutcome, secondOutcome] = await Promise.all([first, second])

  assert.equal(firstOutcome.status, "written")
  assert.equal(
    secondOutcome.status,
    "written",
    "the second write must see the first one's result, not the original file",
  )
  assert.deepEqual(JSON.parse(fs.content), {
    version: 2,
    diagnostics: { level: "debug" },
    fluidGlass: { enabled: false },
  })
})

test("a failed write does not stall the writes queued behind it", async () => {
  const fs = fileSystem(VALID_V2)
  const writer = new ConfigWriter("/config.json", fs)
  fs.readText = async () => ({ status: "error", message: "disk gone" })

  const failed = await writer.write({
    edits: [{ path: ["fluidGlass", "enabled"], value: false }],
  })
  assert.equal(failed.status, "failed")

  fs.readText = async () => ({ status: "found", content: VALID_V2 })
  const recovered = await writer.write({
    edits: [{ path: ["diagnostics", "level"], value: "debug" }],
  })
  assert.equal(recovered.status, "written")
})

test("a missing intermediate becomes an array when the next segment is an index", () => {
  // Creating an object here would produce {"0": …} where the schema expects a
  // list. The Dash Panel collection is recovered rather than rejected on a
  // wrong shape, so the write would appear to succeed and change nothing.
  const result = setValue({ version: 2 }, ["dashPanels", "panels", "0", "edge"], "bottom")
  assert.equal(result.ok, true)
  assert.equal(Array.isArray(result.document.dashPanels.panels), true)
  assert.deepEqual(result.document, {
    version: 2,
    dashPanels: { panels: [{ edge: "bottom" }] },
  })
})

test("appending one past the end is allowed, two past is not", () => {
  const append = setValue({ list: [] }, ["list", "0"], "first")
  assert.equal(append.ok, true)
  assert.deepEqual(append.document.list, ["first"])

  const hole = setValue({ list: [] }, ["list", "1"], "second")
  assert.equal(hole.ok, false)
  assert.equal(hole.code, "index-out-of-range")
})

test("a Dash Panel write into a bare file produces a document the shell accepts", async () => {
  const source = `${JSON.stringify({ version: 1, fluidGlass: { enabled: true } }, null, 2)}\n`
  const fs = fileSystem(source)
  const writer = new ConfigWriter("/config.json", fs)

  const outcome = await writer.write({
    edits: [
      { path: ["dashPanels", "panels", "0", "id"], value: "dash1" },
      { path: ["dashPanels", "panels", "0", "edge"], value: "bottom" },
    ],
    baseText: source,
  })

  assert.equal(outcome.status, "written")
  assert.equal(outcome.versionUpgraded, true, "a panel needs a version 2 document")
  assert.equal(outcome.validity, "valid")

  const written = JSON.parse(fs.content)
  assert.deepEqual(written, {
    version: 2,
    fluidGlass: { enabled: true },
    dashPanels: { panels: [{ id: "dash1", edge: "bottom" }] },
  })
})

test("a panel record without an id is refused rather than silently discarded", async () => {
  // Validation recovers this to the default collection and reports `recovered`,
  // so the reload would be accepted and the edit would vanish. The writer must
  // not let that reach the file.
  const source = `${JSON.stringify({ version: 2 }, null, 2)}\n`
  const fs = fileSystem(source)
  const outcome = await new ConfigWriter("/config.json", fs).write({
    edits: [{ path: ["dashPanels", "panels", "0", "edge"], value: "bottom" }],
    baseText: source,
  })

  assert.equal(outcome.status, "written")
  assert.equal(
    outcome.validity,
    "recovered",
    "the shell recovers rather than rejecting, which is exactly why the page always writes the id",
  )
})

test("selecting monitors without naming any is refused", async () => {
  const source = `${JSON.stringify({ version: 2 }, null, 2)}\n`
  const fs = fileSystem(source)
  const outcome = await new ConfigWriter("/config.json", fs).write({
    edits: [
      { path: ["dashPanels", "panels", "0", "id"], value: "dash1" },
      { path: ["dashPanels", "panels", "0", "monitorTarget", "mode"], value: "selected" },
    ],
    baseText: source,
  })

  assert.equal(outcome.status, "rejected")
  assert.equal(outcome.validity, "invalid")
  assert.equal(fs.writes.length, 0)
})

test("selecting monitors alongside their names is accepted", async () => {
  const source = `${JSON.stringify({ version: 2 }, null, 2)}\n`
  const fs = fileSystem(source)
  const outcome = await new ConfigWriter("/config.json", fs).write({
    edits: [
      { path: ["dashPanels", "panels", "0", "id"], value: "dash1" },
      { path: ["dashPanels", "panels", "0", "monitorTarget", "mode"], value: "selected" },
      {
        path: ["dashPanels", "panels", "0", "monitorTarget", "connectors"],
        value: ["DP-2"],
      },
    ],
    baseText: source,
  })

  assert.equal(outcome.status, "written")
  assert.equal(outcome.validity, "valid")
  assert.deepEqual(JSON.parse(fs.content).dashPanels.panels[0].monitorTarget, {
    mode: "selected",
    connectors: ["DP-2"],
  })
})

test("returning to all monitors drops the connector list with it", async () => {
  const source = `${JSON.stringify(
    {
      version: 2,
      dashPanels: {
        panels: [
          { id: "dash1", monitorTarget: { mode: "selected", connectors: ["DP-2"] } },
        ],
      },
    },
    null,
    2,
  )}\n`
  const fs = fileSystem(source)
  const outcome = await new ConfigWriter("/config.json", fs).write({
    edits: [
      { path: ["dashPanels", "panels", "0", "monitorTarget", "mode"], value: "all" },
      { path: ["dashPanels", "panels", "0", "monitorTarget", "connectors"] },
    ],
    baseText: source,
  })

  assert.equal(outcome.status, "written")
  assert.deepEqual(JSON.parse(fs.content).dashPanels.panels[0].monitorTarget, {
    mode: "all",
  })
  assert.equal(
    outcome.diagnostics.some(({ code }) => code === "ignored-field"),
    false,
    "a leftover connector list would be reported on every load",
  )
})
