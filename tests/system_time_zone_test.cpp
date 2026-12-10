#include "system_time_zone.h"

#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusMessage>
#include <QSignalSpy>
#include <QtTest>

#include <functional>
#include <limits>
#include <utility>

using namespace HyprShelld;

namespace {
const QString timeService = QStringLiteral("org.freedesktop.timedate1");
const QString timePath = QStringLiteral("/org/freedesktop/timedate1");
const QString configService = QStringLiteral("org.hyprshelld.Config1");
const QString configPath = QStringLiteral("/org/hyprshelld/Config1");
const QString kathmandu = QStringLiteral("Asia/Kathmandu");
const QString newYork = QStringLiteral("America/New_York");
const QString london = QStringLiteral("Europe/London");

class FakeTime final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.timedate1")
    Q_PROPERTY(QString Timezone READ current)
public:
    QString zone;
    QString current() const { return zone; }
    int writes = 0;
    bool interactive = false;
    bool denied = false;
    bool ignore = false;
    bool lostReply = false;

public slots:
    QStringList ListTimezones() { return {newYork, london, kathmandu, "Etc/UTC"}; }
    void SetTimezone(const QString &id, bool mayPrompt)
    {
        ++writes;
        interactive = mayPrompt && message().isInteractiveAuthorizationAllowed();
        if (denied) {
            sendErrorReply(QDBusError::AccessDenied, "PRIVATE_SENTINEL");
            return;
        }
        if (!ignore) zone = id;
        if (lostReply) sendErrorReply(QDBusError::NoReply, "PRIVATE_SENTINEL");
    }
};

class FakePolicy final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Config1")
public:
    QVariantMap status;
    int writes = 0;
    int retries = 0;
    bool reject = false;
    std::function<void()> beforeReply;

    void update(bool enabled, const QString &proposal = {})
    {
        status = {{"enabled", enabled}, {"status", !enabled ? "off" : proposal.isEmpty() ? "locating" : "confirmation-required"},
                  {"zone", proposal}, {"hasLocation", !proposal.isEmpty()}};
        if (!proposal.isEmpty()) {
            status.insert("latitude", 27.7);
            status.insert("longitude", 85.3);
        }
    }

public slots:
    QVariantMap GetTimeZoneStatus()
    {
        if (beforeReply) std::exchange(beforeReply, {})();
        return status;
    }
    qulonglong SetAutomaticTimeZone(bool enabled)
    {
        ++writes;
        if (reject) {
            sendErrorReply("org.hyprshelld.Config1.Error.TimeZoneBusy", "PRIVATE_SENTINEL");
            return 0;
        }
        update(enabled);
        emit TimeZoneStatusChanged();
        return writes;
    }
    qulonglong RetryAutomaticTimeZone() { return ++retries; }

signals:
    void TimeZoneStatusChanged();
};

