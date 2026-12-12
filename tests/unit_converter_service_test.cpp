#include "application/systemd_transient_types.h"
#include "component/component_contract.h"
#include "component/declarative_document.h"
#include "coordinator/components/component_plan_controller.h"
#include "coordinator/components/plugin_permission_service.h"
#include "coordinator/components/unit_converter_service.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QProcess>
#include <QTest>
#include <QUuid>

#include <unistd.h>

namespace {
using namespace HyprShelld;
using namespace HyprShelld::Components;

const QString serviceName = QStringLiteral("org.hyprshelld.Coordinator1");
const QString path = QStringLiteral("/org/hyprshelld/Coordinator1/UnitConverter");
const QString interface = QStringLiteral("org.hyprshelld.UnitConverter1");
const QString bar = QStringLiteral("org.example.ConverterTestBar");
const QString instance = QStringLiteral("11111111-1111-4111-8111-111111111111");
const QString managerPath = QStringLiteral("/org/freedesktop/systemd1");

class PlanFixture final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.example.Plan")
public:
    ComponentPlanController plan;

    bool setup()
    {
        const QString id = QStringLiteral("org.example.temperature");
        const QString digest(64, u'b');
        RuntimeCatalogSnapshot catalog;
        RuntimeConfigurationSnapshot config;
        config.catalogDigest = catalog.catalogDigest = QString(64, u'd');
        config.revision = 3;
        const QString workspaces = QString::fromLatin1(workspaceSwitcherId);
        catalog.listedComponentIds.append(workspaces);
        catalog.entries.insert(workspaces, {
            .componentId = workspaces, .componentType = "bar-widget", .packageDigest = QString(64, u'c'),
            .origin = "system", .removable = false, .componentApiVersion = "1.0", .runtimeKind = "builtin-v1",
            .factory = QString::fromLatin1(workspaceSwitcherFactory),
            .capabilityIds = {QString::fromLatin1(workspacesReadCapability), QString::fromLatin1(workspacesActivateCapability)}});
        DeclarativeDocument doc;
        doc.text.value = QStringLiteral("Convert");
        catalog.listedComponentIds.append(id);
        catalog.entries.insert(id, {.componentId = id, .componentType = "bar-widget", .packageDigest = digest,
            .origin = "user", .componentApiVersion = "1.0", .runtimeKind = "declarative-converter-v1",
            .runtimeEntryPoint = "payload/widget.json", .declarativeRuntime = serializeDeclarativeDocument(doc),
            .declarativeDocument = doc, .name = "Unit converter", .version = "1.0"});
        config.components.insert(id, {.enabled = true, .packageDigest = digest});
        config.instances.insert(instance, {.componentId = id, .enabled = true});
        auto &layout = config.barLayouts[QStringLiteral("main")];
        layout.outputMode = QStringLiteral("all");
        layout.end.append(instance);
        return plan.acceptSnapshots(catalog, config) && plan.artifact() && plan.artifact()->plan.instances.contains(instance);
    }
public slots:
    QString Digest() { return plan.digest(); }
    void Invalidate() { plan.sourceUnavailable(QStringLiteral("Unavailable")); }
};

int serve(QCoreApplication &app)
{
    auto bus = QDBusConnection::sessionBus();
    PlanFixture fixture;
    if (!fixture.setup()) return 1;
    PluginPermissionService desktop(&fixture.plan, bus, {}, [&bus](const QString &owner, PluginPermissionService::Role role) {
        return role == PluginPermissionService::Role::Bar && owner == bus.interface()->serviceOwner(bar).value();
    });
    UnitConverterService service(fixture.plan, desktop, bus);
    if (!bus.registerObject("/permissions", &desktop, QDBusConnection::ExportScriptableSlots)
        || !bus.registerObject("/plan", &fixture, QDBusConnection::ExportAllSlots)
        || !bus.registerObject(path, &service, QDBusConnection::ExportScriptableSlots)
        || !bus.registerService(serviceName)) return 2;
    return app.exec();
}

