pragma ComponentBehavior: Bound
import QtQuick
import "NetworkTraffic.js" as Traffic

Canvas {
    id: chart
    property var values: []
    property bool daily: false
    property int days: 7
    property bool compact: false
    property color downColor: ShellTheme.primary
    property color upColor: ShellTheme.onSurfaceMuted
    readonly property real maximum: {
        let high = 0;
        for (const row of values)
            high = Math.max(high, daily ? row.received : row.down, daily ? row.sent : row.up);
        return high;
    }
    readonly property color axisColor: ShellTheme.outline
    implicitHeight: compact ? 20 : 88
    implicitWidth: compact ? 42 : 190
    Accessible.ignored: true

    onValuesChanged: requestPaint()
    onDaysChanged: requestPaint()
    onDailyChanged: requestPaint()
    onAxisColorChanged: requestPaint()
    onUpColorChanged: requestPaint()
    onDownColorChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d");
        ctx.reset();
        const w = width, h = height - 2;
        if (w < 2 || h < 2)
            return;
        if (!compact) {
            ctx.strokeStyle = axisColor;
            ctx.lineWidth = 1;
            for (const fraction of [0.5, 1]) {
                ctx.beginPath(); ctx.moveTo(0, fraction * h + 0.5); ctx.lineTo(w, fraction * h + 0.5); ctx.stroke();
            }
        }
        const rows = values;
        if (rows.length === 0)
            return;
        if (daily) {
            const now = new Date();
            const today = Date.UTC(now.getUTCFullYear(), now.getUTCMonth(), now.getUTCDate());
            const start = today - (days - 1) * 86400000;
            const top = Math.max(1, maximum);
            const slot = w / days;
            for (const r of rows) {
                const x = (Traffic.dayMillis(r.day) - start) / 86400000 * slot;
                for (const [value, color, offset] of [[r.received, downColor, 0.08], [r.sent, upColor, 0.52]]) {
                    const v = (h - 2) * value / top;
                    ctx.fillStyle = color;
                    ctx.fillRect(x + slot * offset, h - v, Math.max(1, slot * 0.36), v);
                }
            }
        } else {
            const top = Math.max(1, maximum);
            const end = rows[rows.length - 1].time;
            const start = end - 300000;
            for (const [key, color] of [["down", downColor], ["up", upColor]]) {
                ctx.strokeStyle = color; ctx.lineWidth = compact ? 1 : 2;
                ctx.beginPath();
                for (let i = 0; i < rows.length; ++i) {
                    const x = (rows[i].time - start) / 300000 * (w - 1);
                    const y = h - rows[i][key] / top * (h - 2);
                    if (i === 0) ctx.moveTo(Math.max(0, x - 1), y);
                    ctx.lineTo(x, y);
                }
                ctx.stroke();
            }
        }
    }
}
