#include "bluetooth_client.h"

#include <QCryptographicHash>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <ctime>

namespace HyprShelld {
namespace {
constexpr uint maxVisibilitySeconds = 180;

qint64 bootMilliseconds()
{
    timespec now{};
    if (clock_gettime(CLOCK_BOOTTIME, &now) != 0) return -1;
    return now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

// BlueZ enforces expiry but reports only the configured duration. Share a
// display hint across Settings and the bar, scoped to this BlueZ instance.
QString deadlineFile(const QString &owner, const QString &path, const QVariantMap &row)
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) return {};
    const auto key = owner + u'/' + path + u'/' + row.value("address").toString();
    const auto hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
    return runtime + QStringLiteral("/hyprshelld-visibility-") + QString::fromLatin1(hash);
}
}

QString BluetoothClient::adapterAction() const
{
    switch (adapterAction_) {
    case AdapterAction::Power: return QStringLiteral("power");
    case AdapterAction::Name: return QStringLiteral("name");
    case AdapterAction::Timeout:
    case AdapterAction::Show: return QStringLiteral("show");
    case AdapterAction::Hide:
    case AdapterAction::HideUnsafe: return QStringLiteral("hide");
    case AdapterAction::None: return {};
    }
    return {};
}

bool BluetoothClient::setPowered(const QString &address, bool powered)
{
    if (!available() || loading() || busy() || !pendingDevicePath_.isEmpty() || discoveryOpen()) return false;
    const auto row = byPath_.value(pathFor(address));
    if (!row.value("powerKnown").toBool() || row.value("powered").toBool() == powered) return false;
    if (powered && row.value("blocked").toBool()) {
        error_ = tr("Bluetooth is blocked. Check the hardware switch or airplane mode.");
        emit changed();
        return false;
    }
    writeAdapter(address, AdapterAction::Power, powered);
    return true;
}

bool BluetoothClient::renameAdapter(const QString &address, const QString &name)
{
    if (!available() || loading() || busy() || !pendingDevicePath_.isEmpty() || discoveryOpen()
        || address != deviceAdapter_ || !validAdapterName(name)) return false;
    const auto row = byPath_.value(pathFor(address));
    if (row.isEmpty() || row.value("name") == name.trimmed()) return false;
    writeAdapter(address, AdapterAction::Name, name.trimmed());
    return true;
}

bool BluetoothClient::setDiscoverable(const QString &address, bool discoverable)
{
    if (!available() || loading() || busy() || address != deviceAdapter_) return false;
    const auto row = byPath_.value(pathFor(address));
    const auto current = row.value("discoverable");
    if (!current.isValid() || current.toBool() == discoverable) return false;
    if (!discoverable) {
        writeAdapter(address, AdapterAction::Hide, false);
        return true;
    }
    if (!row.value("powered").toBool() || row.value("blocked").toBool()
        || !pendingDevicePath_.isEmpty() || discoveryOpen() || !row.contains("discoverableTimeout")) return false;
    const auto timeout = row.value("discoverableTimeout").toUInt();
    if (timeout == 0 || timeout > maxVisibilitySeconds)
        writeAdapter(address, AdapterAction::Timeout, maxVisibilitySeconds);
    else
        writeAdapter(address, AdapterAction::Show, true);
    return true;
}

void BluetoothClient::writeAdapter(const QString &address, AdapterAction action, const QVariant &value)
{
    QString property;
    switch (action) {
    case AdapterAction::Power: property = QStringLiteral("Powered"); break;
    case AdapterAction::Name: property = QStringLiteral("Alias"); break;
    case AdapterAction::Timeout: property = QStringLiteral("DiscoverableTimeout"); break;
    case AdapterAction::Show:
    case AdapterAction::Hide:
    case AdapterAction::HideUnsafe: property = QStringLiteral("Discoverable"); break;
    case AdapterAction::None: return;
    }
    error_.clear();
    confirming_ = false;
    targetAddress_ = address;
    targetPath_ = pathFor(address);
    adapterAction_ = action;
    adapterValue_ = value;
    auto message = QDBusMessage::createMethodCall(owner_, targetPath_, "org.freedesktop.DBus.Properties", "Set");
    message << QStringLiteral("org.bluez.Adapter1") << property << QVariant::fromValue(QDBusVariant(value));
    message.setAutoStartService(false);
    message.setInteractiveAuthorizationAllowed(true);
    auto *watch = new QDBusPendingCallWatcher(bus_.asyncCall(message, 120000), this);
    connect(watch, &QDBusPendingCallWatcher::finished, this, [this, watch, operation = ++operation_] {
        watch->deleteLater();
        if (operation != operation_) return;
        const QDBusPendingReply<> reply = *watch;
        if (reply.isError()) {
            const auto reason = reply.error().name();
            if (adapterAction_ == AdapterAction::HideUnsafe || adapterAction_ == AdapterAction::Hide)
                finishRequest(tr("Could not stop discoverability. This computer may still be visible."));
            else if (reply.error().type() == QDBusError::AccessDenied || reason.endsWith(u".NotAuthorized")
                     || reason.endsWith(u".InteractiveAuthorizationRequired"))
                finishRequest(tr("Permission to change the Bluetooth adapter was denied."));
            else if (reason.endsWith(u".Blocked"))
                finishRequest(tr("Bluetooth is blocked. Check the hardware switch or airplane mode."));
            else if (adapterAction_ == AdapterAction::Name)
                finishRequest(tr("Could not change the Bluetooth name."));
            else if (adapterAction_ == AdapterAction::Power)
                finishRequest(tr("Could not change Bluetooth power. Check the adapter and airplane mode."));
            else
                finishRequest(tr("Could not start temporary discoverability."));
        } else {
            confirming_ = true;
            // BlueZ can acknowledge Alias before the controller reports its new name.
            if (adapterAction_ == AdapterAction::Name) nameConfirmation_.start();
        }
        refresh();
    });
    emit changed();
}

