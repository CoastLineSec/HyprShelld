#include "manual_clock.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QTimeZone>
#include <QtTest>

#include <memory>
#include <utility>

using namespace HyprShelld;

namespace {
const QString service = QStringLiteral("org.freedesktop.timedate1");
const QString path = QStringLiteral("/org/freedesktop/timedate1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString polkit = QStringLiteral("org.freedesktop.PolicyKit1");
const QString authority = QStringLiteral("/org/freedesktop/PolicyKit1/Authority");

qint64 utc(QDate date, QTime time)
{
    return QDateTime(date, time, QTimeZone::utc()).toMSecsSinceEpoch() * 1000;
}

class TimeService final : public QDBusVirtualObject {
public:
    enum Outcome { Apply, Denied, LostReply, Ignored, OneSecondEarly, InvalidReadback, HoldWrite, HoldAuth, RefuseAuth, BadAuth };
    Outcome outcome = Apply;
    QVariantMap state{{"Timezone", "America/New_York"}, {"NTP", false},
                      {"CanNTP", true}, {"NTPSynchronized", false}};
    int reads = 0;
    int readsAtAuth = 0;
    int approvals = 0;
    QString cancellationId;
    bool canceled = false;
    QList<qint64> writes;
    bool authorizedRequest = false;
    bool holdRead = false;
    QDBusMessage held;
    QStringList unexpected;

    void setUsec(qint64 usec) { state["TimeUSec"] = qulonglong(usec); }
    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        if (message.path() == authority && message.member() == "CancelCheckAuthorization") {
            canceled = !cancellationId.isEmpty() && message.arguments() == QVariantList{cancellationId};
            return bus.send(message.createReply());
        }
        if (message.path() == authority && message.member() == "CheckAuthorization"
            && message.interface() == "org.freedesktop.PolicyKit1.Authority"
            && message.signature() == "(sa{sv})sa{ss}us") {
            const auto args = message.arguments();
            const auto subject = args.first().value<QDBusArgument>();
            QString kind;
            QVariantMap details;
            subject.beginStructure();
            subject >> kind >> details;
            subject.endStructure();
            cancellationId = args.at(4).toString();
            if (!message.isInteractiveAuthorizationAllowed() || kind != "system-bus-name"
                || details.size() != 1 || details.value("name") != message.service()
                || args.at(1).toString() != "org.freedesktop.timedate1.set-time" || args.at(3).toUInt() != 1
                || cancellationId.isEmpty())
                unexpected.append("Incorrect authorization subject, action or flags");
            ++approvals;
            readsAtAuth = reads;
            QDBusArgument result;
            result.beginStructure();
            result << (outcome != RefuseAuth) << false << QMap<QString, QString>{};
            result.endStructure();
            const auto reply = message.createReply(outcome == BadAuth ? QVariant("PRIVATE_SENTINEL")
                                                                       : QVariant::fromValue(result));
            if (outcome == HoldAuth) {
                message.setDelayedReply(true);
                held = reply;
                return true;
            }
            return bus.send(reply);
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
        if (message.interface() != service || message.member() != "SetTime" || message.signature() != "xbb") {
            unexpected.append(message.member());
            return false;
        }
        const auto args = message.arguments();
        writes.append(args.at(0).toLongLong());
        authorizedRequest = approvals == 1 && readsAtAuth >= 2 && reads > readsAtAuth
            && !args.at(1).toBool() && !args.at(2).toBool() && !message.isInteractiveAuthorizationAllowed();
        if (!authorizedRequest) unexpected.append("SetTime issued without a verified noninteractive request");
        if (outcome == HoldWrite) {
            message.setDelayedReply(true);
            held = message.createReply();
            return true;
        }
        if (outcome != Denied && outcome != Ignored) setUsec(writes.last());
        if (outcome == OneSecondEarly) setUsec(writes.last() - 1000000);
        if (outcome == InvalidReadback) state.remove("TimeUSec");
        if (outcome == Denied || outcome == LostReply)
            bus.send(message.createErrorReply(outcome == Denied ? QDBusError::AccessDenied : QDBusError::NoReply,
                                              "PRIVATE_SENTINEL"));
        else
            bus.send(message.createReply());
        return true;
    }
};

class ManualClockTest final : public QObject {
    Q_OBJECT
    QDBusConnection server_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "manual-clock-fixture");
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    std::unique_ptr<TimeService> time_;
    std::unique_ptr<ManualClock> client_;
    qint64 elapsed_ = 0;

    void open()
    {
        client_->setActive(true);
        client_->begin();
        QTRY_VERIFY(client_->editing() && !client_->busy());
    }

    void advance(qint64 ms)
    {
        elapsed_ += ms;
        time_->setUsec(time_->state.value("TimeUSec").toLongLong() + ms * 1000);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(server_.isConnected());
        const auto names = server_.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{"org.freedesktop.DBus"});
    }

