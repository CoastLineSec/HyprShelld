#pragma once

#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QQueue>
#include <QTimer>

namespace HyprShelld {

class AudioService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Audio1")

public:
    explicit AudioService(const QDBusConnection &bus);
    ~AudioService() override;
    [[nodiscard]] bool start();

public slots:
    Q_SCRIPTABLE void GetState(bool &available, uint &volume, bool &muted) const;
    Q_SCRIPTABLE void SetVolume(uint volume);
    Q_SCRIPTABLE void AdjustVolume(int delta);
    Q_SCRIPTABLE void SetMuted(bool muted);
    Q_SCRIPTABLE void ToggleMute();

signals:
    Q_SCRIPTABLE void StateChanged(bool available, uint volume, bool muted, bool feedback);

private:
    struct Output {
        uint32_t index = PA_INVALID_INDEX;
        pa_cvolume levels{};
        bool muted = false;
        bool available() const { return index != PA_INVALID_INDEX; }
        uint percent() const;
    };
    enum class Change { SetVolume, AdjustVolume, SetMuted, ToggleMute };
    struct Request {
        QDBusMessage message;
        uint32_t output;
        Change change;
        int value;
    };

    void connectBackend();
    void disconnectBackend();
    void retry();
    void track(pa_operation *operation);
    void refresh();
    void publish(const Output &output);
    void enqueue(Change change, int value = 0);
    void applyNext();
    void complete(bool success);

    static void contextChanged(pa_context *, void *);
    static void subscribed(pa_context *, int, void *);
    static void backendChanged(pa_context *, pa_subscription_event_type_t, uint32_t, void *);
    static void receivedOutput(pa_context *, const pa_sink_info *, int, void *);
    static void writeFinished(pa_context *, int, void *);

    QDBusConnection bus_;
    pa_glib_mainloop *loop_ = nullptr;
    pa_context *context_ = nullptr;
    QTimer reconnect_;
    QTimer deadline_;
    QQueue<Request> pending_;
    Output current_;
    Output snapshot_;
    pa_cvolume balance_{};
    bool dirty_ = false;
};

} // namespace HyprShelld
