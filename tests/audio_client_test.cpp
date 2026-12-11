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

    QStringList tokens{"built-in", "dock"};
    QStringList labels{"Speakers", "Headphones"};
    QString selected = "built-in";
    QStringList selections;
    int outputReads = 0;
    bool holdOutputs = false;
    bool holdSelection = false;
    bool rejectSelection = false;
    bool rejectOutputs = false;
    bool malformedOutputs = false;
    QDBusMessage heldOutputs;
    QDBusMessage heldSelection;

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

    QStringList GetOutputs(QStringList &descriptions, QString &current)
    {
        ++outputReads;
        descriptions = labels;
        current = selected;
        if (holdOutputs) {
            holdOutputs = false;
            setDelayedReply(true);
            heldOutputs = message().createReply(QVariantList{tokens, labels, selected});
        } else if (rejectOutputs) {
            sendErrorReply(QDBusError::Failed, "private device details");
        } else if (malformedOutputs) {
            setDelayedReply(true);
            connection().send(message().createReply(QVariantList{tokens, labels, 12U}));
        }
        return tokens;
    }

    void SetDefaultOutput(const QString &token)
    {
        selections << token;
        if (holdSelection) {
            holdSelection = false;
            setDelayedReply(true);
            heldSelection = message().createErrorReply(QDBusError::Failed, "stale error");
        } else if (rejectSelection) {
            sendErrorReply(QDBusError::Failed, "private device details");
        }
    }

