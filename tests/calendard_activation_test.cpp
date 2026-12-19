#include "application/first_party_application_gate.h"
#include "calendard/application_lifecycle.h"
#include "calendard/application_preferences.h"
#include "component_config_service.h"
#include "component_config_test_fixture.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDynamicPropertyChangeEvent>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>
#include <utility>

using namespace HyprShelld;

namespace {
const QString configBus = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1/Components");
const QString configInterface = QStringLiteral("org.hyprshelld.ComponentConfig1");
const QString managerBus = QStringLiteral("org.hyprshelld.ComponentManager1");
const QString testBus = QStringLiteral("org.example.CalendardFixture");
const QString testInterface = QStringLiteral("org.example.CalendardTest");

Components::ConfigurationCatalog catalog()
{
    return Tests::configurationCatalog(QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE),
        QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE));
}

QByteArray schemaBytes()
{
    return Tests::readBytes(QDir(QFileInfo(QStringLiteral(HYPRSHELLD_WORKSPACE_SCHEMA_FILE)).absolutePath())
        .filePath(QStringLiteral("../io.github.coastlinesec.hyprshelld.calendard/settings.schema.json")));
}

QVariantList componentFields()
{
    return {
        quint32(1), QStringLiteral("shell-application"), QStringLiteral("0.1.0"),
        QStringLiteral("Calendard"), QStringLiteral("Calendar"),
        QStringList{QStringLiteral("CoastLineSec")}, QStringList{QString()}, QStringList{QString()},
        QStringLiteral("LicenseRef-HyprShelld"), QString(), QString(), QString(),
        QStringLiteral("1.0"), QStringLiteral("process-v1"), QString(),
        QStringLiteral("hyprshelld-calendard"), QStringList{QStringLiteral("--run-service")},
        schemaBytes(), QStringList(), QStringList(), QStringList(), QStringList(),
        catalog().entries.value(QString::fromLatin1(calendardId)).packageDigest,
        QStringLiteral("system"), false,
    };
}

QDBusMessage reply(const QVariantList &arguments)
{
    return QDBusMessage::createMethodCall(configBus, configPath, configInterface,
        QStringLiteral("GetSnapshot")).createReply(arguments);
}

