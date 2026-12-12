#include "component/component_contract.h"
#include "component/builtin_component_defaults.h"
#include "coordinator/components/component_plan_controller.h"
#include "coordinator/components/plugin_permission_service.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QProcess>
#include <QSignalSpy>
#include <QTest>
#include <utility>

namespace {
using namespace HyprShelld;
using namespace HyprShelld::Components;

const QString brokerName = QStringLiteral("org.hyprshelld.Coordinator1");
const QString brokerPath = QStringLiteral("/org/hyprshelld/Coordinator1/PluginPermissions");
const QString brokerIface = QStringLiteral("org.hyprshelld.PluginPermissions1");
const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1/Components");
const QString barName = QStringLiteral("org.example.TestBar");
const QString settingsName = QStringLiteral("org.example.TestSettings");
const QString idA = QStringLiteral("org.example.weather");
const QString idB = QStringLiteral("org.example.clock");
const QString widgetA = QStringLiteral("11111111-1111-4111-8111-111111111111");
const QString widgetB = QStringLiteral("22222222-2222-4222-8222-222222222222");
const QString digestA(64, u'a');
const QString digestB(64, u'b');

bool makePlan(ComponentPlanController &plan)
{
    RuntimeCatalogSnapshot catalog;
    RuntimeConfigurationSnapshot config;
    config.catalogDigest = catalog.catalogDigest = QString(64, u'f');
    config.revision = 7;
    const auto workspaces = QString::fromLatin1(workspaceSwitcherId);
    catalog.listedComponentIds.append(workspaces);
    catalog.entries.insert(workspaces, {
        .componentId = workspaces, .componentType = QStringLiteral("bar-widget"), .packageDigest = QString(64, u'd'),
        .origin = QStringLiteral("system"), .removable = false, .componentApiVersion = QStringLiteral("1.0"),
        .runtimeKind = QStringLiteral("builtin-v1"), .factory = QString::fromLatin1(workspaceSwitcherFactory),
        .capabilityIds = {QString::fromLatin1(workspacesReadCapability), QString::fromLatin1(workspacesActivateCapability)}});
    auto &layout = config.barLayouts[QStringLiteral("main")];
    layout.outputMode = QStringLiteral("all");
    for (const auto &id : {idA, idB}) {
        const auto digest = id == idA ? digestA : digestB;
        const auto instance = id == idA ? widgetA : widgetB;
        DeclarativeDocument document;
        document.text.value = QStringLiteral("Area");
        RuntimeCatalogEntry entry{
            .componentId = id, .componentType = QStringLiteral("bar-widget"), .packageDigest = digest,
            .origin = QStringLiteral("user"), .componentApiVersion = QStringLiteral("1.0"),
            .runtimeKind = QStringLiteral("declarative-area-v1"), .runtimeEntryPoint = QStringLiteral("widget.json"),
            .declarativeRuntime = serializeDeclarativeDocument(document), .declarativeDocument = document,
            .capabilityIds = {QString::fromLatin1(approximateLocationCapability)},
            .name = id == idA ? QStringLiteral("Weather") : QStringLiteral("Clock"), .version = QStringLiteral("1.0")};
        catalog.listedComponentIds.append(id);
        catalog.entries.insert(id, entry);
        config.components.insert(id, {.enabled = true, .packageDigest = digest});
        config.instances.insert(instance, {.componentId = id, .enabled = true});
        layout.end.append(instance);
    }
    return plan.acceptSnapshots(catalog, config);
}

class AreaFixture final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.example.AreaFixture")
public:
    void read(PluginPermissionService::AreaResult result)
    {
        if (hold_) pending_ = std::move(result);
        else result(QStringLiteral("Example City"));
    }
public slots:
    void Hold() { hold_ = true; }
    void Release()
    {
        hold_ = false;
        if (auto callback = std::exchange(pending_, {})) callback(QStringLiteral("Example City"));
    }
private:
    bool hold_ = false;
    PluginPermissionService::AreaResult pending_;
};

