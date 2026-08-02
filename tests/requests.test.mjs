import assert from "node:assert/strict"
import test from "node:test"

import { routeRequest } from "../src/application/requests.ts"

test("defaults to a status response", () => {
  const response = routeRequest([], {})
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
        presentationHandoffSupported: false,
        visibilityTransitionSupported: false,
        outputLivenessSupported: false,
        drawingOutputs: [],
        rendererReady: false,
        eventConnection: "stopped",
        phase: "closed",
        desiredTargets: 0,
        resolvedTargets: 0,
        drawnTargets: 0,
        retainedTargets: 0,
        inactiveTargets: 0,
        neutralTargets: 0,
        activeGeneration: null,
        fallbackRequired: false,
        lastSynchronization: "not-started",
        maximumReadinessSequence: 0,
        compositorInstance: null,
        lastErrorCode: null,
      },
      hyprland: {
        available: false,
        activeWorkspace: null,
        workspaces: [],
        attachments: [],
      },
      running: true,
      surfaceProcess: {
        state: "stopped",
        restarts: 0,
        lastExitStatus: null,
      },
      bars: {
        count: 0,
        glass: 0,
        neutral: 0,
        hidden: 0,
        panels: [],
        clock: {
          available: false,
          text: "Time unavailable",
          vertical: {
            weekday: "",
            month: "",
            day: "",
            time: "",
            dayPeriod: "",
          },
        },
        outputs: [],
      },
    },
  })
})

