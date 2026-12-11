#pragma once

#include "audio_endpoint.h"

namespace HyprShelld {

class AudioService final : public AudioEndpoint {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Audio1")

public:
    explicit AudioService(const QDBusConnection &bus, AudioPreferences &preferences)
        : AudioEndpoint(bus, Direction::Output, preferences)
    {
        connect(cards(), &AudioCards::changed, this, &AudioService::CardsChanged);
        connect(mono(), &AudioMono::changed, this, &AudioService::MonoChanged);
        connect(playback(), &PlaybackMixer::changed, this, &AudioService::PlaybackApplicationsChanged);
        connect(this, &AudioEndpoint::devicesChanged, this, &AudioService::OutputsChanged);
        connect(this, &AudioEndpoint::devicesChanged, this, &AudioService::DeviceSettingsChanged);
        connect(this, &AudioEndpoint::stateChanged, this, &AudioService::StateChanged);
        connect(this, &AudioEndpoint::decibelsChanged, this, &AudioService::DecibelsChanged);
    }

public slots:
    Q_SCRIPTABLE QList<QVariantMap> GetDeviceSettings() const { return deviceSettings(); }
    Q_SCRIPTABLE void SetDeviceAlias(const QString &token, const QString &alias) { setDeviceAlias(token, alias); }
    Q_SCRIPTABLE void SetDeviceHidden(const QString &token, bool hidden) { setDeviceHidden(token, hidden); }
    Q_SCRIPTABLE void GetDecibels(bool &supported, double &gain) const { decibels(supported, gain); }
    Q_SCRIPTABLE void GetState(bool &available, uint &volume, bool &muted) const { state(available, volume, muted); }
    Q_SCRIPTABLE void GetOutputs(QStringList &tokens, QStringList &labels, QString &selected) const
    {
        devices(tokens, labels, selected);
    }
    Q_SCRIPTABLE QString GetServerName() const { return serverName(); }
    Q_SCRIPTABLE uint GetOutputMaximum() const { return outputMaximum(); }
    Q_SCRIPTABLE void SetOutputMaximum(const QString &token, uint maximum) { setOutputMaximum(token, maximum); }
    Q_SCRIPTABLE bool GetShowVirtualDevices() const { return showVirtual(); }
    Q_SCRIPTABLE void SetShowVirtualDevices(bool show) { setShowVirtual(show); }
    Q_SCRIPTABLE QList<QVariantMap> GetCards() const { return cards()->rows(); }
    Q_SCRIPTABLE void SetCardEnabled(const QString &token, bool enabled)
    {
        setDelayedReply(true);
        cards()->setEnabled(message(), token, enabled);
    }
    Q_SCRIPTABLE void GetMono(bool &supported, bool &enabled)
    {
        mono()->refresh();
        supported = mono()->supported();
        enabled = mono()->enabled();
    }
    Q_SCRIPTABLE void SetMono(bool enabled)
    {
        setDelayedReply(true);
        mono()->setEnabled(message(), enabled);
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
    Q_SCRIPTABLE void DeviceSettingsChanged();
    Q_SCRIPTABLE void DecibelsChanged(bool supported, double gain);
    Q_SCRIPTABLE void CardsChanged();
    Q_SCRIPTABLE void MonoChanged();
    Q_SCRIPTABLE void PlaybackApplicationsChanged();
    Q_SCRIPTABLE void OutputsChanged();
    Q_SCRIPTABLE void StateChanged(bool available, uint volume, bool muted, bool feedback);
};

class MicrophoneService final : public AudioEndpoint {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Microphone1")

public:
    explicit MicrophoneService(const QDBusConnection &bus, AudioPreferences &preferences)
        : AudioEndpoint(bus, Direction::Input, preferences)
    {
        connect(this, &AudioEndpoint::devicesChanged, this, &MicrophoneService::InputsChanged);
        connect(this, &AudioEndpoint::devicesChanged, this, &MicrophoneService::DeviceSettingsChanged);
        connect(this, &AudioEndpoint::stateChanged, this, &MicrophoneService::StateChanged);
        connect(this, &AudioEndpoint::decibelsChanged, this, &MicrophoneService::DecibelsChanged);
    }

public slots:
    Q_SCRIPTABLE QList<QVariantMap> GetDeviceSettings() const { return deviceSettings(); }
    Q_SCRIPTABLE void SetDeviceAlias(const QString &token, const QString &alias) { setDeviceAlias(token, alias); }
    Q_SCRIPTABLE void SetDeviceHidden(const QString &token, bool hidden) { setDeviceHidden(token, hidden); }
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
    Q_SCRIPTABLE void DeviceSettingsChanged();
    Q_SCRIPTABLE void DecibelsChanged(bool supported, double gain);
    Q_SCRIPTABLE void InputsChanged();
    Q_SCRIPTABLE void StateChanged(bool available, uint gain, bool muted, bool feedback);
};

} // namespace HyprShelld
