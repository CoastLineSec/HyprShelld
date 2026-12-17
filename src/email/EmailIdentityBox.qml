pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

ShellComboBox {
    id: root

    required property var profile
    required property string identityId
    property string savedAddress: ""
    property bool offerAutomatic: false
    readonly property var identities: profile?.identityState === "ready" ? Array.from(profile.identities || []) : []
    readonly property var selected: identities.find(item => item.id === identityId)
    readonly property bool missing: !!identityId && !selected
    signal chosen(string id, string address)

    textRole: "address"
    valueRole: "id"
    model: {
        if (!offerAutomatic)
            return identities;
        const fallback = identities.find(item => item.preferred) || identities[0];
        return [{id: "", address: fallback ? qsTr("Automatic · %1").arg(fallback.address) : qsTr("Automatic")}].concat(identities);
    }
    currentValue: identityId
    displayText: selected?.address || (missing ? savedAddress || qsTr("Unavailable address")
        : offerAutomatic ? model[0].address : qsTr("Choose address"))
    Accessible.name: qsTr("From address")
    Accessible.description: displayText
    onModelChanged: if (popup?.visible) popup.close()
    onActivated: index => {
        const option = model[index];
        if (option)
            chosen(option.id, option.address);
    }
}
