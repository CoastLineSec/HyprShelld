#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class PowerProfiles : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY changed FINAL)
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY changed FINAL)
    Q_PROPERTY(QString performanceDegraded READ performanceDegraded NOTIFY changed FINAL)
    Q_PROPERTY(QString performanceInhibited READ performanceInhibited NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
    explicit PowerProfiles(QObject *parent = nullptr);
    PowerProfiles(QDBusConnection system, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    bool available() const { return !profiles_.isEmpty(); }
    QStringList profiles() const { return profiles_; }
    QString activeProfile() const { return activeProfile_; }
    QString performanceDegraded() const { return degraded_; }
    QString performanceInhibited() const { return inhibited_; }
    bool busy() const { return !requested_.isEmpty(); }
    QString errorText() const { return error_; }
    Q_INVOKABLE void selectProfile(const QString &profile);

signals:
    void activeChanged();
    void changed();

private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    void discover(bool allowActivation);
    void lookupOwner(const QString &service, bool allowActivation);
    void activateService(const QString &service);
    void useEndpoint(const QString &service, const QString &owner = {});
    void refresh();
    void setSnapshot(const QVariantMap &values);

    QDBusConnection bus_;
    QDBusServiceWatcher watcher_;
    QTimer retry_;
    QString service_;
    QString owner_;
    quint64 generation_ = 0;
    bool active_ = false;
    bool reading_ = false;
    bool refreshPending_ = false;
    bool confirming_ = false;
    QStringList profiles_;
    QString activeProfile_;
    QString degraded_;
    QString inhibited_;
    QString requested_;
    QString error_;
};

} // namespace HyprShelld
