#include "clockd/alarms.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <sys/stat.h>

namespace {

using HyprShelld::Clock::Alarms;
using HyprShelld::Clock::Store;

qint64 utc(QString text)
{
    return QDateTime::fromString(text + "Z", Qt::ISODate).toMSecsSinceEpoch();
}

QVariantMap alarm(Alarms &alarms, int index = 0)
{
    return alarms.request({{"action", "read"}}).value("alarms").toList().value(index).toMap();
}

QVariantMap create(Alarms &alarms, int hour, int minute, QVariantList days = {})
{
    return alarms.request({{"action", "alarmSave"}, {"hour", hour}, {"minute", minute}, {"days", days}});
}

QVariantMap command(Alarms &alarms, const QString &name, const QVariantMap &row, QVariantMap fields = {})
{
    fields["action"] = name;
    fields["id"] = row.value("id");
    return alarms.request(fields);
}

class ClockAlarmsTest final : public QObject {
    Q_OBJECT

    Store::Time time_;
    QTimeZone zone_;
    Store::Now now_ = [this] { return time_; };
    Alarms::Zone zoneProvider_ = [this] { return zone_; };

    void elapse(qint64 ms)
    {
        time_.utcMs += ms;
        time_.bootMs += ms;
    }

private slots:
    void init()
    {
        time_ = {utc("2026-03-02T06:59:00"), 1000000, "boot-1"};
        zone_ = QTimeZone::utc();
    }

