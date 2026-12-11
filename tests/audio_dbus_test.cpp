#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <csignal>
#include <memory>

namespace {
const QString service = QStringLiteral("org.hyprshelld.Audio1");
const QString path = QStringLiteral("/org/hyprshelld/Audio1");
const QString microphone = QStringLiteral("org.hyprshelld.Microphone1");
const QString microphonePath = QStringLiteral("/org/hyprshelld/Microphone1");

QDBusMessage request(const QString &method, const QVariantList &args = {}, bool input = false)
{
    auto call = QDBusMessage::createMethodCall(service, input ? microphonePath : path,
                                               input ? microphone : service, method);
    call.setAutoStartService(false);
    call.setArguments(args);
    return call;
}

void stop(QProcess &process)
{
    if (process.state() == QProcess::NotRunning)
        return;
    process.terminate();
    if (!process.waitForFinished(1000)) {
        process.kill();
        process.waitForFinished(1000);
    }
}

class Observer final : public QObject {
    Q_OBJECT
public:
    QList<QVariantList> states;
    QVariantList lastGain;
    int outputChanges = 0;
    QVariantList last() const { return states.isEmpty() ? QVariantList{} : states.last(); }

public slots:
    void gainChanged(bool supported, double gain) { lastGain = {supported, gain}; }
    void outputsChanged() { ++outputChanges; }

    void changed(bool available, uint level, bool muted, bool feedback)
    {
        states.append({available, level, muted, feedback});
    }
};
} // namespace

class AudioDbusTest final : public QObject {
    Q_OBJECT
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QProcess audio_, core_, policy_, pulse_;
    QProcessEnvironment env_;
    std::unique_ptr<QTemporaryDir> home_;
    Observer observer_, microphoneObserver_;

    QDBusMessage call(const QString &method, const QVariantList &args = {})
    {
        return bus_.call(request(method, args), QDBus::BlockWithGui, 5000);
    }

    QVariantList state() { return call("GetState").arguments(); }

    QDBusMessage micCall(const QString &method, const QVariantList &args = {})
    {
        return bus_.call(request(method, args, true), QDBus::BlockWithGui, 5000);
    }
    QVariantList micState() { return micCall("GetState").arguments(); }

    struct Devices {
        QStringList tokens;
        QStringList labels;
        QString selected;
        QString tokenFor(const QString &label) const { return tokens.value(labels.indexOf(label)); }
    };

    Devices devices(const QDBusMessage &reply)
    {
        const auto args = reply.arguments();
        return {args.value(0).toStringList(), args.value(1).toStringList(), args.value(2).toString()};
    }

    Devices outputs() { return devices(call("GetOutputs")); }
    Devices inputs() { return devices(micCall("GetInputs")); }

    bool start(QProcess &process, const QString &program, const QStringList &args = {})
    {
        process.setProcessEnvironment(env_);
        process.start(program, args);
        return process.waitForStarted(2000);
    }

    QByteArray run(const QString &program, const QStringList &args)
    {
        QProcess process;
        if (!start(process, program, args) || !process.waitForFinished(2000)
                || process.exitCode() != 0 || process.exitStatus() != QProcess::NormalExit) {
            stop(process);
            return "error";
        }
        return process.readAllStandardOutput().trimmed();
    }

    QByteArray pactl(const QStringList &args) { return run("/usr/bin/pactl", args); }

    void startPulse()
    {
        QVERIFY(start(pulse_, "/usr/bin/pipewire-pulse"));
        QTRY_VERIFY_WITH_TIMEOUT(pactl({"info"}).contains("Server Name:"), 4000);
    }