class Manager final : public QDBusVirtualObject {
public:
    QString unit;
    QDBusObjectPath job;
    QByteArray input;
    QDBusUnixFileDescriptor output;
    int starts = 0, stops = 0;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.member() == u"StartTransientUnit" && message.signature() == u"ssa(sv)a(sa(sv))") {
            const auto args = message.arguments();
            unit = args[0].toString();
            job = QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/%1").arg(++starts));
            const auto props = qdbus_cast<SystemdTransientTypes::Properties>(args[2]);
            for (const auto &p : props) {
                if (p.name == u"StandardInputFileDescriptor") {
                    const auto fd = p.value.value<QDBusUnixFileDescriptor>();
                    char line[33];
                    const auto n = read(fd.fileDescriptor(), line, sizeof(line));
                    input = n > 0 ? QByteArray(line, n) : QByteArray{};
                } else if (p.name == u"StandardOutputFileDescriptor") {
                    output = p.value.value<QDBusUnixFileDescriptor>();
                }
            }
            return bus.send(message.createReply(QVariant::fromValue(job)));
        }
        if (message.member() == u"StopUnit") {
            ++stops;
            output = {};
            return bus.send(message.createReply(QVariant::fromValue(job)));
        }
        return false;
    }

    void finish(const QDBusConnection &bus, QByteArray bytes, const QString &state)
    {
        if (output.isValid() && !bytes.isEmpty())
            QCOMPARE(write(output.fileDescriptor(), bytes.constData(), bytes.size()), bytes.size());
        output = {};
        auto signal = QDBusMessage::createSignal(managerPath, "org.freedesktop.systemd1.Manager", "JobRemoved");
        signal << uint(starts) << QVariant::fromValue(job) << unit << state;
        QVERIFY(bus.send(signal));
    }
};

class UnitConverterTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusConnection other_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "other-converter");
    QProcess server_;
    QString digest_;
    QString token_;
    Manager manager_;

    QDBusMessage call(const QString &method, const QString &object = path, const QString &iface = interface)
    {
        return QDBusMessage::createMethodCall(serviceName, object, iface, method);
    }
    void visible(bool state)
    {
        auto request = call("SetDesktopVisible", "/permissions", "org.hyprshelld.PluginPermissions1");
        request << state;
        QCOMPARE(bus_.call(request).type(), QDBusMessage::ReplyMessage);
    }
    QDBusPendingReply<QVariantMap> convert(const QDBusConnection &bus, const QString &plan, int milli = 12345)
    {
        auto request = call("Convert");
        request << instance << plan << token_ << QStringLiteral("c-to-f") << milli;
        return bus.asyncCall(request, 8000);
    }
    void close(const QDBusConnection &bus)
    {
        auto request = call("Close");
        request << token_;
        QCOMPARE(bus.call(request).type(), QDBusMessage::ReplyMessage);
    }

