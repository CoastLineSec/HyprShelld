#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QDBusMessage>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <csignal>
#include <memory>
#include <unistd.h>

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
    int playbackChanges = 0;
    QVariantList last() const { return states.isEmpty() ? QVariantList{} : states.last(); }

public slots:
    void gainChanged(bool supported, double gain) { lastGain = {supported, gain}; }
    void playbackChanged() { ++playbackChanges; }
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

    QList<QVariantMap> settings(bool input = false)
    {
        const QDBusPendingReply<QList<QVariantMap>> reply = input ? micCall("GetDeviceSettings") : call("GetDeviceSettings");
        return reply.isError() ? QList<QVariantMap>{} : reply.value();
    }

    struct Playback {
        QStringList tokens, labels;
        QList<uint> levels;
        QList<bool> muted;
    };

    Playback playback()
    {
        const QDBusPendingReply<QStringList, QStringList, QList<uint>, QList<bool>> reply = call("GetPlaybackApplications");
        if (reply.isError())
            return {};
        return {reply.argumentAt<0>(), reply.argumentAt<1>(), reply.argumentAt<2>(), reply.argumentAt<3>()};
    }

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

    QString streamIndex(const QString &title)
    {
        const auto streams = QJsonDocument::fromJson(pactl({"-f", "json", "list", "sink-inputs"})).array();
        for (const auto &stream : streams)
            if (stream.toObject().value("properties").toObject().value("media.name").toString() == title)
                return QString::number(stream.toObject().value("index").toInt());
        return {};
    }

    void play(QProcess &player, const QString &app, const QString &label, const QString &title, int volume = 65536)
    {
        QStringList args{"--playback", "--raw", "--channels=2", "--device=speakers",
                         "--client-name=" + label, "--stream-name=" + title, "--volume=" + QString::number(volume)};
        if (!app.isEmpty())
            args << "--property=application.id=" + app;
        args << "/dev/zero";
        QVERIFY(start(player, "/usr/bin/pacat", args));
        QTRY_VERIFY(!streamIndex(title).isEmpty());
    }

    QList<int> streamLevels(const QString &index)
    {
        const auto streams = QJsonDocument::fromJson(pactl({"-f", "json", "list", "sink-inputs"})).array();
        for (const auto &entry : streams) {
            const auto stream = entry.toObject();
            if (stream.value("index").toInt() == index.toInt()) {
                const auto volume = stream.value("volume").toObject();
                return {volume.value("front-left").toObject().value("value").toInt(),
                        volume.value("front-right").toObject().value("value").toInt()};
            }
        }
        return {};
    }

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
        qDBusRegisterMetaType<QList<QVariantMap>>();
        qDBusRegisterMetaType<QList<uint>>();
        qDBusRegisterMetaType<QList<bool>>();
        QVERIFY(bus_.isConnected());
        // Refuse an existing desktop bus even if the test is invoked by hand.
        const auto services = bus_.interface()->registeredServiceNames();
        QVERIFY(services.isValid());
        for (const auto &name : services.value())
            QVERIFY(name == "org.freedesktop.DBus" || name == bus_.baseService());
        QVERIFY(bus_.connect(service, path, service, "StateChanged", &observer_,
                             SLOT(changed(bool,uint,bool,bool))));
        QVERIFY(bus_.connect(service, path, service, "PlaybackApplicationsChanged", &observer_, SLOT(playbackChanged())));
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

    void playbackGroupsPreserveStreamBalanceMuteAndSpeakerState()
    {
        QCOMPARE(call("GetPlaybackApplications").signature(), "asasauab");
        QVERIFY(playback().tokens.isEmpty());
        startGraph();
        addSink("speakers");
        addInput("fixture-source", "Private microphone");
        QProcess first, second, other;
        const auto cleanup = qScopeGuard([&] { stop(other); stop(second); stop(first); });
        play(first, "org.example.Player", "Player", "Secret movie");
        play(second, "org.example.Player", "Player", "Confidential track");
        play(other, "org.example.Other", "Other", "Private conversation");
        QTRY_COMPARE(playback().labels, QStringList({"Other", "Player"}));
        const auto group = playback().tokens.at(1);
        QVERIFY(!QUuid::fromString(group).isNull());
        const auto a = streamIndex("Secret movie");
        const auto b = streamIndex("Confidential track");
        const auto c = streamIndex("Private conversation");
        const auto otherLevels = streamLevels(c);
        const auto speaker = state();
        const auto mic = micState();
        QCOMPARE(pactl({"set-sink-input-volume", a, "32768", "16384"}), "");
        QCOMPARE(pactl({"set-sink-input-volume", b, "16384", "8192"}), "");
        QCOMPARE(pactl({"set-sink-input-mute", a, "1"}), "");
        QTRY_COMPARE(playback().levels.value(1), 50U);
        QCOMPARE(playback().muted, QList<bool>({false, false}));
        QCOMPARE(call("SetApplicationVolume", {group, 101U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(call("SetApplicationVolume", {group, 0U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(streamLevels(a), QList<int>({0, 0}));
        QTRY_COMPARE(streamLevels(b), QList<int>({0, 0}));
        const auto changes = observer_.playbackChanges;
        QCOMPARE(call("SetApplicationVolume", {group, 100U}).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY(observer_.playbackChanges > changes);
        QTRY_COMPARE(streamLevels(a), QList<int>({65536, 32768}));
        QTRY_COMPARE(streamLevels(b), QList<int>({32768, 16384}));
        QCOMPARE(pactl({"set-sink-input-mute", b, "1"}), "");
        QTRY_COMPARE(playback().muted, QList<bool>({false, true})); // Gain edits kept the first stream muted.
        QCOMPARE(call("SetApplicationMuted", {group, false}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(playback().muted, QList<bool>({false, false}));
        QCOMPARE(call("SetApplicationMuted", {group, true}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(playback().muted, QList<bool>({false, true}));
        QCOMPARE(pactl({"set-sink-input-volume", a, "0%"}), "");
        QCOMPARE(pactl({"set-sink-input-volume", b, "81920", "40960"}), "");
        QTRY_COMPARE(playback().levels.value(1), 125U);
        QCOMPARE(call("SetApplicationVolume", {group, 50U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(streamLevels(a), QList<int>({0, 0}));
        QTRY_COMPARE(streamLevels(b), QList<int>({32768, 16384}));
        QCOMPARE(call("SetApplicationVolume", {group, 0U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(playback().levels.value(1), 0U);
        QCOMPARE(call("SetApplicationVolume", {group, 100U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(streamLevels(a), QList<int>({0, 0}));
        QTRY_COMPARE(streamLevels(b), QList<int>({65536, 32768}));
        QCOMPARE(playback().tokens.at(1), group);
        QCOMPARE(streamLevels(c), otherLevels);
        QCOMPARE(state(), speaker);
        QCOMPARE(micState(), mic);
        QVERIFY(pactl({"list", "short", "source-outputs"}).isEmpty());
    }

    void playbackWritesUseOnlyKnownSurvivingMembers()
    {
        startGraph();
        addSink("speakers");
        QProcess old, added;
        const auto cleanup = qScopeGuard([&] { stop(added); stop(old); });
        const QString id = "org.example.Player";
        play(old, id, "Player", "Original");
        QTRY_COMPARE(playback().tokens.size(), 1);
        const auto token = playback().tokens.first();
        const auto original = streamIndex("Original");
        play(added, id, "Player", "Added", 0);
        const auto later = streamIndex("Added");
        // A previously undisclosed stream cannot inherit an old mute gesture.
        QCOMPARE(call("SetApplicationMuted", {token, true}).type(), QDBusMessage::ReplyMessage);
        QTRY_VERIFY(!playback().muted.value(0, true));
        QCOMPARE(call("SetApplicationVolume", {token, 0U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(streamLevels(original), QList<int>({0, 0}));
        stop(added);
        QTRY_VERIFY(streamIndex("Added").isEmpty());
        play(added, id, "Player", "New silent stream", 0);
        const auto silent = streamIndex("New silent stream");
        QVERIFY(silent != later);
        QCOMPARE(playback().tokens, QStringList{token});
        QCOMPARE(call("SetApplicationVolume", {token, 75U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(streamLevels(original), QList<int>({49152, 49152}));
        QCOMPARE(streamLevels(silent), QList<int>({0, 0}));
        stop(old);
        QTRY_VERIFY(streamIndex("Original").isEmpty());
        QCOMPARE(playback().tokens, QStringList{token});
        stop(added);
        QTRY_VERIFY(streamIndex("New silent stream").isEmpty());
        play(added, id, "Player", "Replacement");
        QCOMPARE(call("SetApplicationVolume", {token, 20U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QTRY_COMPARE(playback().tokens.size(), 1);
        QVERIFY(playback().tokens.first() != token);
        QCOMPARE(streamLevels(streamIndex("Replacement")), QList<int>({65536, 65536}));
    }

    void playbackTokensExpireOnCloseAndFallbackClientsStaySeparate()
    {
        startGraph();
        addSink("speakers");
        QProcess left, right, hidden;
        const auto cleanup = qScopeGuard([&] { stop(hidden); stop(right); stop(left); });
        play(left, {}, "Unknown player", "Secret alpha");
        QTRY_COMPARE(playback().labels, QStringList{"Unknown player"});
        const auto first = playback().tokens.first();
        play(right, {}, "Unknown player", "Secret beta");
        QTRY_COMPARE(playback().labels, QStringList({"Unknown player", "Unknown player (2)"}));
        const auto other = streamIndex("Secret beta");
        QCOMPARE(call("SetApplicationVolume", {first, 25U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(streamLevels(other), QList<int>({65536, 65536}));
        stop(left);
        QTRY_VERIFY(!playback().tokens.contains(first));
        play(left, {}, "Unknown player", "Replacement");
        QTRY_COMPARE(playback().tokens.size(), 2);
        QCOMPARE(call("SetApplicationMuted", {first, true}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QVERIFY(!playback().muted.contains(true));
        play(hidden, {}, "/private/path/to/a/program", "Sensitive filename");
        QTRY_COMPARE(playback().labels, QStringList({"Application", "Unknown player", "Unknown player (2)"}));
        const auto oldTokens = playback().tokens;
        stop(pulse_);
        QTRY_VERIFY(playback().tokens.isEmpty());
        startPulse();
        addSink("speakers");
        stop(left);
        play(left, {}, "Unknown player", "Replacement");
        QTRY_VERIFY(!playback().tokens.isEmpty());
        for (const auto &token : oldTokens)
            QCOMPARE(call("SetApplicationVolume", {token, 25U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
    }

    void deviceSettingsSurviveServiceRestartAndNeverRerouteHiddenDevices()
    {
        QCOMPARE(call("GetServerName").arguments(), QVariantList({QString()}));
        startGraph();
        QTRY_VERIFY(call("GetServerName").arguments().value(0).toString().contains("PipeWire"));
        QVERIFY(settings().isEmpty());
        addSink("studio-output", "Speakers");
        addInput("studio-input", "Studio microphone");
        const auto out = outputs().tokenFor("Speakers");
        const auto in = inputs().tokenFor("Studio microphone");
        QVERIFY2(!out.isEmpty(), qPrintable(outputs().labels.join(", ")));
        QVERIFY2(!in.isEmpty(), qPrintable(inputs().labels.join(", ")));
        QTRY_COMPARE(inputs().selected, in);
        QCOMPARE(call("SetDeviceAlias", {out, "Living room"}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(micCall("SetDeviceAlias", {in, "Desk"}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(call("SetDeviceAlias", {in, "Other"}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(call("SetDeviceAlias", {out, "bad\nname"}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(outputs().labels, QStringList{"Living room"});
        QCOMPARE(inputs().labels, QStringList{"Desk"});
        QCOMPARE(call("SetDeviceHidden", {out, true}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(micCall("SetDeviceHidden", {in, true}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(outputs().tokens.isEmpty());
        QCOMPARE(outputs().selected, out);
        QCOMPARE(inputs().selected, in);
        QCOMPARE(pactl({"get-default-sink"}), "studio-output");
        QCOMPARE(settings().value(0).value("originalName").toString(), "Speakers");
        QCOMPARE(settings(true).value(0).value("hidden").toBool(), true);
        QCOMPARE(call("SetMuted", {true}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(call("SetOutputMaximum", {out, 160U}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(call("SetVolume", {140U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 140U, true}));
        QCOMPARE(call("SetOutputMaximum", {out, 120U}).type(), QDBusMessage::ReplyMessage);
        QTRY_COMPARE(state(), QVariantList({true, 120U, true}));
        QCOMPARE(call("SetVolume", {121U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(call("SetOutputMaximum", {out, 136U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(micCall("SetGain", {120U}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");

        stop(audio_);
        QTRY_VERIFY(!bus_.interface()->isServiceRegistered(service).value());
        QVERIFY(start(audio_, HYPRSHELLD_AUDIOD_EXECUTABLE));
        QTRY_VERIFY(bus_.interface()->isServiceRegistered(service).value());
        QTRY_COMPARE(settings().size(), 1);
        QTRY_COMPARE(settings(true).size(), 1);
        const auto newOut = settings().at(0).value("token").toString();
        const auto newIn = settings(true).at(0).value("token").toString();
        QVERIFY(out != newOut && in != newIn);
        QCOMPARE(call("GetOutputMaximum").arguments().value(0).toUInt(), 120U);
        QCOMPARE(outputs().selected, newOut);
        QVERIFY(outputs().tokens.isEmpty() && inputs().tokens.isEmpty());
        QCOMPARE(call("SetDeviceHidden", {out, false}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        QCOMPARE(call("SetDeviceHidden", {newOut, false}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(micCall("SetDeviceHidden", {newIn, false}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(outputs().labels, QStringList{"Living room"});
        QCOMPARE(inputs().labels, QStringList{"Desk"});
        QCOMPARE(call("SetDeviceAlias", {newOut, QString()}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(outputs().labels, QStringList{"Speakers"});
        QVERIFY(pactl({"list", "short", "source-outputs"}).isEmpty());
    }

    void virtualVisibilityFiltersPickersAndRetainsTheRealSelection()
    {
        startGraph();
        addSink("test-bus", "Mix bus");
        const auto token = outputs().selected;
        QCOMPARE(settings().value(0).value("virtualDevice").toBool(), true);
        QCOMPARE(call("GetShowVirtualDevices").arguments(), QVariantList({true}));
        QCOMPARE(call("SetShowVirtualDevices", {false}).type(), QDBusMessage::ReplyMessage);
        QVERIFY(outputs().tokens.isEmpty());
        QCOMPARE(outputs().selected, token);
        QCOMPARE(settings().value(0).value("selected").toBool(), true);
        QCOMPARE(call("SetShowVirtualDevices", {true}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(outputs().tokens, QStringList{token});
        QCOMPARE(call("GetCards").signature(), "aa{sv}");
        QCOMPARE(call("SetCardEnabled", {token, false}).errorName(), "org.freedesktop.DBus.Error.InvalidArgs");
        stop(pulse_);
        QTRY_VERIFY(call("GetServerName").arguments().value(0).toString().isEmpty());
        QTRY_VERIFY(settings().isEmpty());
    }

    void lockControlsUseTheLiveAudioOwnerAndRespectTheGreeterBoundary()
    {
        if (getuid() == 0)
            QSKIP("The lock helper requires an unprivileged login user.");
        startGraph();
        addSink("speakers");
        QCOMPARE(pactl({"set-sink-volume", "speakers", "98%"}), "");
        QTRY_COMPARE(state().value(1).toUInt(), 98U);
        // The helper must reach the private audiod owner even when it has no
        // direct WirePlumber connection. Only its subprocess gets this remote.
        const auto lockControl = [this](const QString &mode, const QString &action) {
            const auto original = env_;
            env_.insert("PIPEWIRE_REMOTE", "nonexistent-control-graph");
            const auto reply = run(HYPRSHELLD_LOCK_CONTROL_EXECUTABLE, {mode, action});
            env_ = original;
            return reply;
        };
        QCOMPARE(lockControl("lock", "status"), "HSD1 000 1 98 0 0");
        QCOMPARE(lockControl("lock", "volume-up"), "HSD1 000 1 100 0 1");
        QVERIFY(pactl({"get-sink-volume", "speakers"}).contains("100%"));
        QCOMPARE(lockControl("lock", "mute"), "HSD1 000 1 100 1 1");
        QCOMPARE(lockControl("login", "status"), "HSD1 000 0 0 0 0");
        QCOMPARE(lockControl("login", "mute"), "HSD1 000 0 0 0 2");
        QVERIFY(pactl({"get-sink-mute", "speakers"}).contains("yes"));
    }

    void confirmsMonoAndRestoresTheSavedChoice()
    {
        const QStringList query{"send-message", "/core", "pipewire-pulse:force-mono-output", ""};
        QCOMPARE(call("GetMono").arguments(), QVariantList({false, false}));
        startGraph();
        QTRY_COMPARE(call("GetMono").arguments(), QVariantList({true, false}));
        QCOMPARE(call("SetMono", {true}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(pactl(query), "true");
        stop(audio_);
        QCOMPARE(pactl({"send-message", "/core", "pipewire-pulse:force-mono-output", "false"}), "false");
        QVERIFY(start(audio_, HYPRSHELLD_AUDIOD_EXECUTABLE));
        QTRY_COMPARE(pactl(query), "true");
        QCOMPARE(call("SetMono", {false}).type(), QDBusMessage::ReplyMessage);
        QCOMPARE(pactl(query), "false");
        // The default off preference leaves an external choice intact.
        stop(audio_);
        QCOMPARE(pactl({"send-message", "/core", "pipewire-pulse:force-mono-output", "true"}), "true");
        QVERIFY(start(audio_, HYPRSHELLD_AUDIOD_EXECUTABLE));
        QTRY_COMPARE(call("GetMono").arguments(), QVariantList({true, true}));
        QCOMPARE(pactl(query), "true");
    }

    void observesDefaultsWhenPolicyStartsAfterTheAudioClients()
    {
        QVERIFY(start(core_, "/usr/bin/pipewire"));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(home_->filePath("pipewire-0")), 3000);
        startPulse();
        QTRY_VERIFY(pactl({"list", "clients"}).contains("HyprShelld Microphone"));
        QTRY_VERIFY(pactl({"list", "clients"}).contains("HyprShelld Audio"));
        addInput("desk", "Desk microphone");
        // Wait for the device to be published with no routing policy. Its
        // token must survive the eventual automatic selection of a default.
        const auto beforePolicy = inputs();
        const auto token = beforePolicy.tokenFor("Desk microphone");
        QVERIFY(!token.isEmpty());
        QVERIFY(beforePolicy.selected.isEmpty());
        QVERIFY(start(policy_, "/usr/bin/wireplumber", {"--profile=policy"}));
        QTRY_COMPARE(pactl({"get-default-source"}), "desk");
        QTRY_COMPARE(inputs().selected, token);
        addSink("speakers");
        QCOMPARE(pactl({"set-default-source", "speakers.monitor"}), "");
        QTRY_VERIFY(inputs().selected.isEmpty());
        QCOMPARE(inputs().tokenFor("Desk microphone"), token);
        QCOMPARE(micCall("GetState").arguments(), QVariantList({false, 0U, false}));
    }

    void preciseGainUsesTheLoudestChannelBeforeMute()
    {
        QCOMPARE(call("GetDecibels").arguments(), QVariantList({false, 0.0}));
        startGraph();
        addSink("speakers");
        addInput("desk", "Desk microphone");
        QCOMPARE(pactl({"set-default-source", "desk"}), "");
        const auto deskToken = inputs().tokenFor("Desk microphone");
        QVERIFY(!deskToken.isEmpty());
        QTRY_VERIFY2(inputs().selected == deskToken,
                     "Pulse default source: " + pactl({"get-default-source"}) + "\n" + pactl({"list", "short", "sources"}));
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
