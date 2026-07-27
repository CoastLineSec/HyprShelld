import assert from "node:assert/strict"
import test from "node:test"

import { routeRequest } from "../src/application/requests.ts"

test("defaults to a status response", () => {
  const response = routeRequest([], { surfaceCount: 3 })
  assert.equal(response.exitCode, 0)
  assert.deepEqual(JSON.parse(response.response), {
    ok: true,
    result: {
      applicationId: "io.github.coastlinesec.hgs",
      configuration: { path: null, validity: "loading" },
      fluidGlass: {
        configured: false,
        transportActive: false,
        pluginAvailable: false,
        protocolCompatible: false,
        rendererReady: false,
        eventConnection: "stopped",
        phase: "closed",
        desiredTargets: 0,
        resolvedTargets: 0,
        drawnTargets: 0,
        neutralTargets: 0,
        activeGeneration: null,
        fallbackRequired: false,
        lastSynchronization: "not-started",
        maximumReadinessSequence: 0,
        compositorInstance: null,
        lastErrorCode: null,
      },
      hyprland: { available: false, activeWorkspace: null },
      running: true,
      surfaces: 3,
      presentation: { glass: 0, neutral: 3 },
    },
  })
})

test("reports service ownership without exposing plugin secrets", () => {
  const response = routeRequest(["status"], {
    surfaceCount: 2,
    configuration: {
      path: "/tmp/config/hyprglassshell/config.json",
      validity: "valid",
    },
    hyprland: {
      available: true,
      activeWorkspace: { id: 3, name: "3", monitor: "DP-1" },
    },
    fluidGlass: {
      configured: true,
      transportActive: true,
      pluginAvailable: true,
      protocolCompatible: true,
      rendererReady: true,
      eventConnection: "connected",
      phase: "awaiting-draw-acknowledgement",
      desiredTargets: 2,
      resolvedTargets: 2,
      drawnTargets: 1,
      neutralTargets: 1,
      fallbackRequired: true,
      activeGeneration: 9,
      lastSynchronization: "awaiting-draw",
      maximumReadinessSequence: 7,
      compositorInstance: "nested-signature",
      lastError: { code: "invalid-token", message: "owner-token" },
      token: "owner-token",
    },
  })
  const result = JSON.parse(response.response).result
  assert.equal(result.configuration.validity, "valid")
  assert.equal(result.hyprland.activeWorkspace.name, "3")
  assert.deepEqual(result.fluidGlass, {
    configured: true,
    transportActive: true,
    pluginAvailable: true,
    protocolCompatible: true,
    rendererReady: true,
    eventConnection: "connected",
    phase: "awaiting-draw-acknowledgement",
    desiredTargets: 2,
    resolvedTargets: 2,
    drawnTargets: 1,
    neutralTargets: 1,
    activeGeneration: 9,
    fallbackRequired: true,
    lastSynchronization: "awaiting-draw",
    maximumReadinessSequence: 7,
    compositorInstance: "nested-signature",
    lastErrorCode: "invalid-token",
  })
  assert.equal(JSON.stringify(result).includes("owner-token"), false)
  assert.equal(JSON.stringify(result).includes("message"), false)
})

test("answers health probes", () => {
  const response = routeRequest(["ping"], { surfaceCount: 0 })
  assert.deepEqual(JSON.parse(response.response), {
    ok: true,
    result: { reply: "pong" },
  })
})

test("requests an orderly shutdown", () => {
  const response = routeRequest(["quit"], { surfaceCount: 1 })
  assert.equal(response.action, "quit")
  assert.equal(response.exitCode, 0)
})

test("rejects unknown commands", () => {
  const response = routeRequest(["launch"], { surfaceCount: 1 })
  assert.equal(response.action, "none")
  assert.equal(response.exitCode, 2)
  assert.equal(JSON.parse(response.response).error.code, "unknown-command")
})