    void startGraph()
    {
        QVERIFY(start(core_, "/usr/bin/pipewire"));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(home_->filePath("pipewire-0")), 3000);
        // The policy-only profile never starts ALSA, camera or Bluetooth monitors.
        QVERIFY(start(policy_, "/usr/bin/wireplumber", {"--profile=policy"}));
        startPulse();
        QVERIFY(pactl({"list", "short", "sinks"}).isEmpty());
    }

    void addSink(const QString &name, const QString &description = {})
    {
        QStringList args = {"load-module", "module-null-sink", "sink_name=" + name};
        if (!description.isEmpty())
            args << "sink_properties=device.description=" + description;
        bool ok = false;
        pactl(args).toUInt(&ok);
        QVERIFY(ok);
        QTRY_VERIFY(pactl({"list", "short", "sinks"}).contains(name.toUtf8()));
        QTRY_VERIFY2(state().value(0).toBool(),
                     "Default sink: " + pactl({"get-default-sink"}) + "\n" + pactl({"list", "short", "sinks"}));
    }

    void addInput(const QString &name, const QString &description)
    {
        const auto node = QStringLiteral("{ factory.name = support.null-audio-sink node.name = %1 "
            "node.description = \"%2\" media.class = Audio/Source object.linger = true audio.position = [ FL FR ] }")
            .arg(name, description);
        QCOMPARE(run("/usr/bin/pw-cli", {"create-node", "adapter", node}), "");
        QTRY_VERIFY(inputs().labels.contains(description));
    }