QVariantMap properties()
{
    return {{QStringLiteral("Available"), true}, {QStringLiteral("CatalogAvailable"), true},
        {QStringLiteral("Revision"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("CatalogDigest"), catalog().digest},
        {QStringLiteral("LoadState"), QStringLiteral("normal")}};
}

QDBusMessage call(const QString &service, const QString &path,
    const QString &interface, const QString &method, const QVariantList &arguments = {})
{
    auto message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(message, QDBus::Block, 5000);
}

QDBusMessage control(const QString &method, const QVariantList &arguments = {},
    const QString &service = testBus)
{
    return call(service, QStringLiteral("/test"), testInterface, method, arguments);
}

bool affirmative(const QDBusMessage &message)
{
    return message.type() == QDBusMessage::ReplyMessage && message.arguments().size() == 1
        && message.arguments().first().metaType().id() == QMetaType::Bool
        && message.arguments().first().toBool();
}

class Fixture final : public QDBusVirtualObject {
public:
    ComponentConfigService *config = nullptr;
    bool writeFailure = false;
    QStringList starts;
    QString dropOwnerAfterComponent;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        const auto answer = [&](const QVariantList &values = {}) {
            return connection.send(message.createReply(values));
        };
        if (message.path() == QStringLiteral("/org/hyprshelld/ComponentManager1")
            && message.member() == QStringLiteral("GetComponent")) {
            if (message.arguments() != QVariantList{QString::fromLatin1(calendardId), catalog().digest})
                return connection.send(message.createErrorReply(QStringLiteral("org.example.StaleCatalog"), QStringLiteral("Catalog mismatch")));
            const auto sent = answer(componentFields());
            if (!dropOwnerAfterComponent.isEmpty()) {
                auto mutableConnection = connection;
                mutableConnection.unregisterService(std::exchange(dropOwnerAfterComponent, {}));
            }
            return sent;
        }
        if (message.path() == QStringLiteral("/org/freedesktop/systemd1")
            && message.member() == QStringLiteral("StartUnit")) {
            starts.append(message.arguments().value(0).toString()
                + QLatin1Char(':') + message.arguments().value(1).toString());
            return answer({QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/freedesktop/systemd1/job/1")))});
        }
        if (message.path() != QStringLiteral("/test")) return false;
        if (message.member() == QStringLiteral("Ready")) return answer({true});
        if (message.member() == QStringLiteral("Starts")) return answer({starts});
        if (message.member() == QStringLiteral("FailWrites")) {
            writeFailure = message.arguments().value(0).toBool(); return answer();
        }
        if (message.member() == QStringLiteral("CatalogAvailable")) {
            if (message.arguments().value(0).toBool()) config->applyCatalog(catalog());
            else config->setCatalogUnavailable();
            return answer();
        }
        if (message.member() == QStringLiteral("ManagerAvailable")) {
            const bool available = message.arguments().value(0).toBool();
            auto mutableConnection = connection;
            if (available) mutableConnection.registerService(managerBus);
            else mutableConnection.unregisterService(managerBus);
            return answer();
        }
        if (message.member() == QStringLiteral("RestoreConfigOwner")) {
            auto mutableConnection = connection;
            mutableConnection.registerService(configBus);
            return answer();
        }
        if (message.member() == QStringLiteral("DropOwnerAfterComponent")) {
            dropOwnerAfterComponent = message.arguments().value(0).toString();
            return answer();
        }
        if (message.member() == QStringLiteral("Quit")) {
            QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
            return answer();
        }
        return false;
    }
};

class ApplicationControl final : public QDBusVirtualObject {
public:
    QObject window;
    bool busy = false;
    bool busyAfterPrepare = false;
    ApplicationAvailabilityObserver *availability = nullptr;
    CalendarApplicationLifecycle *lifecycle = nullptr;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == &window && event->type() == QEvent::DynamicPropertyChange
            && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "lifecycleBlocked"
            && window.property("lifecycleBlocked").toBool() && busyAfterPrepare) {
            busyAfterPrepare = false;
            busy = true;
            QTimer::singleShot(6000, this, [this] { busy = false; lifecycle->reconcileWindow(); });
        }
        return QDBusVirtualObject::eventFilter(watched, event);
    }

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.path() != QStringLiteral("/test")) return false;
        if (message.member() == QStringLiteral("Dirty")) {
            window.setProperty("unsavedChanges", message.arguments().value(0).toBool());
        } else if (message.member() == QStringLiteral("Busy")) {
            busy = message.arguments().value(0).toBool();
            lifecycle->reconcileWindow();
        } else if (message.member() == QStringLiteral("BusyAfterPrepare")) {
            busyAfterPrepare = true;
        } else if (message.member() == QStringLiteral("RequestedDate")) {
            return connection.send(message.createReply(QVariantList{window.property("requestedDate").toString()}));
        } else if (message.member() == QStringLiteral("Blocked")) {
            return connection.send(message.createReply(QVariantList{window.property("lifecycleBlocked").toBool()}));
        } else if (message.member() == QStringLiteral("Ready")) {
            return connection.send(message.createReply(QVariantList{availability->state().available}));
        } else if (message.member() == QStringLiteral("Refresh")) {
            availability->refresh();
        } else if (message.member() == QStringLiteral("Quit")) {
            QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
        } else return false;
        return connection.send(message.createReply());
    }
};

int runFixture(QCoreApplication &application, const QString &root)
{
    auto connection = QDBusConnection::sessionBus();
    Fixture fixture;
    ComponentStore store(Tests::componentPathsFor(root, QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE)),
        [&fixture](const QString &path, const Components::ComponentConfiguration &state, QString &error) {
            if (fixture.writeFailure) { error = QStringLiteral("Synthetic persistence failure"); return false; }
            return Tests::writeBytes(path, Components::serializeComponentConfiguration(state));
        });
    ComponentConfigService service(std::move(store), connection);
    fixture.config = &service;
    if (!connection.registerService(configBus) || !connection.registerService(managerBus)
        || !connection.registerService(QStringLiteral("org.freedesktop.systemd1"))
        || !connection.registerService(testBus)
        || !connection.registerObject(configPath, &service, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties)
        || !connection.registerVirtualObject(QStringLiteral("/org/hyprshelld/ComponentManager1"), &fixture)
        || !connection.registerVirtualObject(QStringLiteral("/org/freedesktop/systemd1"), &fixture)
        || !connection.registerVirtualObject(QStringLiteral("/test"), &fixture)) return 2;
    service.applyCatalog(catalog());
    if (!service.available()) return 3;
    return application.exec();
}

