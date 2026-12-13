.pragma library

function findAdapter(adapters, preferredAddress) {
    return adapters.find(row => row.address === preferredAddress) ?? adapters[0] ?? null;
}

function label(row, adapters) {
    if (!row) return "";
    if (!row.name || row.name === row.address) return row.address;
    return adapters.some(other => other.address !== row.address && other.name === row.name)
        ? qsTr("%1 (%2)").arg(row.name).arg(row.address) : row.name;
}
