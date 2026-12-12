#pragma once

#include "wifi_backend.h"
#include "networkd_links.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QMap>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <functional>
#include <memory>

namespace HyprShelld {

class IwdWifiAgent;
class IwdWifiBackend final : public WifiBackend {
    Q_OBJECT
public:
    explicit IwdWifiBackend(const QDBusConnection &bus, QObject *parent = nullptr);
    ~IwdWifiBackend() override;
    void setExcludedInterfaces(const QStringList &names) override;
    void scan(const QString &adapter) override;
    void join(const QString &adapter, const QString &network, const QString &password) override;
    void joinEnterprise(const QString &adapter, const QString &network, const QVariantMap &credentials) override;
    void disconnectWifi(const QString &adapter) override;
    void joinHidden(const QString &adapter, const QString &ssid, const QString &security,
                    const QString &password) override;
    void setRadioEnabled(const QString &id, bool enabled) override;
    void setWiredConnected(const QString &id, bool connected) override;
    void setAutoConnect(const QString &id, bool enabled) override;
    void forgetNetwork(const QString &id) override;
    void cancel() override;

private slots:
    void invalidate();
    void propertiesChanged(const QString &interface);
private:
    using Callback = std::function<void(const QDBusMessage &)>;
    void watchOwner(const QString &owner);
    void refresh();
    void updateRows();
    void request(const QString &owner, const QString &path, const QString &interface, const QString &method,
                 const QVariantList &args, Callback callback, int timeout = 5000);
    bool allowed(const QString &adapter) const;
    bool begin(const QString &adapter, const QString &label);
    void finish(const QString &problem = {});
    void clearAgent();
    void connectNetwork();
    void registerAgent(const QString &password, const QString &identity = {});
    void awaitEnterpriseProfile(quint64 serial, int attempts, const QString &identity, const QString &password);
    bool canManageSaved() const;
    void checkWiredTarget();
    void savedAction(const QString &id, const QString &method, const QVariantList &args);
    void completeAction(const QDBusMessage &reply);
    void startManagement(const QString &label);
    void cancelJoinedNetwork();
    void readSignalStrength(const QString &adapter, quint64 revision);
    void readAddressState(const QString &adapter, const QString &name, quint64 revision);

    QDBusConnection bus_;
    NetworkdLinks links_;
    QTimer refreshTimer_;
    QPointer<QProcess> enrollment_;
    QPointer<QProcess> wiredRequest_;
    QString wiredOwner_, wiredName_;
    int wiredIndex_ = 0;
    QString owner_, networkdOwner_, discoveryError_;
    QStringList excluded_;
    QMap<QString, QVariantMap> stations_, found_, known_;
    quint64 revision_ = 0, operation_ = 0;
    QString targetStation_, targetNetwork_, hiddenSsid_, agentPath_;
    bool management_ = false, hiddenCancellation_ = false;
    bool connectSent_ = false, agentRegistered_ = false;
    std::unique_ptr<IwdWifiAgent> agent_;
};

} // namespace HyprShelld
