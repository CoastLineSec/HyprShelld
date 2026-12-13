pragma ComponentBehavior: Bound

import HyprShelld.UI

BluetoothButton {
    // Both previews use the same examples without opening a Bluetooth client.
    enabled: false
    bluetooth: ({
        available: true,
        readoutAdapter: "00:00:00:00:00:01",
        adapters: [{ address: "00:00:00:00:00:01", name: qsTr("Built-in adapter"), powered: true, powerKnown: true }],
        connectedDevices: [
            { address: "00:00:00:00:00:02", name: qsTr("Headphones"), batteryPercentage: 65 },
            { address: "00:00:00:00:00:03", name: qsTr("Mouse"), batteryPercentage: 90 }
        ]
    })
}