    void createEditEnableAndRemove()
    {
        QTemporaryDir directory;
        Alarms model(directory.path(), now_, zoneProvider_);
        QVERIFY(!create(model, 6, 59).contains("error"));
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-03-03T06:59:00"));
        const auto row = alarm(model);
        QVERIFY(!command(model, "alarmSave", row, {{"hour", 7}, {"minute", 30}, {"enabled", false},
                                                  {"label", " Morning "}, {"days", QVariantList{4, 1}}})
                     .contains("error"));
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), 0);
        QVERIFY(!command(model, "alarmEnable", row, {{"enabled", true}}).contains("error"));
        QCOMPARE(alarm(model).value("days").toList(), (QVariantList{1, 4}));
        QCOMPARE(alarm(model).value("label").toString(), "Morning");
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-03-02T07:30:00"));
        Alarms reopened(directory.path(), now_, zoneProvider_);
        QCOMPARE(alarm(reopened), alarm(model));
        QVERIFY(!command(reopened, "alarmRemove", row).contains("error"));
        QVERIFY(alarm(reopened).isEmpty());
        QVERIFY(command(reopened, "alarmRemove", row).contains("error"));
        QVERIFY(command(reopened, "alarmSave", row, {{"hour", 0}, {"minute", 0}}).contains("error"));
    }

    void oneOffAndSimultaneousRepeats()
    {
        QTemporaryDir directory;
        Alarms model(directory.path(), now_, zoneProvider_);
        QVERIFY(!create(model, 7, 0).contains("error"));
        QVERIFY(!create(model, 7, 0, {1, 5}).contains("error"));
        elapse(59999);
        QVERIFY(!model.tick());
        elapse(1);
        QVERIFY(model.tick());
        QVERIFY(!model.tick());
        const auto one = alarm(model);
        const auto weekly = alarm(model, 1);
        QVERIFY(one.value("pending").toBool());
        QVERIFY(weekly.value("pending").toBool());
        QVERIFY(weekly.value("occurrence") != one.value("occurrence"));
        QCOMPARE(one.value("nextMs").toLongLong(), 0);
        QCOMPARE(weekly.value("nextMs").toLongLong(), utc("2026-03-06T07:00:00"));
        QVERIFY(command(model, "alarmDelivered", one).contains("error"));
        QVERIFY(!command(model, "alarmDelivered", one, {{"occurrence", one.value("occurrence")}}).contains("error"));
        Alarms rebooted(directory.path(), now_, zoneProvider_);
        QVERIFY(!alarm(rebooted).value("pending").toBool());
        QVERIFY(alarm(rebooted).value("ringing").toBool());
        QVERIFY(alarm(rebooted, 1).value("pending").toBool());
        QVERIFY(!command(rebooted, "alarmDismiss", one).contains("error"));
        QVERIFY(!alarm(rebooted).value("enabled").toBool());
        QVERIFY(!alarm(rebooted).value("ringing").toBool());
        QVERIFY(!command(rebooted, "alarmDismiss", weekly).contains("error"));
        QVERIFY(alarm(rebooted, 1).value("enabled").toBool());
        QCOMPARE(alarm(rebooted, 1).value("nextMs").toLongLong(), utc("2026-03-06T07:00:00"));
    }

    void recoveredBannerHasOriginalDeadline()
    {
        QTemporaryDir directory;
        Alarms model(directory.path(), now_, zoneProvider_);
        QVERIFY(!create(model, 7, 0).contains("error"));
        elapse(60000);
        QVERIFY(model.tick());
        const auto first = alarm(model);
        const QVariantMap token{{"occurrence", first.value("occurrence")}};
        QVERIFY(!command(model,"alarmDelivered",first,token).contains("error"));
        elapse(25000);
        Alarms restored(directory.path(),now_,zoneProvider_);
        QCOMPARE(alarm(restored).value("bannerMs").toInt(),35000);
        QVERIFY(!command(restored,"alarmDelivered",first,token).contains("error"));
        QCOMPARE(alarm(restored).value("bannerMs").toInt(),35000);
        elapse(35000);
        QVERIFY(!alarm(restored).contains("bannerMs"));
        QVERIFY(alarm(restored).value("ringing").toBool());
    }

    void closedBannerIsNotReissued()
    {
        QTemporaryDir directory;
        Alarms model(directory.path(), now_, zoneProvider_);
        QVERIFY(!create(model,7,0).contains("error"));
        elapse(60000);
        QVERIFY(model.tick());
        const auto first = alarm(model);
        const QVariantMap token{{"occurrence",first.value("occurrence")}};
        QVERIFY(!command(model,"alarmDelivered",first,token).contains("error"));
        QVERIFY(!command(model,"alarmBannerClosed",first,token).contains("error"));
        Alarms restored(directory.path(),now_,zoneProvider_);
        QVERIFY(!alarm(restored).contains("bannerMs"));
        QVERIFY(alarm(restored).value("ringing").toBool());
    }

    void missedDaysAndStaleCallbacks()
    {
        QTemporaryDir directory;
        {
            Alarms model(directory.path(), now_, zoneProvider_);
            QVERIFY(!create(model, 7, 0, {1, 3}).contains("error"));
        }
        time_.utcMs = utc("2026-03-18T07:12:00");
        time_.bootId = "boot-2";
        Alarms restored(directory.path(), now_, zoneProvider_);
        QVERIFY(restored.tick());
        QVERIFY(!restored.tick());
        const auto old = alarm(restored);
        QVERIFY(old.value("pending").toBool());
        QCOMPARE(old.value("nextMs").toLongLong(), utc("2026-03-23T07:00:00"));
        time_.utcMs = utc("2026-03-23T07:00:00");
        QVERIFY(restored.tick());
        QVERIFY(alarm(restored).value("occurrence") != old.value("occurrence"));
        for (const auto &name : {"alarmDelivered", "alarmDismiss", "alarmSnooze"})
            QVERIFY(command(restored, name, old, {{"occurrence", old.value("occurrence")}}).contains("error"));
        QVERIFY(alarm(restored).value("pending").toBool());
    }

    void snoozeSurvivesWallClockChangesAndReboot()
    {
        QTemporaryDir directory;
        Alarms model(directory.path(), now_, zoneProvider_);
        QVERIFY(!create(model, 7, 0).contains("error"));
        elapse(60000);
        QVERIFY(model.tick());
        const auto row = alarm(model);
        QVERIFY(command(model, "alarmSnooze", row, {{"minutes", 0}}).contains("error"));
        QVERIFY(command(model, "alarmSnooze", row, {{"minutes", 61}}).contains("error"));
        QVERIFY(!command(model, "alarmSnooze", row).contains("error"));
        QVERIFY(alarm(model).value("snoozed").toBool());
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-03-02T07:09:00"));
        time_.utcMs += 7200000;
        elapse(60000);
        Alarms resumed(directory.path(), now_, zoneProvider_);
        QVERIFY(resumed.tick());
        QVERIFY(alarm(resumed).value("snoozed").toBool());
        QCOMPARE(alarm(resumed).value("nextMs").toLongLong(), utc("2026-03-02T09:09:00"));
        time_.bootMs = 100;
        time_.bootId = "boot-2";
        time_.utcMs += 479999;
        Alarms rebooted(directory.path(), now_, zoneProvider_);
        QVERIFY(rebooted.tick());
        QVERIFY(!alarm(rebooted).value("ringing").toBool());
        elapse(1);
        QVERIFY(rebooted.tick());
        QVERIFY(alarm(rebooted).value("pending").toBool());
        QVERIFY(alarm(rebooted).value("occurrence") != row.value("occurrence"));
        QVERIFY(!command(rebooted, "alarmSnooze", row, {{"minutes", 2}}).contains("error"));
        QVERIFY(!command(rebooted, "alarmDismiss", row).contains("error"));
        elapse(120000);
        QVERIFY(!rebooted.tick());
        QVERIFY(!alarm(rebooted).value("enabled").toBool());
    }

    void zoneChangesAndSpringGap()
    {
        QTemporaryDir directory;
        Alarms model(directory.path(), now_, zoneProvider_);
        time_.utcMs = utc("2026-03-08T01:00:00");
        QVERIFY(!create(model, 2, 30, {7}).contains("error"));
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-03-08T02:30:00"));
        zone_ = QTimeZone("America/New_York");
        QVERIFY(zone_.isValid());
        QVERIFY(model.tick());
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-03-08T07:30:00"));
        time_.utcMs = utc("2026-03-08T07:30:00");
        QVERIFY(model.tick());
        QVERIFY(alarm(model).value("ringing").toBool());
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-03-15T06:30:00"));
    }

    void autumnFoldRingsOnce()
    {
        QTemporaryDir directory;
        zone_ = QTimeZone("America/New_York");
        time_.utcMs = utc("2026-11-01T04:30:00");
        Alarms model(directory.path(), now_, zoneProvider_);
        QVERIFY(!create(model, 1, 30, {7}).contains("error"));
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-11-01T05:30:00"));
        time_.utcMs = utc("2026-11-01T05:30:00");
        QVERIFY(model.tick());
        QVERIFY(!command(model, "alarmDismiss", alarm(model)).contains("error"));
        time_.utcMs = utc("2026-11-01T06:30:00");
        QVERIFY(!model.tick());
        QCOMPARE(alarm(model).value("nextMs").toLongLong(), utc("2026-11-08T06:30:00"));
    }

    void inputAndStorageBoundaries()
    {
        QTemporaryDir directory;
        Alarms model(directory.path(), now_, zoneProvider_);
        QVERIFY(create(model, 24, 0).contains("error"));
        QVERIFY(create(model, 0, 60).contains("error"));
        for (const auto &day : QVariantList{true, -1, 0, 3.5, "6", 8})
            QVERIFY(create(model, 0, 0, {day}).contains("error"));
        QVERIFY(create(model, 0, 0, {1, 1}).contains("error"));
        QVERIFY(alarm(model).isEmpty());
        QVERIFY(!create(model, 7, 0).contains("error"));
        QCOMPARE(::chmod(QFile::encodeName(directory.path()).constData(), 0755), 0);
        elapse(60000);
        QVERIFY(model.tick());
        QVERIFY(!model.tick());
        QVERIFY(!alarm(model).value("pending").toBool());
        QCOMPARE(::chmod(QFile::encodeName(directory.path()).constData(), 0700), 0);
        QVERIFY(model.tick());
        QVERIFY(alarm(model).value("pending").toBool());
        QFile file(directory.filePath("alarms.json"));
        QVERIFY(file.open(QFile::ReadOnly));
        auto data = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        auto rows = data.value("alarms").toArray();
        rows.append(rows.at(0));
        data["alarms"] = rows;
        const auto bytes = QJsonDocument(data).toJson();
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        Alarms blocked(directory.path(), now_, zoneProvider_);
        QVERIFY(create(blocked, 7, 0).contains("error"));
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
    }
};

} // namespace

QTEST_GUILESS_MAIN(ClockAlarmsTest)
#include "clock_alarms_test.moc"
