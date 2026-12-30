#include "battery_warnings.h"
#include "shared_runtime_directory.h"
#include "notificationd/banner_protocol.h"

#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#include <utility>

namespace HyprShelld {
namespace {
const QString notificationPath = QStringLiteral("/org/freedesktop/Notifications");

bool ambiguous(QDBusError::ErrorType error)
{
    return error == QDBusError::Timeout || error == QDBusError::TimedOut || error == QDBusError::NoReply
        || error == QDBusError::InvalidSignature || error == QDBusError::Disconnected;
}
}

// A runtime directory can outlive a login. A new bus starts a new session.
QString BatteryWarnings::runtimeFile(const QDBusConnection &session)
{
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        return {};
    const auto request = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetId"));
    const auto reply = session.call(request, QDBus::Block, 1000);
    const auto id = reply.arguments().value(0).toString().toLatin1();
    if (reply.type() != QDBusMessage::ReplyMessage || id.size() != 32 || QByteArray::fromHex(id).toHex() != id)
        return {};
    return QDir(runtime).filePath(QStringLiteral("hyprshelld/battery-warning-") + QString::fromLatin1(id));
}

BatteryWarnings::BatteryWarnings(QDBusConnection system, QDBusConnection notifications, QString runtimeFile,
                                 VerifyOwner shellOwner)
    : device_(std::move(system)), notifications_(std::move(notifications)),
      watcher_(BannerProtocol::server, notifications_, QDBusServiceWatcher::WatchForOwnerChange),
      verify_(std::move(shellOwner)), file_(std::move(runtimeFile))
{
    QFile record(file_);
    if (!file_.isEmpty() && record.open(QIODevice::ReadOnly)) {
        const auto value = record.read(16);
        if (value == "low")
            delivered_ = Level::Low;
        else if (value == "critical")
            delivered_ = Level::Critical;
    }
    if (verify_)
        watcher_.addWatchedService(BannerProtocol::shellServer);
    connect(&device_, &DisplayBattery::batteryChanged, this, [this] { evaluate(); });
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &name, const QString &oldOwner, const QString &owner) {
        (name == BannerProtocol::shellServer ? privateOwner_ : publicOwner_) = owner;
        const bool lost = !oldOwner.isEmpty() && oldOwner != privateOwner_ && oldOwner != publicOwner_;
        if (lost && openOwner_ == oldOwner) {
            openOwner_.clear();
            openId_ = 0;
        }
        if (lost && uncertainOwner_ == oldOwner) {
            uncertainOwner_.clear();
            uncertain_ = Level::None;
        } else if (owner.isEmpty()) {
            return;
        }
        retry_.stop();
        evaluate();
    });
    if (auto *bus = notifications_.interface()) {
        publicOwner_ = bus->serviceOwner(BannerProtocol::server).value();
        if (verify_)
            privateOwner_ = bus->serviceOwner(BannerProtocol::shellServer).value();
    }
    retry_.setSingleShot(true);
    retry_.setTimerType(Qt::PreciseTimer);
    connect(&retry_, &QTimer::timeout, this, [this] { evaluate(); });
}

void BatteryWarnings::setEnabled(bool enabled)
{
    enabled_ = enabled;
    if (!enabled) {
        retry_.stop();
        retryLevel_ = Level::None;
        closeWarning();
    }
    // Keep observing an already warned discharge until recharge, even during an opt-out.
    device_.setActive(enabled || delivered_ != Level::None || uncertain_ != Level::None || pending_);
    evaluate();
}

void BatteryWarnings::setDelivered(Level level)
{
    if (delivered_ == level)
        return;
    delivered_ = level;
    if (file_.isEmpty())
        return;
    if (level == Level::None) {
        QFile::remove(file_);
        return;
    }
    const auto parent = QFileInfo(file_).absolutePath();
    if (!ensureSharedRuntimeDirectory(parent) && !QDir().mkpath(parent))
        return;
    QSaveFile record(file_);
    const QByteArray value = level == Level::Low ? "low" : "critical";
    if (record.open(QIODevice::WriteOnly) && record.write(value) == value.size())
        record.commit();
}

void BatteryWarnings::closeWarning()
{
    if (!openId_)
        return;
    // The low warning may already have expired. Never make the next
    // delivery depend on a successful close or on reuse of this ID.
    auto request = QDBusMessage::createMethodCall(openOwner_, notificationPath,
                                                   BannerProtocol::server, "CloseNotification");
    request.setAutoStartService(false);
    request << std::exchange(openId_, 0u);
    openOwner_.clear();
    notifications_.send(request);
}

