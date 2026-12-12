#pragma once

#include "wifi_backend.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QMap>
#include <QTimer>
#include <functional>

namespace HyprShelld {

class NmWifiBackend final : public WifiBackend {
    Q_OBJECT
public:
    explicit NmWifiBackend(const QDBusConnection &bus, QObject *parent = nullptr);
    ~NmWifiBackend() override;
    void scan(const QString &adapter) override;
    void join(const QString &adapter, const QString &network, const QString &password) override;
    void joinEnterprise(const QString &adapter, const QString &network, const QVariantMap &credentials) override;
    void disconnectWifi(const QString &adapter) override;
    void cancel() override;
    void setRadioEnabled(const QString &id, bool enabled) override;
    void setWiredConnected(const QString &id, bool connected) override;
    void joinHidden(const QString &adapter, const QString &ssid, const QString &security, const QString &password) override;
    void setAutoConnect(const QString &id, bool enabled) override;
    void forgetNetwork(const QString &id) override;

private slots:
    void networkEvent(const QDBusMessage &message);

private:
    using Interfaces = QMap<QString, QVariantMap>;
    using Objects = QMap<QDBusObjectPath, Interfaces>;
    using ReplyHandler = std::function<void(const QDBusMessage &)>;

    struct Candidate {
        QString ap;
        QString profile;
        QByteArray ssid;
        QString security;
        QString keyManagement;
        int strength = -1;
        bool connected = false;
    };
    enum class Action { Idle, Scan, Join, Disconnect, Save, Radio, WiredJoin, WiredDisconnect, Profile };
    void setOwner(const QString &owner);
    void discover();
    void applyEvent(const QDBusMessage &message);
    void rebuild();
    void loadProfile(const QString &path);
    void call(const QString &path, const QString &interface, const QString &method,
              const QVariantList &arguments, ReplyHandler callback, bool interactive = false, bool activationRequest = false);
    bool begin(Action action, const QString &adapter, const QString &progress);
    void finish(const QString &progress, const QString &problem = {});
    void updateProgress();
    void activate(const QString &adapter, const QString &profile, const QString &specific,
                  const Interfaces &settings = {});
    void activateWifi(const QString &adapter, const Candidate &candidate, const QString &password);
    void publishProfiles();
    void updateProfile(const QString &id, bool forget, bool enabled);
    void requestDisconnect(const QString &adapter);
    void stopActivation();
    void retireProfile(const QString &path);
    QStringList availableProfiles(const QString &adapter) const;
    QString matchingProfile(const Candidate &candidate, const QStringList &profiles) const;
    QVariantMap props(const QString &path, const QString &interface) const;

    QDBusConnection bus_;
    QString owner_;
    Objects objects_;
    QList<QDBusMessage> pendingEvents_;
    bool loading_ = false;
    QHash<QString, Interfaces> profiles_;
    QHash<QString, quint64> profileRequests_;
    QHash<QString, QString> savedPaths_;
    quint64 sequence_ = 0;
    QMap<QPair<QString, QString>, Candidate> candidates_;
    QTimer deadline_;
    Action action_ = Action::Idle;
    QString target_;
    QString activation_;
    QString newProfile_;
    qint64 previousScan_ = -1;
    bool requestAccepted_ = false;
    bool requestedPower_ = false;
    bool cancelling_ = false;
    quint64 operation_ = 0;
};

} // namespace HyprShelld