    void init()
    {
        elapsed_ = 10000;
        time_ = std::make_unique<TimeService>();
        time_->setUsec(utc({2027, 1, 1}, {19, 5, 17}));
        QVERIFY(server_.registerVirtualObject(path, time_.get()));
        QVERIFY(server_.registerService(service));
        QVERIFY(server_.registerVirtualObject(authority, time_.get()));
        QVERIFY(server_.registerService(polkit));
        client_ = std::make_unique<ManualClock>(bus_, [this] { return elapsed_; });
    }

    void cleanup()
    {
        client_.reset();
        server_.unregisterObject(path);
        server_.unregisterService(service);
        server_.unregisterObject(authority);
        server_.unregisterService(polkit);
        QVERIFY(time_->unexpected.isEmpty());
    }

    void explicitlyAppliesLocalDateAndTimeOnce()
    {
        time_->state["Timezone"] = "Asia/Kathmandu";
        client_->begin();
        QCOMPARE(time_->reads, 0);
        open();
        QCOMPARE(client_->zoneId(), "Asia/Kathmandu");
        QCOMPARE(QDate(client_->year(), client_->month(), client_->day()), QDate(2027, 1, 2));
        QCOMPARE(QTime(client_->hour(), client_->minute(), client_->second()), QTime(0, 50, 17));
        client_->setDate(2028, 2, 29);
        client_->setTime(0, 2, 3);
        advance(23000);
        QVERIFY(client_->canApply());
        QVERIFY(time_->writes.isEmpty());
        QSignalSpy applied(client_.get(), &ManualClock::applied);
        const int reads = time_->reads;
        client_->apply();
        client_->apply();
        QTRY_COMPARE(applied.count(), 1);
        QVERIFY(!client_->editing() && !client_->busy());
        QVERIFY(client_->errorText().isEmpty());
        QCOMPARE(time_->writes, QList<qint64>{utc({2028, 2, 28}, {18, 17, 3})});
        QVERIFY(time_->authorizedRequest);
        QVERIFY(time_->reads >= reads + 3);
    }

    void cancelAndInvalidDatesNeverWrite()
    {
        open();
        client_->setDate(2027, 2, 29);
        QVERIFY(!client_->canApply());
        QVERIFY(!client_->validationText().isEmpty());
        client_->apply();
        client_->setDate(2027, 2, 28);
        client_->setTime(23, 59, 60);
        QVERIFY(!client_->canApply());
        client_->setTime(23, 59, 59);
        QVERIFY(client_->canApply());
        client_->cancel();
        QVERIFY(!client_->editing());
        client_->apply();
        open();
        QCOMPARE(client_->day(), 1);
        QCOMPARE(client_->hour(), 14);
        QVERIFY(time_->writes.isEmpty());
    }

    void discontinuities_data()
    {
        QTest::addColumn<QString>("zone");
        QTest::addColumn<QDate>("date");
        QTest::addColumn<QTime>("local");
        QTest::addColumn<int>("choice");
        QTest::addColumn<qint64>("expected");
        const QString ny = "America/New_York", lordHowe = "Australia/Lord_Howe";
        QTest::newRow("one-hour-gap") << ny << QDate(2027, 3, 14) << QTime(2, 30) << -1 << qint64(0);
        QTest::newRow("half-hour-gap") << lordHowe << QDate(2027, 10, 3) << QTime(2, 15) << -1 << qint64(0);
        QTest::newRow("new-york-first") << ny << QDate(2027, 11, 7) << QTime(1, 30) << 0 << utc({2027, 11, 7}, {5, 30});
        QTest::newRow("new-york-second") << ny << QDate(2027, 11, 7) << QTime(1, 30) << 1 << utc({2027, 11, 7}, {6, 30});
        QTest::newRow("lord-howe-first") << lordHowe << QDate(2027, 4, 4) << QTime(1, 45) << 0 << utc({2027, 4, 3}, {14, 45});
        QTest::newRow("lord-howe-second") << lordHowe << QDate(2027, 4, 4) << QTime(1, 45) << 1 << utc({2027, 4, 3}, {15, 15});
    }

