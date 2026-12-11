#pragma once

#include "audio_preferences.h"

#include <pulse/pulseaudio.h>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QList>
#include <QTimer>
#include <QVariantMap>
#include <optional>

namespace HyprShelld {

class AudioCards final : public QObject {
    Q_OBJECT
public:
    AudioCards(const QDBusConnection &bus, AudioPreferences &preferences);
    ~AudioCards() override;
    void setContext(pa_context *context);
    void invalidate(pa_subscription_event_type_t event, uint32_t index);
    QList<QVariantMap> rows();
    void setEnabled(const QDBusMessage &request, const QString &token, bool enabled);

signals:
    void changed();

private:
    struct Card {
        uint32_t index;
        QByteArray name, active, restore;
        QString token, label;
        bool operator==(const Card &) const = default;
    };
    struct Switch {
        QDBusMessage request;
        QString token;
        bool enabled;
        QByteArray target;
    };
    void refresh();
    void collect(const pa_card_info &card);
    void reconcile();
    void finish(bool ok);
    void clearOperation(bool cancel);
    static void received(pa_context *, const pa_card_info *, int, void *);
    static void written(pa_context *, int, void *);

    QDBusConnection bus_;
    AudioPreferences &preferences_;
    pa_context *context_ = nullptr;
    pa_operation *operation_ = nullptr;
    QTimer deadline_;
    QList<Card> cards_, snapshot_;
    std::optional<Switch> pending_;
    bool dirty_ = false;
};

} // namespace HyprShelld
