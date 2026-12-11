#pragma once

#include <pulse/pulseaudio.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QTimer>

class QProcess;

namespace HyprShelld {
class AudioPreferences;

class AudioMono final : public QObject {
    Q_OBJECT
public:
    AudioMono(const QDBusConnection &bus, AudioPreferences &preferences);
    ~AudioMono() override;
    void setContext(pa_context *context);
    void refresh();
    void setEnabled(const QDBusMessage &request, bool enabled);
    bool supported() const { return supported_; }
    bool enabled() const { return enabled_; }

signals:
    void changed();

private:
    enum class Backend { Discover, Pulse, WirePlumber, Unavailable };
    void send(bool write);
    void startWpctl(bool write);
    void received(bool write, const QByteArray &value);
    void publish(bool supported, bool enabled);
    void finish(const QString &error = {});
    void cancelOperation();
    static void pulseReply(pa_context *, int, char *, void *);
    static void serverInfo(pa_context *, const pa_server_info *, void *);

    QDBusConnection bus_;
    AudioPreferences &preferences_;
    pa_context *context_ = nullptr;
    pa_operation *operation_ = nullptr;
    QProcess *wpctl_ = nullptr;
    QTimer deadline_;
    QTimer discoveryRetry_;
    QDBusMessage request_;
    Backend backend_ = Backend::Discover;
    bool supported_ = false;
    bool enabled_ = false;
    bool writing_ = false;
    bool confirming_ = false;
    bool target_ = false;
    bool restore_ = false;
};
} // namespace HyprShelld
