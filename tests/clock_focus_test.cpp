#include "clockd/focus.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <sys/stat.h>

namespace {

using HyprShelld::Clock::Focus;
using HyprShelld::Clock::Store;

QVariantMap start(Focus &session, int rounds = 2)
{
    return session.request({{"action", "focusStart"}, {"workMinutes", 2}, {"breakMinutes", 1},
                            {"rounds", rounds}, {"quiet", true}});
}

QVariantMap act(Focus &session, const QString &name, const QString &occurrence = {})
{
    return session.request({{"action", name}, {"occurrence", occurrence}});
}

QVariantMap state(Focus &session)
{
    return act(session, "read").value("focus").toMap();
}

class ClockFocusTest final : public QObject {
    Q_OBJECT

    Store::Time time_;
    Store::Now now_ = [this] { return time_; };

    void elapse(qint64 ms)
    {
        time_.utcMs += ms;
        time_.bootMs += ms;
    }

private slots:
    void init()
    {
        time_ = {1800000000000, 1000000, "boot-1"};
    }

    void followsRoundsAndKeepsPreferences()
    {
        QTemporaryDir directory;
        Focus session(directory.path(), now_);
        QCOMPARE(state(session).value("status").toString(), "idle");
        QVERIFY(!state(session).value("quiet").toBool());
        QVERIFY(!start(session).contains("error"));
        QCOMPARE(state(session).value("durationMs").toLongLong(), 120000);
        elapse(119999);
        QVERIFY(!session.tick());
        QCOMPARE(state(session).value("remainingMs").toLongLong(), 1);
        elapse(1);
        QVERIFY(session.tick());
        const auto pause = state(session);
        QCOMPARE(pause.value("phase").toString(), "break");
        QCOMPARE(pause.value("durationMs").toLongLong(), 60000);
        QVERIFY(pause.value("pending").toBool());
        QVERIFY(!session.tick());
        QVERIFY(!act(session, "focusDelivered", pause.value("occurrence").toString()).contains("error"));
        QVERIFY(!state(session).value("pending").toBool());
        elapse(60500);
        QVERIFY(session.tick());
        const auto work = state(session);
        QCOMPARE(work.value("phase").toString(), "work");
        QCOMPARE(work.value("round").toInt(), 2);
        QCOMPARE(work.value("remainingMs").toLongLong(), 119500);
        QVERIFY(act(session, "focusDelivered", pause.value("occurrence").toString()).contains("error"));
        QVERIFY(state(session).value("pending").toBool());
        elapse(119500);
        QVERIFY(session.tick());
        Focus recovered(directory.path(), now_);
        const auto finish = state(recovered);
        QCOMPARE(finish.value("status").toString(), "finished");
        QVERIFY(finish.value("pending").toBool());
        QVERIFY(!act(recovered, "focusDismiss").contains("error"));
        Focus idle(directory.path(), now_);
        QCOMPARE(state(idle).value("status").toString(), "idle");
        QCOMPARE(state(idle).value("workMinutes").toInt(), 2);
        QVERIFY(state(idle).value("quiet").toBool());
        QVERIFY(!state(idle).value("pending").toBool());
    }

    void pauseResumeAndSkip()
    {
        QTemporaryDir directory;
        Focus session(directory.path(), now_);
        QVERIFY(!start(session).contains("error"));
        QVERIFY(start(session).contains("error"));
        elapse(30000);
        QVERIFY(!act(session, "focusPause").contains("error"));
        elapse(600000);
        Focus resumed(directory.path(), now_);
        QVERIFY(!resumed.tick());
        QCOMPARE(state(resumed).value("remainingMs").toLongLong(), 90000);
        QVERIFY(!act(resumed, "focusSkip").contains("error"));
        QCOMPARE(state(resumed).value("status").toString(), "paused");
        QCOMPARE(state(resumed).value("phase").toString(), "break");
        QVERIFY(!act(resumed, "focusResume").contains("error"));
        elapse(5000);
        QCOMPARE(state(resumed).value("remainingMs").toLongLong(), 55000);
        QVERIFY(!act(resumed, "focusSkip").contains("error"));
        QCOMPARE(state(resumed).value("phase").toString(), "work");
        QCOMPARE(state(resumed).value("round").toInt(), 2);
        QVERIFY(!state(resumed).value("pending").toBool());
        QVERIFY(!act(resumed, "focusStop").contains("error"));
        QCOMPARE(state(resumed).value("status").toString(), "idle");
        QCOMPARE(state(resumed).value("rounds").toInt(), 2);
        QVERIFY(!start(resumed, 1).contains("error"));
        elapse(120000);
        QVERIFY(resumed.tick());
        QCOMPARE(state(resumed).value("status").toString(), "finished");
    }