void BatteryWarnings::retryLater(Level level)
{
    retryLevel_ = level;
    retry_.start(retryDelayMs_);
    retryDelayMs_ = qMin(60000, retryDelayMs_ * 4);
}

void BatteryWarnings::evaluate(Level fallback)
{
    const auto sample = device_.battery();
    if (sample.isEmpty())
        return;
    const auto state = sample.value("state").toString();
    if (state == "charging" || state == "fully-charged" || state == "pending-charge") {
        if (!charging_)
            ++cycle_;
        charging_ = true;
        retry_.stop();
        retryLevel_ = Level::None;
        uncertain_ = Level::None;
        uncertainOwner_.clear();
        closeWarning();
        setDelivered(Level::None);
        if (!enabled_ && !pending_)
            device_.setActive(false);
        return;
    }
    if (state != "discharging" && state != "empty" && state != "pending-discharge")
        return;
    charging_ = false;
    const uint level = sample.value("warningLevel").toUInt();
    const auto warning = level == 3 ? Level::Low : (level == 4 || level == 5) ? Level::Critical : Level::None;
    if (warning != retryLevel_) {
        retry_.stop();
        retryLevel_ = Level::None;
        retryDelayMs_ = 2000;
    }
    if (!enabled_ || pending_ || retry_.isActive() || warning <= delivered_ || warning <= uncertain_)
        return;

    // notificationd uses distinct bus connections for its two endpoints.
    // Prefer an incumbent desktop provider, otherwise use the shell's slots.
    const bool ups = sample.value("kind") == QStringLiteral("ups");
    const bool shell = !publicOwner_.isEmpty() && verify_ && verify_(publicOwner_);
    if (verify_ && (publicOwner_.isEmpty() || shell) && fallback != warning) {
        if (privateOwner_.isEmpty())
            notifications_.asyncCall(BannerProtocol::startShellService());
        else if (verify_(privateOwner_))
            return send(warning, ups, Route::Shell);
    }
    if (publicOwner_.isEmpty())
        return retryLater(warning);
    send(warning, ups, shell ? Route::ShellFallback : Route::Desktop);
}

void BatteryWarnings::send(Level level, bool ups, Route route)
{
    const auto owner = route == Route::Shell ? privateOwner_ : publicOwner_;
    pending_ = true;
    const bool critical = level == Level::Critical;
    const auto title = ups ? (critical ? tr("Critically low UPS battery") : tr("Low UPS battery"))
                           : (critical ? tr("Critically low battery") : tr("Low battery"));
    const auto body = critical ? tr("Save your work and connect to power.") : tr("Connect to power to recharge.");
    const QVariantMap hints{{"urgency", QVariant::fromValue(quint8(critical ? 2 : 1))},
                            {"category", QStringLiteral("device")}};
    auto request = QDBusMessage::createMethodCall(owner, notificationPath, BannerProtocol::server, "Notify");
    request.setAutoStartService(false);
    request << tr("Power") << quint32(0) << QStringLiteral("battery-caution") << title << body
            << QStringList{} << hints << (route == Route::Desktop ? -1 : (critical ? 0 : 15000));
    const auto cycle = cycle_;
    auto *call = new QDBusPendingCallWatcher(notifications_.asyncCall(request, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, cycle, level, owner, route] {
        const QDBusPendingReply<quint32> reply = *call;
        call->deleteLater();
        pending_ = false;
        const bool current = owner == (route == Route::Shell ? privateOwner_ : publicOwner_);
        Level fallback = Level::None;
        // An external receiver may acknowledge delivery without returning
        // a usable ID. Repeating that request could show the alert twice.
        if (!reply.isError() && (route == Route::Desktop || reply.value() != 0)) {
            if (cycle_ == cycle)
                setDelivered(level);
            closeWarning();
            if (route != Route::Desktop && current) {
                openOwner_ = owner;
                openId_ = reply.value();
                if (!enabled_ || cycle_ != cycle)
                    closeWarning();
            }
        } else if (cycle_ == cycle && current) {
            if (ambiguous(reply.error().type())) {
                // A slow receiver may already have displayed the warning.
                // A change at the other endpoint does not justify a resend.
                uncertain_ = level;
                uncertainOwner_ = owner;
            } else if (route == Route::Shell && !publicOwner_.isEmpty()) {
                fallback = level;
            } else if (enabled_) {
                retryLater(level);
            }
        }
        if (!enabled_ && delivered_ == Level::None && uncertain_ == Level::None)
            device_.setActive(false);
        evaluate(fallback);
    });
}

} // namespace HyprShelld