// The child runs the production service on its own bus connection and event loop.
// Only peer identification and the asynchronous area provider are replaced.
int serve(QCoreApplication &app)
{
    auto bus = QDBusConnection::sessionBus();
    ComponentPlanController plan;
    if (!makePlan(plan)) return 2;
    AreaFixture area;
    if (!bus.registerObject(QStringLiteral("/org/example/AreaFixture"), &area, QDBusConnection::ExportAllSlots)) return 3;
    PluginPermissionService::AreaProvider provider;
    if (!app.arguments().contains(QStringLiteral("--no-provider"))) {
        provider.available = [] { return true; };
        provider.locate = [&area](PluginPermissionService::AreaResult result) { area.read(std::move(result)); };
    }
    PluginPermissionService svc(&plan, bus, std::move(provider), [&bus](const QString &sender, PluginPermissionService::Role role) {
            const auto name = role == PluginPermissionService::Role::Bar ? barName : settingsName;
            return bus.interface()->serviceOwner(name).value() == sender;
        });
    if (!bus.registerObject(brokerPath, &svc, QDBusConnection::ExportScriptableContents)
        || !bus.registerService(brokerName)) return 3;
    return app.exec();
}

class DecisionStore final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.ComponentConfig1")
public:
    QHash<QString, QString> records;
    bool writable = true;
    bool active = true;
    int activeReads = 0;
public slots:
    QString GetPluginDecision(const QString &id, const QString &digest, const QString &op)
    {
        if (op != QLatin1StringView(approximateLocationCapability)) return {};
        if ((id != idA || digest != digestA) && (id != idB || digest != digestB)) return {};
        return records.value(id, QStringLiteral("ask"));
    }
    QString GetActivePluginDecision(const QString &id, const QString &digest, const QString &op,
                                    const QString &instance, qulonglong revision)
    {
        ++activeReads;
        if (!active || revision != 7 || instance != (id == idA ? widgetA : widgetB)) return {};
        return GetPluginDecision(id, digest, op);
    }
    bool SetPluginDecision(const QString &id, const QString &digest, const QString &op,
                           const QString &expected, const QString &next, const QString &instance, qulonglong revision)
    {
        const auto old = instance.isEmpty() && !revision && next == u"ask"
            ? GetPluginDecision(id, digest, op) : GetActivePluginDecision(id, digest, op, instance, revision);
        if (!writable || old.isEmpty() || old != expected) return false;
        records.insert(id, next);
        return true;
    }
};

class PluginPermissionsTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusConnection settings_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("settings"));
    QDBusConnection stranger_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("untrusted"));
    QProcess server_;
    DecisionStore store_;
    QString planDigest_;

    QDBusMessage message(const QString &method, const QVariantList &args)
    {
        auto request = QDBusMessage::createMethodCall(brokerName, brokerPath, brokerIface, method);
        request.setArguments(args);
        return request;
    }
    QDBusMessage call(QDBusConnection &bus, const QString &method, const QVariantList &args)
    {
        return bus.call(message(method, args), QDBus::BlockWithGui, 4000);
    }
    QVariantMap reply(const QString &method, const QVariantList &args)
    {
        const QDBusReply<QVariantMap> result = call(bus_, method, args);
        if (!result.isValid()) QTest::qFail(qPrintable(result.error().message()), __FILE__, __LINE__);
        return result.value();
    }
    QVariantMap begin(const QString &instance = widgetA) { return reply("Begin", {instance, planDigest_}); }
    QString state(QVariantMap result) { return result.value("status").toString(); }
    QString token(QVariantMap result) { return result.value("token").toString(); }
    QString settingsDecision() { return QDBusReply<QString>(call(settings_, "GetDecision", {idA, digestA})).value(); }
    void startBroker(QStringList options = {})
    {
        options.prepend(QStringLiteral("--serve"));
        server_.start(QCoreApplication::applicationFilePath(), options);
        QVERIFY(server_.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(bus_.interface()->isServiceRegistered(brokerName).value(), 4000);
    }
    void stopBroker()
    {
        server_.terminate();
        QVERIFY(server_.waitForFinished(2000));
        QTRY_VERIFY(!bus_.interface()->isServiceRegistered(brokerName).value());
    }
    void providerControl(const QString &method)
    {
        const auto call = QDBusMessage::createMethodCall(brokerName, QStringLiteral("/org/example/AreaFixture"),
            QStringLiteral("org.example.AreaFixture"), method);
        QCOMPARE(bus_.call(call, QDBus::BlockWithGui, 2000).type(), QDBusMessage::ReplyMessage);
    }
    void visible(bool value) { QCOMPARE(call(bus_, "SetDesktopVisible", {value}).type(), QDBusMessage::ReplyMessage); }
private slots:
    void initTestCase()
    {
        QVERIFY(bus_.registerService(barName));
        QVERIFY(settings_.registerService(settingsName));
        QVERIFY(bus_.registerObject(configPath, &store_, QDBusConnection::ExportAllSlots));
        QVERIFY(bus_.registerService(configName));
        ComponentPlanController plan;
        QVERIFY2(makePlan(plan), qPrintable(plan.lastError()));
        QCOMPARE(plan.artifact()->plan.instances.size(), 2);
        planDigest_ = plan.digest();
    }
    void init()
    {
        store_.records.clear();
        store_.active = store_.writable = true;
        startBroker();
    }
    void cleanup() { stopBroker(); }

    void requiresManagedForegroundAndExactPlan()
    {
        QCOMPARE(state(begin()), "unavailable");
        QCOMPARE(call(stranger_, "SetDesktopVisible", {true}).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
        QCOMPARE(call(stranger_, "Begin", {widgetA, planDigest_}).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
        QCOMPARE(call(bus_, "ResetDecision", {idA, digestA}).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
        visible(true);
        QCOMPARE(state(reply("Begin", {widgetA, digestB})), "unavailable");
        QCOMPARE(state(begin("nonexistent")), "unavailable");
        auto first = begin();
        QCOMPARE(state(first), "prompt");
        QCOMPARE(first.value("name"), "Weather");
        QCOMPARE(first.value("packageDigest"), digestA);
        QCOMPARE(state(begin(widgetB)), "busy");
        QCOMPARE(call(stranger_, "Respond", {token(first), "once"}).errorName(), "org.freedesktop.DBus.Error.AccessDenied");
        QCOMPARE(state(reply("Complete", {token(first)})), "expired");
        call(bus_, "Close", {token(first)});
        QCOMPARE(state(reply("Respond", {token(first), "allow-while-using"})), "expired");
        QCOMPARE(settingsDecision(), "ask");
    }
    void denyRememberResetAndIsolation()
    {
        visible(true);
        auto t = token(begin());
        QCOMPARE(state(reply("Respond", {t, "deny"})), "denied");
        auto refused = begin();
        QCOMPARE(state(refused), "denied");
        QCOMPARE(refused.value("componentId"), idA);
        QCOMPARE(settingsDecision(), "deny");
        const auto second = begin(widgetB);
        QCOMPARE(state(second), "prompt");
        call(bus_, "Close", {token(second)});
        QVERIFY(QDBusReply<bool>(call(settings_, "ResetDecision", {idA, digestA})).value());
        t = token(begin());
        QCOMPARE(state(reply("Respond", {t, "allow-while-using"})), "ready");
        QCOMPARE(reply("Complete", {t}).value("area"), "Example City");
        QCOMPARE(state(reply("Complete", {t})), "expired");
        QCOMPARE(settingsDecision(), "allow-while-using");
        stopBroker();
        startBroker();
        visible(true);
        const auto remembered = begin();
        QCOMPARE(state(remembered), "ready");
        QVERIFY(QDBusReply<bool>(call(settings_, "ResetDecision", {idA, digestA})).value());
        QCOMPARE(state(reply("Complete", {token(remembered)})), "expired");
        QCOMPARE(state(begin()), "prompt");
    }
    void restartDropsOnceAndKeepsDenial()
    {
        visible(true);
        QCOMPARE(state(reply("Respond", {token(begin()), "deny"})), "denied");
        const auto once = token(begin(widgetB));
        QCOMPARE(state(reply("Respond", {once, "once"})), "ready");
        stopBroker();
        startBroker();
        visible(true);
        QCOMPARE(state(reply("Complete", {once})), "expired");
        QCOMPARE(state(begin()), "denied");
        QCOMPARE(state(begin(widgetB)), "prompt");
    }
    void expirationNotifiesOnlyRequestingBar()
    {
        visible(true);
        QDBusInterface bar(brokerName, brokerPath, brokerIface, bus_);
        QDBusInterface outsider(brokerName, brokerPath, brokerIface, stranger_);
        QSignalSpy barNotices(&bar, SIGNAL(RequestExpired(QString)));
        QSignalSpy outsiderNotices(&outsider, SIGNAL(RequestExpired(QString)));
        QVERIFY(barNotices.isValid());
        QVERIFY(outsiderNotices.isValid());
        const auto old = token(begin());
        QVERIFY(!old.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(barNotices.size(), 1, 70000);
        QCOMPARE(barNotices.first().first().toString(), old);
        QCOMPARE(outsiderNotices.size(), 0);
        QCOMPARE(state(reply("Respond", {old, "once"})), "expired");
        QCOMPARE(settingsDecision(), "ask");
        QCOMPARE(state(begin(widgetB)), "prompt");
    }
    void missingProviderNeverPrompts()
    {
        stopBroker();
        startBroker({QStringLiteral("--no-provider")});
        visible(true);
        const auto denied = begin();
        QCOMPARE(state(denied), "unavailable");
        QVERIFY(!denied.contains("token"));
        QCOMPARE(state(reply("Respond", {QString(), "allow-while-using"})), "expired");
        QCOMPARE(settingsDecision(), "ask");
    }
    void onceAndFailedPersistence()
    {
        visible(true);
        QString t = token(begin());
        store_.writable = false;
        QCOMPARE(state(reply("Respond", {t, "allow-while-using"})), "unavailable");
        QCOMPARE(state(reply("Complete", {t})), "expired");
        QCOMPARE(settingsDecision(), "ask");
        store_.writable = true;
        t = token(begin());
        QCOMPARE(state(reply("Respond", {t, "once"})), "ready");
        QCOMPARE(reply("Complete", {t}).value("area"), "Example City");
        QCOMPARE(settingsDecision(), "ask");
        QCOMPARE(state(begin()), "prompt");
    }
    void suppressLateResults_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto *caseName : {"lock", "close", "revoke", "disable", "config-loss"})
            QTest::newRow(caseName) << QString::fromLatin1(caseName);
    }
    void suppressLateResults()
    {
        QFETCH(QString, change);
        visible(true);
        const auto t = token(begin());
        QCOMPARE(state(reply("Respond", {t, "once"})), "ready");
        providerControl("Hold");
        const auto reads = store_.activeReads;
        QDBusPendingCallWatcher pending(bus_.asyncCall(message("Complete", {t})));
        QTRY_VERIFY_WITH_TIMEOUT(store_.activeReads > reads, 3000);
        if (change == "lock") visible(false);
        if (change == "close") call(bus_, "Close", {t});
        if (change == "revoke") QVERIFY(QDBusReply<bool>(call(settings_, "ResetDecision", {idA, digestA})).value());
        if (change == "disable") store_.active = false;
        if (change == "config-loss") QVERIFY(bus_.unregisterService(configName));
        if (change == "disable") providerControl("Release");
        QTRY_VERIFY_WITH_TIMEOUT(pending.isFinished(), 3000);
        const QDBusPendingReply<QVariantMap> result = pending;
        QVERIFY(!result.isError());
        QCOMPARE(state(result.value()), "expired");
        QVERIFY(!result.value().contains("area"));
        if (change == "config-loss") QVERIFY(bus_.registerService(configName));
        visible(true);
        store_.active = true;
        const auto fresh = begin(widgetB);
        QCOMPARE(state(fresh), "prompt");
        providerControl("Release");
        QCOMPARE(state(reply("Respond", {token(fresh), "once"})), "ready");
    }
};
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--serve"))) return serve(app);
    PluginPermissionsTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "plugin_permissions_test.moc"
