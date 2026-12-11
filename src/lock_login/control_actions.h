#pragma once

#include <QString>
#include <QStringList>
#include <array>

namespace HyprShelld::LockLogin {
enum class ControlAction { Suspend, Reboot, PowerOff, Mute, VolumeDown, VolumeUp };
struct ControlState {
    std::array<bool, 3> power{};
    bool audio = false;
    int volume = 0;
    bool muted = false;
};
class ControlBackend {
public:
    virtual ~ControlBackend() = default;
    virtual QString blockedInhibitors() = 0;
    virtual QString capability(const QString &method) = 0;
    virtual bool requestPower(const QString &method, bool interactive) = 0;
    virtual bool readAudio(ControlState &state);
    virtual bool changeAudio(ControlAction action, int volume);
    virtual bool audio(const QStringList &arguments, QByteArray *output) = 0;
};
bool parseControlAction(const QString &name, ControlAction *action);
ControlState inspectControls(ControlBackend &backend, bool login);
bool executeControl(ControlBackend &backend, bool login, ControlAction action);
QString controlReply(const ControlState &state, int result);
}
