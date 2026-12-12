#include "plugin_permission_service.h"
#include "component_plan_controller.h"
#include "component/component_contract.h"
#include "component/declarative_document.h"
#include "application/session_bus_peer.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QPointer>
#include <QUuid>

#include <algorithm>

namespace HyprShelld {
namespace {

const QString configName = QStringLiteral("org.hyprshelld.Config1");
const QString operation = QString::fromLatin1(Components::approximateLocationCapability);
const QString ask = QStringLiteral("ask");
const QString deny = QStringLiteral("deny");
const QString allow = QStringLiteral("allow-while-using");
constexpr int requestLifetimeMs = 60000;

QVariantMap status(const QString &value)
{
    return {{QStringLiteral("status"), value}};
}

QDBusMessage configCall(const QString &owner, const QString &method, const QVariantList &arguments)
{
    auto call = QDBusMessage::createMethodCall(owner, QStringLiteral("/org/hyprshelld/Config1/Components"),
        QStringLiteral("org.hyprshelld.ComponentConfig1"), method);
    call.setAutoStartService(false);
    call.setArguments(arguments);
    return call;
}

} // namespace

PluginPermissionService::PluginPermissionService(ComponentPlanController *plan, QDBusConnection bus,
                                                AreaProvider areaProvider, PeerCheck verifyPeer)
    : plan_(plan), bus_(std::move(bus)), provider_(std::move(areaProvider)), verifyPeer_(std::move(verifyPeer)),
      watcher_(configName, bus_, QDBusServiceWatcher::WatchForOwnerChange)
{
    expiry_.setSingleShot(true);
    connect(&expiry_, &QTimer::timeout, this, &PluginPermissionService::invalidate);
    connect(plan_, &ComponentPlanController::runtimeChanged, this, [this] {
        if (request_ && !current(*request_)) invalidate();
    });
    connect(&watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &name, const QString &oldOwner, const QString &) {
        if (oldOwner.isEmpty()) return;
        if (name == configName) invalidate();
        if (name == visibleOwner_) {
            finish();
            watcher_.removeWatchedService(visibleOwner_);
            visibleOwner_.clear();
            emit desktopVisibilityChanged();
        }
    });
}

bool PluginPermissionService::isTrustedPeer(const QString &owner, Role role) const
{
    if (owner.isEmpty() || !owner.startsWith(u':') || !bus_.interface()) return false;
    if (verifyPeer_) return verifyPeer_(owner, role);
    return role == Role::Bar
        ? isSessionBusPeer(bus_, owner, "hyprshelld-bard.service", HYPRSHELLD_PERMISSION_BAR_EXECUTABLE)
        : isSessionBusPeer(bus_, owner, nullptr, HYPRSHELLD_PERMISSION_SETTINGS_EXECUTABLE);
}

QString PluginPermissionService::sender(Role role)
{
    const auto who = calledFromDBus() ? message().service() : QString{};
    if (isTrustedPeer(who, role)) return who;
    if (calledFromDBus()) sendErrorReply(QDBusError::AccessDenied, QStringLiteral("This operation requires the trusted shell client."));
    return {};
}

QString PluginPermissionService::configOwner() const
{
    return bus_.interface() ? bus_.interface()->serviceOwner(configName).value() : QString{};
}

QString PluginPermissionService::readDecision(const QString &owner, const QString &component,
                                             const QString &digest, const Request *active) const
{
    if (owner.isEmpty()) return {};
    QVariantList args{component, digest, operation};
    if (active) args << active->instance << QVariant::fromValue(active->revision);
    const QDBusReply<QString> reply = bus_.call(configCall(owner, active ? QStringLiteral("GetActivePluginDecision")
        : QStringLiteral("GetPluginDecision"), args), QDBus::Block, 1000);
    const auto value = reply.value();
    if (!reply.isValid() || (value != ask && value != deny && value != allow) || owner != configOwner()) return {};
    return value;
}

bool PluginPermissionService::writeDecision(const QString &owner, const QString &component, const QString &digest,
                                           const QString &expected, const QString &decision, const Request *active) const
{
    if (owner.isEmpty()) return false;
    const QDBusReply<bool> reply = bus_.call(configCall(owner, QStringLiteral("SetPluginDecision"),
        {component, digest, operation, expected, decision, active ? active->instance : QString{},
         QVariant::fromValue<quint64>(active ? active->revision : 0)}), QDBus::Block, 1000);
    return reply.isValid() && reply.value() && owner == configOwner();
}

bool PluginPermissionService::current(const Request &request) const
{
    const auto *artifact = plan_->artifact();
    if (!artifact || artifact->digest != request.planDigest || request.deadline.hasExpired()
        || visibleOwner_ != request.owner || request.configOwner != configOwner()
        || !plan_->installedAreaPlugin(request.component, request.digest)) return false;
    const auto it = artifact->plan.instances.constFind(request.instance);
    return it != artifact->plan.instances.cend() && it->componentId == request.component
        && it->packageDigest == request.digest && it->runtimeKind == u"declarative-area-v1";
}

