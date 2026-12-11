#pragma once

#include "audio_cards.h"
#include "audio_mono.h"
#include "playback_mixer.h"

#include <pulse/glib-mainloop.h>
#include <memory>
#include <pulse/pulseaudio.h>

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QQueue>
#include <QSet>
#include <QStringList>
#include <QTimer>

namespace HyprShelld {

// Input and output have independent connections, operation deadlines and
// device tokens. A stalled route on one side cannot affect the other.
class AudioEndpoint : public QObject, protected QDBusContext {
    Q_OBJECT

public:
    ~AudioEndpoint() override;
    [[nodiscard]] bool start(const QString &path);

signals:
    void devicesChanged();
    void decibelsChanged(bool supported, double decibels);
    void stateChanged(bool available, uint level, bool muted, bool feedback);

protected:
    enum class Direction { Output, Input };
    AudioEndpoint(const QDBusConnection &bus, Direction direction, AudioPreferences &preferences);
    void state(bool &available, uint &level, bool &muted) const;
    void decibels(bool &supported, double &gain) const;
    void devices(QStringList &tokens, QStringList &labels, QString &selected) const;
    void selectDevice(const QString &token);
    void setLevel(uint level);
    void adjustLevel(int delta);
    void setMuted(bool muted);
    void toggleMute();
    QList<QVariantMap> deviceSettings() const;
    void setDeviceAlias(const QString &token, const QString &alias);
    void setDeviceHidden(const QString &token, bool hidden);
    void setOutputMaximum(const QString &token, uint maximum);
    uint outputMaximum() const;
    QString serverName() const { return serverName_; }
    bool showVirtual() const { return preferences_.showVirtual(); }
    void setShowVirtual(bool show);
    AudioCards *cards() const { return cards_.get(); }
    AudioMono *mono() const { return mono_.get(); }
    PlaybackMixer *playback() const { return playback_.get(); }

private:
    struct Device {
        uint32_t index;
        QByteArray name;
        QString token;
        QString label;
        QString key;
        bool virtualDevice;
        bool operator==(const Device &) const = default;
    };
    struct DefaultDevice {
        uint32_t index = PA_INVALID_INDEX;
        QString token;
        pa_cvolume levels{};
        bool muted = false;
        bool supportsDecibels = false;
        double decibels() const;
        bool available() const { return index != PA_INVALID_INDEX; }
        uint percent() const;
    };
    enum class Change { Select, Level, Limit, Adjust, Mute, Toggle };
    struct Request {
        QDBusMessage message;
        QString token;
        Change change;
        int value;
        bool preserveMute;
    };

    void connectBackend();
    void disconnectBackend();
    void retry();
    void track(pa_operation *operation);
    void refresh();
    void collectDevice(uint32_t index, const char *name, const char *description,
                       const pa_cvolume &volume, bool muted, bool supportsDecibels, const pa_proplist *properties, const char *driver);
    const Device *findDevice(const QString &token) const;
    bool setPreference(const QString &token, const QString &field, const QJsonValue &value);
    bool visible(const Device &device) const;
    void finishScan(int end);
    void publish(const DefaultDevice &device, QList<Device> devices);
    void enqueue(Change change, int value = 0, const QString &token = {});
    void applyNext();
    void complete(bool success);

    static void contextChanged(pa_context *, void *);
    static void subscribed(pa_context *, int, void *);
    static void backendChanged(pa_context *, pa_subscription_event_type_t, uint32_t, void *);
    static void receivedServer(pa_context *, const pa_server_info *, void *);
    static void receivedOutput(pa_context *, const pa_sink_info *, int, void *);
    static void receivedInput(pa_context *, const pa_source_info *, int, void *);
    static void protectionFinished(pa_context *, int, void *);
    static void writeFinished(pa_context *, int, void *);

    const bool input_;
    AudioPreferences &preferences_;
    std::unique_ptr<AudioCards> cards_;
    std::unique_ptr<AudioMono> mono_;
    std::unique_ptr<PlaybackMixer> playback_;
    QDBusConnection bus_;
    pa_glib_mainloop *loop_ = nullptr;
    pa_context *context_ = nullptr;
    QTimer reconnect_;
    QTimer deadline_;
    QTimer selectionDeadline_;
    QQueue<Request> pending_;
    DefaultDevice current_;
    QList<Device> devices_;
    QByteArray defaultName_;
    QString serverName_;
    QList<Device> discovered_;
    QSet<uint32_t> mutedInputs_;
    DefaultDevice snapshot_;
    pa_cvolume balance_{};
    unsigned routeRecoveryAttempts_ = 0;
    bool dirty_ = false;
    bool protectionRequested_ = false;
    bool selectionAcknowledged_ = false;
};

} // namespace HyprShelld