    void discontinuities()
    {
        QFETCH(QString, zone);
        QFETCH(QDate, date);
        QFETCH(QTime, local);
        QFETCH(int, choice);
        QFETCH(qint64, expected);
        time_->state["Timezone"] = zone;
        open();
        client_->setDate(date.year(), date.month(), date.day());
        client_->setTime(local.hour(), local.minute(), 0);
        QVERIFY(!client_->canApply());
        client_->apply();
        QVERIFY(!client_->busy());
        QVERIFY(time_->writes.isEmpty());
        if (choice < 0) {
            QVERIFY(!client_->validationText().isEmpty());
            QVERIFY(client_->offsets().isEmpty());
            return;
        }
        QCOMPARE(client_->occurrence(), -1);
        const auto labels = client_->offsets();
        QCOMPARE(labels.size(), 2);
        QVERIFY(labels.first() != labels.last());
        QVERIFY(labels.first().contains("UTC") && labels.last().contains("UTC"));
        client_->selectOccurrence(choice);
        QVERIFY(client_->canApply());
        client_->setTime(local.hour(), local.minute() + 1, 0);
        QVERIFY(!client_->canApply());
        client_->setTime(local.hour(), local.minute(), 0);
        client_->selectOccurrence(choice);
        client_->apply();
        QTRY_VERIFY(!client_->busy());
        QCOMPARE(time_->writes, QList<qint64>{expected});
        QVERIFY(client_->errorText().isEmpty());
    }

