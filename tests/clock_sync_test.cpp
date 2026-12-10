#include "clock_sync.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <utility>

using namespace HyprShelld;

namespace {
const QString service = QStringLiteral("org.freedesktop.timedate1");
const QString path = QStringLiteral("/org/freedesktop/timedate1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString systemd = QStringLiteral("org.freedesktop.systemd1");
const QString unitPath = QStringLiteral("/org/freedesktop/systemd1/unit/systemd_2dtimedated_2eservice");
using EnvironmentFiles = QList<std::pair<QString, bool>>;

class Timedate final : public QDBusVirtualObject {
public:
    enum Outcome { Apply, Deny, Ignore, LostReply };
    Outcome outcome = Apply;
    QVariantMap state{{"CanNTP", true}, {"NTP", false}, {"NTPSynchronized", false}};
    int reads = 0;
    QList<bool> writes;
    bool interactive = false;
    bool holdRead = false;
    QDBusMessage held;
    QStringList unexpected;
    QStringList environment;
    QStringList passEnvironment;
    EnvironmentFiles environmentFiles;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.path() == unitPath && message.interface() == properties && message.member() == "Get"
            && message.arguments().value(0).toString() == "org.freedesktop.systemd1.Service") {
            const auto key = message.arguments().value(1).toString();
            QVariant value;
            if (key == "Environment")
                value = environment;
            else if (key == "PassEnvironment")
                value = passEnvironment;
            else if (key == "EnvironmentFiles")
                value = QVariant::fromValue(environmentFiles);
            if (value.isValid()) {
                bus.send(message.createReply(QVariant::fromValue(QDBusVariant(value))));
                return true;
            }
        }
        if (message.interface() == properties && message.member() == "GetAll"
            && message.arguments() == QVariantList{service}) {
            ++reads;
            auto reply = message.createReply(QVariantList{state});
            if (std::exchange(holdRead, false)) {
                message.setDelayedReply(true);
                held = reply;
            } else {
                bus.send(reply);
            }
            return true;
        }
        if (message.interface() != service || message.member() != "SetNTP" || message.signature() != "bb") {
            unexpected.append(message.member());
            return false;
        }
        writes.append(message.arguments().first().toBool());
        interactive = message.arguments().last().toBool() && message.isInteractiveAuthorizationAllowed();
        if (outcome == Deny) {
            bus.send(message.createErrorReply(QDBusError::AccessDenied, "PRIVATE_SENTINEL"));
            return true;
        }
        if (outcome != Ignore)
            state["NTP"] = writes.last();
        bus.send(outcome == LostReply ? message.createErrorReply(QDBusError::NoReply, "PRIVATE_SENTINEL")
                                      : message.createReply());
        return true;
    }
};

class ClockSyncTest final : public QObject {
    Q_OBJECT
    QDBusConnection server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "clock-sync-fixture");
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    std::unique_ptr<Timedate> time_;
    std::unique_ptr<QTemporaryDir> providers_;
    std::unique_ptr<ClockSync> client_;

    void addProvider(const QString &name, const QByteArray &contents)
    {
        QFile file(providers_->filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(contents), contents.size());
    }

    void activate()
    {
        client_->setActive(true);
        QTRY_VERIFY(client_->canChange());
    }

