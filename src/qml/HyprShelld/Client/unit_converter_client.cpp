#include "unit_converter_client.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QUuid>
#include <QVariantMap>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Coordinator1");

QDBusMessage call(const QString &owner, const QString &method, const QVariantList &arguments)
{
    auto message = QDBusMessage::createMethodCall(owner, QStringLiteral("/org/hyprshelld/Coordinator1/UnitConverter"),
                                                  QStringLiteral("org.hyprshelld.UnitConverter1"), method);
    message.setAutoStartService(false);
    message.setArguments(arguments);
    return message;
}
} // namespace

UnitConverterClient::UnitConverterClient(QObject *parent) : QObject(parent)
{
    auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &previous, const QString &) {
        if (!previous.isEmpty() && previous == owner_) {
            closeRequest();
            resultMilli_ = 0;
            status_ = QStringLiteral("unavailable");
            emit changed();
        }
    });
}

UnitConverterClient::~UnitConverterClient()
{
    closeRequest();
}

void UnitConverterClient::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (!active) clear();
    emit activeChanged();
}

void UnitConverterClient::closeRequest()
{
    if (!requestId_.isEmpty())
        bus_.call(call(owner_, QStringLiteral("Close"), {requestId_}), QDBus::NoBlock);
    requestId_.clear();
    owner_.clear();
}

void UnitConverterClient::clear()
{
    closeRequest();
    if (status_ == u"idle") return;
    resultMilli_ = 0;
    status_ = QStringLiteral("idle");
    emit changed();
}

void UnitConverterClient::convert(const QString &instance, const QString &planDigest,
                                  const QString &direction, int milliValue)
{
    if (!active_ || !requestId_.isEmpty()) return;
    resultMilli_ = 0;
    if ((direction != u"c-to-f" && direction != u"f-to-c") || milliValue < -100000000 || milliValue > 100000000) {
        status_ = QStringLiteral("invalid");
        emit changed();
        return;
    }
    owner_ = bus_.interface() ? bus_.interface()->serviceOwner(service).value() : QString{};
    if (owner_.isEmpty() || instance.isEmpty() || planDigest.isEmpty()) {
        status_ = QStringLiteral("unavailable");
        emit changed();
        return;
    }
    requestId_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    status_ = QStringLiteral("waiting");
    auto *watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call(owner_, QStringLiteral("Convert"),
        {instance, planDigest, requestId_, direction, milliValue}), 10000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, id = requestId_] {
        const QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (requestId_ != id) return;
        status_ = QStringLiteral("unavailable");
        if (reply.isError() || !bus_.interface() || owner_ != bus_.interface()->serviceOwner(service).value()) {
            closeRequest();
        } else {
            requestId_.clear();
            const auto result = reply.value();
            const auto status = result.value(QStringLiteral("status")).toString();
            const auto value = result.value(QStringLiteral("milliValue"));
            if (status == u"result" && result.size() == 2 && value.metaType().id() == QMetaType::Int
                && value.toInt() >= -180032000 && value.toInt() <= 180032000) {
                resultMilli_ = value.toInt();
                status_ = status;
            } else if (result.size() == 1 && (status == u"invalid" || status == u"busy" || status == u"cancelled")) {
                status_ = status;
            }
        }
        emit changed();
    });
    emit changed();
}

} // namespace HyprShelld