    void invalidSnapshot_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QVariant>("value");
        QTest::newRow("ntp-on") << QString("NTP") << QVariant(true);
        QTest::newRow("ntp-missing") << QString("NTP") << QVariant();
        QTest::newRow("ntp-wrong-type") << QString("NTP") << QVariant("false");
        QTest::newRow("unknown-zone") << QString("Timezone") << QVariant("Invalid/Nowhere");
        QTest::newRow("signed-clock") << QString("TimeUSec") << QVariant(qint64(1));
    }

    void invalidSnapshot()
    {
        QFETCH(QString, key);
        QFETCH(QVariant, value);
        if (value.isValid()) time_->state[key] = value;
        else time_->state.remove(key);
        client_->setActive(true);
        client_->begin();
        QTRY_VERIFY(!client_->busy() && !client_->errorText().isEmpty());
        QVERIFY(!client_->editing() && !client_->canApply());
        client_->apply();
        QVERIFY(time_->writes.isEmpty());
    }

    void staleDraft_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto *change : {"ntp", "zone", "clock-step", "expired", "midnight", "offset-transition"})
            QTest::newRow(change) << QString::fromLatin1(change);
    }

    void staleDraft()
    {
        QFETCH(QString, change);
        if (change == "midnight") time_->setUsec(utc({2027, 1, 2}, {4, 59, 59}));
        if (change == "offset-transition") time_->setUsec(utc({2027, 3, 14}, {6, 59, 59}));
        open();
        client_->setTime(11, 2, 3);
        if (change == "ntp") time_->state["NTP"] = true;
        else if (change == "zone") time_->state["Timezone"] = "America/Toronto";
        else if (change == "clock-step") time_->setUsec(utc({2027, 1, 1}, {19, 15, 17}));
        else advance(change == "expired" ? 301000 : 2000);
        client_->apply();
        QTRY_VERIFY(!client_->busy());
        QVERIFY(!client_->errorText().isEmpty() || !client_->validationText().isEmpty());
        QCOMPARE(time_->approvals, 0);
        QVERIFY(time_->writes.isEmpty());
    }

    void failedWritesAreVerifiedAndNeverReplayed_data()
    {
        QTest::addColumn<int>("outcome");
        QTest::newRow("denied") << int(TimeService::Denied);
        QTest::newRow("reply-lost-after-write") << int(TimeService::LostReply);
        QTest::newRow("acknowledged-but-unchanged") << int(TimeService::Ignored);
        QTest::newRow("wrong-second") << int(TimeService::OneSecondEarly);
        QTest::newRow("unreadable-after-write") << int(TimeService::InvalidReadback);
    }

    void failedWritesAreVerifiedAndNeverReplayed()
    {
        QFETCH(int, outcome);
        open();
        client_->setTime(9, 10, 11);
        QSignalSpy applied(client_.get(), &ManualClock::applied);
        time_->outcome = TimeService::Outcome(outcome);
        const int reads = time_->reads;
        client_->apply();
        QTRY_COMPARE(time_->writes.size(), 1);
        QTRY_VERIFY(!client_->busy());
        QVERIFY(time_->reads >= reads + 3);
        QCOMPARE(applied.count(), 0);
        QVERIFY(!client_->errorText().isEmpty());
        QVERIFY(!client_->errorText().contains("PRIVATE_SENTINEL"));
        client_->setActive(false);
        client_->setActive(true);
        QCOMPARE(time_->writes.size(), 1);
    }

    void deactivationCancelsPendingPreflight()
    {
        open();
        time_->holdRead = true;
        client_->setTime(7, 6, 5);
        client_->apply();
        QTRY_COMPARE(time_->held.type(), QDBusMessage::ReplyMessage);
        client_->setActive(false);
        QVERIFY(server_.send(time_->held));
        open();
        QCOMPARE(client_->hour(), 14);
        QVERIFY(time_->writes.isEmpty());
    }

    void authorizationRequiresFreshConfirmation_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto *change : {"denied", "malformed", "zone", "clock", "expired", "ntp", "closed", "notification"})
            QTest::newRow(change) << QString::fromLatin1(change);
    }

    void authorizationRequiresFreshConfirmation()
    {
        QFETCH(QString, change);
        open();
        time_->outcome = change == "denied" ? TimeService::RefuseAuth
                       : change == "malformed" ? TimeService::BadAuth : TimeService::HoldAuth;
        client_->setTime(7, 6, 5);
        client_->apply();
        QTRY_COMPARE(time_->approvals, 1);
        if (time_->outcome == TimeService::HoldAuth) {
            QVERIFY(client_->busy());
            if (change == "zone") time_->state["Timezone"] = "America/Toronto";
            if (change == "ntp") time_->state["NTP"] = true;
            if (change == "clock") time_->setUsec(utc({2027, 1, 1}, {19, 20}));
            if (change == "expired") advance(301000);
            if (change == "notification") {
                auto signal = QDBusMessage::createSignal(path, properties, "PropertiesChanged");
                signal << service << QVariantMap{} << QStringList{"Timezone"};
                QVERIFY(server_.send(signal));
            }
            if (change == "closed") client_->setActive(false);
            if (change == "closed" || change == "notification") QTRY_VERIFY(time_->canceled);
            QVERIFY(server_.send(time_->held));
        }
        QTRY_VERIFY(!client_->busy());
        if (change == "closed") {
            open();
        } else {
            QVERIFY(!client_->errorText().isEmpty());
            QVERIFY(!client_->errorText().contains("PRIVATE_SENTINEL"));
        }
        QVERIFY(time_->writes.isEmpty());
    }

    void uncertainWriteCannotReportSuccess_data()
    {
        QTest::addColumn<QString>("change");
        for (const auto *change : {"zone", "delayed-reply", "delayed-readback"})
            QTest::newRow(change) << QString::fromLatin1(change);
    }

    void uncertainWriteCannotReportSuccess()
    {
        QFETCH(QString, change);
        open();
        QSignalSpy applied(client_.get(), &ManualClock::applied);
        time_->outcome = TimeService::HoldWrite;
        client_->setTime(7, 6, 5);
        client_->apply();
        QTRY_COMPARE(time_->held.type(), QDBusMessage::ReplyMessage);
        QVERIFY(client_->busy());
        client_->apply();
        if (change == "zone") time_->state["Timezone"] = "America/Toronto";
        if (change == "delayed-reply") elapsed_ += 6000;
        if (change == "delayed-readback") time_->holdRead = true;
        time_->setUsec(time_->writes.first());
        QVERIFY(server_.send(std::exchange(time_->held, QDBusMessage{})));
        if (change == "delayed-readback") {
            QTRY_COMPARE(time_->held.type(), QDBusMessage::ReplyMessage);
            elapsed_ += 3000;
            QVERIFY(server_.send(time_->held));
        }
        QTRY_VERIFY(!client_->busy());
        QCOMPARE(time_->writes.size(), 1);
        QCOMPARE(applied.count(), 0);
        QVERIFY(!client_->errorText().isEmpty());
    }
};
} // namespace

QTEST_GUILESS_MAIN(ManualClockTest)
#include "manual_clock_test.moc"
