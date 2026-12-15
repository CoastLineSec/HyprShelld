pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "SystemMonitorWidget"
    when: windowShown

    function sample(time = 1000, cpu = 35, memory = 50) {
        return {available: true, time, cpuPercent: cpu, memoryPercent: memory,
            usedKiB: memory * 16777216 / 100, totalKiB: 16777216,
            samples: [{time: time - 500, cpu: 12, memory: 47}, {time, cpu, memory}]};
    }

    function options(values) {
        return Object.assign({}, SystemMonitorWidgetSettings.defaults, values);
    }

    Component {
        id: fixture
        Window {
            width: 360
            height: 510
            visible: true
            property alias button: face
            property alias panel: panel
            SystemMonitorButton {
                id: face
                width: vertical ? 40 : implicitWidth
                height: vertical ? implicitHeight : 40
                monitor: testCase.sample()
            }
            SystemMonitorPanel {
                id: panel
                trigger: face
                y: 150
                width: 348
                height: implicitHeight
            }
        }
    }

    function test_metricsAndPanel() {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const panel = win.panel;
        const cpu = findChild(button, "systemCpuFaceValue");
        const memory = findChild(button, "systemMemoryFaceValue");
        const cpuGraph = findChild(panel, "cpuGraph");
        const memoryGraph = findChild(panel, "memoryGraph");
        tryCompare(cpu, "visible", true);
        compare(cpu.text, "35%");
        compare(memory.text, "50%");
        verify(button.summary.includes("GiB"));
        verify(cpuGraph.visible && memoryGraph.visible);
        compare(cpuGraph.metric, "cpu");
        compare(memoryGraph.metric, "memory");
        compare(cpuGraph.samples[1].cpu, 35);
        compare(memoryGraph.samples[1].memory, 50);
        const full = panel.implicitHeight;
        waitForRendering(win.contentItem);
        const width = button.implicitWidth;
        button.monitor = sample(1500, 100, 0);
        wait(0);
        compare(button.implicitWidth, width);
        compare(cpu.text, "100%");
        compare(memory.text, "0%");
        compare(memoryGraph.samples[1].memory, 0);
        button.displaySettings = options({metrics: "cpu", display: "icon"});
        verify(!memory.visible && !cpu.visible);
        verify(!findChild(button, "systemMemoryFaceIcon").visible);
        verify(findChild(button, "systemCpuFaceIcon").visible);
        tryCompare(button, "implicitWidth", 40);
        verify(cpuGraph.visible && memoryGraph.visible);
        button.displaySettings = options({metrics: "memory", display: "usage", showGraphs: false});
        verify(memory.visible && memory.text.includes("GiB"));
        verify(!findChild(button, "systemCpuFaceIcon").visible);
        verify(!cpuGraph.visible && !memoryGraph.visible);
        tryVerify(() => panel.implicitHeight < full);
        verify(button.summary.includes("100%"));
    }

    function test_miniGraphs_data() {
        const rows = [];
        ["top", "bottom", "left", "right"].forEach((edge, i) => {
            for (const display of ["graph", "graph-percent"])
                rows.push({ tag: edge + "-" + display, edge, display,
                    graphWidth: ["32", "48", "64", "80"][i], graphHistory: ["15", "30", "60", "15"][i] });
        });
        return rows;
    }

    function test_miniGraphs(data) {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const plot = kind => findChild(button, "system" + kind + "MiniGraphPlot");
        const side = ["left", "right"].includes(data.edge);
        const values = data.display === "graph-percent";
        verify(!plot("Cpu"));
        button.edge = data.edge;
        button.monitor = Object.assign(sample(), {gpus: [
            {id: "card", name: "GPU", busy: 0, clientActivity: false, samples: [{time: 1000, busy: 0}]}
        ]});
        button.displaySettings = options({display: data.display, metrics: "all", graphWidth: data.graphWidth,
            graphHistory: data.graphHistory, order: "value-first", showGraphs: false});
        verify(!findChild(win.panel, "cpuGraph").visible);
        win.panel.visible = false;
        tryVerify(() => !!plot("Gpu") && plot("Gpu").visible);
        for (const [kind, metric, value] of [["Cpu", "cpu", 35], ["Memory", "memory", 50], ["Gpu", "busy", 0]]) {
            const graph = plot(kind);
            const host = findChild(button, "system" + kind + "MiniGraph");
            const label = findChild(button, "system" + kind + "FaceValue");
            compare(graph.metric, metric);
            compare(graph.rotation, side ? 90 : 0);
            compare(graph.width, Number(data.graphWidth));
            compare(graph.durationMs, Number(data.graphHistory) * 1000);
            compare(host.latest, value);
            verify(graph.compact && graph.visible);
            compare(label.visible, values);
            if (values) {
                compare(label.text, value + "%");
                compare(label.rotation, 0);
                const start = host.mapToItem(button, 0, 0);
                const end = label.mapToItem(button, label.width, label.height);
                verify(side ? end.y <= start.y : end.x <= start.x);
            }
        }
        compare(plot("Cpu").accent, ShellTheme.primary);
        compare(plot("Memory").accent, ShellTheme.companion);
        compare(plot("Gpu").accent, ShellTheme.secondary);
        waitForRendering(win.contentItem);
        const size = side ? button.implicitHeight : button.implicitWidth;
        button.monitor = sample(2000, 100, 0);
        compare(plot("Cpu").samples[1].cpu, 100);
        verify(!plot("Gpu").visible);
        verify(button.summary.includes("GPU unavailable"));
        wait(0);
        compare(side ? button.implicitHeight : button.implicitWidth, size);
        button.displaySettings = options({display: "percent"});
        tryVerify(() => !plot("Cpu") && !plot("Memory") && !plot("Gpu"));
    }

    function test_crowdedBarRecoversPreferredLength_data() {
        return test_miniGraphs_data();
    }

    function test_crowdedBarRecoversPreferredLength(data) {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        win.panel.visible = false;
        button.edge = data.edge;
        const side = button.vertical;
        const values = data.display === "graph-percent";
        const extent = side ? "height" : "width";
        const preferred = side ? "implicitHeight" : "implicitWidth";
        button.monitor = Object.assign(sample(1000, 100, 100), {gpus: [
            {id: "card", name: "GPU", busy: 100, clientActivity: false, samples: [{time: 1000, busy: 100}]}
        ]});
        button.displaySettings = options({display: data.display, metrics: "all", graphWidth: "80"});
        tryVerify(() => button[preferred] >= 240);
        const original = button[preferred];
        const graph = kind => findChild(button, "system" + kind + "MiniGraph");
        const value = kind => findChild(button, "system" + kind + "FaceValue");
        const inside = item => {
            const start = item.mapToItem(button, 0, 0);
            const end = item.mapToItem(button, item.width, item.height);
            return start.x >= -0.5 && start.y >= -0.5 && end.x <= button.width + 0.5 && end.y <= button.height + 0.5;
        };
        for (const length of (side ? [180, 68] : [250, 150])) {
            button[extent] = length;
            tryVerify(() => ["Cpu", "Memory", "Gpu"].every(kind => graph(kind)?.visible
                && inside(graph(kind)) && (!values || (value(kind).visible && inside(value(kind))))));
            compare(button[preferred], original);
            verify(graph("Gpu")[extent] >= 12 && graph("Gpu")[extent] < 80);
            compare(value("Gpu").rotation, 0);
        }
        button[extent] = original;
        tryCompare(graph("Gpu"), extent, 80);
        compare(button.displaySettings.graphWidth, "80");
        compare(button.stackedReadout, side && values);
    }

    function test_miniGraphSourcesAndCadence() {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const graph = kind => findChild(button, "system" + kind + "MiniGraph");
        button.displaySettings = options({display: "graph", metrics: "cpu", refresh: "2s", graphHistory: "15"});
        button.monitor = sample(1000, -1);
        tryVerify(() => !!graph("Cpu"));
        verify(!graph("Cpu").measured && graph("Cpu").showPlaceholder);
        verify(!graph("Memory") && !graph("Gpu"));
        button.monitor = sample(1500);
        verify(!graph("Cpu").measured);
        button.monitor = sample(3000, 0);
        verify(graph("Cpu").measured);
        compare(graph("Cpu").latest, 0);
        compare(findChild(win.panel, "cpuGraph").durationMs, 60000);
        button.monitor = {available: false, status: "Disconnected"};
        verify(!graph("Cpu").measured);
        compare(graph("Cpu").samples.length, 0);

        const first = "0000:01:00.0", second = "0000:02:00.0";
        button.displaySettings = options({display: "graph-percent", metrics: "gpu", gpuDevice: second});
        button.monitor = Object.assign(sample(), {gpus: [first, second].map((id, i) => ({
            id, name: id, busy: 30 + i, clientActivity: false, samples: [{time: 1000, busy: 30 + i}]
        }))});
        tryVerify(() => !!graph("Gpu"));
        compare(graph("Gpu").latest, 31);
        button.selected = true;
        button.gpuOverride = first;
        compare(graph("Gpu").latest, 30);
        button.selected = false;
        compare(graph("Gpu").latest, 31);
        button.monitor = sample(2000);
        verify(!graph("Gpu").measured && !graph("Gpu").showPlaceholder);
        compare(findChild(button, "systemGpuFaceValue").text, "—");
    }

    function test_sectionLayout() {
        const win = createTemporaryObject(fixture, null);
        const panel = win.panel;
        const button = win.button;
        const order = ["applications", "gpu", "sensors", "cpu", "virtualMachines", "memory", "storage"];
        const controls = ["applicationToggle", "gpuToggle", "sensorToggle", "cpuToggle",
            "virtualMachinesToggle", "memorySectionToggle", "storageToggle"];
        const details = ["applicationStatus", "gpuGraph", "sensorStatus", "coreToggle", "vmStatus", "memoryToggle", "storagePicker"];
        const saved = options({sectionOrder: order.join(","), expandedSections: "", showVirtualMachines: true});
        button.displaySettings = saved;
        button.selected = true;
        button.monitor = Object.assign(processor(), {
            memoryDetails: {cachedKiB: 4096}, gpus: [{id: "0000:01:00.0", name: "Graphics", busy: 0, clientActivity: false}],
            storage: {inventory: "disk", devices: [{name: "sda"}], mounts: [], all: {}}
        });
        const compact = () => order.map(name => findChild(panel, "monitorSection-" + name));
        tryVerify(() => compact().every((section, i, rows) => section.visible && section.height > 0
            && (!i || section.y >= rows[i - 1].y + rows[i - 1].height)));
        verify(!findChild(panel, "cpuGraph").visible && !findChild(panel, "memoryGraph").visible);
        for (let i = 0; i < order.length; ++i) {
            const header = findChild(panel, controls[i]);
            const detail = findChild(panel, details[i]);
            verify(header.visible && !header.checked && !detail.visible, order[i]);
            header.click();
            verify(header.checked && detail.visible, order[i]);
        }
        verify(button.applicationsExpanded);
        compare(saved.expandedSections, "");
        button.selected = false;
        button.selected = true;
        for (const control of controls)
            verify(!findChild(panel, control).checked, control);
        verify(!button.applicationsExpanded);
        button.displaySettings = Object.assign({}, saved, {expandedSections: order.join(",")});
        for (const control of controls)
            verify(findChild(panel, control).checked, control);
        const view = findChild(panel, "monitorScroll").contentItem;
        panel.height = 220;
        waitForRendering(win.contentItem);
        compare(view.contentY, 0);
        verify(findChild(panel, "cpuGraph").visible && findChild(panel, "memoryGraph").visible);
        findChild(panel, "sensorToggle").click();
        findChild(panel, "applicationToggle").click();
        verify(!button.applicationsExpanded);
        button.selected = false;
        button.selected = true;
        verify(button.applicationsExpanded && findChild(panel, "sensorToggle").checked);
    }

    function test_hiddenSectionsAndIndependentWidgets() {
        const first = createTemporaryObject(fixture, null);
        const second = createTemporaryObject(fixture, null);
        const allOff = options({showCpu: false, showMemory: false, showStorage: false, showGpu: false,
            showSensors: false, showApplications: false, showVirtualMachines: false, expandedSections: "applications"});
        first.button.displaySettings = allOff;
        verify(findChild(first.panel, "monitorEmpty").visible);
        verify(!findChild(second.panel, "monitorEmpty").visible);
        for (const name of allOff.sectionOrder.split(","))
            verify(!findChild(first.panel, "monitorSection-" + name).visible);
        verify(!first.button.applicationsExpanded);
        verify(findChild(first.button, "systemCpuFaceValue").visible);
        verify(findChild(first.button, "systemMemoryFaceValue").visible);
        first.button.displaySettings = Object.assign({}, allOff, {showGpu: true, expandedSections: "gpu"});
        verify(findChild(first.panel, "gpuName").visible && !findChild(first.panel, "monitorEmpty").visible);
        first.button.displaySettings = Object.assign({}, allOff, {showApplications: true});
        verify(first.button.applicationsExpanded && !second.button.applicationsExpanded);
        verify(!findChild(first.panel, "cpuGraph").visible && findChild(second.panel, "cpuGraph").visible);
        first.button.monitor = {available: false};
        verify(!first.button.applicationsExpanded && findChild(first.panel, "monitorStatus").visible);
        first.button.monitor = sample();
        verify(first.button.applicationsExpanded);
        second.button.selected = true;
        findChild(second.panel, "cpuToggle").click();
        first.panel.trigger = second.button;
        verify(!findChild(first.panel, "cpuGraph").visible && !findChild(first.panel, "applicationToggle").checked);
        first.panel.trigger = first.button;
        verify(findChild(first.panel, "applicationToggle").checked);
    }

    function test_switchCopiesWithIdenticalOrder() {
        const first = createTemporaryObject(fixture, null);
        const second = createTemporaryObject(fixture, null);
        first.button.monitor = processor();
        second.button.monitor = processor();
        const panel = first.panel;
        panel.height = 240;
        const view = findChild(panel, "monitorScroll").contentItem;
        findChild(panel, "coreToggle").click();
        verify(findChild(panel, "coreToggle").checked);
        tryVerify(() => view.contentHeight > view.height);
        view.contentY = view.contentHeight - view.height;
        panel.trigger = second.button;
        tryCompare(view, "contentY", 0);
        tryVerify(() => !findChild(panel, "coreToggle").checked);
    }

    function test_memoryDetails() {
        const win = createTemporaryObject(fixture, null);
        const panel = win.panel;
        const button = win.button;
        const toggle = findChild(panel, "memoryToggle");
        verify(!toggle.visible);
        const details = {availableKiB: 8388608, freeKiB: 524288, cachedKiB: 2097152,
            sharedKiB: 12, buffersKiB: 0, reclaimableKiB: 1024, swapTotalKiB: 4194304,
            swapUsedKiB: 1048576, swapPercent: 25, some: [1.23, 0.2, 0.01], full: [0, 0, 0]};
        button.monitor = Object.assign(sample(1500), {memoryDetails: details});
        tryCompare(toggle, "visible", true);
        verify(!toggle.checked);
        waitForRendering(win.contentItem);
        const compact = panel.implicitHeight;
        toggle.click();
        tryVerify(() => panel.implicitHeight > compact);
        verify(findChild(panel, "availableKiB").text.includes("GiB"));
        compare(findChild(panel, "freeKiB").text, "512 MiB");
        compare(findChild(panel, "sharedKiB").text, "12 KiB");
        compare(findChild(panel, "buffersKiB").text, "0 KiB");
        compare(findChild(panel, "reclaimableKiB").text, "1 MiB");
        const fill = findChild(panel, "swapFill");
        tryVerify(() => fill.visible && fill.width > 0);
        fuzzyCompare(fill.width / fill.parent.width, 0.25, 0.001);
        verify(findChild(panel, "memoryPressure").visible);
        button.displaySettings = options({showGraphs: false});
        verify(!panel.graphs && toggle.checked);
        button.monitor = Object.assign(sample(2000), {memoryDetails: {swapTotalKiB: 0, swapUsedKiB: 0, cachedKiB: 512}});
        compare(findChild(panel, "cachedKiB").text, "512 KiB");
        verify(!findChild(panel, "availableKiB").visible);
        verify(!findChild(panel, "memoryPressure").visible);
        verify(!fill.visible);
        compare(findChild(panel, "swapUsage").text, "No swap configured");
        button.monitor = Object.assign(sample(2500), {memoryDetails: {full: [0, 0, 0]}});
        verify(!findChild(panel, "swapUsage").visible);
        verify(findChild(panel, "memoryPressure").visible);
        toggle.click();
        verify(!toggle.checked);
        toggle.click();
        button.displaySettings = options({showMemoryDetails: false});
        verify(!toggle.visible && !toggle.checked);
        button.displaySettings = options({});
        verify(toggle.visible && !toggle.checked);
        toggle.click();
        button.monitor = {available: false};
        verify(!toggle.visible && !toggle.checked);
        button.monitor = Object.assign(sample(3000), {memoryDetails: details});
        verify(toggle.visible && !toggle.checked);
    }

    function test_storageReadouts() {
        const win = createTemporaryObject(fixture, null);
        const panel = win.panel;
        const button = win.button;
        const section = findChild(panel, "storageReadouts");
        const picker = findChild(panel, "storagePicker");
        const toggle = findChild(panel, "mountToggle");
        const graph = findChild(panel, "storagereadGraph");
        const write = findChild(panel, "storagewriteGraph");
        const gib = 1073741824;
        const disk = {name: "nvme0n1", model: "SSD", sizeBytes: 128 * gib, read: 512, write: 1024,
            samples: [{time: 1000, read: 2048, write: 0}, {time: 2000, read: 512, write: 1024}]};
        const second = {name: "sda", model: "SSD", read: 0, write: 0,
            samples: [{time: 2000, read: 0, write: 0}]};
        const mount = {path: "/", type: "ext4", total: 100 * gib, used: 50 * gib, available: 45 * gib,
            drives: [disk.name]};
        const media = {path: "/media/Example", type: "btrfs", total: gib, used: 0,
            available: gib, drives: [second.name]};
        const storage = {inventory: "both", devices: [disk, second], diskSupported: true,
            mountsSupported: true, mounts: [media, mount], all: disk};
        button.monitor = Object.assign(sample(2000), {storage});
        tryCompare(section, "visible", true);
        compare(section.selection, disk.name);
        compare(picker.currentIndex, 1);
        verify(picker.currentText.includes("nvme0n1"));
        verify(findChild(panel, "driveCapacity").text.includes("GiB"));
        verify(findChild(panel, "filesystemSummary").text.includes("45"));
        compare(graph.maximum, 2048);
        compare(write.maximum, graph.maximum);
        compare(graph.samples.length, 2);
        verify(graph.visible && write.visible);
        verify(!toggle.checked);
        toggle.click();
        const fill = findChild(panel, "mountUsage0");
        tryVerify(() => fill.width > 0);
        fuzzyCompare(fill.width / fill.parent.width, 0.5, 0.001);
        compare(findChild(panel, "mountPath0").text, "/");
        verify(findChild(panel, "mountSpace0").text.includes("45"));
        picker.activated(2);
        compare(section.selection, "sda");
        compare(findChild(panel, "mountPath0").text, media.path);
        compare(graph.maximum, 1);
        compare(graph.samples.length, 1);
        compare(findChild(panel, "storageread").text, "0 B/s");
        button.displaySettings = options({refresh: "5s"});
        button.monitor = Object.assign(sample(2500), {storage: Object.assign({}, storage,
            {inventory: "one", devices: [disk], mounts: [mount]})});
        verify(findChild(panel, "driveStatus").text.includes("sda"));
        verify(!toggle.visible && !graph.visible && !toggle.checked);
        button.monitor = Object.assign(sample(3000), {storage});
        verify(graph.visible && toggle.visible);
        picker.activated(0);
        compare(section.filesystems.length, 2);
        verify(section.all);
        button.displaySettings = options({showGraphs: false, storageDevice: "nvme0n1"});
        compare(section.selection, disk.name);
        verify(!graph.visible && toggle.visible);
        button.monitor = Object.assign(sample(3500), {storage: Object.assign({}, storage,
            {mounts: [Object.assign({}, mount, {drives: []})]})});
        verify(!toggle.visible);
        verify(findChild(panel, "filesystemSummary").text.includes("All drives"));
        button.displaySettings = options({});
        verify(section.all && toggle.visible);
        toggle.click();
        button.displaySettings = options({showStorage: false});
        verify(!section.visible && !toggle.checked);
        button.displaySettings = options({});
        button.monitor = {available: false};
        verify(!section.visible && !toggle.checked);
    }

    function test_driveHealth() {
        const win = createTemporaryObject(fixture, null);
        const panel = win.panel;
        const button = win.button;
        const toggle = findChild(panel, "healthToggle");
        const picker = findChild(panel, "storagePicker");
        const storage = {inventory: "both", devices: [{name: "nvme0n1"}, {name: "sda"}],
            diskSupported: true, mountsSupported: true, mounts: [], all: {}};
        const ssd = {healthy: true, updatedUnix: 9950, tempC: 64, wearPercent: 7, mediaErrors: 0, powerOnHours: 84};
        const ata = {healthy: false, updatedUnix: 9980, badSectors: 4};
        function send(status, drives = {}) {
            button.monitor = Object.assign(sample(10000000), {storage, driveHealth: {status, drives}});
        }
        send("waiting");
        tryCompare(toggle, "visible", true);
        verify(!toggle.checked);
        toggle.click();
        const status = findChild(panel, "healthStatus");
        verify(status.visible && status.text.includes("Checking"));
        send("unsupported");
        verify(status.text.includes("Update hyprhwmon"));
        send("unavailable");
        verify(status.text.includes("unavailable"));
        send("available", {nvme0n1: ssd, sda: ata});
        verify(!status.visible);
        let alert = findChild(panel, "healthAlert0");
        verify(!alert.visible);
        verify(findChild(panel, "healthSummary0").text.includes("No SMART warnings"));
        verify(findChild(panel, "healthStats0").text.includes("64 °C"));
        verify(findChild(panel, "healthWear0").text.includes("93%"));
        verify(findChild(panel, "healthErrors0").text.includes("0"));
        verify(findChild(panel, "healthAge0").text.includes("less than"));
        verify(findChild(panel, "healthErrors1").text.includes("4"));
        toggle.click();
        verify(findChild(panel, "healthAlert1").visible);
        findChild(panel, "storageToggle").click();
        verify(!toggle.visible && !picker.visible && findChild(panel, "healthAlert1").visible);
        findChild(panel, "storageToggle").click();
        verify(toggle.visible && !toggle.checked);
        verify(!findChild(panel, "healthStats0").visible);
        picker.activated(1);
        alert = findChild(panel, "healthAlert0");
        button.displaySettings = options({driveTemperature: "60"});
        verify(alert.visible && alert.text.includes("High temperature"));
        button.displaySettings = options({driveTemperature: "off"});
        verify(!alert.visible);
        send("available", {nvme0n1: Object.assign({}, ssd, {wearPercent: 104, mediaErrors: 3, badSectors: 17})});
        verify(alert.visible && alert.text.includes("endurance") && alert.text.includes("Media errors"));
        button.displaySettings = options({driveWarnings: false});
        verify(!alert.visible);
        toggle.click();
        verify(findChild(panel, "healthWear0").text.includes("· 0%"));
        const counts = findChild(panel, "healthErrors0").text;
        verify(counts.includes("Media errors · 3") && counts.includes("Bad sectors · 17"));
        button.displaySettings = options({});
        send("available", {nvme0n1: {healthy: true, updatedUnix: 6400, tempC: 80}});
        verify(!alert.visible);
        verify(findChild(panel, "healthAge0").text.includes("1 h"));
        verify(findChild(panel, "healthSummary0").text.includes("Last report"));
        send("available", {nvme0n1: {unsupported: true}});
        verify(findChild(panel, "healthSummary0").text.includes("unsupported"));
        send("available");
        verify(findChild(panel, "healthSummary0").text.includes("No cached"));
        verify(!findChild(panel, "healthStats0").visible);
        button.displaySettings = options({showDriveHealth: false});
        verify(!toggle.visible && !toggle.checked && picker.visible);
    }

    function test_hardwareSensors() {
        const win = createTemporaryObject(fixture, null);
        const panel = win.panel;
        const button = win.button;
        const toggle = findChild(panel, "sensorToggle");
        const status = findChild(panel, "sensorStatus");
        const alert = findChild(panel, "sensorAlert");
        const temp = {id: "a".repeat(32), stable: true, kind: "temp", chip: "board", label: "VRM", value: 85,
            samples: [{time: 1000, value: -5}, {time: 3000, value: 85}]};
        const fan = {id: "b".repeat(32), stable: true, kind: "fan", chip: "board", label: "fan2", value: 0,
            samples: [{time: 1000, value: 1520}, {time: 3000, value: 0}]};
        function publish(state, channels = []) {
            button.monitor = Object.assign(sample(3000), {sensors: {status: state, channels}});
        }
        publish("waiting");
        tryCompare(toggle, "visible", true);
        verify(!toggle.checked && !alert.visible);
        toggle.click();
        verify(status.visible && status.text.includes("Checking"));
        publish("unsupported");
        verify(status.text.includes("Update hyprhwmon"));
        publish("unavailable");
        verify(status.text.includes("unavailable"));
        publish("available");
        verify(status.text.includes("No supported"));
        publish("available", [temp, fan]);
        verify(!status.visible);
        compare(findChild(panel, "sensorValue0").text, "85 °C");
        compare(findChild(panel, "sensorValue1").text, "0 RPM");
        const section = findChild(panel, "sensorReadouts");
        compare(section.warnings.length, 0);
        findChild(panel, "sensorRow0").click();
        const chart = findChild(panel, "sensorGraph");
        tryCompare(chart, "visible", true);
        compare(chart.samples.length, 2);
        verify(chart.minimum <= -5 && chart.maximum >= 85);
        verify(findChild(panel, "sensorRange").text.includes("-5"));
        findChild(panel, "sensorRow1").click();
        compare(section.selected, fan.id);
        tryVerify(() => findChild(panel, "sensorGraph")?.maximum >= 1520);
        publish("available", [temp]);
        compare(section.selected, "");
        publish("available", [temp, fan]);
        toggle.click();
        button.displaySettings = options({sensorTemperature: "85", sensorFanMinimum: "500"});
        verify(alert.visible && alert.text.includes("High temperature") && alert.text.includes("Low fan speed"));
        const overrides = {};
        overrides[temp.id] = {name: "Power rail", muted: true};
        overrides[fan.id] = {hidden: true};
        button.displaySettings = options({sensorOverrides: JSON.stringify(overrides), sensorTemperature: "60",
            sensorFanMinimum: "1", showGraphs: false});
        verify(!alert.visible);
        toggle.click();
        compare(section.channels.length, 1);
        compare(findChild(panel, "sensorName0").text, "Power rail");
        verify(!findChild(panel, "sensorRow0").enabled);
        publish("available", [fan]);
        verify(status.visible && status.text.includes("hidden"));
        publish("available", [Object.assign({}, fan, {stable: false})]);
        compare(section.channels.length, 1);
        compare(findChild(panel, "sensorName0").text, "fan2");
        button.displaySettings = options({showSensors: false});
        verify(!toggle.visible && !toggle.checked);
    }

    function test_topApplications() {
        const win = createTemporaryObject(fixture, null);
        const panel = win.panel;
        const button = win.button;
        panel.height = 240;
        const view = findChild(panel, "monitorScroll").contentItem;
        const section = findChild(panel, "topApplications");
        function fullyVisible() {
            const top = section.mapToItem(view, 0, 0).y;
            return section.height > 120 && top >= -1 && top + section.height <= view.height + 1;
        }
        tryVerify(() => view.contentHeight > view.height);
        view.contentY = view.contentHeight - view.height;
        const toggle = findChild(panel, "applicationToggle");
        const status = findChild(panel, "applicationStatus");
        button.applicationSourceReady = true;
        button.canCloseApplications = true;
        const a = {pid: 10, key: "app:a", name: "Studio", address: "0x11", stableId: "a1"};
        const b = Object.assign({}, a, {address: "0x12", stableId: "a2"});
        const c = Object.assign({}, a, {pid: 11, address: "0x13", stableId: "a3"});
        const d = {pid: 12, key: "app:d", name: "Editor", address: "0x14", stableId: "a4"};
        function publish(state, owners = {}) {
            button.monitor = Object.assign(sample(1000), {applications: {status: state, owners}});
        }
        const owners = {
            "10": {start: "123", count: 3, rssKiB: 102400, cpu: 5},
            "11": {start: "125", count: 1, rssKiB: 28672, cpu: 8},
            "12": {start: "128", count: 1, rssKiB: 524288, cpu: 2}
        };
        verify(toggle.visible && !toggle.checked);
        toggle.click();
        verify(button.applicationsExpanded && status.text.includes("No open"));
        button.applicationWindows = [a, b, c, d];
        publish("unsupported");
        verify(status.visible && status.text.includes("Update hyprhwmon"));
        publish("available", owners);
        tryVerify(fullyVisible);
        compare(section.ranked.length, 2);
        compare(findChild(panel, "applicationName0").text, "Studio");
        compare(findChild(panel, "applicationProcesses0").text, "4 processes");
        compare(findChild(panel, "applicationMemory0").text, "128 MiB");
        compare(section.ranked[0].cpu, 13);
        findChild(panel, "sortApplicationsMemory").click();
        compare(findChild(panel, "applicationName0").text, "Editor");
        findChild(panel, "sortApplicationsCpu").click();

        let requested = [];
        button.closeApplicationRequested.connect(windows => { requested = windows; });
        findChild(panel, "applicationClose0").click();
        const confirm = findChild(panel, "applicationConfirm");
        const cancel = findChild(panel, "applicationCancel");
        verify(confirm.visible && confirm.enabled);
        waitForRendering(win.contentItem);
        tryVerify(fullyVisible);
        verify(findChild(panel, "applicationConfirmTitle").text.includes("Studio"));
        cancel.click();
        waitForRendering(win.contentItem);
        tryVerify(fullyVisible);
        compare(requested.length, 0);
        findChild(panel, "applicationClose0").click();
        const changed = Object.assign({}, owners, {"12": Object.assign({}, owners["12"], {cpu: 90})});
        publish("available", changed);
        verify(confirm.enabled);
        compare(section.ranked[0].name, "Editor");
        confirm.click();
        compare(requested.map(item => item.stableId), ["a1", "a2", "a3"]);
        requested = [];
        findChild(panel, "applicationClose1").click();
        publish("available", Object.assign({}, changed, {"11": Object.assign({}, owners["11"], {start: "990"})}));
        verify(!confirm.enabled);
        cancel.click();
        publish("available", owners);
        findChild(panel, "applicationClose0").click();
        button.applicationWindows = [a, c, d];
        verify(!confirm.enabled && requested.length === 0);
        cancel.click();
        button.applicationWindows = [Object.assign({}, a, {stableId: ""}), c, d];
        verify(!findChild(panel, "applicationClose0").enabled);
        toggle.click();
        verify(!button.applicationsExpanded);
        button.displaySettings = options({applicationSort: "memory", applicationLimit: "3"});
        toggle.click();
        verify(section.byMemory);
        button.displaySettings = options({showApplications: false});
        verify(!toggle.visible && !button.applicationsExpanded);
    }

    function test_refreshAndRecovery() {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const panel = win.panel;
        button.displaySettings = options({refresh: "5s"});
        button.monitor = sample(3000, 42);
        compare(button.cpuText, "35%");
        compare(panel.samples[1].cpu, 35);
        button.monitor = sample(6000, 86);
        compare(button.cpuText, "86%");
        compare(panel.samples[1].cpu, 86);
        button.displaySettings = options({refresh: "2s"});
        button.monitor = sample(7000, 72);
        compare(button.cpuText, "86%");
        button.monitor = sample(8000, 8);
        compare(button.cpuText, "8%");
        button.monitor = sample(8200, 58);
        button.displaySettings = options({refresh: "live"});
        compare(button.cpuText, "58%");
        button.displaySettings = options({refresh: "5s"});
        button.monitor = {available: false, status: "Waiting for hyprhwmon."};
        verify(!button.available && !panel.graphs);
        compare(panel.samples.length, 0);
        compare(button.cpuText, "—");
        compare(button.memoryText, "—");
        compare(findChild(panel, "monitorStatus").text, button.summary);
        button.monitor = sample(8300, -1);
        compare(button.cpuText, "—");
        compare(button.memoryText, "50%");
        button.monitor = sample(500, 0);
        compare(button.cpuText, "0%");
        verify(panel.graphs);
        panel.trigger = null;
        verify(!panel.available && !panel.graphs);
    }

    function processor(time = 1000) {
        return Object.assign(sample(time), {
            temperature: 53.1, frequency: 4321, coreIds: [0, 1, 2, 3, 4, 5, 7, 9],
            coreUsage: [0, 23, 45, 87, 65, 22, 100, 43],
            coreSamples: [
                {time: time - 500, cores: [10, 40, 66, 23, 35, 65, 12, 45]},
                {time, cores: [0, 23, 45, 87, 65, 22, 100, 43]}
            ]
        });
    }

    function test_sensorsAndDisclosure() {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const panel = win.panel;
        const grid = findChild(panel, "logicalCpus");
        const toggle = findChild(grid, "coreToggle");
        verify(!toggle.visible && !button.cpuDetails);
        button.monitor = processor();
        tryCompare(toggle, "visible", true);
        verify(button.summary.includes("53 °C") && button.summary.includes("GHz"));
        verify(!grid.expanded && !findChild(grid, "logicalCpuGraph0"));
        const collapsed = panel.implicitHeight;
        toggle.click();
        tryVerify(() => panel.implicitHeight > collapsed);
        verify(grid.expanded);
        compare(grid.pages, 2);
        const first = findChild(grid, "logicalCpuValue0");
        const chart = findChild(grid, "logicalCpuGraph0");
        compare(first.text, "0%");
        compare(chart.seriesIndex, 0);
        compare(chart.samples[0].cores[0], 10);
        verify(chart.visible && !findChild(grid, "logicalCpuGraph6"));
        waitForRendering(win.contentItem);
        const previous = findChild(grid, "previousCorePage");
        const next = findChild(grid, "nextCorePage");
        verify(!previous.enabled && next.enabled);
        next.click();
        compare(grid.page, 1);
        verify(previous.enabled && !next.enabled);
        compare(findChild(grid, "logicalCpuLabel0").text, "CPU 7");
        compare(findChild(grid, "logicalCpuValue0").text, "100%");
        compare(findChild(grid, "logicalCpuGraph1").seriesIndex, 7);
        button.monitor = Object.assign(processor(2000), {frequency: 850, temperature: 0});
        compare(button.cpuDetails, "850 MHz");
        compare(grid.page, 1);
        previous.click();
        compare(grid.page, 0);
        button.displaySettings = options({showGraphs: false, showFrequency: false});
        verify(!button.cpuDetails && !findChild(grid, "logicalCpuGraph0").visible);
        verify(findChild(grid, "logicalCpuValue0").visible);
        button.monitor = processor(3000);
        compare(button.cpuDetails, "53 °C");
        button.displaySettings = options({showTemperature: false, showCores: false});
        verify(!toggle.visible && !grid.expanded);
        verify(!button.cpuDetails.includes("°C") && button.cpuDetails.includes("GHz"));
        button.displaySettings = options({});
        verify(!grid.expanded);
        toggle.click();
        verify(grid.expanded);
        toggle.click();
        verify(!grid.expanded);
        toggle.click();
        button.monitor = sample(4000);
        verify(!toggle.visible && !grid.expanded && !button.cpuDetails);
        button.monitor = processor(5000);
        verify(!grid.expanded && toggle.visible);
    }

    function test_gpuSelectionAndMissingSensors() {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const section = findChild(win.panel, "gpuReadouts");
        const picker = findChild(section, "gpuPicker");
        const graph = findChild(section, "gpuGraph");
        const source = findChild(section, "gpuSource");
        const sensors = findChild(section, "gpuSensors");
        const memory = findChild(section, "gpuMemory");
        const value = findChild(button, "systemGpuFaceValue");
        const arc = {id: "0000:03:00.0", name: "Arc A770", busy: 0, temperature: 42, power: 24.5,
            clientActivity: true, totalMiB: 16384, usedMiB: 2048, samples: [{time: 1000, busy: 0}]};
        const other = {id: "0000:04:00.0", name: "Arc A770", busy: 72, totalMiB: 8192,
            clientActivity: true, samples: [{time: 1000, busy: 72}]};
        const update = (time, gpus) => button.monitor = Object.assign(sample(time), {gpus});
        verify(!section.visible);
        button.displaySettings = options({metrics: "gpu", refresh: "5s"});
        button.selected = true;
        update(1100, [arc, other]);
        tryVerify(() => section.visible && picker.visible && value.visible);
        compare(value.text, "0%");
        verify(source.text.includes("visible clients"));
        verify(sensors.text.includes("42 °C") && sensors.text.includes("W"));
        verify(memory.text.includes("GiB") && memory.text.includes(" of "));
        verify(graph.visible && graph.samples[0].busy === 0);
        verify(picker.textAt(0) !== picker.textAt(1));
        verify(!button.showCpu && !button.showMemory && button.showGpu);
        picker.activated(1);
        compare(button.gpuSelection, other.id);
        compare(value.text, "72%");
        compare(graph.samples[0].busy, 72);
        verify(memory.text.includes("capacity") && !sensors.text);
        update(1200, [other, arc]);
        compare(picker.currentIndex, 0);
        compare(button.gpu.id, other.id);
        update(1300, [arc]);
        verify(!graph.visible && !memory.visible && picker.visible);
        compare(button.gpuText, "—");
        verify(findChild(section, "gpuName").text.includes(other.id));
        button.selected = false;
        compare(button.gpuSelection, "auto");
        compare(button.gpu.id, arc.id);
        button.displaySettings = options({metrics: "all", gpuDevice: other.id, showGraphs: false});
        update(1700, [arc, other]);
        verify(!graph.visible && button.showCpu && button.showMemory && button.showGpu);
        compare(value.text, "72%");
        update(1800, [arc, {id: other.id, name: other.name, busy: -1, power: 0}]);
        verify(source.visible && source.text.includes("unavailable"));
        verify(!memory.visible && sensors.text.includes("W"));
        compare(value.text, "—");
        button.displaySettings = options({showGpu: false});
        verify(!section.visible && !value.visible);
        update(1900, []);
        verify(button.available && button.cpuText === "35%");
    }

    function test_virtualMachineReadouts() {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        const panel = win.panel;
        const section = findChild(panel, "virtualMachines");
        const status = findChild(section, "vmStatus");
        const vm = {name: "Linux", cpuPercent: 20, vcpus: 4, vcpuPercent: 40, memoryBytes: 3221225472};
        const report = {status: "available", guests: [vm], hostCpuPercent: 15};
        const update = vms => button.monitor = Object.assign(processor(), {vms});
        verify(!section.visible);
        button.displaySettings = options({showVirtualMachines: true, refresh: "5s"});
        verify(section.visible && status.text.includes("Waiting"));
        update({status: "unsupported"});
        verify(status.text.includes("Update hyprhwmon") && button.available);
        update({status: "unavailable"});
        verify(status.text.includes("No readable"));
        update({status: "available", guests: []});
        verify(status.text.includes("No running"));
        update(report);
        compare(findChild(section, "vmHost").usage, 15);
        compare(findChild(section, "vmShare0").usage, 20);
        compare(findChild(section, "vmShare0").title, "Linux");
        const detail = findChild(section, "vmDetail0");
        verify(detail.text.includes("4 vCPUs") && detail.text.includes("40%") && detail.text.includes("GiB"));
        compare(button.cpuText, "35%");
        update({status: "available", guests: [{name: "Other", cpuPercent: -1, vcpus: 0, memoryBytes: -1}]});
        compare(detail.text, "RAM unavailable");
        compare(findChild(section, "vmShare0").usage, -1);
        button.displaySettings = options({});
        verify(!section.visible);
        button.monitor = {available: false};
        verify(!section.visible && !button.available);
    }

    function test_alignment_data() {
        const rows = [];
        for (const edge of ["top", "bottom", "left", "right"])
            for (const alignment of ["left", "center", "right"])
                rows.push({tag: edge + "-" + alignment, edge, alignment});
        return rows;
    }

    function test_alignment(data) {
        const win = createTemporaryObject(fixture, null);
        const button = win.button;
        button.edge = data.edge;
        button.displaySettings = options({metrics: "all", layout: "stacked", order: "value-first",
            emphasis: "value", stackAlignment: data.alignment});
        const factor = data.alignment === "left" ? 0 : data.alignment === "right" ? 1 : 0.5;
        const cpu = findChild(button, "systemCpuFaceIcon");
        const ram = findChild(button, "systemMemoryFaceIcon");
        const gpu = findChild(button, "systemGpuFaceIcon");
        tryVerify(() => button.stackedReadout && button.width > 0 && button.height > 0);
        waitForRendering(win.contentItem);
        for (const icon of [cpu, ram, gpu]) {
            const value = findChild(button, icon === cpu ? "systemCpuFaceValue" : icon === ram ? "systemMemoryFaceValue" : "systemGpuFaceValue");
            verify(value.y < icon.y);
            verify(value.font.pixelSize > icon.width);
            fuzzyCompare(icon.x + factor * icon.width, value.x + factor * value.width, 0.1);
            const point = icon.mapToItem(button, 0, 0);
            verify(point.x >= 0 && point.y >= 0);
            verify(point.x + icon.width <= button.width && point.y + icon.height <= button.height);
        }
        const a = cpu.mapToItem(button, 0, 0);
        const b = ram.mapToItem(button, 0, 0);
        verify(button.vertical ? b.y > a.y : b.x > a.x);
        button.displaySettings = options({layout: "inline", emphasis: "icon"});
        const label = findChild(button, "systemCpuFaceValue");
        compare(button.stackedReadout, button.vertical);
        verify(button.vertical ? cpu.y < label.y : cpu.x < label.x);
        verify(cpu.width > label.font.pixelSize);
        button.displaySettings = options({display: "usage"});
        const memory = findChild(button, "systemMemoryFaceValue");
        if (button.vertical)
            verify(memory.text.includes("\n"));
        verify(memory.text.includes("GiB"));
    }
}
