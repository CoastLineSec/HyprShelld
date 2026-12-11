#include "audio_client.h"
#include "audio_settings_client.h"
#include "playback_client.h"

#include <QDBusMetaType>

#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QSignalSpy>
#include <QTest>

using HyprShelld::AudioClient;
using HyprShelld::AudioSettingsClient;
using HyprShelld::MicrophoneClient;
using HyprShelld::PlaybackClient;

namespace {
const QString service = QStringLiteral("org.hyprshelld.Audio1");
const QString path = QStringLiteral("/org/hyprshelld/Audio1");
const QString microphonePath = QStringLiteral("/org/hyprshelld/Microphone1");
}

class AudioHost final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Audio1")

public:
    bool available = true;
    uint volume = 42;
    bool muted = false;
    int reads = 0;
    bool holdDecibels = false;
    QDBusMessage heldDecibels;
    bool holdNextRead = false;
    bool failNextRead = false;
    bool rejectWrites = false;
    QDBusMessage heldReply;
    QStringList actions;
    QStringList appTokens{"browser", "music"};
    QStringList appLabels{"Browser", "Music"};
    QList<uint> appVolumes{45, 70};
    QList<bool> appMuted{true, false};
    uint maximum = 100;
    int settingsReads = 0;
    bool hideVirtual = false;
    int playbackReads = 0;
    bool holdPlayback = false;
    QDBusMessage heldPlayback;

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
    uint GetOutputMaximum() const { return maximum; }
    QList<QVariantMap> GetDeviceSettings()
    {
        ++settingsReads;
        return {{{"token", selected}, {"originalName", "Speakers"}, {"alias", "Desk"}, {"hidden", false},
                 {"virtualDevice", true}, {"maximum", maximum}, {"selected", true}}};
    }
    QList<QVariantMap> GetCards() const { return {}; }
    QString GetServerName() const { return QStringLiteral("PulseAudio"); }
    bool GetMono(bool &enabled) const { enabled = false; return false; }
    bool GetShowVirtualDevices() const { return !hideVirtual; }
    void SetShowVirtualDevices(bool show) {
        if (rejectWrites) {
            sendErrorReply(QDBusError::Failed, "private diagnostic");
            return;
        }
        hideVirtual = !show;
        emit DeviceSettingsChanged();
    }
    QStringList GetPlaybackApplications(QStringList &labels, QList<uint> &volumes, QList<bool> &muted)
    {
        ++playbackReads;
        labels = appLabels;
        volumes = appVolumes;
        muted = appMuted;
        if (holdPlayback) {
            holdPlayback = false;
            setDelayedReply(true);
            heldPlayback = message().createReply({appTokens, labels, QVariant::fromValue(volumes), QVariant::fromValue(muted)});
        }
        return appTokens;
    }
    void SetApplicationVolume(const QString &token, uint level)
    {
        actions << QStringLiteral("volume %1 %2").arg(token).arg(level);
    }
    void SetApplicationMuted(const QString &token, bool muted)
    {
        actions << QStringLiteral("mute %1 %2").arg(token).arg(muted);
        if (rejectWrites)
            sendErrorReply(QDBusError::Failed, "private diagnostic");
    }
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

    bool GetDecibels(double &gain)
    {
        gain = -18.06;
        if (holdDecibels) {
            setDelayedReply(true);
            heldDecibels = message().createReply(QVariantList{true, gain});
        }
        return true;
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
    void DeviceSettingsChanged();
    void DecibelsChanged(bool supported, double gain);
    void PlaybackApplicationsChanged();
    void OutputsChanged();
    void StateChanged(bool available, uint level, bool muted, bool feedback);
};

class MicrophoneHost final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Microphone1")

public:
    uint gain = 63;
    bool muted = true;
    QStringList tokens{"mic", "usb"};
    QStringList labels{"Microphone", "USB microphone"};
    QString selected = "mic";
    QStringList actions;
    bool holdInputs = false;
    bool holdSelection = false;
    QDBusMessage heldRead;
    QDBusMessage heldWrite;
    int reads = 0;