private slots:
    void initTestCase()
    {
        QVERIFY(server_.isConnected());
        const auto names = server_.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{"org.freedesktop.DBus"});
        qDBusRegisterMetaType<std::pair<QString, bool>>();
        qDBusRegisterMetaType<EnvironmentFiles>();
    }

    void init()
    {
        providers_ = std::make_unique<QTemporaryDir>();
        QVERIFY(providers_->isValid());
        addProvider("80-test.list", "# Private provider\n\ntest-clock.service\n");
        time_ = std::make_unique<Timedate>();
        QVERIFY(server_.registerVirtualObject(path, time_.get()));
        QVERIFY(server_.registerVirtualObject(unitPath, time_.get()));
        QVERIFY(server_.registerService(service));
        QVERIFY(server_.registerService(systemd));
        client_ = std::make_unique<ClockSync>(bus_, QStringList{providers_->path()});
    }

    void cleanup()
    {
        client_.reset();
        server_.unregisterObject(path);
        server_.unregisterObject(unitPath);
        server_.unregisterService(service);
        server_.unregisterService(systemd);
        QVERIFY(time_->unexpected.isEmpty());
    }

    void observesServiceAndKernelSeparately()
    {
        // The kernel may still report synchronization after the service stops.
        time_->state["NTPSynchronized"] = true;
        activate();
        QCOMPARE(client_->status(), "off");
        QVERIFY(!client_->automatic());
        QVERIFY(client_->manualAllowed());
        time_->state["NTPSynchronized"] = false;
        time_->state["NTP"] = true;
        auto signal = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
        signal << service << QVariantMap{{"NTP", true}} << QStringList{};
        QVERIFY(server_.send(signal));
        QTRY_COMPARE(client_->status(), "waiting");
        QVERIFY(client_->automatic());
        QVERIFY(!client_->manualAllowed());
        time_->state["NTPSynchronized"] = true;
        client_->refresh();
        QTRY_COMPARE(client_->status(), "synchronized");
        time_->state["NTP"] = false;
        signal.setArguments({service, QVariantMap{}, QStringList{"NTP"}});
        QVERIFY(server_.send(signal));
        QTRY_COMPARE(client_->status(), "off");
        QVERIFY(time_->writes.isEmpty());
    }

    void pollsSilentChangesOnlyWhileActive()
    {
        time_->state["NTP"] = true;
        activate();
        QCOMPARE(client_->status(), "waiting");
        auto *poll = client_->findChild<QTimer *>();
        QVERIFY(poll);
        QTRY_VERIFY(poll->isActive());
        time_->state["NTPSynchronized"] = true;
        poll->start(1);
        QTRY_COMPARE(client_->status(), "synchronized");
        client_->setActive(false);
        QVERIFY(!poll->isActive());
        QVERIFY(time_->writes.isEmpty());
    }

    void explicitChangesUseAuthorizationAndReadBack()
    {
        time_->environment = {"LANG=en_US.UTF-8", "LOG_LEVEL=notice"};
        time_->passEnvironment = {"TZ"};
        activate();
        client_->setAutomatic(false);
        client_->setAutomatic(true);
        QVERIFY(!client_->manualAllowed());
        client_->setAutomatic(true);
        QTRY_VERIFY(!client_->busy() && client_->automatic());
        QCOMPARE(time_->writes, QList<bool>{true});
        QVERIFY(time_->interactive);
        QCOMPARE(client_->status(), "waiting");
        QVERIFY(client_->errorText().isEmpty());
        time_->interactive = false;
        client_->setAutomatic(false);
        QTRY_VERIFY(!client_->busy() && !client_->automatic());
        QCOMPARE(time_->writes, (QList<bool>{true, false}));
        QVERIFY(time_->interactive);
        QCOMPARE(client_->status(), "off");
    }

    void neverReplaysAmbiguousOrRejectedWrites_data()
    {
        QTest::addColumn<int>("outcome");
        QTest::addColumn<bool>("applied");
        QTest::newRow("authorization-denied") << int(Timedate::Deny) << false;
        QTest::newRow("success-without-change") << int(Timedate::Ignore) << false;
        QTest::newRow("reply-lost-after-change") << int(Timedate::LostReply) << true;
    }

    void neverReplaysAmbiguousOrRejectedWrites()
    {
        QFETCH(int, outcome);
        QFETCH(bool, applied);
        activate();
        const int reads = time_->reads;
        time_->outcome = Timedate::Outcome(outcome);
        client_->setAutomatic(true);
        QTRY_COMPARE(time_->writes.size(), 1);
        QTRY_VERIFY(!client_->busy());
        QVERIFY(time_->reads >= reads + 2); // preflight and actual state after the reply
        QCOMPARE(client_->automatic(), applied);
        QVERIFY(!client_->errorText().isEmpty());
        QVERIFY(!client_->errorText().contains("PRIVATE_SENTINEL"));
        client_->setActive(false);
        activate();
        QCOMPARE(client_->automatic(), applied);
        QCOMPARE(time_->writes.size(), 1);
    }

    void rechecksExternalChangeBeforeWriting()
    {
        activate();
        time_->state["NTP"] = true;
        client_->setAutomatic(true);
        QTRY_VERIFY(!client_->busy() && client_->automatic());
        QVERIFY(time_->writes.isEmpty());
        time_->state["CanNTP"] = false;
        time_->state["NTP"] = false;
        client_->setAutomatic(false);
        QTRY_COMPARE(client_->status(), "unavailable");
        QVERIFY(!client_->canChange());
        QVERIFY(client_->manualAllowed());
        QVERIFY(time_->writes.isEmpty());
    }

    void aChangeDuringPreflightInvalidatesTheOldSnapshot()
    {
        activate();
        time_->holdRead = true;
        client_->setAutomatic(true);
        QTRY_COMPARE(time_->held.type(), QDBusMessage::ReplyMessage);
        time_->state["NTP"] = true;
        auto signal = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
        signal << service << QVariantMap{} << QStringList{"NTP"};
        QVERIFY(server_.send(signal));
        QVERIFY(server_.send(time_->held));
        QTRY_VERIFY(!client_->busy() && client_->automatic());
        QCOMPARE(client_->status(), "waiting");
        QVERIFY(time_->writes.isEmpty());
    }

    void invalidObservationsCannotEnableWrites_data()
    {
        QTest::addColumn<QString>("key");
        QTest::newRow("missing") << QStringLiteral("NTPSynchronized");
        QTest::newRow("malformed") << QStringLiteral("NTP");
    }

    void invalidObservationsCannotEnableWrites()
    {
        QFETCH(QString, key);
        if (key == "NTP")
            time_->state[key] = QStringLiteral("true");
        else
            time_->state.remove(key);
        client_->setActive(true);
        QTRY_COMPARE(client_->status(), "error");
        QVERIFY(!client_->canChange());
        QVERIFY(!client_->manualAllowed());
        client_->setAutomatic(true);
        time_->state[key] = false;
        client_->refresh();
        QTRY_VERIFY(client_->canChange());
        QCOMPARE(client_->status(), "off");
        QVERIFY(time_->writes.isEmpty());
    }

    void refusesToSwitchBetweenProviders()
    {
        activate();
        addProvider("10-other.list", "other-clock.service\n");
        client_->setAutomatic(true);
        QTRY_VERIFY(!client_->busy() && !client_->canChange());
        QCOMPARE(client_->status(), "off");
        QVERIFY(!client_->restrictionText().isEmpty());
        QVERIFY(time_->writes.isEmpty());
        time_->state["NTP"] = true;
        client_->refresh();
        QTRY_VERIFY(client_->automatic());
        QCOMPARE(client_->status(), "waiting");
        QVERIFY(!client_->canChange());
        client_->setAutomatic(false);
        QVERIFY(QFile::remove(providers_->filePath("10-other.list")));
        client_->refresh();
        QTRY_VERIFY(client_->canChange());
        QVERIFY(time_->writes.isEmpty());
    }

    void rechecksTheProviderIdentityEvenWithOneCandidate()
    {
        activate();
        addProvider("80-test.list", "replacement.service\n");
        client_->setAutomatic(true);
        QTRY_VERIFY(!client_->busy());
        QVERIFY(!client_->errorText().isEmpty());
        QCOMPARE(client_->status(), "off");
        QVERIFY(time_->writes.isEmpty());
    }

    void administratorListsOverrideAndMaskVendorLists()
    {
        QTemporaryDir vendor;
        QVERIFY(vendor.isValid());
        for (const auto &name : {"80-test.list", "90-default.list"}) {
            QFile file(vendor.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.write(QByteArray(name) + ".service\n") > 0);
        }
        QVERIFY(QFile::link("/dev/null", providers_->filePath("90-default.list")));
        client_ = std::make_unique<ClockSync>(bus_, QStringList{providers_->path(), vendor.path()});
        activate();
        client_->setAutomatic(true);
        QTRY_VERIFY(!client_->busy() && client_->automatic());
        QCOMPARE(time_->writes, QList<bool>{true});
    }

    void providerOverrideBlocksAnOtherwiseValidChange_data()
    {
        QTest::addColumn<QString>("source");
        QTest::newRow("unit") << QStringLiteral("Environment");
        QTest::newRow("inherited") << QStringLiteral("PassEnvironment");
        QTest::newRow("file") << QStringLiteral("EnvironmentFiles");
    }

    void providerOverrideBlocksAnOtherwiseValidChange()
    {
        QFETCH(QString, source);
        activate();
        if (source == "Environment")
            time_->environment = {"SYSTEMD_TIMEDATED_NTP_SERVICES=other.service:test-clock.service"};
        else if (source == "PassEnvironment")
            time_->passEnvironment = {"SYSTEMD_TIMEDATED_NTP_SERVICES"};
        else
            time_->environmentFiles = {{"/PRIVATE_SENTINEL", false}};
        client_->setAutomatic(true);
        QTRY_VERIFY(!client_->busy() && !client_->canChange());
        QCOMPARE(client_->status(), "off");
        QVERIFY(!client_->restrictionText().isEmpty());
        QVERIFY(!client_->restrictionText().contains("other.service"));
        QVERIFY(!client_->restrictionText().contains("PRIVATE_SENTINEL"));
        const int reads = time_->reads;
        auto *poll = client_->findChild<QTimer *>();
        QVERIFY(poll);
        poll->start(1);
        QTRY_VERIFY(time_->reads > reads && poll->isActive());
        QVERIFY(!client_->canChange());
        time_->environment.clear();
        time_->passEnvironment.clear();
        time_->environmentFiles.clear();
        client_->refresh();
        QTRY_VERIFY(client_->canChange());
        QVERIFY(time_->writes.isEmpty());
    }

    void noPreflightSurvivesClosingSettings()
    {
        client_->refresh();
        client_->setAutomatic(true);
        activate();
        QVERIFY(time_->writes.isEmpty());
        time_->holdRead = true;
        client_->setAutomatic(true);
        QTRY_COMPARE(time_->held.type(), QDBusMessage::ReplyMessage);
        client_->setActive(false);
        QVERIFY(server_.send(time_->held));
        activate();
        QCOMPARE(client_->status(), "off");
        QVERIFY(time_->writes.isEmpty());
    }

    void absentServiceRecoversWithoutAWrite()
    {
        QVERIFY(server_.unregisterService(service));
        client_->setActive(true);
        QTRY_COMPARE(client_->status(), "unavailable");
        QVERIFY(!client_->canChange());
        client_->setAutomatic(true);
        QVERIFY(server_.registerService(service));
        QTRY_VERIFY(client_->canChange());
        QCOMPARE(client_->status(), "off");
        QVERIFY(time_->writes.isEmpty());
    }
};
} // namespace

QTEST_GUILESS_MAIN(ClockSyncTest)
#include "clock_sync_test.moc"
