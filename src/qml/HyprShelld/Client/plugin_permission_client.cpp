#include "plugin_permission_client.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QPointer>
#include <QVariantMap>
#include <utility>

namespace HyprShelld {
namespace {

const QString service = QStringLiteral("org.hyprshelld.Coordinator1");
const QString path = QStringLiteral("/org/hyprshelld/Coordinator1/PluginPermissions");
const QString interface = QStringLiteral("org.hyprshelld.PluginPermissions1");

QDBusMessage call(const QString &method, const QVariantList &args)
{
    auto message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setArguments(args);
    return message;
}

void closeToken(const QDBusConnection &bus, const QString &token)
{
    if (!token.isEmpty())
        bus.asyncCall(call(QStringLiteral("Close"), {token}), 3000);
}

void watchDecisions(QDBusConnection &bus, QObject *receiver)
{
    bus.connect(service, path, interface, QStringLiteral("DecisionChanged"), receiver,
                SLOT(decisionChanged(QString,QString)));
}

} // namespace

PluginAreaRequest::PluginAreaRequest(QObject *parent) : QObject(parent)
{
    watchDecisions(bus_, this);
    bus_.connect(service, path, interface, QStringLiteral("RequestExpired"), this, SLOT(requestExpired(QString)));
    auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &PluginAreaRequest::close);
}

PluginAreaRequest::~PluginAreaRequest()
{
    closeToken(bus_, token_);
}

void PluginAreaRequest::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (!active)
        close();
    emit activeChanged();
}

void PluginAreaRequest::begin(const QString &instanceId, const QString &planDigest)
{
    if (!active_ || status_ == QStringLiteral("waiting") || status_ == QStringLiteral("prompt")
        || instanceId.isEmpty() || planDigest.isEmpty())
        return;
    close();
    send(QStringLiteral("Begin"), {instanceId, planDigest});
}

void PluginAreaRequest::respond(const QString &choice)
{
    if (!active_ || status_ != QStringLiteral("prompt") || token_.isEmpty())
        return;
    if (choice != QStringLiteral("once") && choice != QStringLiteral("allow-while-using")
        && choice != QStringLiteral("deny"))
        return;
    send(QStringLiteral("Respond"), {token_, choice});
}

void PluginAreaRequest::close()
{
    ++generation_;
    closeToken(bus_, std::exchange(token_, {}));
    status_ = QStringLiteral("idle");
    componentId_.clear();
    componentName_.clear();
    packageDigest_.clear();
    version_.clear();
    area_.clear();
    emit changed();
}

void PluginAreaRequest::decisionChanged(const QString &componentId, const QString &packageDigest)
{
    if (componentId == componentId_ && packageDigest == packageDigest_
        && (status_ == QStringLiteral("area") || status_ == QStringLiteral("denied")))
        close();
}

void PluginAreaRequest::requestExpired(const QString &token)
{
    if (token.isEmpty() || token != token_)
        return;
    ++generation_;
    token_.clear();
    area_.clear();
    status_ = QStringLiteral("expired");
    emit changed();
}

void PluginAreaRequest::send(const QString &method, const QVariantList &arguments)
{
    status_ = QStringLiteral("waiting");
    emit changed();
    // A dismissed or destroyed panel can still receive a newly minted token.
    // Keep its reply watcher alive long enough to release it.
    const int timeout = method == QStringLiteral("Complete") ? 65000 : 6000;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call(method, arguments), timeout));
    connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
            [client = QPointer(this), generation = generation_, bus = bus_, watcher, method] {
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        const auto value = reply.isError() ? QVariantMap{} : reply.value();
        if (!client || generation != client->generation_ || !client->active_) {
            closeToken(bus, value.value(QStringLiteral("token")).toString());
            return;
        }
        client->accept(value, method);
    });
}

void PluginAreaRequest::accept(const QVariantMap &result, const QString &method)
{
    const auto status = result.value(QStringLiteral("status")).toString();
    const auto returnedToken = result.value(QStringLiteral("token")).toString();
    const auto componentId = result.value(QStringLiteral("componentId")).toString();
    if (!componentId.isEmpty()) {
        componentId_ = componentId;
        componentName_ = result.value(QStringLiteral("name")).toString();
        version_ = result.value(QStringLiteral("version")).toString();
        packageDigest_ = result.value(QStringLiteral("packageDigest")).toString();
    }
    if (method != QStringLiteral("Complete") && !returnedToken.isEmpty()
        && (token_.isEmpty() || returnedToken == token_)
        && (status == QStringLiteral("ready") || (status == QStringLiteral("prompt") && !componentId_.isEmpty()))) {
        token_ = returnedToken;
        if (status == QStringLiteral("ready")) {
            send(QStringLiteral("Complete"), {token_});
            return;
        }
        status_ = status;
    } else {
        closeToken(bus_, std::exchange(token_, {}));
        if (status == QStringLiteral("area") && method == QStringLiteral("Complete")
            && !result.value(QStringLiteral("area")).toString().isEmpty()) {
            area_ = result.value(QStringLiteral("area")).toString();
            status_ = status;
        } else if (status == QStringLiteral("denied") || status == QStringLiteral("busy")
                   || status == QStringLiteral("expired")) {
            status_ = status;
        } else {
            status_ = QStringLiteral("unavailable");
        }
    }
    emit changed();
}

