#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

namespace HyprShelld {

class WifiBackend : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void scan(const QString &adapter) = 0;
    virtual void join(const QString &adapter, const QString &network, const QString &password) = 0;
    virtual void disconnectWifi(const QString &adapter) = 0;
    virtual void cancel() = 0;
    virtual void setExcludedInterfaces(const QStringList &) {}

    QVariantList adapters;
    QVariantList networks;
    QString status;
    QString error;
    bool busy = false;
    // Standalone iwd writes wait for a definitive NetworkManager inventory.
    QStringList claimedInterfaces;
    bool ownershipKnown = false;

signals:
    void changed();
};

} // namespace HyprShelld
