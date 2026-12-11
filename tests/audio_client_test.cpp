#include "audio_client.h"

#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QSignalSpy>
#include <QTest>

using HyprShelld::AudioClient;

namespace {
const QString service = QStringLiteral("org.hyprshelld.Audio1");
const QString path = QStringLiteral("/org/hyprshelld/Audio1");
}

class AudioHost final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Audio1")

public:
    bool available = true;
    uint volume = 42;
    bool muted = false;
    int reads = 0;
    bool holdNextRead = false;
    bool failNextRead = false;
    bool rejectWrites = false;
    QDBusMessage heldReply;
    QStringList actions;

public slots:
    bool GetState(uint &level, bool &silent)
    {
        ++reads;
        level = volume;
        silent = muted;
        if (holdNextRead) {
            holdNextRead = false;
            setDelayedReply(true);
            heldReply = message().createReply(QVariantList{available, level, silent});
        } else if (failNextRead) {
            failNextRead = false;
            sendErrorReply(QDBusError::Failed, "unavailable");
        }
        return available;
    }

    void SetVolume(uint level)
    {
        actions << QStringLiteral("set %1").arg(level);
        if (rejectWrites)
            sendErrorReply(QDBusError::Failed, "denied");
    }
    void AdjustVolume(int delta) { actions << QStringLiteral("adjust %1").arg(delta); }
    void SetMuted(bool silent) { actions << (silent ? "mute" : "unmute"); }
    void ToggleMute() { actions << "toggle"; }

signals:
    void StateChanged(bool available, uint level, bool muted, bool feedback);
};

class AudioClientTest final : public QObject {
    Q_OBJECT

    QDBusConnection first_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "first-audio-host");
    QDBusConnection second_ = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "second-audio-host");

    static bool publish(QDBusConnection &bus, AudioHost &host)
    {
        return bus.registerObject(path, &host, QDBusConnection::ExportAllContents)
            && bus.registerService(service);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(first_.isConnected());
        QVERIFY(second_.isConnected());
        QCOMPARE(first_.interface()->activatableServiceNames().value(),
                 QStringList{"org.freedesktop.DBus"});
    }

    void cleanup()
    {
        for (auto *bus : {&first_, &second_}) {
            bus->unregisterObject(path);
            bus->unregisterService(service);
        }
        QTRY_VERIFY(first_.interface()->serviceOwner(service).value().isEmpty());
    }

    void controlsWaitForConfirmedState()
    {
        AudioHost host;
        AudioClient client;
        QSignalSpy feedback(&client, &AudioClient::feedbackRequested);
        QVERIFY(!client.available());
        QVERIFY(!client.toggleMute());
        QVERIFY(publish(first_, host));
        QTRY_VERIFY(client.available());
        QCOMPARE(client.volume(), 42U);
        QCOMPARE(feedback.size(), 0);
        QVERIFY(!client.setVolume(-1));
        QVERIFY(!client.setVolume(101));
        QVERIFY(!client.adjustVolume(0));
        QVERIFY(!client.adjustVolume(-101));
        QVERIFY(!client.adjustVolume(101));
        QVERIFY(client.setVolume(0));
        QVERIFY(client.setVolume(100));
        QVERIFY(client.adjustVolume(-5));
        QVERIFY(client.adjustVolume(5));
        QVERIFY(client.setMuted(true));
        QVERIFY(client.setMuted(false));
        QVERIFY(client.toggleMute());
        QTRY_COMPARE(host.actions, QStringList({"set 0", "set 100", "adjust -5", "adjust 5",
                                               "mute", "unmute", "toggle"}));
        QCOMPARE(client.volume(), 42U);
        QVERIFY(!client.muted());
        QCOMPARE(feedback.size(), 0);

        emit host.StateChanged(true, 137, false, true);
        QTRY_COMPARE(client.volume(), 137U);
        QCOMPARE(feedback.size(), 1);
        emit host.StateChanged(true, 137, false, true);
        emit host.StateChanged(true, 137, true, true);
        QTRY_VERIFY(client.muted());
        QCOMPARE(feedback.size(), 2);
    }

    void silentSwitchAndRecovery()
    {
        AudioHost host;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QSignalSpy feedback(&client, &AudioClient::feedbackRequested);
        QTRY_VERIFY(client.available());
        QSignalSpy cancelled(&client, &AudioClient::feedbackCancelled);
        emit host.StateChanged(true, 42, false, false);
        QTRY_COMPARE(cancelled.size(), 1);
        emit host.StateChanged(false, 88, true, false);
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.volume(), 0U);
        QVERIFY(!client.muted());
        QVERIFY(!client.adjustVolume(5));
        emit host.StateChanged(true, 70, false, true);
        QTRY_VERIFY(client.available());
        QCOMPARE(client.volume(), 70U);
        QCOMPARE(feedback.size(), 0);
        QVERIFY(first_.unregisterService(service));
        QTRY_VERIFY(!client.available());
        QVERIFY(first_.registerService(service));
        QTRY_COMPARE(client.volume(), 42U);
        QCOMPARE(feedback.size(), 0);
    }

    void oldSnapshotAndUnrelatedSignalsCannotReplaceNewerState()
    {
        AudioHost host;
        host.holdNextRead = true;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QSignalSpy feedback(&client, &AudioClient::feedbackRequested);
        QTRY_COMPARE(host.reads, 1);
        emit host.StateChanged(true, 66, true, false);
        QTRY_COMPARE(client.volume(), 66U);
        QVERIFY(first_.send(host.heldReply));
        auto spoof = QDBusMessage::createSignal(path, service, "StateChanged");
        spoof << true << 10U << false << true;
        QVERIFY(second_.send(spoof));
        auto malformed = QDBusMessage::createSignal(path, service, "StateChanged");
        malformed << 1 << 10 << 0 << 1;
        QVERIFY(first_.send(malformed));
        QTest::qWait(50);
        QCOMPARE(client.volume(), 66U);
        QVERIFY(client.muted());
        QCOMPARE(feedback.size(), 0);
    }

    void replacementInvalidatesDelayedRepliesAndRoutesNewActions()
    {
        AudioHost old;
        old.holdNextRead = true;
        QVERIFY(publish(first_, old));
        AudioClient client;
        QSignalSpy feedback(&client, &AudioClient::feedbackRequested);
        QTRY_COMPARE(old.reads, 1);
        AudioHost replacement;
        replacement.volume = 25;
        QVERIFY(first_.unregisterService(service));
        QVERIFY(publish(second_, replacement));
        QTRY_COMPARE(client.volume(), 25U);
        emit old.StateChanged(true, 88, true, true);
        QVERIFY(first_.send(old.heldReply));
        QVERIFY(client.adjustVolume(-5));
        QTRY_COMPARE(replacement.actions, QStringList({"adjust -5"}));
        QVERIFY(old.actions.isEmpty());
        QCOMPARE(client.volume(), 25U);
        QCOMPARE(feedback.size(), 0);
    }

    void failedReadRecoversAndRejectedWriteDoesNotInventFeedback()
    {
        AudioHost host;
        host.failNextRead = true;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QSignalSpy feedback(&client, &AudioClient::feedbackRequested);
        QTRY_VERIFY(client.available());
        QCOMPARE(host.reads, 2);
        host.rejectWrites = true;
        host.volume = 37;
        QVERIFY(client.setVolume(95));
        QTRY_COMPARE(client.volume(), 37U);
        QCOMPARE(host.actions, QStringList({"set 95"}));
        QCOMPARE(feedback.size(), 0);
    }
};

QTEST_GUILESS_MAIN(AudioClientTest)
#include "audio_client_test.moc"
