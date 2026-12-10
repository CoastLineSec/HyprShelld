#include "clock_sync.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include <utility>

namespace HyprShelld {
namespace {

const QString timedate = QStringLiteral("org.freedesktop.timedate1");
const QString timePath = QStringLiteral("/org/freedesktop/timedate1");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString overrideName = QStringLiteral("SYSTEMD_TIMEDATED_NTP_SERVICES");
const QStringList serviceProperties{"Environment", "PassEnvironment", "EnvironmentFiles"};

// SetNTP can stop every listed provider and choose a different one on enable.
// Honor systemd's basename precedence, including masks, and require one choice.
QString singleProvider(const QStringList &directories)
{
    QSet<QString> seen;
    QString provider;
    static const QRegularExpression serviceName(QStringLiteral("^[a-zA-Z0-9_.:-]+\\.service$"));
    for (const auto &path : directories) {
        const QDir dir(path);
        if (!dir.exists()) continue;
        if (!dir.isReadable()) return {};
        const auto files = dir.entryInfoList({"*.list"}, QDir::Files | QDir::System | QDir::Hidden);
        for (const auto &file : files) {
            if (seen.contains(file.fileName())) continue;
            seen.insert(file.fileName());
            if (file.isSymLink() && file.canonicalFilePath() == "/dev/null") continue;
            if (!file.isFile() || file.size() > 65536) return {};
            QFile input(file.filePath());
            if (!input.open(QIODevice::ReadOnly)) return {};
            while (!input.atEnd()) {
                const auto line = input.readLine(2049).trimmed();
                if (line.isEmpty() || line.startsWith('#')) continue;
                const auto name = QString::fromUtf8(line);
                if (!serviceName.match(name).hasMatch() || (!provider.isEmpty() && provider != name))
                    return {};
                provider = name;
            }
            if (input.error() != QFileDevice::NoError) return {};
        }
    }
    return provider;
}

// The time service can override the on-disk list. Check its unit settings
// only for an explicit change. Never read environment files or retain values.
bool usesStandardList(const QString &property, const QVariant &value)
{
    if (property == "EnvironmentFiles") {
        if (value.metaType() != QMetaType::fromType<QDBusArgument>()) return false;
        const auto files = value.value<QDBusArgument>();
        if (files.currentSignature() != "a(sb)") return false;
        files.beginArray();
        const bool empty = files.atEnd();
        files.endArray();
        return empty;
    }
    if (value.metaType().id() != QMetaType::QStringList) return false;
    for (const auto &line : value.toStringList()) {
        if (line == overrideName || line.startsWith(overrideName + u'=')) return false;
    }
    return true;
}

QString writeError(const QDBusError &error)
{
    if (error.type() == QDBusError::AccessDenied || error.name().endsWith(".NotAuthorized")
        || error.name().endsWith(".Cancelled") || error.name().endsWith(".Canceled"))
        return ClockSync::tr("Permission was denied or canceled. Check that a desktop authentication agent is running.");
    if (error.name().endsWith(".InteractiveAuthorizationRequired") || error.name().endsWith(".NoAgent"))
        return ClockSync::tr("A desktop authentication agent is required to change network time.");
    return ClockSync::tr("Couldn’t confirm the change. Refresh the status before trying again.");
}

} // namespace

ClockSync::ClockSync(QObject *parent)
    : ClockSync(QDBusConnection::systemBus(),
                {"/etc/systemd/ntp-units.d", "/run/systemd/ntp-units.d",
                 "/usr/local/lib/systemd/ntp-units.d", "/usr/lib/systemd/ntp-units.d"}, parent)
{
}

ClockSync::ClockSync(QDBusConnection system, QStringList providerDirectories, QObject *parent)
    : QObject(parent), system_(std::move(system)), providerDirectories_(std::move(providerDirectories))
{
    // The kernel synchronization flag does not emit change notifications.
    poll_.setSingleShot(true);
    connect(&poll_, &QTimer::timeout, this, &ClockSync::invalidate);
    system_.connect(timedate, timePath, properties, QStringLiteral("PropertiesChanged"),
                    this, SLOT(propertiesChanged(QString,QVariantMap,QStringList)));
    auto *service = new QDBusServiceWatcher(timedate, system_,
                                            QDBusServiceWatcher::WatchForRegistration, this);
    connect(service, &QDBusServiceWatcher::serviceRegistered, this, [this] {
        if (!reading_) invalidate();
    });
}

bool ClockSync::canChange() const
{
    return active_ && !busy() && !provider_.isEmpty() && restriction_.isEmpty();
}

void ClockSync::setActive(bool active)
{
    if (active_ == active) return;
    active_ = active;
    poll_.stop();
    ++generation_;
    reading_ = invalidated_ = false;
    // A dispatched system authorization may outlive the page. Never repeat it.
    if (action_ != Action::Write) action_ = Action::Observe;
    providerBlocked_ = false;
    provider_.clear();
    restriction_.clear();
    error_.clear();
    status_ = QStringLiteral("loading");
    automatic_ = false;
    confirmedOff_ = false;
    emit activeChanged();
    emit changed();
    if (active_ && !busy()) read();
}

void ClockSync::propertiesChanged(const QString &interface, const QVariantMap &values,
                                  const QStringList &invalidated)
{
    if (interface != timedate) return;
    for (const auto &name : {"CanNTP", "NTP", "NTPSynchronized"}) {
        if (values.contains(name) || invalidated.contains(name)) {
            invalidate();
            return;
        }
    }
}

void ClockSync::invalidate()
{
    if (!active_) return;
    if (reading_ || busy()) {
        invalidated_ = true;
        return;
    }
    read();
}

void ClockSync::refresh()
{
    if (!active_ || busy()) return;
    error_.clear();
    action_ = Action::Refresh;
    if (providerBlocked_) {
        poll_.stop();
        ++generation_;
        reading_ = false;
        checkOverrides(0);
    } else {
        read();
    }
    emit changed();
}

void ClockSync::read()
{
    poll_.stop();
    const auto generation = ++generation_;
    reading_ = true;
    invalidated_ = false;
    auto message = QDBusMessage::createMethodCall(timedate, timePath, properties, QStringLiteral("GetAll"));
    message << timedate;
    auto *call = new QDBusPendingCallWatcher(system_.asyncCall(message, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation] {
        const QDBusPendingReply<QVariantMap> reply = *call;
        call->deleteLater();
        if (generation != generation_) return;
        reading_ = false;
        const auto previousProvider = provider_;
        provider_.clear();
        restriction_.clear();
        automatic_ = false;
        const auto state = reply.isError() ? QVariantMap{} : reply.value();
        const auto canNtp = state.value("CanNTP");
        const auto ntp = state.value("NTP");
        const auto synced = state.value("NTPSynchronized");
        const bool complete = canNtp.metaType().id() == QMetaType::Bool && ntp.metaType().id() == QMetaType::Bool
            && synced.metaType().id() == QMetaType::Bool;
        // A system with no installed provider can still report NTP off.
        confirmedOff_ = complete && !ntp.toBool();
        if (reply.isError()) {
            status_ = QStringLiteral("unavailable");
            restriction_ = tr("The system time service is unavailable. Refresh to check again.");
        } else if (!complete) {
            status_ = QStringLiteral("error");
            restriction_ = tr("The system returned incomplete clock information. Refresh to check again.");
        } else if (!canNtp.toBool()) {
            status_ = QStringLiteral("unavailable");
            restriction_ = tr("The system has no available network time service.");
        } else {
            automatic_ = ntp.toBool();
            status_ = !automatic_ ? QStringLiteral("off") : synced.toBool()
                ? QStringLiteral("synchronized") : QStringLiteral("waiting");
            provider_ = singleProvider(providerDirectories_);
            if (provider_.isEmpty())
                restriction_ = tr("A single time provider couldn’t be identified. Manage synchronization in your system configuration.");
            else if (providerBlocked_)
                restriction_ = tr("The system’s provider selection couldn’t be verified. Manage synchronization in your system configuration.");
        }
        if (action_ == Action::Preflight) {
            if (provider_.isEmpty() || provider_ != previousProvider || invalidated_) {
                error_ = tr("Network time settings changed or are unavailable. Review the status before trying again.");
            } else if (automatic_ != requested_) {
                write();
                return;
            }
        } else if (action_ == Action::Verify && error_.isEmpty()
                   && (provider_.isEmpty() || automatic_ != requested_)) {
            error_ = tr("The system didn’t confirm the requested network time setting. Refresh to check again.");
        }
        finish();
    });
}

void ClockSync::setAutomatic(bool enabled)
{
    if (!canChange() || enabled == automatic_) return;
    poll_.stop();
    ++generation_;
    reading_ = invalidated_ = false;
    action_ = Action::Preflight;
    requested_ = enabled;
    error_.clear();
    checkOverrides(0);
    emit changed();
}

void ClockSync::checkOverrides(int index)
{
    if (index == serviceProperties.size()) {
        providerBlocked_ = false;
        read();
        return;
    }
    const auto generation = generation_;
    auto message = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.systemd1"),
        QStringLiteral("/org/freedesktop/systemd1/unit/systemd_2dtimedated_2eservice"),
        properties, QStringLiteral("Get"));
    message << QStringLiteral("org.freedesktop.systemd1.Service") << serviceProperties.at(index);
    auto *call = new QDBusPendingCallWatcher(system_.asyncCall(message, 5000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, generation, index] {
        const QDBusPendingReply<QDBusVariant> reply = *call;
        call->deleteLater();
        if (generation != generation_) return;
        if (reply.isError() || !usesStandardList(serviceProperties.at(index), reply.value().variant())) {
            providerBlocked_ = true;
            action_ = Action::Refresh;
            read();
            return;
        }
        checkOverrides(index + 1);
    });
}

void ClockSync::write()
{
    action_ = Action::Write;
    auto message = QDBusMessage::createMethodCall(timedate, timePath, timedate, QStringLiteral("SetNTP"));
    message.setInteractiveAuthorizationAllowed(true);
    message << requested_ << true;
    auto *call = new QDBusPendingCallWatcher(system_.asyncCall(message, 120000), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, call] {
        const QDBusPendingReply<> reply = *call;
        call->deleteLater();
        if (!active_) {
            action_ = Action::Observe;
            emit changed();
            return;
        }
        if (reply.isError()) error_ = writeError(reply.error());
        action_ = Action::Verify;
        read();
    });
}

void ClockSync::finish()
{
    action_ = Action::Observe;
    if (invalidated_) read();
    else poll_.start(status_ == "waiting" ? 5000 : 15000);
    emit changed();
}

} // namespace HyprShelld
