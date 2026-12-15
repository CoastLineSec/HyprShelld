pragma ComponentBehavior: Bound

import QtQuick

// Each point is placed by sample time, including when the daemon changes cadence.
Canvas {
    id: chart
    required property var samples
    required property string metric
    property bool compact: false
    property int seriesIndex: -1
    property color accent: ShellTheme.primary
    property color grid: ShellTheme.outline
    property int durationMs: 60000
    property real minimum: 0
    property real maximum: 100
    implicitHeight: 76
    implicitWidth: 200
    Accessible.ignored: true

    onCompactChanged: requestPaint()
    onSamplesChanged: requestPaint()
    onMetricChanged: requestPaint()
    onSeriesIndexChanged: requestPaint()
    onAccentChanged: requestPaint()
    onGridChanged: requestPaint()
    onMinimumChanged: requestPaint()
    onMaximumChanged: requestPaint()
    onDurationMsChanged: requestPaint()
    onVisibleChanged: if (visible) requestPaint()
    onPaint: {
        const ctx = getContext("2d");
        ctx.reset();
        const inset = compact ? 2 : 4;
        const w = width - 2 * inset, h = height - 2 * inset;
        if (w <= 0 || h <= 0 || durationMs <= 0 || maximum <= minimum)
            return;
        ctx.translate(inset, inset);
        ctx.strokeStyle = grid;
        ctx.lineWidth = 1;
        ctx.beginPath();
        for (let i = compact ? 4 : 0; i <= 4; ++i) {
            const y = Math.floor(h * i / 4) + 0.5;
            ctx.moveTo(0, y);
            ctx.lineTo(w, y);
        }
        ctx.stroke();
        if (!samples.length)
            return;
        const end = samples[samples.length - 1].time;
        let first = -1, last = 0, tip = 0;
        ctx.beginPath();
        for (const row of samples) {
            const value = seriesIndex < 0 ? row[metric] : row[metric]?.[seriesIndex];
            const x = w * (1 - (end - row.time) / durationMs);
            if (x < 0 || value < minimum || value > maximum || !Number.isFinite(value))
                continue;
            last = x;
            tip = h * (1 - (value - minimum) / (maximum - minimum));
            if (first < 0) {
                first = x;
                ctx.moveTo(x, tip);
            } else {
                ctx.lineTo(x, tip);
            }
        }
        if (first < 0)
            return;
        ctx.strokeStyle = accent;
        ctx.lineWidth = compact ? 1.5 : 2;
        ctx.lineJoin = "round";
        ctx.stroke();
        ctx.lineTo(last, h);
        ctx.lineTo(first, h);
        ctx.closePath();
        const fade = ctx.createLinearGradient(0, 0, 0, h);
        fade.addColorStop(0, Qt.alpha(accent, 0.38));
        fade.addColorStop(1, Qt.alpha(accent, 0.05));
        ctx.fillStyle = fade;
        ctx.fill();
        ctx.fillStyle = accent;
        ctx.beginPath();
        ctx.arc(last, tip, compact ? 1.8 : 3, 0, 2 * Math.PI);
        ctx.fill();
    }
}