    void recoveryAcrossClockAdjustmentsAndLongSuspends()
    {
        QTemporaryDir directory;
        Focus session(directory.path(), now_);
        QVERIFY(!start(session, 5).contains("error"));
        time_.utcMs -= 3600000;
        elapse(15000);
        QVERIFY(session.tick());
        QCOMPARE(state(session).value("remainingMs").toLongLong(), 105000);
        time_.bootMs = 100;
        time_.bootId = "boot-2";
        time_.utcMs += 380000;
        Focus restarted(directory.path(), now_);
        QVERIFY(restarted.tick());
        const auto latest = state(restarted);
        QCOMPARE(latest.value("round").toInt(), 3);
        QCOMPARE(latest.value("phase").toString(), "work");
        QCOMPARE(latest.value("remainingMs").toLongLong(), 85000);
        QVERIFY(latest.value("pending").toBool());
        QVERIFY(!restarted.tick());
        QCOMPARE(state(restarted), latest);
        elapse(86400000);
        QVERIFY(restarted.tick());
        QCOMPARE(state(restarted).value("status").toString(), "finished");
        QCOMPARE(state(restarted).value("round").toInt(), 5);
        QVERIFY(state(restarted).value("occurrence") != latest.value("occurrence"));
        const auto final = state(restarted).value("occurrence").toString();
        QVERIFY(!act(restarted, "focusDelivered", final).contains("error"));
        Focus complete(directory.path(), now_);
        QVERIFY(!complete.tick());
        QVERIFY(!state(complete).value("pending").toBool());
    }

    void invalidOptionsAndFailedSave()
    {
        QTemporaryDir directory;
        Focus session(directory.path(), now_);
        const QVariantMap valid{{"action", "focusStart"}, {"workMinutes", 25}, {"breakMinutes", 5},
                                {"rounds", 4}, {"quiet", false}};
        for (const auto &field : {"workMinutes", "breakMinutes", "rounds", "quiet"}) {
            auto invalid = valid;
            for (const auto &bad : QVariantList{0, 1.5, 181, "1"}) {
                invalid[field] = bad;
                QVERIFY(session.request(invalid).contains("error"));
            }
        }
        QCOMPARE(state(session).value("status").toString(), "idle");
        QVERIFY(!start(session, 1).contains("error"));
        QCOMPARE(::chmod(QFile::encodeName(directory.path()).constData(), 0755), 0);
        elapse(120000);
        QVERIFY(session.tick());
        QVERIFY(!session.tick());
        QVERIFY(act(session, "read").contains("error"));
        QVERIFY(!state(session).value("pending").toBool());
        QCOMPARE(::chmod(QFile::encodeName(directory.path()).constData(), 0700), 0);
        QVERIFY(session.tick());
        QVERIFY(state(session).value("pending").toBool());
        QFile file(directory.filePath("focus.json"));
        QVERIFY(file.open(QFile::ReadOnly));
        auto data = QJsonDocument::fromJson(file.readAll()).object();
        file.close();
        data["status"] = "running";
        data["remainingMs"] = 0;
        const auto bytes = QJsonDocument(data).toJson();
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        Focus failed(directory.path(), now_);
        QVERIFY(!failed.tick());
        QVERIFY(start(failed).contains("error"));
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
    }
};

} // namespace

QTEST_GUILESS_MAIN(ClockFocusTest)
#include "clock_focus_test.moc"
