pragma ComponentBehavior: Bound

import HyprShelld.UI

SystemMonitorButton {
    required property var settings
    displaySettings: Object.assign({}, SystemMonitorWidgetSettings.defaults, settings)

    // The preview stays stable and never subscribes to the hardware monitor.
    enabled: false
    monitor: ({
        available: true,
        cpuPercent: 32,
        memoryPercent: 56.25,
        gpus: [{ id: displaySettings.gpuDevice, name: "GPU", busy: 24 }],
        usedKiB: 9 * 1024 * 1024,
        totalKiB: 16 * 1024 * 1024,
        status: ""
    })
}
