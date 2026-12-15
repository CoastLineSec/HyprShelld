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
        button.displaySettings = options({layout: "stacked", order: "value-first",
            emphasis: "value", stackAlignment: data.alignment});
        const factor = data.alignment === "left" ? 0 : data.alignment === "right" ? 1 : 0.5;
        const cpu = findChild(button, "systemCpuFaceIcon");
        const ram = findChild(button, "systemMemoryFaceIcon");
        tryVerify(() => button.stackedReadout && button.width > 0 && button.height > 0);
        waitForRendering(win.contentItem);
        for (const icon of [cpu, ram]) {
            const value = findChild(button, icon === cpu ? "systemCpuFaceValue" : "systemMemoryFaceValue");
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