PluginManualArea::PluginManualArea(QObject *parent) : QObject(parent)
{
    auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    watcher->addWatchedService(QStringLiteral("org.hyprshelld.Config1"));
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &PluginManualArea::refresh);
}

void PluginManualArea::open(const QString &instanceId, const QString &planDigest)
{
    if (instanceId_ == instanceId && planDigest_ == planDigest && !failed_)
        return;
    instanceId_ = instanceId;
    planDigest_ = planDigest;
    refresh();
}

void PluginManualArea::close()
{
    instanceId_.clear();
    planDigest_.clear();
    refresh();
}

void PluginManualArea::refresh()
{
    const auto generation = ++generation_;
    city_.clear();
    failed_ = false;
    busy_ = !instanceId_.isEmpty() && !planDigest_.isEmpty();
    emit changed();
    if (!busy_)
        return;
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(
        call(QStringLiteral("GetManualArea"), {instanceId_, planDigest_}), 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        const QDBusPendingReply<QString> result = *watcher;
        watcher->deleteLater();
        if (generation != generation_) return;
        busy_ = false;
        failed_ = result.isError();
        if (!failed_) city_ = result.value();
        emit changed();
    });
}

void PluginManualArea::save(const QString &label)
{
    if (busy_ || instanceId_.isEmpty() || planDigest_.isEmpty()) return;
    const auto generation = ++generation_;
    const auto city = label.trimmed().normalized(QString::NormalizationForm_C);
    busy_ = true;
    failed_ = false;
    emit changed();
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(
        call(QStringLiteral("SetManualArea"), {instanceId_, planDigest_, city}), 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation, city] {
        const QDBusPendingReply<bool> result = *watcher;
        watcher->deleteLater();
        if (generation != generation_) return;
        busy_ = false;
        failed_ = result.isError() || !result.value();
        if (!failed_) city_ = city;
        emit changed();
        if (!failed_) emit saved();
    });
}

PluginPermissionPreference::PluginPermissionPreference(QObject *parent) : QObject(parent)
{
    watchDecisions(bus_, this);
    auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    watcher->addWatchedService(QStringLiteral("org.hyprshelld.Config1"));
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &PluginPermissionPreference::invalidate);
}

void PluginPermissionPreference::setComponentId(const QString &id)
{
    if (componentId_ == id)
        return;
    componentId_ = id;
    invalidate();
    emit identityChanged();
}

void PluginPermissionPreference::setPackageDigest(const QString &digest)
{
    if (packageDigest_ == digest)
        return;
    packageDigest_ = digest;
    invalidate();
    emit identityChanged();
}

void PluginPermissionPreference::invalidate()
{
    const auto generation = ++generation_;
    busy_ = false;
    failed_ = false;
    decision_.clear();
    emit changed();
    QMetaObject::invokeMethod(this, [this, generation] {
        if (generation == generation_)
            refresh();
    }, Qt::QueuedConnection);
}

void PluginPermissionPreference::decisionChanged(const QString &id, const QString &digest)
{
    if (id == componentId_ && digest == packageDigest_)
        refresh();
}

void PluginPermissionPreference::refresh()
{
    if (componentId_.isEmpty() || packageDigest_.isEmpty())
        return;
    const auto generation = ++generation_;
    busy_ = true;
    failed_ = false;
    emit changed();
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(
        call(QStringLiteral("GetDecision"), {componentId_, packageDigest_}), 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        const QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (generation != generation_)
            return;
        busy_ = false;
        const auto value = reply.isError() ? QString() : reply.value();
        if (value == QStringLiteral("ask") || value == QStringLiteral("deny") || value == QStringLiteral("allow-while-using")) {
            decision_ = value;
        } else {
            decision_.clear();
            failed_ = true;
        }
        emit changed();
    });
}

void PluginPermissionPreference::reset()
{
    if (busy_ || (decision_ != QStringLiteral("allow-while-using") && decision_ != QStringLiteral("deny")))
        return;
    const auto generation = ++generation_;
    busy_ = true;
    failed_ = false;
    emit changed();
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(
        call(QStringLiteral("ResetDecision"), {componentId_, packageDigest_}), 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation] {
        const QDBusPendingReply<bool> reply = *watcher;
        watcher->deleteLater();
        if (generation != generation_)
            return;
        if (!reply.isError() && reply.value()) {
            refresh();
            return;
        }
        busy_ = false;
        failed_ = true;
        emit changed();
    });
}

} // namespace HyprShelld
