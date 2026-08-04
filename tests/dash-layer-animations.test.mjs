import assert from "node:assert/strict"
import test from "node:test"

import { DashLayerAnimations } from "../src/services/hyprland/DashLayerAnimations.ts"

const ANIMATION_TREES = JSON.stringify([[
  { name: "layers", enabled: true, speed: 3.81, bezier: "easeOutQuint" },
  {
    name: "layersIn",
    enabled: true,
    speed: 4,
    bezier: "easeOutQuint",
    style: "fade",
  },
  { name: "layersOut", enabled: true, speed: 1.5, bezier: "linear", style: "fade" },
  { name: "windows", enabled: true, speed: 4.79, bezier: "easy" },
]])

function fakeRunner(behavior) {
  const calls = []
  return {
    calls,
    run(argv) {
      calls.push([...argv])
      const result = behavior(argv)
      return Promise.resolve(
        result ?? { ok: true, stdout: "ok", stderr: "", exitCode: 0 },
      )
    },
  }
}

function fakeDiagnostics() {
  const warnings = []
  return {
    warnings,
    warning(code, message, detail) {
      warnings.push({ code, message, detail })
    },
  }
}

const luaBehavior = (argv) => {
  if (argv.includes("-j") && argv.includes("animations")) {
    return { ok: true, stdout: ANIMATION_TREES, stderr: "", exitCode: 0 }
  }
  return null
}

test("the lua profile scopes a slide rule and re-emits tree speeds", async () => {
  const runner = fakeRunner(luaBehavior)
  const applier = new DashLayerAnimations(runner, "inst", fakeDiagnostics())
  await applier.apply({ enabled: true, durationMs: 400 })

  const evals = runner.calls.filter((argv) => argv.includes("eval"))
  // Probe plus the profile program.
  assert.equal(evals.length, 2)
  const program = evals[1].at(-1)
  assert.match(
    program,
    /hl\.layer_rule\(\{ match = \{ namespace = "\^hyprshelld:dash:\.\*" \}, no_anim = false, animation = "slide" \}\)/,
  )
  assert.match(
    program,
    /hl\.animation\(\{ leaf = "layers", enabled = true, speed = 4, bezier = "easeOutQuint" \}\)/,
  )
  assert.match(
    program,
    /hl\.animation\(\{ leaf = "layersIn", enabled = true, speed = 4, bezier = "easeOutQuint", style = "fade" \}\)/,
  )
  // Exits run at 40% of the configured duration so a leaving panel never
  // lingers.
  assert.match(
    program,
    /hl\.animation\(\{ leaf = "layersOut", enabled = true, speed = 1\.6, bezier = "linear", style = "fade" \}\)/,
  )
})

test("disabling animations pushes only a scoped no_anim rule", async () => {
  const runner = fakeRunner(luaBehavior)
  const applier = new DashLayerAnimations(runner, "inst", fakeDiagnostics())
  await applier.apply({ enabled: false, durationMs: 400 })

  const evals = runner.calls.filter((argv) => argv.includes("eval"))
  assert.equal(evals.length, 2)
  assert.equal(
    evals[1].at(-1),
    'hl.layer_rule({ match = { namespace = "^hyprshelld:dash:.*" }, no_anim = true })',
  )
  assert.equal(
    runner.calls.some((argv) => argv.includes("animations")),
    false,
    "the disabled profile must not touch the animation trees",
  )
})

test("a rejected profile retries every curve on default", async () => {
  let profileAttempts = 0
  const runner = fakeRunner((argv) => {
    if (argv.includes("-j") && argv.includes("animations")) {
      return { ok: true, stdout: ANIMATION_TREES, stderr: "", exitCode: 0 }
    }
    if (argv.includes("eval") && String(argv.at(-1)).includes("layer_rule")) {
      profileAttempts += 1
      if (profileAttempts === 1) {
        return {
          ok: false,
          kind: "nonzero-exit",
          message: "spring curve",
          stdout: "error: bezier or spring is required",
          stderr: "",
          exitCode: 7,
        }
      }
    }
    return null
  })
  const applier = new DashLayerAnimations(runner, "inst", fakeDiagnostics())
  await applier.apply({ enabled: true, durationMs: 300 })

  const retry = runner.calls.at(-1).at(-1)
  assert.match(retry, /bezier = "default"/)
  assert.doesNotMatch(retry, /easeOutQuint/)
})

test("the legacy parser gets only the scoped layer rule", async () => {
  const runner = fakeRunner((argv) => {
    if (argv.includes("eval")) {
      return {
        ok: false,
        kind: "nonzero-exit",
        message: "legacy",
        stdout: "eval can't work with legacy parsers. Use keyword.",
        stderr: "",
        exitCode: 1,
      }
    }
    return null
  })
  const applier = new DashLayerAnimations(runner, "inst", fakeDiagnostics())
  await applier.apply({ enabled: true, durationMs: 400 })

  const keywords = runner.calls.filter((argv) => argv.includes("keyword"))
  assert.deepEqual(
    keywords.map((argv) => argv.at(-1)),
    ["unset,^hyprshelld:dash:.*$", "animation slide,^hyprshelld:dash:.*$"],
  )
  // Forcing tree speeds through keyword would re-enable layer animation on
  // instances that globally disabled it — the nested gates' determinism.
  assert.equal(
    runner.calls.some((argv) => argv.at(-2) === "animation"),
    false,
  )

  await applier.apply({ enabled: false, durationMs: 400 })
  assert.equal(
    runner.calls.at(-1).at(-1),
    "noanim,^hyprshelld:dash:.*$",
  )
  // The parser answer is remembered; no second probe.
  assert.equal(
    runner.calls.filter((argv) => argv.includes("eval")).length,
    1,
  )
})

test("a compositor accepting neither dialect costs a warning, not the shell", async () => {
  const diagnostics = fakeDiagnostics()
  const runner = fakeRunner(() => ({
    ok: false,
    kind: "missing-executable",
    message: "no hyprctl",
    stdout: "",
    stderr: "",
    exitCode: null,
  }))
  const applier = new DashLayerAnimations(runner, "inst", diagnostics)
  await applier.apply({ enabled: true, durationMs: 400 })
  assert.equal(diagnostics.warnings.length, 1)
  assert.equal(diagnostics.warnings[0].code, "dash-animation-profile-failed")
})
