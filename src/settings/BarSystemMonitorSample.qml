pragma ComponentBehavior: Bound

import HyprShelld.UI

SystemMonitorButton {
    required property var settings
    displaySettings: Object.assign({}, SystemMonitorWidgetSettings.defaults, settings)

    // The preview stays stable and never subscribes to the hardware monitor.
    enabled: false
    readonly property var history: {
        const rows = [];
        if (graphMode) {
            for (let i = -60; i <= 0; ++i) {
                rows.push({ time: (60 + i) * 1000,
                    cpu: 32 + 18 * Math.sin(i) + 12 * Math.sin(i * 0.4),
                    memory: 56.25 + 6 * Math.sin(i * 0.25),
                    busy: 24 + 45 * Math.pow(Math.sin(i * 0.3), 4) });
            }
        }
        return rows;
    }
    monitor: ({
        available: true,
        cpuPercent: 32,
        memoryPercent: 56.25,
        samples: history,
        gpus: [{ id: displaySettings.gpuDevice, name: "GPU", busy: 24, samples: history }],
        usedKiB: 9 * 1024 * 1024,
        totalKiB: 16 * 1024 * 1024,
        status: ""
    })
}
