#include "lock_login/control_actions.h"
#include "lock_login/native/ControlsModel.hpp"
#include <QtTest>
using namespace HyprShelld::LockLogin;
class Backend final : public ControlBackend {
public:
    QString blockers, can = QStringLiteral("yes"), powerMethod;
    bool interactive = true, sound = true, powerResult = true;
    int requests = 0, audioCalls = 0;
    QByteArray volume = "Volume: 0.42 [MUTED]\n";
    QStringList lastAudio;
    QString blockedInhibitors() override { return blockers; }
    QString capability(const QString &) override { return can; }
    bool requestPower(const QString &method, bool flag) override { ++requests; powerMethod = method; interactive = flag; return powerResult; }
    bool audio(const QStringList &args, QByteArray *output) override { ++audioCalls; lastAudio = args; *output = args[0] == QStringLiteral("get-volume") ? volume : QByteArray(); return sound; }
};
class LockControlsTest : public QObject {
    Q_OBJECT
private slots:
    void rejectsUnknownActions() { ControlAction action; QVERIFY(!parseControlAction(QStringLiteral("reboot; sh"), &action)); QVERIFY(!parseControlAction(QStringLiteral("hibernate"), &action)); }
    void capabilityAndNoPrompt() { Backend b; QVERIFY(executeControl(b, false, ControlAction::Reboot)); QCOMPARE(b.powerMethod, QStringLiteral("Reboot")); QVERIFY(!b.interactive); }
    void neverRequestsAuthorization() { for (const auto &can : {QStringLiteral("challenge"), QStringLiteral("no"), QStringLiteral("na"), QString()}) { Backend b; b.can = can; QVERIFY(!executeControl(b, false, ControlAction::PowerOff)); QCOMPARE(b.requests, 0); } }
    void inhibitsRelevantActions() { Backend b; b.blockers = QStringLiteral("sleep:shutdown"); const auto state = inspectControls(b, false); QVERIFY(!state.power[0] && !state.power[1] && !state.power[2]); QVERIFY(!executeControl(b, false, ControlAction::Suspend)); QCOMPARE(b.requests, 0); }
    void unavailableInhibitorStateFailsClosed() { Backend b; b.blockers = QStringLiteral("unknown"); QVERIFY(!executeControl(b, false, ControlAction::Reboot)); }
    void unrelatedInhibitorsAreAllowed() { Backend b; b.blockers = QStringLiteral("idle:handle-lid-switch"); QVERIFY(executeControl(b, false, ControlAction::Suspend)); }
    void capabilityIsRechecked() { Backend b; QVERIFY(inspectControls(b, false).power[1]); b.can = QStringLiteral("challenge"); QVERIFY(!executeControl(b, false, ControlAction::Reboot)); QCOMPARE(b.requests, 0); }
    void requestFailureIsNotSuccess() { Backend b; b.powerResult = false; QVERIFY(!executeControl(b, false, ControlAction::PowerOff)); }
    void audioStateAndFixedBoundedActions() { Backend b; const auto state = inspectControls(b, false); QVERIFY(state.audio && state.muted); QCOMPARE(state.volume, 42); QVERIFY(executeControl(b, false, ControlAction::VolumeUp)); QCOMPARE(b.lastAudio, QStringList({QStringLiteral("set-volume"), QStringLiteral("--limit"), QStringLiteral("1.0"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("5%+")})); }
    void noPreLoginAudio() { Backend b; QVERIFY(!inspectControls(b, true).audio); QVERIFY(!executeControl(b, true, ControlAction::Mute)); QCOMPARE(b.audioCalls, 0); }
    void volumeDownDoesNotSnapExistingAmplification() { Backend b; b.volume = "Volume: 1.50\n"; QVERIFY(executeControl(b, false, ControlAction::VolumeDown)); QCOMPARE(b.lastAudio, QStringList({QStringLiteral("set-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@"), QStringLiteral("5%-")})); }
    void volumeUpAtCeilingDoesNotLowerAmplification() { Backend b; b.volume = "Volume: 1.50\n"; QVERIFY(executeControl(b, false, ControlAction::VolumeUp)); QCOMPARE(b.audioCalls, 1); }
    void missingAudioIsUnavailable() { Backend b; b.sound = false; QVERIFY(!executeControl(b, false, ControlAction::VolumeDown)); QCOMPARE(b.audioCalls, 1); }
    void rejectsMalformedAudio() { for (const auto &value : {QByteArray("Volume: nan"), QByteArray("Volume: 100"), QByteArray("secret"), QByteArray(129, 'x')}) { Backend b; b.volume = value; QVERIFY(!inspectControls(b, false).audio); } }
    void replyHasClosedGrammar() { Backend b; QCOMPARE(controlReply(inspectControls(b, false), 0), QStringLiteral("HSD1 111 1 42 1 0\n")); }
    void nativeConfirmationStartsAtCancel() { HsdControls::Controller c; c.enabled.fill(true); c.activate(HsdControls::Focus::Reboot); QCOMPARE(c.focus, HsdControls::Focus::Cancel); c.key(HsdControls::Key::Enter, true); QVERIFY(!c.action); QVERIFY(!c.pending); }
    void nativeHeldActivationCannotConfirm() { using namespace HsdControls; Controller c; c.enabled.fill(true); c.focus = Focus::Reboot; c.key(Key::Enter, true); c.key(Key::Right, true); c.key(Key::Enter, true); QVERIFY(!c.action); c.key(Key::Enter, false); c.key(Key::Enter, true); QCOMPARE(*c.action, Focus::Reboot); QVERIFY(!c.pending); }
    void nativeModalConsumesPasswordInput() { using namespace HsdControls; Controller c; c.enabled.fill(true); c.activate(Focus::PowerOff); QVERIFY(c.key(Key::Other, true)); QVERIFY(c.key(Key::Space, true)); QVERIFY(!c.action); }
    void nativeCapabilityLossBlocksConfirm() { using namespace HsdControls; Controller c; c.enabled.fill(true); c.activate(Focus::Suspend); c.enabled.fill(false); c.activate(Focus::Confirm); QVERIFY(!c.action); QVERIFY(!c.pending); }
    void nativePointerRequiresSameTargetRelease() { using namespace HsdControls; Controller c; c.enabled.fill(true); c.press(Focus::Reboot); c.release(Focus::PowerOff); QVERIFY(!c.pending); c.press(Focus::PowerOff); c.release(Focus::PowerOff); QVERIFY(c.pending); c.press(Focus::Confirm); c.release(std::nullopt); QVERIFY(!c.action); c.key(Key::Escape, true); QVERIFY(!c.pending); }
    void nativeControlTypingNeverSubmits() { using namespace HsdControls; Controller c; c.key(Key::Tab, true); QVERIFY(c.focus != Focus::Input); QVERIFY(c.key(Key::Other, true)); QVERIFY(c.key(Key::Enter, true)); QVERIFY(!c.action); }
    void nativeLoginSessionNavigation() { using namespace HsdControls; Controller c(true); c.key(Key::Tab, true); QCOMPARE(c.focus, Focus::Session); c.key(Key::Left, true); QCOMPARE(c.sessionDelta, -1); c.key(Key::Escape, true); QCOMPARE(c.focus, Focus::Input); }
};
QTEST_GUILESS_MAIN(LockControlsTest)
#include "lock_controls_test.moc"
