#pragma once

#include "audio_endpoint.h"

namespace HyprShelld {

class AudioService final : public AudioEndpoint {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Audio1")

public:
    explicit AudioService(const QDBusConnection &bus) : AudioEndpoint(bus, Direction::Output)
    {
        connect(playback(), &PlaybackMixer::changed, this, &AudioService::PlaybackApplicationsChanged);
        connect(this, &AudioEndpoint::devicesChanged, this, &AudioService::OutputsChanged);
        connect(this, &AudioEndpoint::stateChanged, this, &AudioService::StateChanged);
        connect(this, &AudioEndpoint::decibelsChanged, this, &AudioService::DecibelsChanged);
    }

public slots:
    Q_SCRIPTABLE void GetDecibels(bool &supported, double &gain) const { decibels(supported, gain); }
    Q_SCRIPTABLE void GetState(bool &available, uint &volume, bool &muted) const { state(available, volume, muted); }
    Q_SCRIPTABLE void GetOutputs(QStringList &tokens, QStringList &labels, QString &selected) const
    {
        devices(tokens, labels, selected);
    }
    Q_SCRIPTABLE void GetPlaybackApplications(QStringList &, QStringList &, QList<uint> &, QList<bool> &)
    {
        setDelayedReply(true);
        playback()->list(message());
    }
    Q_SCRIPTABLE void SetApplicationVolume(const QString &token, uint level)
    {
        setDelayedReply(true);
        playback()->setVolume(message(), token, level);
    }
    Q_SCRIPTABLE void SetApplicationMuted(const QString &token, bool muted)
    {
        setDelayedReply(true);
        playback()->setMuted(message(), token, muted);
    }
    Q_SCRIPTABLE void SetDefaultOutput(const QString &token) { selectDevice(token); }
    Q_SCRIPTABLE void SetVolume(uint volume) { setLevel(volume); }
    Q_SCRIPTABLE void AdjustVolume(int delta) { adjustLevel(delta); }
    Q_SCRIPTABLE void SetMuted(bool muted) { setMuted(muted); }
    Q_SCRIPTABLE void ToggleMute() { toggleMute(); }

signals:
    Q_SCRIPTABLE void DecibelsChanged(bool supported, double gain);
    Q_SCRIPTABLE void PlaybackApplicationsChanged();
    Q_SCRIPTABLE void OutputsChanged();
    Q_SCRIPTABLE void StateChanged(bool available, uint volume, bool muted, bool feedback);
};

class MicrophoneService final : public AudioEndpoint {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Microphone1")

public:
    explicit MicrophoneService(const QDBusConnection &bus) : AudioEndpoint(bus, Direction::Input)
    {
        connect(this, &AudioEndpoint::devicesChanged, this, &MicrophoneService::InputsChanged);
        connect(this, &AudioEndpoint::stateChanged, this, &MicrophoneService::StateChanged);
        connect(this, &AudioEndpoint::decibelsChanged, this, &MicrophoneService::DecibelsChanged);
    }

public slots:
    Q_SCRIPTABLE void GetDecibels(bool &supported, double &gain) const { decibels(supported, gain); }
    Q_SCRIPTABLE void GetState(bool &available, uint &gain, bool &muted) const { state(available, gain, muted); }
    Q_SCRIPTABLE void GetInputs(QStringList &tokens, QStringList &labels, QString &selected) const
    {
        devices(tokens, labels, selected);
    }
    Q_SCRIPTABLE void SetDefaultInput(const QString &token) { selectDevice(token); }
    Q_SCRIPTABLE void SetGain(uint gain) { setLevel(gain); }
    Q_SCRIPTABLE void AdjustGain(int delta) { adjustLevel(delta); }
    Q_SCRIPTABLE void SetMuted(bool muted) { setMuted(muted); }
    Q_SCRIPTABLE void ToggleMute() { toggleMute(); }

signals:
    Q_SCRIPTABLE void DecibelsChanged(bool supported, double gain);
    Q_SCRIPTABLE void InputsChanged();
    Q_SCRIPTABLE void StateChanged(bool available, uint gain, bool muted, bool feedback);
};

} // namespace HyprShelld