private slots:
    void initTestCase()
    {
        QVERIFY(bus_.isConnected());
        // Refuse an existing desktop bus even if the test is invoked by hand.
        const auto services = bus_.interface()->registeredServiceNames();
        QVERIFY(services.isValid());
        for (const auto &name : services.value())
            QVERIFY(name == "org.freedesktop.DBus" || name == bus_.baseService());
        QVERIFY(bus_.connect(service, path, service, "StateChanged", &observer_,
                             SLOT(changed(bool,uint,bool,bool))));
        QVERIFY(bus_.connect(service, path, service, "DecibelsChanged", &observer_, SLOT(gainChanged(bool,double))));
        QVERIFY(bus_.connect(service, path, service, "OutputsChanged", &observer_, SLOT(outputsChanged())));
        QVERIFY(bus_.connect(service, microphonePath, microphone, "StateChanged", &microphoneObserver_,
                             SLOT(changed(bool,uint,bool,bool))));
        QVERIFY(bus_.connect(service, microphonePath, microphone, "InputsChanged", &microphoneObserver_,
                             SLOT(outputsChanged())));
    }

    void init()
    {
        observer_.states.clear();
        observer_.lastGain.clear();
        observer_.outputChanges = 0;
        microphoneObserver_.states.clear();
        microphoneObserver_.outputChanges = 0;
        home_ = std::make_unique<QTemporaryDir>("/tmp/hyprshelld-audio-XXXXXX");
        QVERIFY(home_->isValid());
        // Every process sees only the fixture's sockets and a fresh configuration.
        env_ = QProcessEnvironment();
        env_.insert("PATH", "/usr/bin");
        env_.insert("LC_ALL", "C");
        env_.insert("HOME", home_->path());
        env_.insert("DBUS_SESSION_BUS_ADDRESS", qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS"));
        env_.insert("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=" + home_->filePath("no-system-bus"));
        env_.insert("XDG_RUNTIME_DIR", home_->path());
        env_.insert("PIPEWIRE_RUNTIME_DIR", home_->path());
        env_.insert("PULSE_SERVER", "unix:" + home_->filePath("pulse/native"));
        const auto conf = home_->filePath(".config/pipewire/pipewire-pulse.conf.d");
        QVERIFY(QDir().mkpath(conf));
        QFile fragment(conf + "/test.conf");
        QVERIFY(fragment.open(QIODevice::WriteOnly));
        QVERIFY(fragment.write("pulse.properties = { pulse.cmd.always-sink = false }\n") > 0);
        fragment.close();

        QVERIFY(start(audio_, HYPRSHELLD_AUDIOD_EXECUTABLE));
        QTRY_VERIFY_WITH_TIMEOUT(bus_.interface()->isServiceRegistered(service).value(), 3000);
        QCOMPARE(state(), QVariantList({false, 0U, false}));
        QCOMPARE(micState(), QVariantList({false, 0U, false}));
    }

    void cleanup()
    {
        stop(audio_);
        stop(pulse_);
        stop(policy_);
        stop(core_);
        home_.reset();
    }

    void rejectsInvalidAndUnavailableWrites()
    {
        QCOMPARE(call("GetState").signature(), "bub");
        QCOMPARE(call("GetOutputs").signature(), "asass");
        QVERIFY(outputs().tokens.isEmpty());
        QVERIFY(outputs().labels.isEmpty());
        QVERIFY(outputs().selected.isEmpty());
        QCOMPARE(call("SetDefaultOutput", {QString()}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(call("SetVolume", {101U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        for (int delta : {-101, 0, 101})
            QCOMPARE(call("AdjustVolume", {delta}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(call("SetVolume", {70U}).errorName(), "org.freedesktop.DBus.Error.Failed");
        QCOMPARE(call("AdjustVolume", {-5}).errorName(), "org.freedesktop.DBus.Error.Failed");
        QCOMPARE(call("SetMuted", {true}).errorName(), "org.freedesktop.DBus.Error.Failed");
        QCOMPARE(call("ToggleMute").errorName(), "org.freedesktop.DBus.Error.Failed");
        QVERIFY(observer_.states.isEmpty());
        QCOMPARE(micCall("GetState").signature(), "bub");
        QCOMPARE(micCall("GetInputs").signature(), "asass");
        QCOMPARE(micCall("SetGain", {101U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        for (int delta : {-101, 0, 101})
            QCOMPARE(micCall("AdjustGain", {delta}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(micCall("SetMuted", {false}).errorName(), "org.freedesktop.DBus.Error.Failed");
        QCOMPARE(micCall("ToggleMute").errorName(), "org.freedesktop.DBus.Error.Failed");
        QVERIFY(!bus_.interface()->isServiceRegistered(microphone).value());
    }

    void preciseGainUsesTheLoudestChannelBeforeMute()
    {
        QCOMPARE(call("GetDecibels").arguments(), QVariantList({false, 0.0}));
        startGraph();
        addSink("speakers");
        addInput("desk", "Desk microphone");
        QCOMPARE(pactl({"set-source-volume", "desk", "50%"}), "");
        QTRY_COMPARE(micState().at(1).toUInt(), 50U);
        const auto microphoneGain = micCall("GetDecibels").arguments();
        QCOMPARE(microphoneGain.at(0).toBool(), true);
        QVERIFY(qAbs(microphoneGain.at(1).toDouble() + 18.0618) < 0.02);
        QCOMPARE(pactl({"set-source-mute", "desk", "1"}), "");
        QTRY_COMPARE(micState().at(2).toBool(), true);
        QCOMPARE(micCall("GetDecibels").arguments(), microphoneGain);
        QCOMPARE(pactl({"set-sink-volume", "speakers", "26214", "32896"}), "");
        QTRY_COMPARE(state().at(1).toUInt(), 50U);
        const auto gain = call("GetDecibels").arguments();
        QCOMPARE(gain.at(0).toBool(), true);
        QVERIFY(qAbs(gain.at(1).toDouble() + 17.9602) < 0.02);
        QTRY_COMPARE(observer_.lastGain, gain);
        QCOMPARE(pactl({"set-sink-volume", "speakers", "32768"}), "");
        QTRY_VERIFY(qAbs(call("GetDecibels").arguments().at(1).toDouble() + 18.0618) < 0.02);
        QTRY_COMPARE(observer_.lastGain, call("GetDecibels").arguments());
        QCOMPARE(state().at(1).toUInt(), 50U);
        QCOMPARE(pactl({"set-sink-volume", "speakers", "120%"}), "");
        QTRY_VERIFY(call("GetDecibels").arguments().at(1).toDouble() > 4.7);
        QCOMPARE(pactl({"set-source-volume", "desk", "0%"}), "");
        QTRY_COMPARE(micCall("GetDecibels").arguments(), QVariantList({true, -qInf()}));
        QVERIFY(pactl({"list", "short", "source-outputs"}).isEmpty());
    }

    void filtersMonitorsAndIsolatesInputControls()
    {
        startGraph();
        addSink("speakers");
        QVERIFY(pactl({"list", "short", "sources"}).contains("speakers.monitor"));
        QVERIFY(inputs().tokens.isEmpty());
        QVERIFY(!micState().value(0).toBool());
        QCOMPARE(micCall("SetDefaultInput", {outputs().selected}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        addInput("desk", "Desk microphone");
        QCOMPARE(inputs().labels, QStringList{"Desk microphone"});
        QTRY_COMPARE(microphoneObserver_.last(), QVariantList({true, 100U, false, false}));
        QCOMPARE(call("SetDefaultOutput", {inputs().selected}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QVERIFY(!inputs().tokens.contains("desk"));
        QCOMPARE(micCall("SetDefaultInput", {"speakers.monitor"}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        const auto desk = inputs().selected;
        QCOMPARE(pactl({"set-default-source", "speakers.monitor"}), "");
        QTRY_VERIFY(inputs().selected.isEmpty());
        QVERIFY(!micState().value(0).toBool());
        QCOMPARE(inputs().tokenFor("Desk microphone"), desk);
        QCOMPARE(micCall("SetGain", {10U}).errorName(), "org.freedesktop.DBus.Error.Failed");
        QCOMPARE(micCall("SetDefaultInput", {desk}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(inputs().selected, desk);
        observer_.states.clear();
        QCOMPARE(pactl({"set-source-mute", "desk", "1"}), "");
        QCOMPARE(pactl({"set-source-volume", "desk", "30%", "15%"}), "");
        QTRY_COMPARE(microphoneObserver_.last(), QVariantList({true, 30U, true, true}));
        QCOMPARE(micCall("SetGain", {60U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(micState(), QVariantList({true, 60U, true}));
        QVERIFY(pactl({"get-source-volume", "desk"}).contains("30%"));
        QCOMPARE(pactl({"set-source-volume", "desk", "120%"}), "");
        QTRY_COMPARE(micState(), QVariantList({true, 120U, true}));
        QCOMPARE(micCall("AdjustGain", {-5}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(micState(), QVariantList({true, 100U, true}));
        QVERIFY(observer_.states.isEmpty());
        QCOMPARE(state(), QVariantList({true, 100U, false}));
        QCOMPARE(pactl({"unload-module", "module-null-sink"}), "");
        QTRY_VERIFY(!state().value(0).toBool());
        QCOMPARE(micCall("ToggleMute").type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(micState(), QVariantList({true, 100U, false}));
        QVERIFY(pactl({"list", "short", "source-outputs"}).isEmpty());
    }

    void selectingFromMutedMicrophoneMutesDestinationBeforeRouting()
    {
        startGraph();
        addInput("one", "Desk");
        addInput("two", "Headset");
        QCOMPARE(pactl({"set-default-source", "one"}), "");
        const auto headset = inputs().tokenFor("Headset");
        const auto desk = inputs().tokenFor("Desk");
        QTRY_COMPARE(inputs().selected, desk);
        QCOMPARE(micCall("SetMuted", {true}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(micState(), QVariantList({true, 100U, true}));
        QCOMPARE(pactl({"set-source-volume", "two", "45%"}), "");
        QCOMPARE(pactl({"get-source-mute", "two"}), "Mute: no");
        const auto before = pactl({"get-default-source"});
        QCOMPARE(before, "one");
        const auto sources = pactl({"list", "short", "sources"}).split('\n');
        QByteArray index;
        for (const auto &source : sources) {
            if (source.split('\t').value(1) == "two")
                index = source.split('\t').value(0);
        }
        QVERIFY(!index.isEmpty());
        QProcess subscription;
        QVERIFY(start(subscription, "/usr/bin/pactl", {"subscribe"}));
        const auto pid = "application.process.id = \"" + QByteArray::number(subscription.processId()) + '"';
        QTRY_VERIFY(pactl({"list", "clients"}).contains(pid));
        microphoneObserver_.states.clear();
        QCOMPARE(micCall("SetDefaultInput", {headset}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(inputs().selected, headset);
        QTRY_COMPARE(microphoneObserver_.last(), QVariantList({true, 45U, true, false}));
        for (const auto &sample : std::as_const(microphoneObserver_.states))
            QVERIFY(sample.value(2).toBool() && !sample.value(3).toBool());
        QCOMPARE(pactl({"get-default-source"}), "two");
        QCOMPARE(pactl({"get-source-mute", "two"}), "Mute: yes");
        QCOMPARE(pactl({"get-source-mute", "one"}), "Mute: yes");
        QByteArray events;
        QTRY_VERIFY((events += subscription.readAllStandardOutput()).contains("Event 'change' on server"));
        const auto protectiveMute = events.indexOf("Event 'change' on source #" + index + '\n');
        QVERIFY2(protectiveMute >= 0 && protectiveMute < events.indexOf("Event 'change' on server"), events);
        stop(subscription);

        // Choose a previously muted destination from a live microphone.
        QCOMPARE(micCall("SetMuted", {false}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(micState(), QVariantList({true, 45U, false}));
        QCOMPARE(micCall("SetDefaultInput", {desk}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(micState(), QVariantList({true, 100U, true}));
        QCOMPARE(pactl({"get-source-mute", "one"}), "Mute: yes");
        QCOMPARE(pactl({"get-source-mute", "two"}), "Mute: no");
        QVERIFY(pactl({"list", "short", "source-outputs"}).isEmpty());
    }

    void rejectsInputWritesBoundToThePreviousDefault()
    {
        startGraph();
        addInput("first", "Desk");
        addInput("second", "Headset");
        QCOMPARE(pactl({"set-default-source", "first"}), "");
        const auto desk = inputs().tokenFor("Desk");
        const auto headset = inputs().tokenFor("Headset");
        QTRY_COMPARE(inputs().selected, desk);
        QCOMPARE(micCall("SetMuted", {true}).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY(micState().value(2).toBool());
        QVERIFY(pulse_.processId() > 1);
        QCOMPARE(::kill(pid_t(pulse_.processId()), SIGSTOP), 0);
        QDBusPendingReply<> select = bus_.asyncCall(request("SetDefaultInput", {headset}, true));
        QDBusPendingReply<> unmute = bus_.asyncCall(request("ToggleMute", {}, true));
        QDBusPendingReply<> gain = bus_.asyncCall(request("SetGain", {17U}, true));
        QCOMPARE(inputs().selected, desk);
        QCOMPARE(::kill(pid_t(pulse_.processId()), SIGCONT), 0);
        QTRY_VERIFY(select.isFinished() && unmute.isFinished() && gain.isFinished());
        QVERIFY(!select.isError());
        QVERIFY(unmute.isError() && gain.isError());
        QCOMPARE(inputs().selected, headset);
        QCOMPARE(micState(), QVariantList({true, 100U, true}));
        for (const auto &name : {"first", "second"}) {
            QCOMPARE(pactl({"get-source-mute", name}), "Mute: yes");
            QVERIFY(pactl({"get-source-volume", name}).contains("100%"));
        }
    }

    void retiresInputTokensAndRecoversWithoutUnmuting()
    {
        startGraph();
        addInput("private-mic", "Studio");
        const auto retired = inputs().tokenFor("Studio");
        QCOMPARE(run("/usr/bin/pw-cli", {"destroy", "private-mic"}), "");
        QTRY_VERIFY(inputs().tokens.isEmpty());
        QTRY_COMPARE(microphoneObserver_.last(), QVariantList({false, 0U, false, false}));
        addInput("private-mic", "Studio");
        const auto replacement = inputs().tokenFor("Studio");
        QVERIFY(!replacement.isEmpty() && replacement != retired);
        QCOMPARE(micCall("SetDefaultInput", {retired}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QTRY_COMPARE(inputs().selected, replacement);
        QCOMPARE(micCall("SetGain", {75U}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(micCall("SetMuted", {true}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(micState(), QVariantList({true, 75U, true}));
        stop(pulse_);
        QTRY_VERIFY(inputs().tokens.isEmpty());
        QCOMPARE(micCall("ToggleMute").errorName(), "org.freedesktop.DBus.Error.Failed");
        startPulse();
        QTRY_COMPARE(micState(), QVariantList({true, 75U, true}));
        QTRY_COMPARE(microphoneObserver_.last(), QVariantList({true, 75U, true, false}));
        QVERIFY(!inputs().tokens.contains(replacement));
        QCOMPARE(pactl({"get-source-mute", "private-mic"}), "Mute: yes");
        QVERIFY(pactl({"list", "short", "source-outputs"}).isEmpty());
    }

    void selectsOnlyLiveOutputsAndFollowsExternalPolicy()
    {
        startGraph();
        addSink("pw-first", "Speakers");
        const auto speakers = outputs().selected;
        QVERIFY(!QUuid(speakers).isNull());
        QCOMPARE(outputs().tokenFor("Speakers"), speakers);
        addSink("pw-second", "Headphones");
        QTRY_COMPARE(outputs().labels.size(), 2);
        const auto headphones = outputs().tokenFor("Headphones");
        QVERIFY(!QUuid(headphones).isNull());
        QVERIFY(speakers != headphones);
        QCOMPARE(outputs().tokenFor("Speakers"), speakers);
        QCOMPARE(pactl({"set-default-sink", "pw-first"}), "");
        QTRY_COMPARE(outputs().selected, speakers);
        QCOMPARE(pactl({"set-sink-volume", "pw-second", "31%"}), "");
        QCOMPARE(pactl({"set-sink-mute", "pw-second", "1"}), "");
        QCOMPARE(call("SetDefaultOutput", {"pw-second"}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(call("SetDefaultOutput", {"Headphones"}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(pactl({"get-default-sink"}), "pw-first");

        observer_.states.clear();
        const auto beforeSwitch = observer_.outputChanges;
        QCOMPARE(call("SetDefaultOutput", {headphones}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(pactl({"get-default-sink"}), "pw-second");
        QTRY_COMPARE(outputs().selected, headphones);
        QTRY_VERIFY(observer_.outputChanges > beforeSwitch);
        QTRY_COMPARE(observer_.last(), QVariantList({true, 31U, true, false}));
        const auto afterSwitch = observer_.outputChanges;
        QCOMPARE(call("SetVolume", {45U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(observer_.last(), QVariantList({true, 45U, true, true}));
        QCOMPARE(observer_.outputChanges, afterSwitch);
        QVERIFY(pactl({"get-sink-volume", "pw-first"}).contains("100%"));

        QCOMPARE(pactl({"set-default-sink", "pw-first"}), "");
        QTRY_COMPARE(outputs().selected, speakers);
        QTRY_COMPARE(observer_.last(), QVariantList({true, 100U, false, false}));
        QTRY_VERIFY(observer_.outputChanges > afterSwitch);
    }

    void sanitizesAndDistinguishesOutputLabels()
    {
        startGraph();
        addSink("private-device-name");
        addSink("other-device", QString(110, 'A'));
        addSink("duplicate", QString(110, 'A'));
        addSink("untrusted", QStringLiteral("Desk\u202e<speaker>"));
        QTRY_COMPARE(outputs().tokens.size(), 4);
        const auto labels = outputs().labels;
        QCOMPARE(labels.size(), 4);
        QVERIFY(!labels.join(' ').contains("private-device-name"));
        QVERIFY(labels.contains(QString(96, 'A')));
        QVERIFY(labels.contains(QString(92, 'A') + " (2)"));
        QVERIFY(labels.contains("Desk speaker"));
    }

    void queuedChangesStayBoundToTheOriginalOutput()
    {
        startGraph();
        addSink("source1", "First");
        addSink("source2", "Second");
        QCOMPARE(pactl({"set-default-sink", "source1"}), "");
        QTRY_COMPARE(outputs().labels.size(), 2);
        const auto first = outputs().tokenFor("First");
        const auto second = outputs().tokenFor("Second");
        QTRY_COMPARE(outputs().selected, first);
        QVERIFY(pulse_.processId() > 1);
        QCOMPARE(::kill(pid_t(pulse_.processId()), SIGSTOP), 0);
        QDBusPendingReply<> select = bus_.asyncCall(request("SetDefaultOutput", {second}));
        QDBusPendingReply<> adjust = bus_.asyncCall(request("AdjustVolume", {-20}));
        QDBusPendingReply<> mute = bus_.asyncCall(request("ToggleMute"));
        // This round-trip also ensures that audiod has processed all three
        // requests while the server cannot confirm a change of route.
        QCOMPARE(outputs().selected, first);
        QVERIFY(!select.isFinished());
        QCOMPARE(::kill(pid_t(pulse_.processId()), SIGCONT), 0);
        QTRY_VERIFY(select.isFinished() && adjust.isFinished() && mute.isFinished());
        QVERIFY(!select.isError());
        QTRY_COMPARE(outputs().selected, second);
        QVERIFY(adjust.isError());
        QVERIFY(mute.isError());
        QCOMPARE(state(), QVariantList({true, 100U, false}));
        for (const auto &sink : {"source1", "source2"}) {
            QVERIFY(pactl({"get-sink-volume", sink}).contains("100%"));
            QCOMPARE(pactl({"get-sink-mute", sink}), "Mute: no");
        }
    }

    void stalledSelectionFailsWithoutReplayingQueuedChanges()
    {
        startGraph();
        addSink("stable", "Speakers");
        addSink("target", "Headphones");
        QCOMPARE(pactl({"set-default-sink", "stable"}), "");
        QTRY_COMPARE(outputs().labels.size(), 2);
        QTRY_COMPARE(outputs().selected, outputs().tokenFor("Speakers"));
        const auto target = outputs().tokenFor("Headphones");
        QVERIFY(!target.isEmpty());
        QVERIFY(pulse_.processId() > 1);
        QCOMPARE(::kill(pid_t(pulse_.processId()), SIGSTOP), 0);
        QDBusPendingReply<> select = bus_.asyncCall(request("SetDefaultOutput", {target}), 3000);
        QDBusPendingReply<> volume = bus_.asyncCall(request("SetVolume", {17U}), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(select.isFinished() && volume.isFinished(), 2600);
        QCOMPARE(select.error().type(), QDBusError::Failed);
        QCOMPARE(volume.error().type(), QDBusError::Failed);
        QVERIFY(outputs().selected.isEmpty());
        QCOMPARE(::kill(pid_t(pulse_.processId()), SIGCONT), 0);
        QTRY_COMPARE(state(), QVariantList({true, 100U, false}));
        QCOMPARE(pactl({"get-default-sink"}), "stable");
        QVERIFY(pactl({"get-sink-volume", "target"}).contains("100%"));
        QVERIFY(!outputs().tokens.contains(target));
    }

    void observesExternalChangesAndPreservesBalance()
    {
        startGraph();
        addSink("left");
        QTRY_COMPARE(observer_.states.size(), 1);
        QCOMPARE(observer_.states.first(), QVariantList({true, 100U, false, false}));
        QCOMPARE(pactl({"set-sink-volume", "left", "60%", "30%"}), "");
        QTRY_COMPARE(state(), QVariantList({true, 60U, false}));
        QTRY_COMPARE(observer_.last(), QVariantList({true, 60U, false, true}));
        QCOMPARE(call("SetVolume", {80U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 80U, false}));
        const auto levels = pactl({"get-sink-volume", "left"});
        QVERIFY2(levels.contains("80%") && levels.contains("40%"), levels);
        QCOMPARE(call("SetVolume", {0U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 0U, false}));
        QCOMPARE(call("SetVolume", {80U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 80U, false}));
        QVERIFY(pactl({"get-sink-volume", "left"}).contains("40%"));
        QCOMPARE(pactl({"set-sink-mute", "left", "1"}), "");
        QTRY_COMPARE(state(), QVariantList({true, 80U, true}));
        QTRY_COMPARE(observer_.last(), QVariantList({true, 80U, true, true}));
        QCOMPARE(call("AdjustVolume", {-10}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 70U, true}));
        QCOMPARE(call("ToggleMute").type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(pactl({"get-sink-mute", "left"}), "Mute: no");
        QCOMPARE(call("SetMuted", {true}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(pactl({"get-sink-mute", "left"}), "Mute: yes");
        QTRY_COMPARE(state(), QVariantList({true, 70U, true}));
    }

    void repeatedKeysAndExternalBoost()
    {
        startGraph();
        addSink("keys");
        QCOMPARE(call("SetVolume", {0U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 0U, false}));
        QList<QDBusPendingReply<>> replies;
        for (int i = 0; i < 10; ++i)
            replies.append(bus_.asyncCall(request("AdjustVolume", {5})));
        for (auto &reply : replies) {
            reply.waitForFinished();
            QVERIFY(!reply.isError());
        }
        QTRY_COMPARE(state(), QVariantList({true, 50U, false}));
        QCOMPARE(call("AdjustVolume", {100}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 100U, false}));
        QCOMPARE(pactl({"set-sink-volume", "keys", "135%"}), "");
        QTRY_COMPARE(state(), QVariantList({true, 135U, false}));
        QCOMPARE(call("AdjustVolume", {5}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(state(), QVariantList({true, 135U, false}));
        QCOMPARE(call("AdjustVolume", {-5}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 100U, false}));
    }

    void followsTheDefaultWithoutFeedbackOnSwitch()
    {
        startGraph();
        addSink("first");
        addSink("second");
        QCOMPARE(pactl({"set-default-sink", "first"}), "");
        QCOMPARE(pactl({"set-sink-volume", "first", "45%"}), "");
        QCOMPARE(pactl({"set-sink-volume", "second", "25%"}), "");
        QTRY_COMPARE(state(), QVariantList({true, 45U, false}));
        observer_.states.clear();
        QCOMPARE(pactl({"set-default-sink", "second"}), "");
        QTRY_COMPARE(state(), QVariantList({true, 25U, false}));
        QTRY_VERIFY(!observer_.states.isEmpty());
        QCOMPARE(observer_.last(), QVariantList({true, 25U, false, false}));
        QCOMPARE(call("SetVolume", {67U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 67U, false}));
        QVERIFY(pactl({"get-sink-volume", "first"}).contains("45%"));
        QVERIFY(pactl({"get-sink-volume", "second"}).contains("67%"));
    }

    void clearsWhenTheLastOutputIsRemoved()
    {
        startGraph();
        addSink("removable");
        const auto retired = outputs().selected;
        QVERIFY(!retired.isEmpty());
        QCOMPARE(pactl({"unload-module", "module-null-sink"}), "");
        QTRY_COMPARE(state(), QVariantList({false, 0U, false}));
        QVERIFY(outputs().tokens.isEmpty());
        QVERIFY(outputs().selected.isEmpty());
        QTRY_VERIFY(!observer_.states.isEmpty());
        QCOMPARE(observer_.last(), QVariantList({false, 0U, false, false}));
        QCOMPARE(call("ToggleMute").errorName(), "org.freedesktop.DBus.Error.Failed");
        addSink("removable");
        QVERIFY(outputs().selected != retired);
        QCOMPARE(call("SetDefaultOutput", {retired}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QTRY_COMPARE(observer_.last(), QVariantList({true, 100U, false, false}));
    }

    void recoversAfterBackendLossWithoutReplayingWrites()
    {
        startGraph();
        addSink("old");
        const auto retired = outputs().selected;
        QVERIFY(!retired.isEmpty());
        const auto owner = bus_.interface()->serviceOwner(service).value();
        QVERIFY(pulse_.processId() > 1);
        QCOMPARE(::kill(pid_t(pulse_.processId()), SIGSTOP), 0);
        QDBusPendingReply<> write = bus_.asyncCall(request("SetVolume", {42U}), 5000);
        QTest::qWait(100);
        pulse_.kill();
        QVERIFY(pulse_.waitForFinished(2000));
        QTRY_VERIFY(write.isFinished());
        QVERIFY(write.isError());
        QTRY_COMPARE(state(), QVariantList({false, 0U, false}));
        QVERIFY(outputs().tokens.isEmpty());
        QTRY_COMPARE(observer_.last(), QVariantList({false, 0U, false, false}));
        startPulse();
        addSink("old");
        QVERIFY(outputs().selected != retired);
        QCOMPARE(call("SetDefaultOutput", {retired}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QTRY_COMPARE(state(), QVariantList({true, 100U, false}));
        QTRY_COMPARE(observer_.last(), QVariantList({true, 100U, false, false}));
        QCOMPARE(bus_.interface()->serviceOwner(service).value(), owner);
        QCOMPARE(call("ToggleMute").type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 100U, true}));
    }
};

QTEST_GUILESS_MAIN(AudioDbusTest)
#include "audio_dbus_test.moc"
