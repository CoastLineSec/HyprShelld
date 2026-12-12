#include "unit_converter_service.h"

#include "component_plan_controller.h"
#include "plugin_permission_service.h"
#include "temperature_worker_job.h"

#include <QRegularExpression>

namespace HyprShelld {
namespace {
constexpr int requestTimeoutMs = 7000;
}

UnitConverterService::UnitConverterService(ComponentPlanController &plan, PluginPermissionService &desktop,
                                           QDBusConnection bus)
    : plan_(plan), desktop_(desktop), bus_(std::move(bus))
{
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, [this] { complete(QStringLiteral("unavailable")); });
    const auto recheck = [this] {
        if (pending_ && !active(pending_->owner, pending_->instance, pending_->planDigest))
            complete(QStringLiteral("cancelled"));
    };
    connect(&plan_, &ComponentPlanController::runtimeChanged, this, recheck);
    connect(&plan_, &ComponentPlanController::runtimeHealthChanged, this, recheck);
    connect(&desktop_, &PluginPermissionService::desktopVisibilityChanged, this, recheck);
}

bool UnitConverterService::active(const QString &owner, const QString &instance, const QString &planDigest) const
{
    if (plan_.state() != ComponentPlanController::State::Authoritative || plan_.thirdPartySafeMode()
        || !desktop_.isVisibleBar(owner)) return false;
    const auto *artifact = plan_.artifact();
    if (!artifact || artifact->digest != planDigest) return false;
    const auto it = artifact->plan.instances.constFind(instance);
    return it != artifact->plan.instances.cend() && it->componentType == u"bar-widget"
        && it->runtimeKind == u"declarative-converter-v1";
}

QVariantMap UnitConverterService::Convert(const QString &instanceId, const QString &surfacePlanDigest,
                                         const QString &requestId, const QString &direction, int milliValue)
{
    const auto owner = calledFromDBus() ? message().service() : QString{};
    if (!active(owner, instanceId, surfacePlanDigest)) return {{"status", "unavailable"}};
    static const QRegularExpression token(QStringLiteral("^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$"));
    if (requestId.size() != 36 || !token.match(requestId).hasMatch()
        || (direction != u"c-to-f" && direction != u"f-to-c")
        || milliValue < -100000000 || milliValue > 100000000) return {{"status", "invalid"}};
    if (pending_) return {{"status", "busy"}};

    setDelayedReply(true);
    auto *job = new TemperatureWorkerJob(bus_, this);
    pending_ = Request{owner, instanceId, surfacePlanDigest, requestId, message(), job, QDeadlineTimer(requestTimeoutMs)};
    connect(job, &TemperatureWorkerJob::finished, this, [this, job](bool ok, int value) {
        if (!pending_ || pending_->job != job) return;
        if (!active(pending_->owner, pending_->instance, pending_->planDigest))
            complete(QStringLiteral("cancelled"));
        else if (ok && !pending_->expires.hasExpired())
            complete(QStringLiteral("result"), value);
        else
            complete(QStringLiteral("unavailable"));
    });
    deadline_.start(requestTimeoutMs);
    job->start(direction == u"c-to-f", milliValue);
    return {};
}

void UnitConverterService::Close(const QString &requestId)
{
    if (calledFromDBus() && pending_ && pending_->owner == message().service() && pending_->token == requestId)
        complete(QStringLiteral("cancelled"));
}

void UnitConverterService::complete(const QString &status, std::optional<int> value)
{
    if (!pending_) return;
    deadline_.stop();
    auto request = std::move(*pending_);
    pending_.reset();
    request.job->stop();
    request.job->deleteLater();
    QVariantMap result{{"status", status}};
    if (value) result.insert(QStringLiteral("milliValue"), *value);
    bus_.send(request.call.createReply(QVariant::fromValue(result)));
}

} // namespace HyprShelld
