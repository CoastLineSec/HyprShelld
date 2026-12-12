#include "wifi_client.h"
#include <QFile>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QUrl>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "iwd_wifi_backend.h"
#include "nm_wifi_backend.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDir>
#include <QLockFile>
#include <QStandardPaths>

#include <algorithm>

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
        auto reservations = std::make_shared<Reservations>(std::move(reservations_));
        connect(operation_, &WifiBackend::changed, pending, [backend = operation_, pending, reservations] {
            if (!backend->busy) {
                reservations->clear();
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
    reservations_.clear();
}

void WifiClient::providerChanged()
{
    if (sender() != iwd_ && nm_ && iwd_) {
        iwd_->setExcludedInterfaces(nm_->ownershipKnown ? nm_->claimedInterfaces : QStringList{"*"});
    }
    if (!busy()) reservations_.clear();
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
    if (adapters().isEmpty() && radios().isEmpty() && wired().isEmpty() && iwd_) return iwd_->error;
    return {};
}

QString WifiClient::status() const
{
    if (busy() && !operation_->status.isEmpty()) return operation_->status;
    if (nm_ && !nm_->ownershipKnown) return tr("Checking which service manages the network adapters…");
    return {};
}

QVariantList WifiClient::rows(Inventory inventory) const
{
    QVariantList out;
    if (!nm_ || !iwd_) return out;
    for (const auto backend : {nm_, iwd_}) {
        const bool standalone = backend == iwd_;
        if (standalone && !nm_->ownershipKnown) continue;
        const QString prefix = standalone ? QStringLiteral("iwd:") : QStringLiteral("nm:");
        QStringList allowedAdapters;
        if (inventory == &WifiBackend::networks) {
            for (const auto &device : backend->adapters) {
                const auto adapter = device.toMap();
                if (!standalone || !nm_->claimedInterfaces.contains(adapter.value("name").toString()))
                    allowedAdapters.append(adapter.value("id").toString());
            }
        }
        for (const auto &item : backend->*inventory) {
            auto row = item.toMap();
            const QString id = row.value("id").toString();
            if (id.isEmpty()) continue;
            if (standalone && (inventory == &WifiBackend::adapters || inventory == &WifiBackend::wired)
                && nm_->claimedInterfaces.contains(row.value("name").toString())) continue;
            if (inventory == &WifiBackend::networks) {
                const QString adapter = row.value("adapter").toString();
                if (!allowedAdapters.contains(adapter)) continue;
                row["adapter"] = prefix + adapter;
            }
            row["id"] = prefix + id;
            out.append(row);
        }
    }
    return out;
}

QVariantList WifiClient::adapters() const { return rows(&WifiBackend::adapters); }
QVariantList WifiClient::networks() const { return rows(&WifiBackend::networks); }
QVariantList WifiClient::radios() const { return rows(&WifiBackend::radios); }
QVariantList WifiClient::wired() const { return rows(&WifiBackend::wired); }
QVariantList WifiClient::savedNetworks() const { return rows(&WifiBackend::savedNetworks); }

void WifiClient::reject(const QString &message)
{
    localError_ = message;
    emit changed();
}

bool WifiClient::reserveResources(QStringList names)
{
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) return false;
    names.removeDuplicates();
    names.sort();
    Reservations acquired;
    for (const QString &name : names) {
        const auto key = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex();
        auto lock = std::make_unique<QLockFile>(
            QDir(runtime).filePath(QStringLiteral("hyprshelld-wifi-%1.lock").arg(QString::fromLatin1(key))));
        lock->setStaleLockTime(0);
        if (!lock->tryLock()) return false;
        acquired.push_back(std::move(lock));
    }
    reservations_ = std::move(acquired);
    return true;
}

void WifiClient::perform(Inventory inventory, const QString &id, const Dispatch &dispatch, bool reserve)
{
    if (!active_ || busy()) return;
    operation_ = nullptr;
    localError_.clear();
    QVariantMap selected;
    const auto items = rows(inventory);
    for (const auto &item : items) {
        const auto row = item.toMap();
        if (row.value("id") == id) {
            selected = row;
            break;
        }
    }
    if (selected.isEmpty() || !nm_->ownershipKnown) {
        reject(tr("The selected network or adapter is no longer available."));
        return;
    }
    auto *backend = id.startsWith(u"nm:") ? nm_ : iwd_;
    if (reserve) {
        QStringList names;
        if (inventory == &WifiBackend::adapters || inventory == &WifiBackend::wired) {
            names.append(selected.value("name").toString());
        } else {
            // Radio switches and profiles may affect several interfaces. A widget
            // joining on one of them must finish before Settings changes it.
            names.append((inventory == &WifiBackend::radios ? QStringLiteral("radio:") : QStringLiteral("profile:")) + id);
            const QString bound = selected.value("interfaceName").toString();
            for (const auto &device : backend->adapters) {
                const QString name = device.toMap().value("name").toString();
                if (!name.isEmpty() && (bound.isEmpty() || name == bound)) names.append(name);
            }
        }
        if (!reserveResources(names)) {
            reject(tr("Could not reserve the network settings. Another change may be in progress."));
            return;
        }
    }
    operation_ = backend;
    dispatch(*backend, id.sliced(id.indexOf(u':') + 1));
    if (!busy()) reservations_.clear();
    emit changed();
}

void WifiClient::scan(const QString &adapter)
{
    perform(&WifiBackend::adapters, adapter, [](auto &backend, const QString &id) { backend.scan(id); }, false);
}

void WifiClient::disconnectWifi(const QString &adapter)
{
    perform(&WifiBackend::adapters, adapter, [](auto &backend, const QString &id) { backend.disconnectWifi(id); });
}

void WifiClient::join(const QString &adapter, const QString &network, const QString &password)
{
    if (!active_ || busy()) return;
    const auto available = networks();
    const bool found = std::any_of(available.cbegin(), available.cend(), [&](const QVariant &item) {
        const auto row = item.toMap();
        return row.value("adapter") == adapter && row.value("id") == network;
    });
    if (!found) {
        reject(tr("The selected Wi-Fi network is no longer available. Scan again."));
        return;
    }
    perform(&WifiBackend::adapters, adapter, [&](auto &backend, const QString &id) {
        backend.join(id, network.sliced(network.indexOf(u':') + 1), password);
    });
}

void WifiClient::joinEnterprise(const QString &adapter, const QString &network, const QVariantMap &form)
{
    if (!active_ || busy()) return;
    const auto available = networks();
    bool saved = false;
    const bool present = std::any_of(available.cbegin(), available.cend(), [&](const QVariant &item) {
        const auto row = item.toMap();
        if (row.value("adapter") != adapter || row.value("id") != network || row.value("security").toString() != u"enterprise") return false;
        saved = row.value("saved").toBool();
        return true;
    });
    if (!present) { reject(tr("This enterprise network is no longer available.")); return; }
    const auto identity = form.value("identity").toString();
    const auto password = form.value("password").toString();
    if (identity.toUtf8().size() > 253 || password.isEmpty() || password.size() > 1024
        || identity.contains(QChar::Null) || password.contains(QChar::Null)) {
        reject(tr("Enter valid enterprise sign-in details.")); return;
    }
    QVariantMap credentials{{"identity",identity},{"password",password}};
    if (!saved) {
        const auto method = form.value("method").toString();
        const auto server = form.value("server").toString().trimmed().toLower();
        static const QRegularExpression hostname(QStringLiteral(R"(^(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$)"));
        if ((method != u"peap" && method != u"ttls") || identity.trimmed().isEmpty()
            || server.size() > 253 || !hostname.match(server).hasMatch()) {
            reject(tr("Enter your account and the exact authentication server name supplied by your administrator.")); return;
        }
        const auto url = form.value("ca").toUrl();
        const QString input = form.value("ca").toString();
        const QString path = input.startsWith(u'/') ? input
            : url.isLocalFile() && url.host().isEmpty() ? url.toLocalFile() : QString{};
        QFile file;
        const auto fd = path.isEmpty() ? -1 : ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        struct stat st {};
        if (fd < 0 || !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            if (fd >= 0) ::close(fd);
            reject(tr("Choose a readable CA certificate file.")); return;
        }
        if (::fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > 65536) {
            reject(tr("Choose a CA certificate file smaller than 64 KiB.")); return;
        }
        const auto bytes = file.read(65537);
        auto certs = QSslCertificate::fromData(bytes, QSsl::Pem);
        if (certs.isEmpty()) certs = QSslCertificate::fromData(bytes, QSsl::Der);
        if (bytes.size() > 65536 || certs.size() != 1 || certs.first().isNull()) {
            reject(tr("Select one PEM or DER CA certificate.")); return;
        }
        credentials.insert("ca", certs.first().toDer());
        credentials.insert("server", server);
        credentials.insert("method", method);
    } else if (!adapter.startsWith(u"iwd:") || !form.value("saved").toBool()) {
        reject(tr("The saved profile changed. Select it again.")); return;
    }
    perform(&WifiBackend::adapters, adapter, [&](auto &backend, const QString &id) {
        backend.joinEnterprise(id, network.sliced(network.indexOf(u':') + 1), credentials);
    });
}

void WifiClient::joinHidden(const QString &adapter, const QString &ssid, const QString &security,
                            const QString &password)
{
    if (!active_ || busy()) return;
    if (ssid.isEmpty() || ssid.toUtf8().size() > 32 || ssid.contains(QChar::Null)) {
        reject(tr("Enter a network name between 1 and 32 UTF-8 bytes."));
        return;
    }
    if (security != u"personal" && security != u"open" && security != u"auto") {
        reject(tr("Select a supported Wi-Fi security type."));
        return;
    }
    if (security == u"open" && !password.isEmpty()) {
        reject(tr("An open Wi-Fi network does not use a password."));
        return;
    }
    perform(&WifiBackend::adapters, adapter, [&](auto &backend, const QString &id) {
        backend.joinHidden(id, ssid, security, password);
    });
}

void WifiClient::setRadioEnabled(const QString &id, bool enabled)
{
    perform(&WifiBackend::radios, id, [enabled](auto &backend, const QString &radio) {
        backend.setRadioEnabled(radio, enabled);
    });
}

void WifiClient::setWiredConnected(const QString &id, bool connected)
{
    perform(&WifiBackend::wired, id, [connected](auto &backend, const QString &link) {
        backend.setWiredConnected(link, connected);
    });
}

void WifiClient::setAutoConnect(const QString &id, bool enabled)
{
    perform(&WifiBackend::savedNetworks, id, [enabled](auto &backend, const QString &profile) {
        backend.setAutoConnect(profile, enabled);
    });
}

void WifiClient::forgetNetwork(const QString &id)
{
    perform(&WifiBackend::savedNetworks, id, [](auto &backend, const QString &profile) {
        backend.forgetNetwork(profile);
    });
}

void WifiClient::cancel()
{
    if (busy()) operation_->cancel();
}

} // namespace HyprShelld
