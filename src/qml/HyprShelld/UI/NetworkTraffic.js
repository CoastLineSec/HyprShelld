.pragma library

function amount(bytes, bits, rate) {
    let n = Math.max(0, Number(bytes) || 0) * (bits ? 8 : 1)
    const units = bits ? ["bit", "kbit", "Mbit", "Gbit", "Tbit", "Pbit"] : ["B", "kB", "MB", "GB", "TB", "PB"]
    let index = 0
    while (n >= 1000 && index < units.length - 1) { n /= 1000; ++index }
    return n.toLocaleString(Qt.locale(), "f", index > 0 && n < 10 ? 1 : 0) + " " + units[index] + (rate ? "/s" : "")
}
function dayMillis(day) { return Date.parse(day + "T00:00:00Z") }