bool PluginPermissionService::ownsRequest(const QString &owner, const QString &token)
{
    if (!request_ || owner.isEmpty() || owner != request_->owner || token != request_->token) return false;
    if (current(*request_)) return true;
    invalidate();
    return false;
}

bool PluginPermissionService::isVisibleBar(const QString &owner) const
{
    return !owner.isEmpty() && owner == visibleOwner_ && isTrustedPeer(owner, Role::Bar);
}

void PluginPermissionService::SetDesktopVisible(bool visible)
{
    const QString owner = sender(Role::Bar);
    if (owner.isEmpty() || (visible && owner == visibleOwner_)) return;
    if (!visibleOwner_.isEmpty() && owner != visibleOwner_) return;
    invalidate();
    if (visible) {
        visibleOwner_ = owner;
        watcher_.addWatchedService(owner);
    } else {
        watcher_.removeWatchedService(owner);
        visibleOwner_.clear();
    }
    emit desktopVisibilityChanged();
}

QVariantMap PluginPermissionService::Begin(const QString &instanceId, const QString &surfacePlanDigest)
{
    const auto owner = sender(Role::Bar);
    const auto *artifact = plan_->artifact();
    if (owner.isEmpty() || owner != visibleOwner_ || !artifact || artifact->digest != surfacePlanDigest)
        return status(QStringLiteral("unavailable"));
    if (request_ && !current(*request_)) invalidate();
    if (request_) return status(QStringLiteral("busy"));
    const auto instance = artifact->plan.instances.constFind(instanceId);
    if (instance == artifact->plan.instances.cend() || instance->runtimeKind != u"declarative-area-v1")
        return status(QStringLiteral("unavailable"));
    const auto *entry = plan_->installedAreaPlugin(instance->componentId, instance->packageDigest);
    if (!entry) return status(QStringLiteral("unavailable"));
    Request pending{owner, configOwner(), instance->componentId, instance->packageDigest, instanceId,
                    artifact->digest, artifact->plan.configurationRevision,
                    QUuid::createUuid().toString(QUuid::WithoutBraces), {}, false, QDeadlineTimer(requestLifetimeMs), {}};
    pending.decision = readDecision(pending.configOwner, pending.component, pending.digest, &pending);
    if (pending.decision.isEmpty())
        return status(QStringLiteral("unavailable"));
    pending.ready = pending.decision == allow;
    QVariantMap result;
    result.insert(QStringLiteral("componentId"), pending.component);
    result.insert(QStringLiteral("packageDigest"), pending.digest);
    result.insert(QStringLiteral("name"), entry->name);
    result.insert(QStringLiteral("version"), entry->version);
    if (pending.decision == deny) {
        result.insert(QStringLiteral("status"), QStringLiteral("denied"));
        return result;
    }
    if (!provider_.available || !provider_.available()) return status(QStringLiteral("unavailable"));
    result.insert(QStringLiteral("status"), pending.ready ? QStringLiteral("ready") : QStringLiteral("prompt"));
    result.insert(QStringLiteral("token"), pending.token);
    request_ = std::move(pending);
    expiry_.start(requestLifetimeMs);
    return result;
}

QVariantMap PluginPermissionService::Respond(const QString &token, const QString &choice)
{
    if (!ownsRequest(sender(Role::Bar), token) || request_->ready) return status(QStringLiteral("expired"));
    auto &req = *request_;
    const bool once = choice == u"once";
    if ((!once && choice != deny && choice != allow)
        || (choice != deny && !provider_.available())
        || readDecision(req.configOwner, req.component, req.digest, &req) != ask
        || req.deadline.hasExpired()
        || (!once && !writeDecision(req.configOwner, req.component, req.digest, ask, choice, &req))) {
        finish();
        return status(QStringLiteral("unavailable"));
    }
    if (!once) {
        req.decision = choice;
        emit DecisionChanged(req.component, req.digest);
    }
    if (choice == deny) {
        finish();
        return status(QStringLiteral("denied"));
    }
    if (req.deadline.hasExpired()) {
        invalidate();
        return status(QStringLiteral("expired"));
    }
    req.ready = true;
    auto result = status(QStringLiteral("ready"));
    result.insert(QStringLiteral("token"), req.token);
    return result;
}

QVariantMap PluginPermissionService::Complete(const QString &token)
{
    if (!ownsRequest(sender(Role::Bar), token) || !request_->ready || request_->delivery)
        return status(QStringLiteral("expired"));
    const auto &req = *request_;
    if (!provider_.locate || !provider_.available() || readDecision(req.configOwner, req.component, req.digest, &req) != req.decision
        || req.deadline.hasExpired()) {
        finish();
        return status(QStringLiteral("unavailable"));
    }
    setDelayedReply(true);
    request_->delivery = message();
    provider_.locate([guard = QPointer(this), token](QString area) {
        if (guard) guard->deliver(token, area);
    });
    return {};
}