test("reports service ownership without exposing plugin secrets", () => {
  const response = routeRequest(["status"], {
    configuration: {
      path: "/tmp/config/hyprglassshell/config.json",
      validity: "valid",
    },
    hyprland: {
      available: true,
      activeWorkspace: { id: 3, name: "3", monitor: "DP-1" },
      workspaces: [
        { id: 3, name: "3", monitor: "DP-1", focused: true },
        { id: 7, name: "docs", monitor: "HDMI-A-1", focused: false },
      ],
      attachments: [
        {
          monitor: "DP-1",
          activeWorkspaceId: 3,
          attachment: "attached",
          workspaceState: "maximized",
          reason: "active-workspace-maximized",
        },
        {
          monitor: "HDMI-A-1",
          activeWorkspaceId: 7,
          attachment: "floating",
          workspaceState: "normal",
          reason: "active-workspace-not-maximized",
        },
      ],
    },
    bars: {
      count: 2,
      glass: 1,
      neutral: 1,
      hidden: 0,
      panels: [{
        id: "dash1",
        displayName: "Primary",
        enabled: true,
        edge: "right",
        orientation: "vertical",
        fluidGlassEnabled: true,
        globalFluidGlassEnabled: true,
        fluidGlassEligible: true,
        monitorTarget: {
          mode: "selected",
          configuredConnectors: ["DP-1", "HDMI-A-1"],
          resolvedConnectors: ["DP-1"],
          unresolvedConnectors: ["HDMI-A-1"],
        },
        floatingGeometry: {
          margins: { top: 3, right: 21, bottom: 9, left: 7 },
          roundness: 6,
        },
        runtimeInstanceIds: ["dash1@DP-1"],
      }],
      clock: {
        available: true,
        text: "Mon, Jul 27 · 8:42 AM",
        vertical: {
          weekday: "Mon",
          month: "Jul",
          day: "27",
          time: "8:42",
          dayPeriod: "AM",
        },
      },
      outputs: [{
        panelId: "dash1",
        displayName: "Primary",
        instanceId: "dash1@DP-1",
        outputId: "DP-1",
        connector: "DP-1",
        namespace: "hgs:dash:dash1:DP-1",
        targetId: "dash-dash1-DP-1",
        presentation: "glass",
        fluidGlass: {
          panelEnabled: true,
          globalEnabled: true,
          eligible: true,
          targetPublished: true,
          targetId: "dash-dash1-DP-1",
          pluginAvailable: true,
          protocolCompatible: true,
          rendererReady: true,
          mode: "glass",
          reason: "drawn",
        },
        workspace: {
          available: true,
          id: 3,
          name: "3",
          text: "Workspace 3",
        },
        attachment: "attached",
        attachmentReason: "active-workspace-maximized",
        edge: "right",
        orientation: "vertical",
        recreation: "settled",
        workspaceState: "maximized",
        visibility: {
          state: "visible-attached",
          mapped: true,
          input: "active",
          exclusiveZone: 44,
          transitionId: null,
          direction: null,
          durationMs: null,
          destination: "attached",
          fallbackReason: null,
          transitionState: "none",
          retention: "live",
        },
        transition: {
          state: "settled",
          current: {
            rect: { x: 3396, y: 0, width: 44, height: 1440 },
            radius: 0,
          },
          destination: {
            rect: { x: 3396, y: 0, width: 44, height: 1440 },
            radius: 0,
          },
          envelopeExtent: 44,
          exclusiveZone: 44,
          reducedMotion: false,
        },
        resolvedFloatingGeometry: {
          state: "resolved",
          reason: null,
          geometry: {
            edge: "right",
            orientation: "vertical",
            anchors: ["right", "top", "bottom"],
            margins: { top: 3, right: 21, bottom: 9, left: 7 },
            thickness: 44,
            primarySpan: 1440,
            visibleSpan: 1428,
            reservedExtent: 72,
            envelopeExtent: 72,
            monitorRect: { x: 3375, y: 3, width: 44, height: 1428 },
            surfaceRect: { x: 21, y: 3, width: 44, height: 1428 },
            cornerRadii: {
              topLeft: 6,
              topRight: 6,
              bottomRight: 6,
              bottomLeft: 6,
            },
            fluidGlassShape: "rounded-rect",
          },
        },
        attachedGeometry: {
          edge: "right",
          orientation: "vertical",
          anchors: ["right", "top", "bottom"],
          margins: { top: 0, right: 0, bottom: 0, left: 0 },
          thickness: 44,
          primarySpan: 1440,
          visibleSpan: 1440,
          reservedExtent: 44,
          envelopeExtent: 44,
          monitorRect: { x: 3396, y: 0, width: 44, height: 1440 },
          surfaceRect: { x: 0, y: 0, width: 44, height: 1440 },
          cornerRadii: {
            topLeft: 0,
            topRight: 0,
            bottomRight: 0,
            bottomLeft: 0,
          },
          fluidGlassShape: "rounded-rect",
        },
        geometry: {
          edge: "right",
          orientation: "vertical",
          anchors: ["right", "top", "bottom"],
          margins: { top: 0, right: 0, bottom: 0, left: 0 },
          thickness: 44,
          primarySpan: 1440,
          visibleSpan: 1440,
          reservedExtent: 44,
          envelopeExtent: 44,
          monitorRect: { x: 3396, y: 0, width: 44, height: 1440 },
          surfaceRect: { x: 0, y: 0, width: 44, height: 1440 },
          cornerRadii: {
            topLeft: 0,
            topRight: 0,
            bottomRight: 0,
            bottomLeft: 0,
          },
          fluidGlassShape: "rounded-rect",
        },
      }],
    },
    // Cast on purpose: `token` is not a real status field. It is planted so
    // the assertions below can prove the serializer never forwards fields it
    // does not explicitly pick.
    fluidGlass: /** @type {any} */ ({
      configured: true,
      transportActive: true,
      pluginAvailable: true,
      protocolCompatible: true,
      presentationHandoffSupported: true,
      visibilityTransitionSupported: false,
      outputLivenessSupported: true,
      drawingOutputs: ["DP-1"],
      rendererReady: true,
      eventConnection: "connected",
      phase: "awaiting-draw-acknowledgement",
      desiredTargets: 2,
      resolvedTargets: 2,
      drawnTargets: 1,
      retainedTargets: 1,
      inactiveTargets: 0,
      neutralTargets: 1,
      fallbackRequired: true,
      activeGeneration: 9,
      lastSynchronization: "awaiting-draw",
      maximumReadinessSequence: 7,
      compositorInstance: "nested-signature",
      lastError: { code: "invalid-token", message: "owner-token" },
      token: "owner-token",
    }),
  })
  const result = JSON.parse(response.response).result
  assert.equal(result.configuration.validity, "valid")
  assert.equal(result.hyprland.activeWorkspace.name, "3")
  assert.equal(result.hyprland.workspaces[1].name, "docs")
  assert.equal(result.hyprland.attachments[0].attachment, "attached")
  assert.equal(result.bars.count, 2)
  assert.deepEqual(result.bars.panels, [{
    id: "dash1",
    displayName: "Primary",
    enabled: true,
    fluidGlassEnabled: true,
    globalFluidGlassEnabled: true,
      fluidGlassEligible: true,
      edge: "right",
      orientation: "vertical",
    monitorTarget: {
      mode: "selected",
      configuredConnectors: ["DP-1", "HDMI-A-1"],
      resolvedConnectors: ["DP-1"],
      unresolvedConnectors: ["HDMI-A-1"],
    },
    floatingGeometry: {
      margins: { top: 3, right: 21, bottom: 9, left: 7 },
      roundness: 6,
    },
    runtimeInstanceIds: ["dash1@DP-1"],
  }])
  assert.equal(result.bars.outputs[0].panelId, "dash1")
  assert.equal(result.bars.outputs[0].displayName, "Primary")
  assert.equal(result.bars.outputs[0].instanceId, "dash1@DP-1")
  assert.equal(result.bars.outputs[0].connector, "DP-1")
  assert.deepEqual(result.bars.outputs[0].fluidGlass, {
    panelEnabled: true,
    globalEnabled: true,
    eligible: true,
    targetPublished: true,
    targetId: "dash-dash1-DP-1",
    pluginAvailable: true,
    protocolCompatible: true,
    rendererReady: true,
    mode: "glass",
    reason: "drawn",
  })
  assert.equal(
    result.bars.outputs[0].namespace,
    "hgs:dash:dash1:DP-1",
  )
  assert.equal(result.bars.outputs[0].edge, "right")
  assert.equal(result.bars.outputs[0].orientation, "vertical")
  assert.equal(result.bars.outputs[0].recreation, "settled")
  assert.deepEqual(result.bars.outputs[0].geometry, {
    edge: "right",
    orientation: "vertical",
    anchors: ["right", "top", "bottom"],
    margins: { top: 0, right: 0, bottom: 0, left: 0 },
    thickness: 44,
    primarySpan: 1440,
    visibleSpan: 1440,
    reservedExtent: 44,
    envelopeExtent: 44,
    monitorRect: { x: 3396, y: 0, width: 44, height: 1440 },
    surfaceRect: { x: 0, y: 0, width: 44, height: 1440 },
    cornerRadii: {
      topLeft: 0,
      topRight: 0,
      bottomRight: 0,
      bottomLeft: 0,
    },
    fluidGlassShape: "rounded-rect",
  })
  assert.equal(result.bars.outputs[0].transition.state, "settled")
  assert.equal(result.bars.outputs[0].transition.exclusiveZone, 44)
  assert.deepEqual(
    result.bars.outputs[0].resolvedFloatingGeometry.geometry.monitorRect,
    { x: 3375, y: 3, width: 44, height: 1428 },
  )
  assert.equal(
    result.bars.outputs[0].attachedGeometry.reservedExtent,
    44,
  )
  assert.deepEqual(result.fluidGlass, {
    configured: true,
    transportActive: true,
    pluginAvailable: true,
    protocolCompatible: true,
    presentationHandoffSupported: true,
    visibilityTransitionSupported: false,
    outputLivenessSupported: true,
    drawingOutputs: ["DP-1"],
    rendererReady: true,
    eventConnection: "connected",
    phase: "awaiting-draw-acknowledgement",
    desiredTargets: 2,
    resolvedTargets: 2,
    drawnTargets: 1,
    retainedTargets: 1,
    inactiveTargets: 0,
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
  assert.equal(JSON.stringify(result).includes("foundation"), false)
})

test("answers health probes", () => {
  const response = routeRequest(["ping"], {})
  assert.deepEqual(JSON.parse(response.response), {
    ok: true,
    result: { reply: "pong" },
  })
})

test("requests an orderly shutdown", () => {
  const response = routeRequest(["quit"], {})
  assert.equal(response.action, "quit")
  assert.equal(response.exitCode, 0)
})

test("accepts a configuration reload request", () => {
  const response = routeRequest(["reload"], {})
  assert.equal(response.action, "reload")
  assert.equal(response.exitCode, 0)
  assert.deepEqual(JSON.parse(response.response), {
    ok: true,
    result: { reloading: true },
  })
})

test("rejects unknown commands", () => {
  const response = routeRequest(["launch"], {})
  assert.equal(response.action, "none")
  assert.equal(response.exitCode, 2)
  assert.equal(JSON.parse(response.response).error.code, "unknown-command")
})
