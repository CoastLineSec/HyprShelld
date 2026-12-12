pragma ComponentBehavior: Bound
import QtQuick
import HyprShelld.UI

NetworkButton {
    enabled: false
    network: ({kind: "wifi", strength: 85, connectionName: qsTr("Home Wi-Fi")})
    metrics: ({
        available: true, down: 2760000, up: 425000,
        samples: Array.from({length: 25}, (_, i) => ({
            time: i * 12500, down: (2 + Math.sin(i) + Math.cos(i / 2)) * 750000,
            up: (1 + Math.cos(i / 3)) * 300000
        }))
    })
}