void PluginPermissionService::deliver(const QString &token, const QString &area)
{
    if (!request_ || !request_->delivery || request_->token != token) return;
    const auto &req = *request_;
    if (!current(req) || !isTrustedPeer(req.owner, Role::Bar)
        || readDecision(req.configOwner, req.component, req.digest, &req) != req.decision
        || req.deadline.hasExpired()) {
        finish();
        return;
    }
    if (area.trimmed().isEmpty() || area.size() > 128 || std::any_of(area.cbegin(), area.cend(),
            [](QChar ch) { return !ch.isPrint(); })) {
        finish(status(QStringLiteral("unavailable")));
        return;
    }
    finish({{QStringLiteral("status"), QStringLiteral("area")}, {QStringLiteral("area"), area}});
}

void PluginPermissionService::finish(const QVariantMap &result)
{
    if (!request_) return;
    if (request_->delivery) {
        const auto reply = result.isEmpty() ? status(QStringLiteral("expired")) : result;
        bus_.send(request_->delivery->createReply(QVariant::fromValue(reply)));
    }
    const bool locating = request_->delivery.has_value();
    expiry_.stop();
    request_.reset();
    if (locating && provider_.cancel) provider_.cancel();
}

void PluginPermissionService::invalidate()
{
    if (!request_) return;
    auto notice = QDBusMessage::createTargetedSignal(request_->owner,
        QStringLiteral("/org/hyprshelld/Coordinator1/PluginPermissions"),
        QStringLiteral("org.hyprshelld.PluginPermissions1"), QStringLiteral("RequestExpired"));
    notice << request_->token;
    bus_.send(notice);
    finish();
}

void PluginPermissionService::Close(const QString &token)
{
    if (ownsRequest(sender(Role::Bar), token)) finish();
}

QDBusMessage PluginPermissionService::manualAreaCall(const QString &instanceId, const QString &planDigest,
                                                       const std::optional<QString> &label)
{
    const auto inactive = QDBusMessage::createError(QDBusError::AccessDenied, QStringLiteral("The widget is no longer active."));
    const auto *artifact = plan_->artifact();
    if (message().service() != visibleOwner_ || !artifact || artifact->digest != planDigest)
        return inactive;
    const auto instance = artifact->plan.instances.constFind(instanceId);
    if (instance == artifact->plan.instances.cend() || instance->runtimeKind != u"declarative-area-v1"
        || !plan_->installedAreaPlugin(instance->componentId, instance->packageDigest))
        return inactive;
    const QString owner = configOwner();
    if (owner.isEmpty())
        return inactive;
    QVariantList args{instance->componentId, instance->packageDigest, instanceId,
                      QVariant::fromValue(artifact->plan.configurationRevision)};
    if (label)
        args << *label;
    const auto method = label ? QStringLiteral("SetManualArea") : QStringLiteral("GetManualArea");
    const auto result = bus_.call(configCall(owner, method, args), QDBus::Block, 1000);
    return owner == configOwner() ? result : inactive;
}

QString PluginPermissionService::GetManualArea(const QString &instanceId, const QString &planDigest)
{
    if (sender(Role::Bar).isEmpty()) return {};
    const QDBusReply<QString> result = manualAreaCall(instanceId, planDigest, std::nullopt);
    if (!result.isValid()) sendErrorReply(QDBusError::Failed, QStringLiteral("The saved city is unavailable."));
    return result.value();
}

bool PluginPermissionService::SetManualArea(const QString &instanceId, const QString &planDigest, const QString &label)
{
    if (sender(Role::Bar).isEmpty()) return false;
    if (!label.isEmpty() && !Components::isValidDeclarativeResolvedText(label)) return false;
    const QDBusReply<bool> result = manualAreaCall(instanceId, planDigest, label);
    return result.isValid() && result.value();
}

QString PluginPermissionService::GetDecision(const QString &componentId, const QString &packageDigest)
{
    if (sender(Role::Settings).isEmpty()) return {};
    const auto decision = plan_->installedAreaPlugin(componentId, packageDigest)
        ? readDecision(configOwner(), componentId, packageDigest) : QString{};
    if (decision.isEmpty()) sendErrorReply(QDBusError::Failed, QStringLiteral("The permission record is unavailable."));
    return decision;
}

bool PluginPermissionService::ResetDecision(const QString &componentId, const QString &packageDigest)
{
    if (sender(Role::Settings).isEmpty() || !plan_->installedAreaPlugin(componentId, packageDigest)) return false;
    if (request_ && request_->component == componentId && request_->digest == packageDigest) invalidate();
    const auto owner = configOwner();
    const auto old = readDecision(owner, componentId, packageDigest);
    if (old.isEmpty() || !writeDecision(owner, componentId, packageDigest, old, ask)) return false;
    emit DecisionChanged(componentId, packageDigest);
    return true;
}

} // namespace HyprShelld
