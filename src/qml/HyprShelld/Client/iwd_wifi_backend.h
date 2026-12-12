#pragma once

#include "wifi_backend.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QMap>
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
    void disconnectWifi(const QString &adapter) override;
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
    void readSignalStrength(const QString &adapter, quint64 revision);
    void readAddressState(const QString &adapter, const QString &name, quint64 revision);

    QDBusConnection bus_;
    QTimer refreshTimer_;
    QString owner_, networkdOwner_, discoveryError_;
    QStringList excluded_;
    QMap<QString, QVariantMap> stations_, found_;
    quint64 revision_ = 0, operation_ = 0;
    QString targetStation_, targetNetwork_, agentPath_;
    bool connectSent_ = false, agentRegistered_ = false;
    std::unique_ptr<IwdWifiAgent> agent_;
};

} // namespace HyprShelld
