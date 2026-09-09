pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "SearchResultGeometry"
    when: windowShown
    visible: true
    width: 600
    height: 180

    Component {
        id: rowComponent

        SearchResultRow {
            resultId: "geometry"
            resultKind: "file"
            title: "Searchd design.md"
            subtitle: "Synthetic folder"
            excerptText: "A matching excerpt from this synthetic file."
            iconSource: ""
            primaryActionId: "open"
            primaryActionLabel: "Open"
            secondaryActionId: "reveal"
            secondaryActionLabel: "Show in folder"
            badgeText: "Markdown"
            animationsEnabled: false
        }
    }

    SignalSpy {
        id: activationSpy
        signalName: "activationRequested"
    }

    function cleanup() {
        activationSpy.target = null;
        activationSpy.clear();
    }

    function verifyContentBounds(row) {
        const secondary = findChild(row, row.objectName + "-secondary");
        verify(secondary !== null);
        const content = row.contentItem;
        verify(content.width > 0);
        verify(content.x >= 0);
        verify(content.x + content.width <= row.width);
        for (const child of content.children) {
            if (!child.visible)
                continue;
            verify(child.x >= -0.5, "Content starts inside its reserved area");
            verify(child.x + child.width <= content.width + 0.5,
                "Icon, text and badge stay inside the reserved area");
        }
        if (secondary.visible) {
            compare(secondary.width, 44);
            compare(secondary.height, 44);
            const gap = row.layoutDirection === Qt.RightToLeft
                ? content.x - (secondary.x + secondary.width)
                : secondary.x - (content.x + content.width);
            verify(gap >= 6, "Secondary action retains its 6px content gap: " + gap);
        } else {
            compare(content.width, row.width - 22,
                "No empty action slot when the secondary action is absent");
        }
    }

    function test_contentReservesSecondaryAction_data() {
        const rows = [];
        for (const width of [320, 520]) {
            for (const direction of [Qt.LeftToRight, Qt.RightToLeft]) {
                for (const state of ["normal", "busy", "no-action", "no-badge"]) {
                    rows.push({
                        tag: width + "-" + direction + "-" + state,
                        width: width,
                        direction: direction,
                        state: state
                    });
                }
            }
        }
        return rows;
    }

    function test_contentReservesSecondaryAction(data) {
        const row = createTemporaryObject(rowComponent, testCase, {
            width: data.width,
            layoutDirection: data.direction,
            busy: data.state === "busy",
            secondaryActionId: data.state === "no-action" ? "" : "reveal",
            badgeText: data.state === "no-badge" ? "" : "Markdown"
        });
        verify(row !== null);
        waitForPolish(row);
        verifyContentBounds(row);
    }

    function test_directionAndActionChangesRelayout() {
        const row = createTemporaryObject(rowComponent, testCase, { width: 320 });
        verify(row !== null);
        for (const direction of [Qt.LeftToRight, Qt.RightToLeft, Qt.LeftToRight]) {
            row.layoutDirection = direction;
            for (const action of ["", "reveal"]) {
                row.secondaryActionId = action;
                waitForPolish(row);
                verifyContentBounds(row);
            }
        }
    }

    function test_secondaryActionRemainsClickable_data() {
        return [
            { tag: "ltr", direction: Qt.LeftToRight },
            { tag: "rtl", direction: Qt.RightToLeft }
        ];
    }

    function test_secondaryActionRemainsClickable(data) {
        const row = createTemporaryObject(rowComponent, testCase, {
            width: 320,
            layoutDirection: data.direction
        });
        verify(row !== null);
        waitForPolish(row);
        activationSpy.target = row;
        const secondary = findChild(row, row.objectName + "-secondary");
        verify(secondary !== null);
        mouseClick(secondary);
        compare(activationSpy.count, 1);
        compare(Array.from(activationSpy.signalArguments[0]), ["geometry", "file", "reveal"]);
        mouseClick(row.contentItem);
        compare(activationSpy.count, 2);
        compare(Array.from(activationSpy.signalArguments[1]), ["geometry", "file", "open"]);
    }
}
