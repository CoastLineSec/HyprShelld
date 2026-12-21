pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    property string title: ""
    property string iconName: ""
    property string statusText: ""
    property string statusTone: "neutral"
    property string summaryText: ""
    property string badgeText: ""
    property string badgeTone: "warning"
    property string statusObjectName: objectName.length > 0 ? objectName + "Status" : ""
    property string summaryObjectName: objectName.length > 0 ? objectName + "Summary" : ""
    default property alias bodyData: body.data
    readonly property int bodyContentCount: body.children.length

    padding: 14
    implicitHeight: contentColumn.implicitHeight + topPadding + bottomPadding
    Accessible.role: Accessible.Grouping
    Accessible.name: {
        const heading = badgeText.length > 0 ? qsTr("%1, %2").arg(title).arg(badgeText) : title;
        return statusText.length > 0 ? qsTr("%1. %2").arg(heading).arg(statusText) : heading;
    }
    Accessible.description: summaryText

    function statusFill() {
        switch (statusTone) {
        case "positive": return ShellTheme.successContainer;
        case "warning": return ShellTheme.warningContainer;
        case "error": return ShellTheme.errorContainer;
        case "info": return ShellTheme.infoContainer;
        default: return ShellTheme.well;
        }
    }
    function statusForeground() {
        switch (statusTone) {
        case "positive": return ShellTheme.successContainerForeground;
        case "warning": return ShellTheme.warningContainerForeground;
        case "error": return ShellTheme.errorContainerForeground;
        case "info": return ShellTheme.infoContainerForeground;
        default: return ShellTheme.onSurface;
        }
    }
    function statusOutline() {
        switch (statusTone) {
        case "positive": return ShellTheme.successOutline;
        case "warning": return ShellTheme.warningOutline;
        case "error": return ShellTheme.errorOutline;
        case "info": return ShellTheme.infoOutline;
        default: return ShellTheme.outline;
        }
    }

    background: Rectangle {
        radius: 12
        color: ShellTheme.well
        border.color: ShellTheme.outline
    }

    contentItem: ColumnLayout {
        id: contentColumn
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 10

            Rectangle {
                Layout.preferredWidth: 36
                Layout.preferredHeight: 36
                radius: 10
                color: ShellTheme.primaryContainer
                Accessible.ignored: true

                Canvas {
                    id: iconCanvas
                    anchors.centerIn: parent
                    width: 22
                    height: 22
                    property string kind: root.iconName
                    property color ink: ShellTheme.primaryContainerForeground
                    onKindChanged: requestPaint()
                    onInkChanged: requestPaint()
                    Component.onCompleted: requestPaint()
                    onPaint: {
                        const context = getContext("2d");
                        context.reset();
                        context.strokeStyle = ink.toString();
                        context.fillStyle = ink.toString();
                        context.lineWidth = 1.8;
                        context.lineCap = "round";
                        context.lineJoin = "round";
                        if (kind === "calendar") {
                            context.strokeRect(3.5, 5.5, 15, 13);
                            context.beginPath();
                            context.moveTo(3.5, 9); context.lineTo(18.5, 9);
                            context.moveTo(7, 3.5); context.lineTo(7, 7);
                            context.moveTo(15, 3.5); context.lineTo(15, 7);
                            context.stroke();
                            context.fillRect(7, 12, 2.2, 2.2);
                            context.fillRect(12.8, 12, 2.2, 2.2);
                        } else if (kind === "email") {
                            context.strokeRect(2.5, 5, 17, 12);
                            context.beginPath();
                            context.moveTo(3.5, 6); context.lineTo(11, 12);
                            context.lineTo(18.5, 6);
                            context.stroke();
                        } else if (kind === "contacts") {
                            context.strokeRect(4, 2.5, 15, 17);
                            context.beginPath();
                            context.arc(11.5, 8, 2.5, 0, Math.PI * 2);
                            context.moveTo(7, 16);
                            context.bezierCurveTo(7, 11, 16, 11, 16, 16);
                            context.moveTo(2, 7); context.lineTo(5, 7);
                            context.moveTo(2, 15); context.lineTo(5, 15);
                            context.stroke();
                        } else if (kind === "notes") {
                            context.beginPath();
                            context.moveTo(4, 3); context.lineTo(18, 3);
                            context.lineTo(18, 14); context.lineTo(13, 19);
                            context.lineTo(4, 19); context.closePath();
                            context.moveTo(13, 19); context.lineTo(13, 14);
                            context.lineTo(18, 14);
                            context.moveTo(7, 7); context.lineTo(15, 7);
                            context.moveTo(7, 11); context.lineTo(12, 11);
                            context.stroke();
                        } else if (kind === "files") {
                            context.beginPath();
                            context.moveTo(2.5, 7); context.lineTo(8.5, 7);
                            context.lineTo(10.5, 9); context.lineTo(19.5, 9);
                            context.lineTo(18, 18); context.lineTo(3, 18);
                            context.closePath();
                            context.stroke();
                        } else {
                            context.beginPath();
                            context.moveTo(11, 2.5); context.lineTo(18, 5.5);
                            context.lineTo(17, 13.5);
                            context.quadraticCurveTo(15.5, 18, 11, 20);
                            context.quadraticCurveTo(6.5, 18, 5, 13.5);
                            context.lineTo(4, 5.5); context.closePath();
                            context.stroke();
                            context.beginPath();
                            context.arc(11, 10, 1.7, 0, Math.PI * 2);
                            context.fill();
                            context.fillRect(10.25, 11, 1.5, 4);
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.title
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
                font.pixelSize: 16
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }

            Label {
                objectName: root.objectName.length > 0 ? root.objectName + "Badge" : ""
                visible: root.badgeText.length > 0
                text: root.badgeText
                textFormat: Text.PlainText
                color: root.badgeTone === "warning"
                    ? ShellTheme.warningContainerForeground : ShellTheme.onSurface
                font.pixelSize: 11
                font.weight: Font.DemiBold
                leftPadding: 8
                rightPadding: 8
                topPadding: 4
                bottomPadding: 4
                background: Rectangle {
                    radius: 8
                    color: root.badgeTone === "warning" ? ShellTheme.warningContainer : ShellTheme.well
                    border.color: root.badgeTone === "warning" ? ShellTheme.warningOutline : ShellTheme.outline
                }
                Accessible.ignored: true
            }
        }

        Label {
            objectName: root.statusObjectName
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.statusText.length > 0
            text: root.statusText
            textFormat: Text.PlainText
            color: root.statusForeground()
            font.pixelSize: 12
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            padding: 7
            background: Rectangle {
                radius: 8
                color: root.statusFill()
                border.color: root.statusOutline()
            }
            Accessible.role: Accessible.StaticText
        }

        Label {
            objectName: root.summaryObjectName
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: root.summaryText.length > 0
            text: root.summaryText
            textFormat: Text.PlainText
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            Accessible.role: Accessible.StaticText
        }

        ColumnLayout {
            id: body
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 10
            visible: root.bodyContentCount > 0
        }
    }
}