void BluetoothClient::checkAdapterRequest()
{
    if (pathFor(targetAddress_) != targetPath_) {
        finishRequest(tr("The selected Bluetooth adapter is no longer available."));
        return;
    }
    if (!confirming_) return;
    const auto row = byPath_.value(targetPath_);
    const auto timeout = row.value("discoverableTimeout").toUInt();
    const auto visible = row.value("discoverable");
    bool confirmed = false;
    switch (adapterAction_) {
    case AdapterAction::Power:
        confirmed = row.value("powerKnown").toBool() && row.value("powered") == adapterValue_;
        break;
    case AdapterAction::Name:
        confirmed = row.value("name") == adapterValue_;
        if (!confirmed && nameConfirmation_.isActive()) return;
        break;
    case AdapterAction::Timeout:
        if (deviceAdapter_ == targetAddress_ && row.value("powered").toBool() && !row.value("blocked").toBool()
            && visible.isValid() && !visible.toBool() && timeout == maxVisibilitySeconds) {
            writeAdapter(deviceAdapter_, AdapterAction::Show, true);
            return;
        }
        break;
    case AdapterAction::Show:
        if (visible.toBool() && (timeout == 0 || timeout > maxVisibilitySeconds)) {
            // Another client may have changed the timeout between the two operations.
            writeAdapter(row.value("address").toString(), AdapterAction::HideUnsafe, false);
            return;
        }
        confirmed = visible.toBool();
        break;
    case AdapterAction::Hide:
    case AdapterAction::HideUnsafe:
        confirmed = visible.isValid() && !visible.toBool();
        if (confirmed && adapterAction_ == AdapterAction::HideUnsafe) {
            finishRequest(tr("Stopped discoverability because the time limit changed."));
            return;
        }
        break;
    case AdapterAction::None: return;
    }
    finishRequest(confirmed ? QString{} : tr("Bluetooth did not confirm the adapter change."));
}

void BluetoothClient::finishRequest(const QString &error)
{
    ++operation_;
    nameConfirmation_.stop();
    confirming_ = false;
    targetPath_.clear();
    targetAddress_.clear();
    adapterAction_ = AdapterAction::None;
    adapterValue_.clear();
    error_ = error;
}

void BluetoothClient::trackVisibility(const QString &path, const QVariantMap &previous, const QVariantMap &row)
{
    const bool same = previous.value("address") == row.value("address");
    const bool visible = row.value("discoverable").toBool();
    const auto timeout = row.value("discoverableTimeout").toUInt();
    if (same && previous.value("discoverable").toBool() && visible
        && previous.value("discoverableTimeout") == row.value("discoverableTimeout")) return;
    visibilityDeadlines_.remove(path);
    if (previous.value("discoverable").toBool()) {
        const auto file = deadlineFile(owner_, path, previous);
        if (!file.isEmpty()) QFile::remove(file);
    }
    if (!visible || timeout == 0 || timeout > maxVisibilitySeconds) return;
    const auto now = bootMilliseconds();
    if (now < 0) return;
    const auto file = deadlineFile(owner_, path, row);
    const auto latest = now + timeout * 1000;
    if (same && previous.value("discoverable").isValid() && !previous.value("discoverable").toBool()) {
        visibilityDeadlines_.insert(path, latest);
        if (file.isEmpty()) return;
        QSaveFile hint(file);
        if (hint.open(QIODevice::WriteOnly)) {
            hint.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            hint.write(QByteArray::number(latest));
            hint.commit();
        }
    } else if (!file.isEmpty()) {
        const QFileInfo info(file);
        QFile hint(file);
        if (!info.isFile() || info.isSymLink() || info.size() > 20 || !hint.open(QIODevice::ReadOnly)) return;
        const auto deadline = hint.read(20).toLongLong();
        if (deadline > now && deadline <= latest) visibilityDeadlines_.insert(path, deadline);
    }
}

void BluetoothClient::updateCountdown()
{
    countdown_.stop();
    int seconds = -1;
    const auto deadline = visibilityDeadlines_.value(pathFor(deviceAdapter_));
    if (deadline > 0) {
        const auto now = bootMilliseconds();
        if (now >= 0) {
            const auto ms = qMax<qint64>(0, deadline - now);
            seconds = int((ms + 999) / 1000);
            if (ms > 0) countdown_.start(int((ms - 1) % 1000) + 1);
        }
    }
    if (remainingSeconds_ == seconds) return;
    remainingSeconds_ = seconds;
    emit discoverableSecondsChanged();
}

}