int runApplication(QCoreApplication &application)
{
    auto connection = QDBusConnection::sessionBus();
    ApplicationAvailabilityObserver availability(connection);
    CalendarApplicationLifecycle lifecycle(&availability);
    ApplicationControl control;
    control.availability = &availability;
    control.lifecycle = &lifecycle;
    control.window.installEventFilter(&control);
    control.window.setProperty("unsavedChanges", false);
    control.window.setProperty("lifecycleBlocked", false);
    lifecycle.setWindow(&control.window);
    lifecycle.setBusyProbe([&] { return control.busy; });
    if (!connection.registerService(QString::fromLatin1(calendardBus))
        || !connection.registerObject(QString::fromLatin1(calendardPath), &lifecycle, QDBusConnection::ExportAllSlots)
        || !connection.registerVirtualObject(QStringLiteral("/test"), &control)) return 2;
    availability.start();
    return application.exec();
}
}

class CalendardActivationTest final : public QObject {
    Q_OBJECT
private:
    QTemporaryDir root_;
    QProcess fixture_;
    QProcess app_;

    void startApplication()
    {
        app_.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--application")});
        QVERIFY(app_.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(affirmative(control(QStringLiteral("Ready"), {},
            QString::fromLatin1(calendardBus))), 5000);
    }

    QDBusMessage setEnabled(bool enabled)
    {
        const auto snapshot = call(configBus, configPath, configInterface, QStringLiteral("GetSnapshot"));
        if (snapshot.type() != QDBusMessage::ReplyMessage) return snapshot;
        auto state = Components::parseComponentConfiguration(snapshot.arguments().value(0).toByteArray(), catalog());
        if (!state) return {};
        state.value->components[QString::fromLatin1(calendardId)].enabled = enabled;
        return call(configBus, configPath, configInterface, QStringLiteral("ReplaceSnapshot"),
            {snapshot.arguments()[1], catalog().digest, Components::serializeComponentConfiguration(*state.value)});
    }

private slots:
    void initTestCase()
    {
        QVERIFY(root_.isValid());
        QVERIFY(QDBusConnection::sessionBus().isConnected());
        // Refuse accidental execution against a real desktop session. CTest
        // runs this fixture on a private bus with service activation disabled.
        for (const auto &service : {configBus, managerBus, testBus,
                 QString::fromLatin1(calendardBus), QStringLiteral("org.freedesktop.systemd1")}) {
            const auto registered = QDBusConnection::sessionBus().interface()->isServiceRegistered(service);
            QVERIFY(registered.isValid());
            QVERIFY2(!registered.value(), "Calendard integration tests require an empty private bus");
        }
        fixture_.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--fixture"), root_.path()});
        QVERIFY(fixture_.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(affirmative(control(QStringLiteral("Ready"))), 5000);
    }

    void cleanup()
    {
        if (app_.state() != QProcess::NotRunning) {
            control(QStringLiteral("Quit"), {}, QString::fromLatin1(calendardBus));
            if (!app_.waitForFinished(5000)) { app_.kill(); QVERIFY(app_.waitForFinished()); }
        }
        control(QStringLiteral("FailWrites"), {false});
        control(QStringLiteral("RestoreConfigOwner"));
        control(QStringLiteral("ManagerAvailable"), {true});
        control(QStringLiteral("CatalogAvailable"), {true});
        const auto enabled = setEnabled(true);
        QVERIFY2(enabled.type() == QDBusMessage::ReplyMessage,
            qPrintable(enabled.errorName() + QStringLiteral(": ") + enabled.errorMessage()));
    }

    void cleanupTestCase()
    {
        if (fixture_.state() == QProcess::NotRunning) return;
        control(QStringLiteral("Quit"));
        QVERIFY(fixture_.waitForFinished(5000));
        QCOMPARE(fixture_.exitCode(), 0);
    }

    void decoderAcceptsOnlyCompleteProtectedAuthority_data()
    {
        QTest::addColumn<int>("mutation");
        for (int mutation = 0; mutation < 17; ++mutation)
            QTest::newRow(qPrintable(QString::number(mutation))) << mutation;
    }

    void decoderAcceptsOnlyCompleteProtectedAuthority()
    {
        QFETCH(int, mutation);
        auto p = properties();
        QVariantList s{Tests::readBytes(QStringLiteral(HYPRSHELLD_COMPONENT_DEFAULTS_FILE)),
            QVariant::fromValue<qulonglong>(0), catalog().digest};
        auto c = componentFields();
        switch (mutation) {
        case 0: break;
        case 1: p[QStringLiteral("Available")] = false; break;
        case 2: p[QStringLiteral("CatalogAvailable")] = false; break;
        case 3: p[QStringLiteral("Available")] = QStringLiteral("true"); break;
        case 4: s[1] = QVariant::fromValue<qulonglong>(1); break;
        case 5: s[2] = QString(64, QLatin1Char('b')); break;
        case 6: s[0] = QByteArrayLiteral("not JSON"); break;
        case 7: c[0] = quint32(2); break;
        case 8: c[1] = QStringLiteral("bar-widget"); break;
        case 9: c[13] = QStringLiteral("builtin-v1"); break;
        case 10: c[14] = QStringLiteral("arbitrary-factory"); break;
        case 11: c[15] = QStringLiteral("arbitrary-executable"); break;
        case 12: c[16] = QStringList{QStringLiteral("--arbitrary")}; break;
        case 13: c[18] = QStringList{QStringLiteral("shell.files.read")}; break;
        case 14: c[22] = QString(64, QLatin1Char('b')); break;
        case 15: c[23] = QStringLiteral("user"); break;
        case 16: c[24] = true; break;
        }
        const auto state = decodeCalendardAvailability(p, reply(s), reply(c));
        QCOMPARE(state.available, mutation == 0);
        QCOMPARE(state.enabled, mutation == 0);
        if (mutation == 0) {
            QCOMPARE(state.revision, quint64(0));
            QCOMPARE(state.settings, Components::calendardDefaultSettings().toVariantMap());
        }
        else { QVERIFY(state.settings.isEmpty()); QVERIFY(!state.error.isEmpty()); }
    }

    void launchUsesOnlyFixedApplicationUnit()
    {
        const auto before = qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0));
        QString error;
        QVERIFY2(launchCalendard(QDBusConnection::sessionBus(), error), qPrintable(error));
        const auto after = qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0));
        QCOMPARE(after.size(), before.size() + 1);
        QCOMPARE(after.last(), QStringLiteral("hyprshelld-calendard.service:fail"));
        QVERIFY(!after.contains(QStringLiteral("hyprshelld.target:fail")));
    }

    void selectedDayReachesColdAndRunningCalendar()
    {
        const auto bus = QDBusConnection::sessionBus();
        const auto calendarBus = QString::fromLatin1(calendardBus);
        const auto starts = [] { return qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0)); };
        const auto requested = [&] { return control(QStringLiteral("RequestedDate"), {}, calendarBus).arguments().value(0).toString(); };
        const auto before = starts();
        QString error;
        for (const auto &invalid : {"2026-02-29", "1899-12-31", "2024-2-29", "2024-02-29T00:00:00Z", ""})
            QVERIFY(!launchCalendardDate(bus, QString::fromLatin1(invalid), error));
        QCOMPARE(starts(), before);

        QProcess launcher;
        launcher.start(QStringLiteral(CALENDARD_EXECUTABLE), {QStringLiteral("--open-date"), QStringLiteral("2024-02-29")});
        QVERIFY(launcher.waitForStarted());
        QTRY_COMPARE_WITH_TIMEOUT(starts().size(), before.size() + 1, 5000);
        QCOMPARE(starts().last(), QStringLiteral("hyprshelld-calendard.service:fail"));
        startApplication();
        QTRY_COMPARE_WITH_TIMEOUT(launcher.state(), QProcess::NotRunning, 5000);
        QVERIFY2(launcher.exitCode() == 0, launcher.readAllStandardError().constData());
        QTRY_COMPARE(requested(), QStringLiteral("2024-02-29"));

        QVERIFY2(launchCalendardDate(bus, QStringLiteral("2026-11-01"), error), qPrintable(error));
        QTRY_COMPARE(requested(), QStringLiteral("2026-11-01"));
        QCOMPARE(starts().size(), before.size() + 1);
        QVERIFY(!affirmative(call(calendarBus, QString::fromLatin1(calendardPath), calendarBus,
            QStringLiteral("OpenDate"), {QStringLiteral("2026-13-01")})));
        QVERIFY(!affirmative(call(calendarBus, QString::fromLatin1(calendardPath), calendarBus,
            QStringLiteral("ReviewMailEvent"), {QByteArray("{}")})));
        QCOMPARE(requested(), QStringLiteral("2026-11-01"));
        QCOMPARE(control(QStringLiteral("CatalogAvailable"), {false}).type(), QDBusMessage::ReplyMessage);
        const QDBusReply<bool> unavailable = call(calendarBus, QString::fromLatin1(calendardPath), calendarBus,
            QStringLiteral("OpenDate"), {QStringLiteral("2026-12-01")});
        QVERIFY(unavailable.isValid());
        QVERIFY(!unavailable.value());
        QCOMPARE(control(QStringLiteral("CatalogAvailable"), {true}).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY(affirmative(control(QStringLiteral("Ready"), {}, calendarBus)));
        QCOMPARE(requested(), QStringLiteral("2026-11-01"));
    }

    void disabledAndUnavailableAuthorityNeverStartUnit()
    {
        const auto before = qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0));
        QCOMPARE(setEnabled(false).type(), QDBusMessage::ReplyMessage);
        auto state = readCalendardAvailability(QDBusConnection::sessionBus());
        QVERIFY(state.available); QVERIFY(!state.enabled);
        QString error;
        QVERIFY(!launchCalendard(QDBusConnection::sessionBus(), error));
        QVERIFY(error.contains(QStringLiteral("disabled")));
        QVERIFY(!launchCalendardDate(QDBusConnection::sessionBus(), QStringLiteral("2026-09-10"), error));
        QCOMPARE(setEnabled(true).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(control(QStringLiteral("CatalogAvailable"), {false}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(!readCalendardAvailability(QDBusConnection::sessionBus()).available);
        QVERIFY(!launchCalendard(QDBusConnection::sessionBus(), error));
        QCOMPARE(qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0)), before);
    }

    void ownerLostDuringReadNeverAuthorizesLaunch_data()
    {
        QTest::addColumn<QString>("service");
        QTest::newRow("config") << configBus;
        QTest::newRow("catalog") << managerBus;
    }

    void ownerLostDuringReadNeverAuthorizesLaunch()
    {
        QFETCH(QString, service);
        const auto before = qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0));
        QCOMPARE(control(QStringLiteral("DropOwnerAfterComponent"), {service}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(!readCalendardAvailability(QDBusConnection::sessionBus()).available);
        QString error;
        QVERIFY(!launchCalendard(QDBusConnection::sessionBus(), error));
        QCOMPARE(qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0)), before);
    }

    void dirtyOrBusyApplicationRefusesDisableWithoutDataLoss_data()
    {
        QTest::addColumn<QString>("state");
        QTest::newRow("unsaved event or preferences") << QStringLiteral("Dirty");
        QTest::newRow("saving event or preferences") << QStringLiteral("Busy");
    }

    void serviceOutageRevokesObservedAndFreshAuthority()
    {
        ApplicationAvailabilityObserver availability(QDBusConnection::sessionBus());
        availability.start();
        QTRY_VERIFY_WITH_TIMEOUT(availability.state().available && availability.state().enabled, 5000);
        const auto before = qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0));
        QCOMPARE(control(QStringLiteral("ManagerAvailable"), {false}).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY_WITH_TIMEOUT(!availability.state().available && !availability.state().enabled, 5000);
        QVERIFY(!readCalendardAvailability(QDBusConnection::sessionBus()).available);
        QString error;
        QVERIFY(!launchCalendard(QDBusConnection::sessionBus(), error));
        QCOMPARE(qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0)), before);
        QCOMPARE(control(QStringLiteral("ManagerAvailable"), {true}).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY_WITH_TIMEOUT(availability.state().available && availability.state().enabled, 5000);
    }

    void dirtyOrBusyApplicationRefusesDisableWithoutDataLoss()
    {
        QFETCH(QString, state);
        startApplication();
        QCOMPARE(control(state, {true}, QString::fromLatin1(calendardBus)).type(), QDBusMessage::ReplyMessage);
        const auto before = call(configBus, configPath, configInterface, QStringLiteral("GetSnapshot")).arguments();
        const auto result = setEnabled(false);
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(result.errorName(), QStringLiteral("org.hyprshelld.ComponentConfig1.Error.ApplicationBusy"));
        QCOMPARE(call(configBus, configPath, configInterface, QStringLiteral("GetSnapshot")).arguments(), before);
        QVERIFY(readCalendardAvailability(QDBusConnection::sessionBus()).enabled);
        QCOMPARE(app_.state(), QProcess::Running);
        QVERIFY(!control(QStringLiteral("Blocked"), {}, QString::fromLatin1(calendardBus)).arguments().value(0).toBool());
    }

    void failedPersistenceCancelsPreparation()
    {
        startApplication();
        QCOMPARE(control(QStringLiteral("FailWrites"), {true}).type(), QDBusMessage::ReplyMessage);
        const auto result = setEnabled(false);
        QCOMPARE(result.type(), QDBusMessage::ErrorMessage);
        QCOMPARE(result.errorName(), QStringLiteral("org.hyprshelld.ComponentConfig1.Error.PersistenceFailed"));
        QTRY_VERIFY_WITH_TIMEOUT(!control(QStringLiteral("Blocked"), {},
            QString::fromLatin1(calendardBus)).arguments().value(0).toBool(), 5000);
        QVERIFY(readCalendardAvailability(QDBusConnection::sessionBus()).enabled);
        QCOMPARE(app_.state(), QProcess::Running);
    }

    void cleanDisableClosesApplicationAfterPersistence()
    {
        startApplication();
        QCOMPARE(setEnabled(false).type(), QDBusMessage::ReplyMessage);
        QVERIFY(app_.waitForFinished(5000));
        QCOMPARE(app_.exitCode(), 0);
        const auto state = readCalendardAvailability(QDBusConnection::sessionBus());
        QVERIFY(state.available); QVERIFY(!state.enabled);
    }

    void disableWaitsForReadThatStartsAfterPreparation()
    {
        startApplication();
        QCOMPARE(control(QStringLiteral("BusyAfterPrepare"), {},
            QString::fromLatin1(calendardBus)).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(setEnabled(false).type(), QDBusMessage::ReplyMessage);
        QVERIFY(!app_.waitForFinished(5500));
        QVERIFY(app_.waitForFinished(4000));
        QCOMPARE(app_.exitCode(), 0);
        QVERIFY(!readCalendardAvailability(QDBusConnection::sessionBus()).enabled);
    }

    void foreignCallerCannotFreezeApplication()
    {
        startApplication();
        const auto result = call(QString::fromLatin1(calendardBus), QString::fromLatin1(calendardPath),
            QString::fromLatin1(calendardBus), QStringLiteral("PrepareDisable"));
        QCOMPARE(result.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(result.arguments(), QVariantList{false});
        QVERIFY(!control(QStringLiteral("Blocked"), {}, QString::fromLatin1(calendardBus)).arguments().value(0).toBool());
        const auto before = qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0));
        QString error;
        QVERIFY2(launchCalendard(QDBusConnection::sessionBus(), error), qPrintable(error));
        QCOMPARE(qdbus_cast<QStringList>(control(QStringLiteral("Starts")).arguments().value(0)), before);
    }

    void preferencesAreAcknowledgedOnlyAfterPersistence()
    {
        ApplicationAvailabilityObserver availability(QDBusConnection::sessionBus());
        CalendarApplicationPreferences preferences(&availability);
        QSignalSpy saved(&preferences, &CalendarApplicationPreferences::saved);
        QSignalSpy failed(&preferences, &CalendarApplicationPreferences::saveFailed);
        availability.start();
        QTRY_VERIFY_WITH_TIMEOUT(preferences.available(), 5000);
        const auto before = readCalendardAvailability(QDBusConnection::sessionBus()).settings;
        QCOMPARE(control(QStringLiteral("FailWrites"), {true}).type(), QDBusMessage::ReplyMessage);
        preferences.save(QStringLiteral("monday"), 90);
        QTRY_VERIFY_WITH_TIMEOUT(!preferences.busy() && !preferences.errorMessage().isEmpty(), 5000);
        QCOMPARE(saved.count(), 0);
        QCOMPARE(failed.count(), 1);
        QCOMPARE(readCalendardAvailability(QDBusConnection::sessionBus()).settings, before);

        QCOMPARE(control(QStringLiteral("FailWrites"), {false}).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY_WITH_TIMEOUT(preferences.available(), 5000);
        preferences.save(QStringLiteral("monday"), 90);
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 5000);
        QCOMPARE(readCalendardAvailability(QDBusConnection::sessionBus()).settings,
            (QVariantMap{{QStringLiteral("defaultView"), QStringLiteral("month")}, {QStringLiteral("weekStart"), QStringLiteral("monday")},
                        {QStringLiteral("defaultDurationMinutes"), 90}}));
        QTRY_COMPARE_WITH_TIMEOUT(preferences.weekStart(), QStringLiteral("monday"), 5000);
        QCOMPARE(preferences.defaultDurationMinutes(), 90);
        QCOMPARE(preferences.defaultView(), QStringLiteral("month"));
        QVERIFY(preferences.errorMessage().isEmpty());

        preferences.save(QStringLiteral("monday"), 90, QStringLiteral("week"));
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 2, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(preferences.defaultView(), QStringLiteral("week"), 5000);
        preferences.save(QStringLiteral("monday"), 90, QStringLiteral("year"));
        QCOMPARE(saved.count(), 2);
        QVERIFY(!preferences.errorMessage().isEmpty());

        preferences.save(QStringLiteral("invalid"), 45);
        QCOMPARE(saved.count(), 2);
        QVERIFY(!preferences.errorMessage().isEmpty());
        QCOMPARE(readCalendardAvailability(QDBusConnection::sessionBus()).settings
                     .value(QStringLiteral("defaultDurationMinutes")).toInt(), 90);
    }

    void realNativeWindowLoadsAndCleanDisableClosesIt()
    {
        auto environment = QProcessEnvironment::systemEnvironment();
        const auto isolated = root_.path() + QStringLiteral("/native");
        for (const auto &name : {QStringLiteral("config"), QStringLiteral("data"),
                 QStringLiteral("cache"), QStringLiteral("runtime")})
            QVERIFY(QDir().mkpath(isolated + QLatin1Char('/') + name));
        QFile::setPermissions(isolated + QStringLiteral("/runtime"),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        environment.insert(QStringLiteral("XDG_CONFIG_HOME"), isolated + QStringLiteral("/config"));
        environment.insert(QStringLiteral("XDG_DATA_HOME"), isolated + QStringLiteral("/data"));
        environment.insert(QStringLiteral("XDG_CACHE_HOME"), isolated + QStringLiteral("/cache"));
        environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), isolated + QStringLiteral("/runtime"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        environment.insert(QStringLiteral("QT_QPA_PLATFORMTHEME"), QStringLiteral("generic"));
        environment.insert(QStringLiteral("QSG_RHI_BACKEND"), QStringLiteral("software"));
        environment.insert(QStringLiteral("QT_QUICK_BACKEND"), QStringLiteral("software"));
        environment.insert(QStringLiteral("GSETTINGS_BACKEND"), QStringLiteral("memory"));
        app_.setProcessEnvironment(environment);
        app_.start(QStringLiteral(CALENDARD_EXECUTABLE), {QStringLiteral("--run-service")});
        QVERIFY(app_.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(QDBusConnection::sessionBus().interface()
            ->isServiceRegistered(QString::fromLatin1(calendardBus)).value(), 5000);
        // A disable is accepted only after Main.qml created a clean window and
        // the controller finished its unavailable-EDS check. No host EDS runs.
        QDBusMessage disabled;
        QTRY_VERIFY_WITH_TIMEOUT((disabled = setEnabled(false)).type() == QDBusMessage::ReplyMessage, 10000);
        QVERIFY(app_.waitForFinished(5000));
        const auto output = app_.readAllStandardError();
        QCOMPARE(app_.exitStatus(), QProcess::NormalExit);
        QCOMPARE(app_.exitCode(), 0);
        QVERIFY2(!output.contains("failed to load component"), output.constData());
        QVERIFY2(!output.contains("ReferenceError"), output.constData());
        QVERIFY2(!output.contains("TypeError"), output.constData());
        QVERIFY2(!output.contains("Unable to assign"), output.constData());
        QVERIFY(!readCalendardAvailability(QDBusConnection::sessionBus()).enabled);
    }
};

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (argc == 3 && QByteArray(argv[1]) == "--fixture") return runFixture(application, QString::fromLocal8Bit(argv[2]));
    if (argc == 2 && QByteArray(argv[1]) == "--application") return runApplication(application);
    CalendardActivationTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "calendard_activation_test.moc"
