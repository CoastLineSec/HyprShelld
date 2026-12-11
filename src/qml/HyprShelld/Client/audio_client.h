#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class AudioClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool available READ available NOTIFY stateChanged FINAL)
    Q_PROPERTY(uint volume READ volume NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool muted READ muted NOTIFY stateChanged FINAL)

public:
    explicit AudioClient(QObject *parent = nullptr);

    bool available() const { return available_; }
    uint volume() const { return volume_; }
    bool muted() const { return muted_; }

    Q_INVOKABLE bool setVolume(int percent);
    Q_INVOKABLE bool adjustVolume(int delta);
    Q_INVOKABLE bool setMuted(bool muted);
    Q_INVOKABLE bool toggleMute();

signals:
    void stateChanged();
    void feedbackRequested();
    void feedbackCancelled();

private slots:
    void receiveState(const QDBusMessage &message);

private:
    void changeOwner(const QString &owner);
    void fetchState();
    void publish(bool available, uint volume, bool muted, bool feedback);
    bool send(const QString &method, const QVariantList &arguments);

    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString owner_;
    quint64 observation_ = 0;
    bool available_ = false;
    uint volume_ = 0;
    bool muted_ = false;
};

} // namespace HyprShelld
