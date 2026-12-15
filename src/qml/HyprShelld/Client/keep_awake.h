#pragma once

#include <QDBusConnection>
#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>
#include <functional>

namespace HyprShelld {

// One session per bar process, shared by all widget placements. No running
// session is persisted or transferred to another process.
class KeepAwake final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool permitted READ permitted WRITE setPermitted NOTIFY permittedChanged)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool displayAvailable READ displayAvailable NOTIFY changed)
    Q_PROPERTY(bool displayRequested READ displayRequested NOTIFY changed)
    Q_PROPERTY(QString scope READ scope NOTIFY changed)
    Q_PROPERTY(QString duration READ duration NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(int remainingSeconds READ remainingSeconds NOTIFY remainingSecondsChanged)

public:
    explicit KeepAwake(QObject *parent = nullptr);
    using Clock = std::function<qint64()>;
    KeepAwake(QDBusConnection system, Clock bootMilliseconds, bool displayAvailable,
              QObject *parent = nullptr);

    bool permitted() const { return permitted_; }
    void setPermitted(bool permitted);
    bool active() const { return !scope_.isEmpty(); }
    bool busy() const { return pending_; }
    bool displayAvailable() const { return displayAvailable_; }
    bool displayRequested() const { return active() && scope_ != u"suspend"; }
    QString scope() const { return scope_; }
    QString duration() const { return duration_; }
    QString errorMessage() const { return error_; }
    int remainingSeconds() const { return remainingSeconds_; }

    Q_INVOKABLE void start(const QString &duration, const QString &scope);
    Q_INVOKABLE void stop();

signals:
    void permittedChanged();
    void changed();
    void remainingSecondsChanged();

private:
    void activate(const QString &duration, const QString &scope);
    void release(const QString &error = {});
    void setRemaining(int seconds);
    void tick();

    QDBusConnection system_;
    Clock bootMilliseconds_;
    QDBusUnixFileDescriptor idleLock_;
    QTimer countdown_;
    QString scope_;
    QString duration_;
    QString error_;
    qint64 deadline_ = 0;
    quint64 generation_ = 0;
    int remainingSeconds_ = 0;
    bool permitted_ = false;
    bool pending_ = false;
    bool displayAvailable_ = false;
};

} // namespace HyprShelld
