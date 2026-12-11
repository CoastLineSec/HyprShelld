pragma ComponentBehavior: Bound

import HyprShelld.UI

AudioButton {
    // Both previews use synthetic device controls, including a representative dB value.
    audio: microphone ? ({available: true, volume: 45, decibels: -20.8, muted: true, devicePending: false})
                      : ({available: true, volume: 60, decibels: -13.3, muted: false, devicePending: false})
    enabled: false
}
