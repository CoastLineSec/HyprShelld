#include "control_actions.h"
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace HyprShelld::LockLogin {
namespace {
const QStringList methods{QStringLiteral("Suspend"), QStringLiteral("Reboot"), QStringLiteral("PowerOff")};
const QString sink = QStringLiteral("@DEFAULT_AUDIO_SINK@");
bool allowed(ControlBackend &backend, int index)
{
    const QString blockers = backend.blockedInhibitors();
    if (blockers == QStringLiteral("unknown")) return false;
    if (blockers.split(u':').contains(index == 0 ? QStringLiteral("sleep") : QStringLiteral("shutdown"))) return false;
    return backend.capability(QStringLiteral("Can") + methods.at(index)) == QStringLiteral("yes");
}
}

bool ControlBackend::readAudio(ControlState &state)
{
    QByteArray output;
    if (!audio({QStringLiteral("get-volume"), sink}, &output) || output.size() > 128) return false;
    static const QRegularExpression grammar(QStringLiteral("^Volume: ([0-9]+(?:\\.[0-9]+)?)( \\[MUTED\\])?\\s*$"));
    const auto match = grammar.match(QString::fromLatin1(output));
    if (!match.hasMatch()) return false;
    bool ok = false;
    const double value = match.captured(1).toDouble(&ok);
    if (!ok || !std::isfinite(value) || value > 20) return false;
    state.audio = true;
    state.volume = std::clamp(static_cast<int>(std::lround(value * 100)), 0, 2000);
    state.muted = !match.captured(2).isEmpty();
    return true;
}

bool parseControlAction(const QString &name, ControlAction *action)
{
    static const QStringList names{QStringLiteral("suspend"), QStringLiteral("reboot"), QStringLiteral("poweroff"),
        QStringLiteral("mute"), QStringLiteral("volume-down"), QStringLiteral("volume-up")};
    const int index = static_cast<int>(names.indexOf(name));
    if (index < 0 || !action) return false;
    *action = static_cast<ControlAction>(index);
    return true;
}
ControlState inspectControls(ControlBackend &backend, bool login)
{
    ControlState state;
    const QString blockers = backend.blockedInhibitors();
    for (int i = 0; i < 3; ++i) state.power[i] = blockers != QStringLiteral("unknown")
        && !blockers.split(u':').contains(i == 0 ? QStringLiteral("sleep") : QStringLiteral("shutdown"))
        && backend.capability(QStringLiteral("Can") + methods.at(i)) == QStringLiteral("yes");
    if (!login) backend.readAudio(state);
    return state;
}
bool executeControl(ControlBackend &backend, bool login, ControlAction action)
{
    const int index = static_cast<int>(action);
    if (index < 0 || index > 5) return false;
    if (index < 3) return allowed(backend, index) && backend.requestPower(methods.at(index), false);
    ControlState current;
    if (login || !backend.readAudio(current)) return false;
    if (action == ControlAction::VolumeUp && current.volume >= 100) return true;
    return backend.changeAudio(action, current.volume);
}

bool ControlBackend::changeAudio(ControlAction action, int)
{
    QByteArray ignored;
    if (action == ControlAction::Mute)
        return audio({QStringLiteral("set-mute"), sink, QStringLiteral("toggle")}, &ignored);
    if (action == ControlAction::VolumeDown)
        return audio({QStringLiteral("set-volume"), sink, QStringLiteral("5%-")}, &ignored);
    return audio({QStringLiteral("set-volume"), QStringLiteral("--limit"), QStringLiteral("1.0"), sink, QStringLiteral("5%+")}, &ignored);
}
QString controlReply(const ControlState &state, int result)
{
    return QStringLiteral("HSD1 %1%2%3 %4 %5 %6 %7\n").arg(state.power[0] ? 1 : 0).arg(state.power[1] ? 1 : 0)
        .arg(state.power[2] ? 1 : 0).arg(state.audio ? 1 : 0).arg(state.volume).arg(state.muted ? 1 : 0).arg(result);
}
}
