#pragma once

#include <pulse/pulseaudio.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDeadlineTimer>
#include <QMap>
#include <QQueue>
#include <QTimer>

namespace HyprShelld {

class PlaybackMixer final : public QObject {
    Q_OBJECT

public:
    explicit PlaybackMixer(const QDBusConnection &bus);
    ~PlaybackMixer() override;
    void setContext(pa_context *context);
    void streamChanged(pa_subscription_event_type_t event, uint32_t index);
    void list(const QDBusMessage &message);
    void setVolume(const QDBusMessage &message, const QString &token, uint level);
    void setMuted(const QDBusMessage &message, const QString &token, bool muted);

signals:
    void changed();

private:
    enum class Action { List, Volume, Mute };
    struct Request {
        QDBusMessage message;
        Action action;
        uint value;
        QMap<uint32_t, quint64> targets;
        QDeadlineTimer deadline;
    };
    struct Stream {
        QByteArray key;
        QString label;
        pa_cvolume volume;
        bool muted;
    };
    struct Member {
        QByteArray key;
        QString token;
        quint64 generation;
        pa_cvolume balance;
    };

    void enqueue(const QDBusMessage &message, Action action, const QString &token = {}, uint value = 0);
    void startNext();
    void scan();
    void reconcile();
    void replyWithList();
    void writeGroup();
    void finish(const QDBusMessage &reply);
    void fail(QDBusError::ErrorType error, const QString &reason);
    void cancelOperations();
    void notifyChange();

    static void received(pa_context *, const pa_sink_input_info *, int end, void *);
    static void written(pa_context *, int success, void *);

    QDBusConnection bus_;
    pa_context *context_ = nullptr;
    QQueue<Request> requests_;
    QMap<uint32_t, Stream> observed_;
    QMap<uint32_t, Member> members_;
    quint64 generation_ = 0;
    QList<pa_operation *> operations_;
    QTimer deadline_, notification_;
    bool dirty_ = false;
    bool overflow_ = false;
    bool writeFailed_ = false;
    int outstanding_ = 0;
};

} // namespace HyprShelld