private slots:
    void initTestCase()
    {
        SystemdTransientTypes::registerTypes();
        QVERIFY(bus_.registerVirtualObject(managerPath, &manager_));
        QVERIFY(bus_.registerService(QStringLiteral("org.freedesktop.systemd1")));
        QVERIFY(bus_.registerService(bar));
    }
    void init()
    {
        manager_.starts = manager_.stops = 0;
        token_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
        server_.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--serve")});
        QVERIFY(server_.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(bus_.interface()->isServiceRegistered(serviceName).value(), 2500);
        digest_ = QDBusReply<QString>(bus_.call(call("Digest", "/plan", "org.example.Plan"))).value();
        QCOMPARE(digest_.size(), 64);
        visible(true);
    }
    void cleanup()
    {
        server_.terminate();
        QVERIFY(server_.waitForFinished());
        manager_.output = {};
    }
    void resultRequiresValidFrameAndSuccessfulExit_data()
    {
        QTest::addColumn<QByteArray>("frame");
        QTest::addColumn<QString>("job");
        QTest::addColumn<QString>("status");
        QTest::newRow("valid") << QByteArray("RESULT 54221\n") << QString("done") << QString("result");
        QTest::newRow("failed") << QByteArray("RESULT 54221\n") << QString("failed") << QString("unavailable");
        QTest::newRow("malformed") << QByteArray("RESULT 54221\nRESULT 1\n") << QString("done") << QString("unavailable");
        QTest::newRow("overflow") << QByteArray(33, '1') << QString("done") << QString("unavailable");
        QTest::newRow("range") << QByteArray("RESULT 180032001\n") << QString("done") << QString("unavailable");
    }
    void resultRequiresValidFrameAndSuccessfulExit()
    {
        QFETCH(QByteArray, frame); QFETCH(QString, job); QFETCH(QString, status);
        auto pending = convert(bus_, digest_);
        QTRY_COMPARE(manager_.starts, 1);
        QCOMPARE(manager_.input, QByteArray("C 12345\n"));
        QVERIFY(manager_.output.isValid());
        manager_.finish(bus_, frame, job);
        QTRY_VERIFY(pending.isFinished());
        QVERIFY2(pending.isValid(), qPrintable(pending.error().message()));
        QCOMPARE(pending.value().value("status").toString(), status);
        QCOMPARE(pending.value().contains("milliValue"), status == u"result");
        if (status == u"result") QCOMPARE(pending.value().value("milliValue").toInt(), 54221);
    }
    void requestRequiresActiveTrustedWidget()
    {
        auto foreign = convert(other_, digest_);
        QTRY_VERIFY(foreign.isFinished());
        QCOMPARE(foreign.value().value("status").toString(), "unavailable");
        auto stale = convert(bus_, QString(64, u'0'));
        QTRY_VERIFY(stale.isFinished());
        QCOMPARE(stale.value().value("status").toString(), "unavailable");
        auto invalid = convert(bus_, digest_, 100000001);
        QTRY_VERIFY(invalid.isFinished());
        QCOMPARE(invalid.value().value("status").toString(), "invalid");
        QCOMPARE(manager_.starts, 0);
    }
    void retiringManagerCannotDeliverToTheWidget()
    {
        auto pending = convert(bus_, digest_);
        QTRY_COMPARE(manager_.starts, 1);
        QVERIFY(bus_.unregisterService(QStringLiteral("org.freedesktop.systemd1")));
        QTRY_VERIFY(pending.isFinished());
        QCOMPARE(pending.value().value("status").toString(), "unavailable");
        QTRY_COMPARE(manager_.stops, 1);
        QVERIFY(bus_.registerService(QStringLiteral("org.freedesktop.systemd1")));
    }
    void delayedWorkerTimesOut()
    {
        auto pending = convert(bus_, digest_);
        QTRY_COMPARE(manager_.starts, 1);
        QTRY_VERIFY_WITH_TIMEOUT(pending.isFinished(), 8000);
        QCOMPARE(pending.value().value("status").toString(), "unavailable");
        QTRY_COMPARE(manager_.stops, 1);
    }
    void pendingJobStops_data()
    {
        QTest::addColumn<QString>("action");
        for (const char *action : {"close", "lock", "plan"}) QTest::newRow(action) << QString::fromLatin1(action);
    }
    void pendingJobStops()
    {
        QFETCH(QString, action);
        auto pending = convert(bus_, digest_);
        QTRY_COMPARE(manager_.starts, 1);
        close(other_);
        auto busy = convert(bus_, digest_);
        QTRY_VERIFY(busy.isFinished());
        QCOMPARE(busy.value().value("status").toString(), "busy");
        if (action == u"close") close(bus_);
        else if (action == u"lock") visible(false);
        else QCOMPARE(bus_.call(call("Invalidate", "/plan", "org.example.Plan")).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY(pending.isFinished());
        QTRY_COMPARE(manager_.stops, 1);
        QCOMPARE(pending.value().value("status").toString(), "cancelled");
    }
};
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--serve"))) return serve(app);
    UnitConverterTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "unit_converter_service_test.moc"
