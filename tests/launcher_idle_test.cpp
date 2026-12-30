#include <QElapsedTimer>
#include <QEventLoop>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <sys/resource.h>

namespace {

// Process the normal event loop. Polling with qWait would count the test's
// own wakeups and hide a stranded scene-graph animation.
void settle(int milliseconds)
{
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

constexpr auto fixture = R"(
import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Window {
    id: host
    width: 960
    height: 720
    property string phase: ""
    property bool cleared: false
    readonly property var matches: ["example", "editor", "browser", "music"].map(id => ({
        desktopId: id + ".desktop", name: id, genericName: "",
        comment: "", iconSource: "", hasActions: true
    }))
    readonly property bool compact: phase.startsWith("compact")
    function focusField() {
        if (compact)
            bar.focusQuery();
        else
            launcher.focusFilter();
    }
    function hasSpinner(item) {
        if (item instanceof BusyIndicator)
            return true;
        return item.children.some(child => hasSpinner(child));
    }
    LauncherPanel {
        id: launcher
        anchors.fill: parent
        visible: !host.compact
        categoryModel: [{categoryId: "all", name: "All", iconSource: ""}]
        applicationModel: host.cleared ? [] : host.matches
        selectedApplicationIndex: host.cleared ? -1 : 0
        selectedDesktopId: host.cleared ? "" : "example.desktop"
        actionModel: []
        shellBorderEnabled: true
        shellBorderWidth: 1
        catalogStatus: host.phase === "catalog" ? "initializing" : "ready"
        queryPending: host.phase === "filter"
        selectedSourceId: host.phase.startsWith("files") ? "files" : "applications"
        fileStatus: host.phase === "files-loading" ? "building" : "ready"
        fileQueryPending: host.phase === "files-search"
        actionsPending: host.phase === "drawer"
        onActionsPendingChanged: if (actionsPending) openActions("example.desktop", "Example")
        activationPendingDesktopId: host.phase === "starting" || host.phase === "typed"
            ? "example.desktop" : ""
    }
    SearchBarPanel {
        id: bar
        anchors.fill: parent
        visible: host.compact
        queryText: "example"
        applicationQueryPending: host.phase.startsWith("compact-")
        applicationModel: host.phase === "compact-results"
            ? [{resultId: "app", resultKind: "application", title: "Example", subtitle: "",
                excerptText: "", iconSource: "", primaryActionId: "open", primaryActionLabel: "Open",
                secondaryActionId: "", secondaryActionLabel: "", badgeText: ""}] : []
        fileModel: []
        folderModel: []
        webModel: []
        shellBorderEnabled: true
        shellBorderWidth: 1
    }
}
)";

} // namespace

class LauncherIdleTest : public QObject {
    Q_OBJECT

    static bool hasSpinner(QQuickWindow *window)
    {
        QVariant result;
        return QMetaObject::invokeMethod(window, "hasSpinner", Q_RETURN_ARG(QVariant, result),
                                         Q_ARG(QVariant, QVariant::fromValue(window->contentItem())))
            && result.toBool();
    }

private slots:
    void hidden_data()
    {
        QTest::addColumn<QString>("phase");
        QTest::addColumn<int>("visibleMs");
        QTest::addColumn<int>("endMs");
        QTest::newRow("typed-launch") << QString("typed") << 350 << -1;
        QTest::newRow("never-opened") << QString("catalog") << 0 << 100;
        QTest::newRow("filter-start") << QString("filter") << 210 << 0;
        QTest::newRow("filter-running") << QString("filter") << 500 << -1;
        QTest::newRow("filter-fade") << QString("filter") << 500 << -40;
        QTest::newRow("filter-ends-hidden") << QString("filter") << 500 << 100;
        for (const auto *name : {"catalog", "starting", "drawer", "files-loading",
                                 "files-search", "compact-empty", "compact-results"})
            QTest::newRow(name) << QString(name) << 350 << -1;
    }

    void hidden()
    {
        QFETCH(QString, phase);
        QFETCH(int, visibleMs);
        QFETCH(int, endMs);
        std::atomic_bool renderedOffMainThread = false;
        QQmlApplicationEngine engine;
        engine.loadData(fixture);
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        connect(window, &QQuickWindow::beforeRendering, window, [&] {
            renderedOffMainThread = !QThread::isMainThread();
        }, Qt::DirectConnection);
        if (visibleMs) {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
        }
        window->setProperty("phase", phase);
        if (visibleMs) {
            settle(visibleMs);
            if (phase != "starting" && phase != "typed")
                QVERIFY(hasSpinner(window));
        }
        if (endMs < -1) {
            window->setProperty("phase", "");
            settle(-endMs);
        }
        // Activation completes, the surface hides and endSession retires
        // the filtered tiles in the same turn, before the next frame.
        if (phase == "typed")
            window->setProperty("phase", "");
        window->hide();
        if (phase == "typed")
            window->setProperty("cleared", true);
        if (endMs >= 0) {
            settle(endMs);
            window->setProperty("phase", "");
        }
        settle(500);
        rusage before{}, after{};
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(getrusage(RUSAGE_SELF, &before), 0);
        settle(3000);
        QCOMPARE(getrusage(RUSAGE_SELF, &after), 0);
        const double rate = (after.ru_nvcsw - before.ru_nvcsw) * 1000.0 / timer.elapsed();
        qInfo("Hidden voluntary context switches/s: %.2f", rate);
        QVERIFY(rate < 15);
        QVERIFY(!hasSpinner(window));
        window->setProperty("cleared", false);
        window->setProperty("phase", phase.startsWith("compact") ? "compact" : "");
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const auto api = window->rendererInterface()->graphicsApi();
        QVERIFY2(api != QSGRendererInterface::Software && api != QSGRendererInterface::Unknown,
                 "launcher-idle requires Qt Quick RHI, not the software scene graph");
        QTRY_VERIFY2_WITH_TIMEOUT(renderedOffMainThread.load(),
                                  "launcher-idle requires a separate render thread", 2000);
        QVERIFY(QMetaObject::invokeMethod(window, "focusField"));
        QTRY_VERIFY(window->activeFocusItem());
        QVERIFY(!hasSpinner(window));
        QCOMPARE(window->activeFocusItem()->objectName(), phase.startsWith("compact")
                     ? QString("searchBarQueryInput") : QString("launcherFilterInput"));
    }
};

QTEST_MAIN(LauncherIdleTest)
#include "launcher_idle_test.moc"
