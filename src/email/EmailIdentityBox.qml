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
    readonly property bool smtp: profile?.sendingProvider === "SMTP" || profile?.sendingProvider === "Proton Mail Bridge"
    readonly property bool singleSender: smtp || profile?.sendingProvider === "Microsoft"
    readonly property string verificationHelp: identities.length ? ""
        : profile?.sendingProvider === "Proton Mail Bridge"
        ? qsTr("Start Proton Mail Bridge and choose Sync inbox to verify your sending address.")
        : smtp ? qsTr("Choose Sync inbox to verify your sending address. The outgoing login in Online Accounts must be a full email address.")
        : profile?.sendingProvider === "Microsoft"
        ? qsTr("Choose Sync inbox to verify your Microsoft address. If it’s still missing, choose Reauthorize Email in Online Accounts and sync again.")
        : ""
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