public slots:
    bool GetState(uint &level, bool &silent) const
    {
        level = gain;
        silent = muted;
        return true;
    }

    QList<QVariantMap> GetDeviceSettings() const { return {}; }
    QStringList GetInputs(QStringList &descriptions, QString &current)
    {
        ++reads;
        descriptions = labels;
        current = selected;
        if (holdInputs) {
            holdInputs = false;
            setDelayedReply(true);
            heldRead = message().createReply(QVariantList{tokens, labels, selected});
        }
        return tokens;
    }

    void SetGain(uint level) { actions << QStringLiteral("gain %1").arg(level); }
    void AdjustGain(int delta) { actions << QStringLiteral("adjust %1").arg(delta); }
    void SetMuted(bool silent) { actions << (silent ? "mute" : "unmute"); }
    void ToggleMute() { actions << "toggle"; }
    void SetDefaultInput(const QString &token)
    {
        actions << QStringLiteral("select %1").arg(token);
        if (holdSelection) {
            holdSelection = false;
            setDelayedReply(true);
            heldWrite = message().createErrorReply(QDBusError::Failed, "stale input");
        }
    }

signals:
    void InputsChanged();
    void StateChanged(bool available, uint gain, bool muted, bool feedback);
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
        qDBusRegisterMetaType<QList<QVariantMap>>();
        qDBusRegisterMetaType<QList<uint>>();
        qDBusRegisterMetaType<QList<bool>>();
        QVERIFY(first_.isConnected());
        QVERIFY(second_.isConnected());
        QCOMPARE(first_.interface()->activatableServiceNames().value(),
                 QStringList{"org.freedesktop.DBus"});
    }

    void cleanup()
    {
        for (auto *bus : {&first_, &second_}) {
            bus->unregisterObject(microphonePath);
            bus->unregisterObject(path);
            bus->unregisterService(service);
        }
        QTRY_VERIFY(first_.interface()->serviceOwner(service).value().isEmpty());
    }

    void audioSettingsOnlyReadWhileOpenAndReportConfirmedChanges()
    {
        AudioHost speaker;
        MicrophoneHost microphone;
        QVERIFY(first_.registerObject(microphonePath, &microphone, QDBusConnection::ExportAllContents));
        QVERIFY(publish(first_, speaker));
        AudioSettingsClient settings;
        AudioClient volume;
        QTRY_VERIFY(volume.available());
        QCOMPARE(speaker.settingsReads, 0);
        settings.setActive(true);
        QTRY_VERIFY(settings.available());
        QCOMPARE(settings.serverName(), QStringLiteral("PulseAudio"));
        QCOMPARE(settings.outputs().first().toMap().value("alias").toString(), QStringLiteral("Desk"));
        QVERIFY(!settings.monoAvailable());
        QVERIFY(!settings.setMonoEnabled(true));
        QVERIFY(settings.setShowVirtualDevices(false));
        QTRY_VERIFY(!settings.showVirtualDevices());
        speaker.rejectWrites = true;
        QVERIFY(settings.setShowVirtualDevices(true));
        QTRY_VERIFY(!settings.error().isEmpty());
        QVERIFY(!settings.error().contains("private diagnostic"));
        QVERIFY(!settings.showVirtualDevices());
        settings.setActive(false);
        const int reads = speaker.settingsReads;
        emit speaker.DeviceSettingsChanged();
        speaker.maximum = 145;
        speaker.tokens.clear();
        speaker.labels.clear();
        emit speaker.OutputsChanged();
        QTRY_COMPARE(volume.maximumVolume(), 145U);
        QTRY_VERIFY(volume.devices().isEmpty());
        QCOMPARE(volume.selectedDevice(), speaker.selected);
        QVERIFY(volume.setVolume(140));
        QVERIFY(!volume.setVolume(150));
        QTRY_COMPARE(speaker.actions, QStringList{"set 140"});
        QCOMPARE(speaker.settingsReads, reads);
    }

    void preciseGainTracksTheOwnerWithoutTriggeringOutputFeedback()
    {
        AudioHost host;
        host.holdDecibels = true;
        QVERIFY(publish(first_, host));
        AudioClient client;
        QSignalSpy feedback(&client, &AudioClient::feedbackRequested);
        QTRY_VERIFY(client.available());
        QTRY_COMPARE(host.heldDecibels.type(), QDBusMessage::ReplyMessage);
        QVERIFY(qIsNaN(client.decibels()));
        emit host.DecibelsChanged(true, -17.91);
        QTRY_COMPARE(client.decibels(), -17.91);
        QVERIFY(first_.send(host.heldDecibels));
        emit host.DecibelsChanged(true, -qInf());
        QTRY_COMPARE(client.decibels(), -qInf());
        emit host.DecibelsChanged(false, 0.0);
        QTRY_VERIFY(qIsNaN(client.decibels()));
        emit host.DecibelsChanged(true, 2.1);
        QTRY_COMPARE(client.decibels(), 2.1);
        QVERIFY(first_.unregisterService(service));
        QTRY_VERIFY(qIsNaN(client.decibels()));
        AudioHost replacement;
        QVERIFY(publish(second_, replacement));
        QTRY_COMPARE(client.decibels(), -18.06);
        emit host.DecibelsChanged(true, 42.0);
        emit replacement.StateChanged(true, 50, true, false);
        QTRY_VERIFY(client.muted());
        QCOMPARE(client.decibels(), -18.06);
        QCOMPARE(feedback.size(), 0);
    }

    void applicationMixerOwnsRowsForItsLifetime()
    {
        AudioHost speaker;
        QVERIFY(publish(first_, speaker));
        AudioClient output;
        QTRY_VERIFY(output.available());
        QCOMPARE(speaker.playbackReads, 0);
        {
            PlaybackClient mixer;
            QTRY_COMPARE(mixer.rowCount(), 2);
            const int volume = mixer.roleNames().key("volume");
            const int muted = mixer.roleNames().key("muted");
            const QPersistentModelIndex music(mixer.index(1));
            QCOMPARE(music.data(volume).toUInt(), 70U);
            mixer.setVolume("unknown", 12);
            mixer.setVolume("music", 101);
            mixer.setVolume("music", 29);
            QTRY_COMPARE(speaker.actions, QStringList{"volume music 29"});
            QCOMPARE(music.data(volume).toUInt(), 70U);
            speaker.appTokens.removeFirst();
            speaker.appLabels.removeFirst();
            speaker.appVolumes = {29};
            speaker.appMuted = {true};
            emit speaker.PlaybackApplicationsChanged();
            QTRY_COMPARE(mixer.rowCount(), 1);
            QCOMPARE(music.row(), 0);
            QCOMPARE(music.data(volume).toUInt(), 29U);
            QVERIFY(music.data(muted).toBool());
            speaker.rejectWrites = true;
            mixer.setMuted("music", false);
            QTRY_VERIFY(!mixer.error().isEmpty());
            QVERIFY(!mixer.error().contains("private diagnostic"));
            mixer.refresh();
            QTRY_VERIFY(mixer.error().isEmpty());
            speaker.appLabels = {"unsafe<text>"};
            emit speaker.PlaybackApplicationsChanged();
            QTRY_COMPARE(mixer.rowCount(), 0);
            QVERIFY(!music.isValid());
            QVERIFY(!mixer.error().isEmpty());
        }
        const int reads = speaker.playbackReads;
        emit speaker.PlaybackApplicationsChanged();
        emit speaker.StateChanged(true, 17, false, false);
        QTRY_COMPARE(output.volume(), 17U);
        QCOMPARE(speaker.playbackReads, reads);
    }

    void playbackSnapshotCannotRestoreAnOldOwnersRows()
    {
        AudioHost first;
        first.holdPlayback = true;
        QVERIFY(publish(first_, first));
        PlaybackClient mixer;
        QTRY_COMPARE(first.playbackReads, 1);
        QVERIFY(first_.unregisterService(service));
        QTRY_VERIFY(!mixer.loading() && !mixer.error().isEmpty());
        AudioHost second;
        second.appTokens = {"new"};
        second.appLabels = {"New player"};
        second.appVolumes = {7};
        second.appMuted = {false};
        QVERIFY(publish(second_, second));
        QTRY_COMPARE(mixer.rowCount(), 1);
        QVERIFY(first_.send(first.heldPlayback));
        emit first.PlaybackApplicationsChanged();
        second.appVolumes = {12};
        emit second.PlaybackApplicationsChanged();
        QTRY_COMPARE(mixer.index(0).data(mixer.roleNames().key("volume")).toUInt(), 12U);
        QCOMPARE(mixer.rowCount(), 1);
        mixer.setMuted("music", true);
        mixer.setMuted("new", true);
        QTRY_COMPARE(second.actions, QStringList{"mute new 1"});
        QVERIFY(first.actions.isEmpty());
    }

    void inputAndOutputAreIndependent()
    {
        AudioHost speaker;
        MicrophoneHost mic;
        QVERIFY(first_.registerObject(microphonePath, &mic, QDBusConnection::ExportAllContents));
        QVERIFY(publish(first_, speaker));
        AudioClient output;
        MicrophoneClient input;
        QSignalSpy osd(&output, &AudioClient::feedbackRequested);
        QSignalSpy micFeedback(&input, &MicrophoneClient::feedbackRequested);
        QTRY_COMPARE(input.selectedDevice(), mic.selected);
        QTRY_COMPARE(output.selectedDevice(), speaker.selected);
        QTRY_VERIFY(input.available() && output.available());
        QVERIFY(qIsNaN(input.decibels())); // Older endpoint without the optional readout.
        QCOMPARE(output.devices(), output.outputs());
        QCOMPARE(output.selectedDevice(), output.selectedOutput());
        QCOMPARE(input.devices().at(1).toMap().value("label").toString(), mic.labels.at(1));
        QCOMPARE(input.volume(), mic.gain);
        QVERIFY(input.muted());
        QCOMPARE(output.volume(), speaker.volume);
        QVERIFY(!output.muted());
        QVERIFY(!input.selectDevice("dock"));
        QVERIFY(input.deviceError().contains("microphone"));
        QVERIFY(output.deviceError().isEmpty());
        QVERIFY(!input.setVolume(101));
        QVERIFY(!input.adjustVolume(-101));
        QVERIFY(input.setVolume(71));
        QVERIFY(input.adjustVolume(5));
        QVERIFY(input.selectDevice("usb"));
        QVERIFY(input.devicePending());
        QVERIFY(!output.devicePending());
        QTRY_COMPARE(mic.actions, QStringList({"gain 71", "adjust 5", "select usb"}));
        QCOMPARE(input.selectedDevice(), QStringLiteral("mic"));
        QVERIFY(input.muted());
        QVERIFY(speaker.actions.isEmpty());
        QVERIFY(speaker.selections.isEmpty());

        mic.selected = "usb";
        emit mic.InputsChanged();
        emit mic.StateChanged(true, 114, true, true);
        QTRY_COMPARE(input.selectedDevice(), mic.selected);
        QTRY_COMPARE(input.volume(), 114U);
        QVERIFY(!input.devicePending());
        QVERIFY(input.deviceError().isEmpty());
        QVERIFY(input.muted());
        QCOMPARE(output.volume(), speaker.volume);
        QCOMPARE(osd.size(), 0);
        QCOMPARE(micFeedback.size(), 0);

        QVERIFY(input.setMuted(false));
        QVERIFY(input.toggleMute());
        QTRY_COMPARE(mic.actions.mid(3), QStringList({"unmute", "toggle"}));
        // Mute and gain do not change locally while the server is silent.
        QVERIFY(input.muted());
        QVERIFY(output.adjustVolume(-5));
        QVERIFY(output.selectDevice("dock"));
        QVERIFY(output.outputPending());
        QCOMPARE(output.devicePending(), output.outputPending());
        QTRY_COMPARE(speaker.actions, QStringList{"adjust -5"});
        QTRY_COMPARE(speaker.selections, QStringList{"dock"});
        QVERIFY(!input.devicePending());
        speaker.selected = "dock";
        emit speaker.OutputsChanged();
        emit speaker.StateChanged(true, 37, true, true);
        QTRY_COMPARE(output.selectedOutput(), speaker.selected);
        QTRY_COMPARE(osd.size(), 1);
        QCOMPARE(input.selectedDevice(), mic.selected);
        QCOMPARE(input.volume(), 114U);
        emit mic.StateChanged(false, 99, false, false);
        QTRY_VERIFY(!input.available());
        QVERIFY(!input.toggleMute());
        QVERIFY(output.available());
        QCOMPARE(output.volume(), 37U);
    }

    void oldMicrophoneOwnerCannotReviveADeviceOrASelection()
    {
        MicrophoneHost first;
        AudioHost speaker;
        QVERIFY(first_.registerObject(microphonePath, &first, QDBusConnection::ExportAllContents));
        QVERIFY(publish(first_, speaker));
        MicrophoneClient input;
        QTRY_COMPARE(input.selectedDevice(), first.selected);
        first.holdSelection = true;
        QVERIFY(input.selectDevice("usb"));
        QTRY_COMPARE(first.actions.size(), 1);
        first.holdInputs = true;
        input.refreshDevices();
        QTRY_COMPARE(first.reads, 2);

        QVERIFY(first_.unregisterService(service));
        QTRY_VERIFY(!input.devicePending());
        QVERIFY(!input.available());
        QVERIFY(input.devices().isEmpty());
        QVERIFY(!input.deviceError().isEmpty());

        MicrophoneHost replacement;
        replacement.tokens = {"new"};
        replacement.labels = {"External microphone"};
        replacement.selected = "new";
        replacement.gain = 12;
        AudioHost replacementSpeaker;
        QVERIFY(second_.registerObject(microphonePath, &replacement, QDBusConnection::ExportAllContents));
        QVERIFY(publish(second_, replacementSpeaker));
        QTRY_COMPARE(input.selectedDevice(), replacement.selected);
        QVERIFY(first_.send(first.heldRead));
        QVERIFY(first_.send(first.heldWrite));
        emit first.StateChanged(true, 81, false, true);
        emit first.InputsChanged();
        emit replacement.StateChanged(true, 13, true, false);
        QTRY_COMPARE(input.volume(), 13U);
        QCOMPARE(replacement.reads, 1);
        QCOMPARE(input.selectedDevice(), replacement.selected);
        QVERIFY(input.muted());
        QVERIFY(input.deviceError().isEmpty());
        QVERIFY(!input.selectDevice("usb"));
        QVERIFY(input.adjustVolume(5));
        QTRY_COMPARE(replacement.actions, QStringList{"adjust 5"});
        QCOMPARE(first.actions.size(), 1);
    }

    void missingInputInterfaceLeavesOutputUntouched()
    {
        AudioHost speaker;
        QVERIFY(publish(first_, speaker));
        AudioClient output;
        MicrophoneClient input;
        QTRY_COMPARE(output.selectedDevice(), speaker.selected);
        QTRY_VERIFY(!input.deviceError().isEmpty());
        QVERIFY(input.deviceError().contains("microphone"));
        QVERIFY(!input.available());
        QVERIFY(!input.toggleMute());
        QVERIFY(input.devices().isEmpty());
        QCOMPARE(output.deviceError(), output.outputError());
        QVERIFY(output.deviceError().isEmpty());
        QVERIFY(output.toggleMute());
        QTRY_COMPARE(speaker.actions, QStringList{"toggle"});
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
        QTest::newRow("bad selection") << one << label << QString("<invalid>");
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