class SystemTimeZoneTest final : public QObject {
    Q_OBJECT
    QDBusConnection server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "system-zone-fixture");
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    FakeTime time_;
    FakePolicy config_;

    void externalZone(const QString &zone)
    {
        time_.zone = zone;
        auto changed = QDBusMessage::createSignal(timePath, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        changed << timeService << QVariantMap{} << QStringList{"Timezone"};
        QVERIFY(server_.send(changed));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(server_.isConnected());
        const auto services = server_.interface()->activatableServiceNames();
        QVERIFY(services.isValid());
        QCOMPARE(services.value(), QStringList{"org.freedesktop.DBus"});
        QVERIFY(server_.registerService(timeService));
        QVERIFY(server_.registerService(configService));
        const auto flags = QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties
            | QDBusConnection::ExportAllSignals;
        QVERIFY(server_.registerObject(timePath, &time_, flags));
        QVERIFY(server_.registerObject(configPath, &config_, flags));
    }

    void init()
    {
        time_.zone = newYork;
        time_.writes = 0;
        time_.interactive = time_.denied = time_.ignore = time_.lostReply = false;
        config_.writes = config_.retries = 0;
        config_.reject = false;
        config_.beforeReply = {};
        config_.update(false);
    }

    void previewUsesTheSelectedZonesRules()
    {
        const TimeZoneCatalog catalog({kathmandu, newYork, "Australia/Lord_Howe", "Pacific/Kiritimati",
            "US/Eastern", "Etc/UTC", "/etc/passwd", "Unknown/Nowhere", newYork}, QLocale("en_US"));
        const QDateTime winter(QDate(2026, 1, 20), QTime(13, 0), QTimeZone::utc());
        const auto summer = winter.addMonths(6);
        QCOMPARE(catalog.search({}, winter).size(), 6);
        QCOMPARE(catalog.search("united states", winter).size(), 2);
        QCOMPARE(catalog.search("new york", winter).first().toMap().value("id").toString(), newYork);
        QCOMPARE(catalog.search("utc+05:45", winter).size(), 1);
        QVERIFY(catalog.search("no such place", winter).isEmpty());
        QVERIFY(catalog.preview("../../etc/passwd", winter).isEmpty());
        QVERIFY(!catalog.contains("Unknown/Nowhere"));
        const auto ny = catalog.preview(newYork, winter);
        QCOMPARE(ny.value("offset").toString(), "UTC-05:00");
        QCOMPARE(ny.value("season").toString(), "Standard time");
        QVERIFY(!ny.value("nextChange").toString().isEmpty());
        QCOMPARE(catalog.preview(newYork, summer).value("season").toString(), "Daylight saving is active");
        QCOMPARE(catalog.preview(newYork, summer).value("offset").toString(), "UTC-04:00");
        QCOMPARE(catalog.preview(kathmandu, winter).value("minuteOfDay").toInt(), 18 * 60 + 45);
        QCOMPARE(catalog.preview(kathmandu, winter).value("season").toString(), "No seasonal changes");
        QCOMPARE(catalog.preview("Australia/Lord_Howe", summer).value("offset").toString(), "UTC+10:30");
        QCOMPARE(catalog.preview("Pacific/Kiritimati", winter).value("minuteOfDay").toInt(), 180);
        QCOMPARE(catalog.preview("US/Eastern", summer).value("id").toString(), "US/Eastern");
        QVERIFY(ny.value("hasCoordinates").toBool());
        QVERIFY(std::abs(ny.value("latitude").toDouble() - 40.714) < 0.01);
        QVERIFY(std::abs(ny.value("longitude").toDouble() + 74.006) < 0.01);
        QCOMPARE(catalog.zoneAt(40.71, -74.0).value("id").toString(), newYork);
        QVERIFY(catalog.zoneAt(0, 0).value("approximate").toBool());
        QVERIFY(catalog.zoneAt(99, 0).isEmpty());
        QVERIFY(catalog.zoneAt(0, std::numeric_limits<double>::infinity()).isEmpty());
    }

    void browsesWithoutWritingAndVerifiesManualChange()
    {
        SystemTimeZone client(bus_, bus_);
        QSignalSpy applied(&client, &SystemTimeZone::applied);
        client.applyZone(london);
        client.setActive(true);
        QTRY_VERIFY(client.systemAvailable() && client.automaticAvailable());
        QCOMPARE(client.currentZone(), newYork);
        QCOMPARE(client.search("Kathmandu").size(), 1);
        QCOMPARE(client.preview(london).value("id").toString(), london);
        client.applyZone("Invalid/City");
        QVERIFY(!client.errorText().isEmpty());
        QCOMPARE(time_.writes, 0);
        client.applyZone(london);
        client.applyZone(kathmandu);
        QTRY_COMPARE(applied.count(), 1);
        QCOMPARE(client.currentZone(), london);
        QCOMPARE(time_.writes, 1);
        QVERIFY(time_.interactive);
        QCOMPARE(config_.writes, 0);
        QVERIFY(client.errorText().isEmpty());
        externalZone(kathmandu);
        QTRY_COMPARE(client.currentZone(), kathmandu);
    }

    void externalChangesDuringAnAction()
    {
        SystemTimeZone client(bus_, bus_);
        client.setActive(true);
        QTRY_VERIFY(client.systemAvailable() && client.automaticAvailable());
        config_.beforeReply = [this] { externalZone(kathmandu); };
        client.applyZone(london);
        QTRY_VERIFY(!client.busy());
        QTRY_COMPARE(client.currentZone(), kathmandu);
        QCOMPARE(time_.writes, 0);
        QVERIFY(!client.errorText().isEmpty());
        config_.beforeReply = [this] { externalZone(london); };
        client.setAutomatic(true);
        QTRY_VERIFY(!client.busy());
        QTRY_COMPARE(client.currentZone(), london);
        QVERIFY(client.automatic());
        QCOMPARE(time_.writes, 0);
    }

    void noChangeWithoutConfirmedManualOverride()
    {
        config_.update(true, kathmandu);
        SystemTimeZone client(bus_, bus_);
        client.setActive(true);
        QTRY_VERIFY(client.automatic() && client.systemAvailable());
        config_.reject = true;
        client.applyZone(london);
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.automatic());
        QVERIFY(!client.errorText().isEmpty());
        QCOMPARE(time_.writes, 0);
        config_.reject = false;
        client.applyZone(london);
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.automatic());
        QCOMPARE(config_.writes, 2);
        QCOMPARE(time_.zone, london);
        QCOMPARE(time_.writes, 1);
        QVERIFY(!client.hasLocation());
    }

    void rechecksDetectedZoneAndRetainsOptIn()
    {
        SystemTimeZone client(bus_, bus_);
        client.setActive(true);
        QTRY_VERIFY(client.systemAvailable() && client.automaticAvailable());
        client.setAutomatic(true);
        QTRY_VERIFY(!client.busy() && client.automatic());
        client.retryLocation();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(config_.retries, 1);
        config_.update(true, london);
        emit config_.TimeZoneStatusChanged();
        QTRY_COMPARE(client.proposedZone(), london);
        QVERIFY(client.hasLocation());
        QCOMPARE(client.latitude(), 27.7);
        // The current proposal must be re-read even before the change signal arrives.
        config_.update(true, kathmandu);
        client.confirmDetectedZone();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(time_.writes, 0);
        QCOMPARE(client.proposedZone(), kathmandu);
        QVERIFY(!client.errorText().isEmpty());
        client.confirmDetectedZone();
        QTRY_COMPARE(client.currentZone(), kathmandu);
        QCOMPARE(time_.writes, 1);
        QCOMPARE(config_.writes, 1);
        QVERIFY(client.automatic());
        client.setActive(false);
        QVERIFY(!client.hasLocation());
        QVERIFY(client.proposedZone().isEmpty());
        QCOMPARE(client.latitude(), 0.0);
    }

    void rereadsAfterErrorsAndDoesNotReplay()
    {
        SystemTimeZone client(bus_, bus_);
        client.setActive(true);
        QTRY_VERIFY(client.systemAvailable() && client.automaticAvailable());
        QSignalSpy applied(&client, &SystemTimeZone::applied);
        time_.denied = true;
        client.applyZone(kathmandu);
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.errorText().contains("denied"));
        QVERIFY(!client.errorText().contains("PRIVATE_SENTINEL"));
        QCOMPARE(time_.writes, 1);
        QCOMPARE(client.currentZone(), newYork);
        time_.denied = false;
        time_.ignore = true;
        client.applyZone(london);
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.errorText().isEmpty());
        QCOMPARE(applied.count(), 0);
        QCOMPARE(time_.writes, 2);
        time_.ignore = false;
        time_.lostReply = true;
        client.applyZone(london);
        QTRY_COMPARE(applied.count(), 1);
        QCOMPARE(time_.writes, 3);
        QCOMPARE(client.currentZone(), london);
    }

    void rejectsStaleSystemZoneAndInvalidLocation()
    {
        SystemTimeZone client(bus_, bus_);
        client.setActive(true);
        QTRY_VERIFY(client.systemAvailable() && client.automaticAvailable());
        time_.zone = london;
        client.applyZone(kathmandu);
        QTRY_VERIFY(!client.busy());
        QCOMPARE(client.currentZone(), london);
        QCOMPARE(time_.writes, 0);
        config_.update(true, kathmandu);
        config_.status.insert("latitude", 120.0);
        emit config_.TimeZoneStatusChanged();
        QTRY_VERIFY(!client.automaticAvailable());
        QVERIFY(!client.hasLocation());
        config_.update(true, london);
        emit config_.TimeZoneStatusChanged();
        QTRY_VERIFY(client.hasLocation());
        QVERIFY(server_.unregisterService(configService));
        QTRY_VERIFY(!client.automaticAvailable());
        QVERIFY(!client.hasLocation());
        QVERIFY(server_.registerService(configService));
        QTRY_VERIFY(client.automaticAvailable());
    }
};

} // namespace

QTEST_GUILESS_MAIN(SystemTimeZoneTest)
#include "system_time_zone_test.moc"
