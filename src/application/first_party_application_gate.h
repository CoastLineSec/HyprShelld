#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QVariantMap>

namespace HyprShelld {

inline constexpr auto calendardId = "io.github.coastlinesec.hyprshelld.calendard";
inline constexpr auto calendardBus = "org.hyprshelld.Calendard1";
inline constexpr auto calendardPath = "/org/hyprshelld/Calendard1";

struct ApplicationAvailability {
    bool available = false;
    bool enabled = false;
    QString error;
    QString packageDigest;
    QVariantMap settings;
};

// Fixed first-party entry point only. No author-controlled command is executed.
ApplicationAvailability decodeCalendardAvailability(const QVariantMap &properties,
    const QDBusMessage &snapshot, const QDBusMessage &component);
ApplicationAvailability readCalendardAvailability(const QDBusConnection &connection);
bool launchCalendard(const QDBusConnection &connection, QString &error);

// Nonblocking projection for GUI/catalog consumers. Invalidate immediately on
// authority changes; authorize launches using a fresh read, never this cache.
class ApplicationAvailabilityObserver final : public QObject {
    Q_OBJECT
public:
    explicit ApplicationAvailabilityObserver(QDBusConnection connection, QObject *parent = nullptr);
    const ApplicationAvailability &state() const { return state_; }
    void start();
public slots:
    void refresh();
signals:
    void changed();
private:
    void publish(ApplicationAvailability state);
    QDBusConnection connection_;
    ApplicationAvailability state_;
    quint64 generation_ = 0;
    bool started_ = false;
};
}