signals:
    void OutputsChanged();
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

    void outputSelectionWaitsForTheObservedRoute()
    {
        AudioHost host;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QSignalSpy feedback(&client, &AudioClient::feedbackRequested);
        QTRY_COMPARE(client.selectedOutput(), host.selected);
        const QVariantList outputs{QVariantMap{{"token", "built-in"}, {"label", "Speakers"}},
                                  QVariantMap{{"token", "dock"}, {"label", "Headphones"}}};
        QCOMPARE(client.outputs(), outputs);
        QVERIFY(!client.outputPending());
        QVERIFY(client.outputError().isEmpty());
        QVERIFY(client.selectOutput(host.selected));
        QVERIFY(!client.selectOutput("missing"));
        QVERIFY(!client.outputError().isEmpty());
        QVERIFY(host.selections.isEmpty());

        QSignalSpy rows(&client, &AudioClient::outputsChanged);
        QVERIFY(client.selectOutput("dock"));
        QVERIFY(client.outputPending());
        QVERIFY(client.outputError().isEmpty());
        QVERIFY(!client.selectOutput("built-in"));
        QTRY_COMPARE(host.outputReads, 2);
        QCOMPARE(host.selections, QStringList{"dock"});
        QCOMPARE(client.selectedOutput(), QStringLiteral("built-in"));
        QVERIFY(client.outputPending());

        host.selected = "dock";
        emit host.OutputsChanged();
        QTRY_VERIFY(!client.outputPending());
        QCOMPARE(client.selectedOutput(), host.selected);
        QVERIFY(client.outputError().isEmpty());
        QCOMPARE(rows.size(), 0);
        QCOMPARE(feedback.size(), 0);

        host.tokens.clear();
        host.labels.clear();
        host.selected.clear();
        emit host.OutputsChanged();
        QTRY_VERIFY(client.outputs().isEmpty());
        QVERIFY(client.selectedOutput().isEmpty());
        QVERIFY(client.outputError().isEmpty());
        QVERIFY(!client.selectOutput("dock"));
        QCOMPARE(host.selections.size(), 1);
    }

    void outputRefreshDiscardsInvalidatedAndSpoofedSnapshots()
    {
        AudioHost host;
        host.holdOutputs = true;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QSignalSpy rows(&client, &AudioClient::outputsChanged);
        QTRY_COMPARE(host.outputReads, 1);
        host.tokens = {"hdmi"};
        host.labels = {"Display audio"};
        host.selected.clear();
        emit host.OutputsChanged();
        emit host.OutputsChanged();
        QVERIFY(first_.send(host.heldOutputs));
        QTRY_COMPARE(client.outputs().size(), 1);
        QCOMPARE(client.outputs().first().toMap().value("token").toString(), QStringLiteral("hdmi"));
        QVERIFY(client.selectedOutput().isEmpty());
        QCOMPARE(rows.size(), 1);
        QCOMPARE(host.outputReads, 2);

        auto spoof = QDBusMessage::createSignal(path, service, "OutputsChanged");
        QVERIFY(second_.send(spoof));
        spoof << 7U;
        QVERIFY(first_.send(spoof));
        QTest::qWait(50);
        QCOMPARE(host.outputReads, 2);
        QVERIFY(!client.selectOutput("dock"));
        QVERIFY(client.selectOutput("hdmi"));
        host.selected = "hdmi";
        emit host.OutputsChanged();
        QTRY_COMPARE(client.selectedOutput(), host.selected);
        QVERIFY(!client.outputPending());
    }

    void outputOwnerLossRejectsOldReadsAndWrites()
    {
        AudioHost old;
        old.holdSelection = true;
        QVERIFY(publish(first_, old));
        AudioClient client;
        QTRY_COMPARE(client.selectedOutput(), old.selected);
        QVERIFY(client.selectOutput("dock"));
        QTRY_COMPARE(old.selections.size(), 1);
        old.holdOutputs = true;
        client.refreshOutputs();
        QTRY_COMPARE(old.outputReads, 2);
        QVERIFY(first_.unregisterService(service));
        QTRY_VERIFY(!client.outputPending());
        QVERIFY(client.outputs().isEmpty());
        QVERIFY(client.selectedOutput().isEmpty());
        QVERIFY(!client.outputError().isEmpty());

        AudioHost replacement;
        replacement.tokens = {"next"};
        replacement.labels = {"Wireless"};
        replacement.selected = "next";
        QVERIFY(publish(second_, replacement));
        QTRY_COMPARE(client.selectedOutput(), replacement.selected);
        QVERIFY(first_.send(old.heldOutputs));
        QVERIFY(first_.send(old.heldSelection));
        emit old.OutputsChanged();
        QTest::qWait(50);
        QCOMPARE(replacement.outputReads, 1);
        QCOMPARE(client.selectedOutput(), replacement.selected);
        QVERIFY(client.outputError().isEmpty());
        QVERIFY(!client.selectOutput("dock"));
        QVERIFY(replacement.selections.isEmpty());
    }

    void selectionFailureAndDisappearanceAreRecoverable()
    {
        AudioHost host;
        host.rejectSelection = true;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QTRY_COMPARE(client.selectedOutput(), host.selected);
        QVERIFY(client.selectOutput("dock"));
        QTRY_VERIFY(!client.outputPending());
        QVERIFY(!client.outputError().isEmpty());
        QVERIFY(!client.outputError().contains("private"));
        QCOMPARE(client.selectedOutput(), host.selected);

        host.rejectSelection = false;
        QVERIFY(client.selectOutput("dock"));
        QTRY_COMPARE(host.selections.size(), 2);
        host.tokens.removeLast();
        host.labels.removeLast();
        emit host.OutputsChanged();
        QTRY_VERIFY(!client.outputPending());
        QVERIFY(!client.outputError().isEmpty());
        QCOMPARE(client.outputs().size(), 1);
        QVERIFY(!client.selectOutput("dock"));
        host.rejectOutputs = true;
        client.refreshOutputs();
        QTRY_VERIFY(client.outputs().isEmpty());
        QVERIFY(!client.outputError().isEmpty());
        QVERIFY(!client.outputError().contains("private"));
        QVERIFY(client.available());
        host.rejectOutputs = false;
        emit host.OutputsChanged();
        QTRY_COMPARE(client.outputs().size(), 1);
        QVERIFY(client.outputError().isEmpty());
    }

    void confirmedRouteSurvivesLateErrorAndRejectsInvalidatedTokens()
    {
        AudioHost host;
        host.holdSelection = true;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QTRY_COMPARE(client.selectedOutput(), host.selected);
        QVERIFY(client.selectOutput("dock"));
        QTRY_COMPARE(host.selections.size(), 1);
        host.selected = "dock";
        emit host.OutputsChanged();
        QTRY_VERIFY(!client.outputPending());
        QCOMPARE(client.selectedOutput(), host.selected);
        QVERIFY(first_.send(host.heldSelection));
        emit host.StateChanged(true, 27, false, false);
        QTRY_COMPARE(client.volume(), 27U);
        QVERIFY(client.outputError().isEmpty());

        host.holdOutputs = true;
        const int reads = host.outputReads;
        emit host.OutputsChanged();
        QTRY_COMPARE(host.outputReads, reads + 1);
        QVERIFY(!client.selectOutput("built-in"));
        QCOMPARE(host.selections.size(), 1);
        host.tokens.removeFirst();
        host.labels.removeFirst();
        emit host.OutputsChanged();
        QVERIFY(first_.send(host.heldOutputs));
        QTRY_COMPARE(client.outputs().size(), 1);
        QVERIFY(!client.selectOutput("built-in"));
    }

    void unconfirmedSelectionTimesOutWithoutInventingARoute()
    {
        AudioHost host;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QTRY_COMPARE(client.selectedOutput(), host.selected);
        QVERIFY(client.selectOutput("dock"));
        QTRY_VERIFY_WITH_TIMEOUT(!client.outputPending(), 5000);
        QVERIFY(!client.outputError().isEmpty());
        QCOMPARE(client.selectedOutput(), host.selected);
        QCOMPARE(host.selections, QStringList{"dock"});
    }

    void invalidOutputSnapshots_data()
    {
        QTest::addColumn<QStringList>("tokens");
        QTest::addColumn<QStringList>("labels");
        QTest::addColumn<QString>("selected");
        const QStringList one{"id"};
        const QStringList label{"USB Audio"};
        QTest::newRow("different lengths") << one << QStringList{} << QString{};
        QTest::newRow("duplicate") << QStringList{"a", "a"} << QStringList{"A", "B"} << QString{};
        QTest::newRow("empty token") << QStringList{""} << label << QString{};
        QTest::newRow("long token") << QStringList{QString(129, 'x')} << label << QString{};
        QTest::newRow("bad selection") << one << label << QString("another");
        QTest::newRow("long label") << one << QStringList{QString(97, 'x')} << QString{};
        QTest::newRow("blank label") << one << QStringList{"  "} << QString{};
        QTest::newRow("bidirectional override") << one << QStringList{QStringLiteral("USB\u202eD")} << QString{};
        QTest::newRow("markup") << one << QStringList{"<b>USB</b>"} << QString{};
        QTest::newRow("multiline label") << one << QStringList{"Device\nUSB"} << QString{};
        QStringList many;
        for (int i = 0; i < 129; ++i)
            many.append(QString::number(i));
        QTest::newRow("too many") << many << many << QString{};
        QTest::newRow("bad signature") << one << label << QString{};
    }

    void invalidOutputSnapshots()
    {
        QFETCH(QStringList, tokens);
        QFETCH(QStringList, labels);
        QFETCH(QString, selected);
        AudioHost host;
        host.tokens = tokens;
        host.labels = labels;
        host.selected = selected;
        host.malformedOutputs = QByteArray(QTest::currentDataTag()) == "bad signature";
        QVERIFY(publish(first_, host));
        AudioClient client;
        QTRY_VERIFY(!client.outputError().isEmpty());
        QVERIFY(client.outputs().isEmpty());
        QVERIFY(client.selectedOutput().isEmpty());
        QVERIFY(!client.outputPending());
        QVERIFY(!client.selectOutput("id"));
        QVERIFY(host.selections.isEmpty());
        QTRY_VERIFY(client.available());
        QCOMPARE(client.volume(), 42U);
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
