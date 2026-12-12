#include "wifi_client.h"

#include "iwd_wifi_backend.h"
#include "nm_wifi_backend.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDir>
#include <QLockFile>
#include <QStandardPaths>

namespace HyprShelld {

WifiClient::WifiClient(QObject *parent) : QObject(parent) {}

WifiClient::~WifiClient()
{
    releaseProviders();
}

void WifiClient::setActive(bool active)
{
    if (active == active_) return;
    active_ = active;
    localError_.clear();
    if (active) {
        const auto bus = QDBusConnection::systemBus();
        if (!bus.isConnected()) {
            localError_ = tr("The system network services are unavailable.");
        } else {
            nm_ = new NmWifiBackend(bus, this);
            iwd_ = new IwdWifiBackend(bus, this);
            connect(nm_, &WifiBackend::changed, this, &WifiClient::providerChanged);
            connect(iwd_, &WifiBackend::changed, this, &WifiClient::providerChanged);
            providerChanged();
        }
    } else {
        releaseProviders();
    }
    emit activeChanged();
    emit changed();
}

void WifiClient::releaseProviders()
{
    if (nm_) QObject::disconnect(nm_, nullptr, this, nullptr);
    if (iwd_) QObject::disconnect(iwd_, nullptr, this, nullptr);
    if (busy()) {
        // A view can close before the provider replies to activation. Keep the
        // cancellation and adapter reservation alive until its reply arrives.
        auto *pending = new QObject(QCoreApplication::instance());
        auto *nm = nm_;
        auto *iwd = iwd_;
        nm->setParent(pending);
        iwd->setParent(pending);
        connect(nm, &WifiBackend::changed, pending, [nm, iwd] {
            iwd->setExcludedInterfaces(nm->ownershipKnown ? nm->claimedInterfaces : QStringList{"*"});
        });
        auto reservation = std::shared_ptr<QLockFile>(std::move(operationLock_));
        connect(operation_, &WifiBackend::changed, pending, [backend = operation_, pending, reservation] {
            if (!backend->busy) {
                if (reservation && reservation->isLocked()) reservation->unlock();
                pending->deleteLater();
            }
        });
        operation_->cancel();
        if (!operation_->busy) pending->deleteLater();
    } else {
        delete nm_;
        delete iwd_;
    }
    operation_ = nullptr;
    nm_ = nullptr;
    iwd_ = nullptr;
    operationLock_.reset();
}

void WifiClient::providerChanged()
{
    if (sender() != iwd_ && nm_ && iwd_) {
        iwd_->setExcludedInterfaces(nm_->ownershipKnown ? nm_->claimedInterfaces : QStringList{"*"});
    }
    if (!busy()) operationLock_.reset();
    emit changed();
}

bool WifiClient::busy() const
{
    return operation_ && operation_->busy;
}

QString WifiClient::error() const
{
    if (!localError_.isEmpty()) return localError_;
    if (operation_ && !operation_->error.isEmpty()) return operation_->error;
    if (nm_ && !nm_->ownershipKnown) return nm_->error;
    if (adapters().isEmpty() && iwd_) return iwd_->error;
    return {};
}

QString WifiClient::status() const
{
    if (busy() && !operation_->status.isEmpty()) return operation_->status;
    if (nm_ && !nm_->ownershipKnown) return tr("Checking which service manages Wi-Fi…");
    return {};
}

QVariantList WifiClient::rows(bool listNetworks) const
{
    QVariantList out;
    if (!nm_ || !iwd_) return out;
    for (const auto backend : {nm_, iwd_}) {
        const bool standalone = backend == iwd_;
        if (standalone && !nm_->ownershipKnown) continue;
        const QString prefix = standalone ? QStringLiteral("iwd:") : QStringLiteral("nm:");
        QStringList allowed;
        for (const auto &item : backend->adapters) {
            auto row = item.toMap();
            if (standalone && nm_->claimedInterfaces.contains(row.value("name").toString())) continue;
            const QString id = row.value("id").toString();
            if (id.isEmpty()) continue;
            allowed.append(id);
            if (!listNetworks) {
                row["id"] = prefix + id;
                out.append(row);
            }
        }
        if (!listNetworks) continue;
        for (const auto &item : backend->networks) {
            auto row = item.toMap();
            if (!allowed.contains(row.value("adapter").toString())) continue;
            row["id"] = prefix + row.value("id").toString();
            row["adapter"] = prefix + row.value("adapter").toString();
            out.append(row);
        }
    }
    return out;
}

QVariantList WifiClient::adapters() const { return rows(false); }
QVariantList WifiClient::networks() const { return rows(true); }

void WifiClient::scan(const QString &adapter) { perform(Action::Scan, adapter); }
void WifiClient::disconnectWifi(const QString &adapter) { perform(Action::Disconnect, adapter); }

void WifiClient::join(const QString &adapter, const QString &network, const QString &password)
{
    perform(Action::Join, adapter, network, password);
}

void WifiClient::perform(Action action, const QString &adapter, const QString &network, const QString &password)
{
    if (!active_ || busy()) return;
    localError_.clear();
    operation_ = nullptr;
    QString name;
    const auto devices = adapters();
    for (const auto &item : devices) {
        const auto row = item.toMap();
        if (row.value("id") == adapter) {
            name = row.value("name").toString();
            break;
        }
    }
    if (name.isEmpty()) {
        localError_ = tr("The selected Wi-Fi adapter is no longer available.");
        emit changed();
        return;
    }
    if (action == Action::Join) {
        bool found = false;
        const auto available = networks();
        for (const auto &item : available) {
            const auto row = item.toMap();
            if (row.value("adapter") == adapter && row.value("id") == network) {
                found = true;
                break;
            }
        }
        if (!found) {
            localError_ = tr("The selected Wi-Fi network is no longer available. Scan again.");
            emit changed();
            return;
        }
    }

    // Settings and the shell are independent processes. Reserve the device for one
    // user operation while leaving other adapters free. A scan takes no credentials.
    if (action != Action::Scan) {
        const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        const auto key = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex();
        if (!runtime.isEmpty()) {
            operationLock_ = std::make_unique<QLockFile>(
                QDir(runtime).filePath(QStringLiteral("hyprshelld-wifi-%1.lock").arg(QString::fromLatin1(key))));
            operationLock_->setStaleLockTime(0);
        }
        if (!operationLock_ || !operationLock_->tryLock()) {
            localError_ = tr("Could not reserve this Wi-Fi adapter. Another connection change may be in progress.");
            operationLock_.reset();
            emit changed();
            return;
        }
    }

    operation_ = adapter.startsWith(u"iwd:") ? iwd_ : nm_;
    const auto deviceId = adapter.sliced(adapter.indexOf(u':') + 1);
    switch (action) {
    case Action::Scan: operation_->scan(deviceId); break;
    case Action::Disconnect: operation_->disconnectWifi(deviceId); break;
    case Action::Join: operation_->join(deviceId, network.sliced(network.indexOf(u':') + 1), password); break;
    }
    if (!busy()) operationLock_.reset();
    emit changed();
}

void WifiClient::cancel()
{
    if (busy()) operation_->cancel();
}

} // namespace HyprShelld
