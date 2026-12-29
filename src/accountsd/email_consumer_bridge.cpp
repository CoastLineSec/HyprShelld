#include "email_consumer_bridge.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QMetaType>
#include <QTimer>

namespace HyprShelld::Accounts {
namespace {
constexpr auto emailService = "org.hyprshelld.Email1";
constexpr auto emailPath = "/org/hyprshelld/Email1";
constexpr auto emailInterface = "org.hyprshelld.Email1";
constexpr int callTimeoutMs = 5000;

bool exactKeys(const QVariantMap &map, QStringList expected)
{
    expected.sort();
    return map.keys() == expected;
}

bool exactUInt(const QVariant &value, quint32 expected)
{
    return value.metaType().id() == QMetaType::UInt && value.toUInt() == expected;
}

bool exactUInt64(const QVariant &value, quint64 expected)
{
    return value.metaType().id() == QMetaType::ULongLong && value.toULongLong() == expected;
}

bool exactString(const QVariant &value, const QString &expected)
{
    return value.metaType().id() == QMetaType::QString && value.toString() == expected;
}

bool exactBool(const QVariant &value)
{
    return value.metaType().id() == QMetaType::Bool;
}

bool exactCount(const QVariant &value, quint64 &result)
{
    if (value.metaType().id() != QMetaType::ULongLong) return false;
    result = value.toULongLong();
    return true;
}

EmailReconcileResult reconcileFailure(QString code)
{
    return {false, std::move(code)};
}

EmailPauseResult pauseFailure(QString code)
{
    EmailPauseResult result;
    result.errorCode = std::move(code);
    return result;
}

EmailRetireResult retireFailure(QString code)
{
    EmailRetireResult result;
    result.errorCode = std::move(code);
    return result;
}
}

QVariantMap emailConsumerBindingMap(const EmailConsumerBinding &binding,
                                    const QString &providerId,
                                    const QString &displayName)
{
    return {
        {QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
        {QStringLiteral("profileId"), binding.profileId},
        {QStringLiteral("accountId"), binding.accountId},
        {QStringLiteral("serviceConnectionId"), binding.serviceConnectionId},
        {QStringLiteral("adapterKind"), binding.adapterKind},
        {QStringLiteral("providerId"), providerId},
        {QStringLiteral("displayName"), displayName},
        {QStringLiteral("bindingReceipt"), binding.bindingReceipt},
        {QStringLiteral("generation"), QVariant::fromValue<qulonglong>(binding.generation)},
        {QStringLiteral("activationState"), binding.activationState},
        {QStringLiteral("backgroundEnabled"), binding.backgroundEnabled},
        {QStringLiteral("allowedResourceIds"), binding.allowedResourceIds},
        {QStringLiteral("sendingIdentityIds"), binding.sendingIdentityIds},
    };
}

EmailRetireResult validateEmailRetireAck(const QVariantMap &ack,
                                         const QString &requestId,
                                         const EmailConsumerBinding &binding,
                                         quint64 pauseGeneration,
                                         const QString &disposition)
{
    EmailRetireResult result;
    if (!exactKeys(ack, {QStringLiteral("version"), QStringLiteral("requestId"),
                         QStringLiteral("profileId"), QStringLiteral("bindingReceipt"),
                         QStringLiteral("pauseGeneration"), QStringLiteral("disposition"),
                         QStringLiteral("state"), QStringLiteral("removed"),
                         QStringLiteral("dirtyDraftCount"), QStringLiteral("queuedOutboxCount"),
                         QStringLiteral("unknownSubmissionCount"),
                         QStringLiteral("pendingMutationCount"), QStringLiteral("storedItemCount"),
                         QStringLiteral("cacheObjectCount")})
        || !exactUInt(ack.value(QStringLiteral("version")), 1)
        || !exactString(ack.value(QStringLiteral("requestId")), requestId)
        || !exactString(ack.value(QStringLiteral("profileId")), binding.profileId)
        || !exactString(ack.value(QStringLiteral("bindingReceipt")), binding.bindingReceipt)
        || !exactUInt64(ack.value(QStringLiteral("pauseGeneration")), pauseGeneration)
        || !exactString(ack.value(QStringLiteral("disposition")), disposition)
        || !exactBool(ack.value(QStringLiteral("removed")))
        || !exactCount(ack.value(QStringLiteral("dirtyDraftCount")), result.dirtyDraftCount)
        || !exactCount(ack.value(QStringLiteral("queuedOutboxCount")), result.queuedOutboxCount)
        || !exactCount(ack.value(QStringLiteral("unknownSubmissionCount")), result.unknownSubmissionCount)
        || !exactCount(ack.value(QStringLiteral("pendingMutationCount")), result.pendingMutationCount)
        || !exactCount(ack.value(QStringLiteral("storedItemCount")), result.storedItemCount)
        || !exactCount(ack.value(QStringLiteral("cacheObjectCount")), result.cacheObjectCount)
        || !ack.value(QStringLiteral("state")).isValid()
        || ack.value(QStringLiteral("state")).metaType().id() != QMetaType::QString)
        return retireFailure(QStringLiteral("malformed-acknowledgement"));
    result.state = ack.value(QStringLiteral("state")).toString();
    result.removed = ack.value(QStringLiteral("removed")).toBool();
    const quint64 retained = result.dirtyDraftCount + result.queuedOutboxCount
        + result.unknownSubmissionCount + result.pendingMutationCount
        + result.storedItemCount + result.cacheObjectCount;
    if ((result.removed && (result.state != QStringLiteral("removed") || retained != 0))
        || (!result.removed && result.state != QStringLiteral("retained")))
        return retireFailure(QStringLiteral("malformed-acknowledgement"));
    result.acknowledged = true;
    return result;
}

EmailReconcileResult validateEmailReconcileAck(const QVariantMap &ack,
                                               const QString &requestId,
                                               const EmailConsumerBinding &binding)
{
    if (!exactKeys(ack, {QStringLiteral("version"), QStringLiteral("requestId"),
                         QStringLiteral("profileId"), QStringLiteral("bindingReceipt"),
                         QStringLiteral("generation"), QStringLiteral("state")})
        || !exactUInt(ack.value(QStringLiteral("version")), 1)
        || !exactString(ack.value(QStringLiteral("requestId")), requestId)
        || !exactString(ack.value(QStringLiteral("profileId")), binding.profileId)
        || !exactString(ack.value(QStringLiteral("bindingReceipt")), binding.bindingReceipt)
        || !exactUInt64(ack.value(QStringLiteral("generation")), binding.generation)
        || !exactString(ack.value(QStringLiteral("state")), QStringLiteral("reconciled")))
        return reconcileFailure(QStringLiteral("malformed-acknowledgement"));
    return {true, {}};
}

EmailPauseResult validateEmailPauseAck(const QVariantMap &ack,
                                       const QString &requestId,
                                       const EmailConsumerBinding &binding,
                                       quint64 pauseGeneration)
{
    EmailPauseResult result;
    if (!exactKeys(ack, {QStringLiteral("version"), QStringLiteral("requestId"),
                         QStringLiteral("profileId"), QStringLiteral("bindingReceipt"),
                         QStringLiteral("pauseGeneration"), QStringLiteral("state"),
                         QStringLiteral("safeToPause"), QStringLiteral("draftsRetained"),
                         QStringLiteral("outboxRetained"), QStringLiteral("dirtyDraftCount"),
                         QStringLiteral("queuedOutboxCount"),
                         QStringLiteral("unknownSubmissionCount"),
                         QStringLiteral("pendingMutationCount")})
        || !exactUInt(ack.value(QStringLiteral("version")), 1)
        || !exactString(ack.value(QStringLiteral("requestId")), requestId)
        || !exactString(ack.value(QStringLiteral("profileId")), binding.profileId)
        || !exactString(ack.value(QStringLiteral("bindingReceipt")), binding.bindingReceipt)
        || !exactUInt64(ack.value(QStringLiteral("pauseGeneration")), pauseGeneration)
        || !exactString(ack.value(QStringLiteral("state")), QStringLiteral("prepared"))
        || !exactBool(ack.value(QStringLiteral("safeToPause")))
        || !exactBool(ack.value(QStringLiteral("draftsRetained")))
        || !ack.value(QStringLiteral("draftsRetained")).toBool()
        || !exactBool(ack.value(QStringLiteral("outboxRetained")))
        || !ack.value(QStringLiteral("outboxRetained")).toBool()
        || !exactCount(ack.value(QStringLiteral("dirtyDraftCount")), result.dirtyDraftCount)
        || !exactCount(ack.value(QStringLiteral("queuedOutboxCount")), result.queuedOutboxCount)
        || !exactCount(ack.value(QStringLiteral("unknownSubmissionCount")), result.unknownSubmissionCount)
        || !exactCount(ack.value(QStringLiteral("pendingMutationCount")), result.pendingMutationCount))
        return pauseFailure(QStringLiteral("malformed-acknowledgement"));
    result.acknowledged = true;
    result.safeToPause = ack.value(QStringLiteral("safeToPause")).toBool();
    if (!result.safeToPause) result.errorCode = QStringLiteral("pause-unconfirmed");
    return result;
}

DbusEmailConsumerBridge::DbusEmailConsumerBridge(QDBusConnection connection,
                                                 QObject *parent)
    : EmailConsumerBridge(parent), connection_(std::move(connection))
{
    connection_.connect(QStringLiteral("org.freedesktop.DBus"),
                        QStringLiteral("/org/freedesktop/DBus"),
                        QStringLiteral("org.freedesktop.DBus"),
                        QStringLiteral("NameOwnerChanged"), this,
                        SLOT(ownerChanged(QString,QString,QString)));
    connection_.connect(QString::fromLatin1(emailService),
                        QString::fromLatin1(emailPath),
                        QString::fromLatin1(emailInterface),
                        QStringLiteral("AuthorityChanged"), this,
                        SLOT(authorityChanged(bool)));
    QTimer::singleShot(0, this, [this] {
        if (!currentOwner().isEmpty()) emit ownerAvailable();
    });
}

void DbusEmailConsumerBridge::authorityChanged(bool available)
{
    if (available && !currentOwner().isEmpty()) emit ownerAvailable();
}

QString DbusEmailConsumerBridge::currentOwner() const
{
    if (!connection_.isConnected() || !connection_.interface()) return {};
    const QDBusReply<QString> owner = connection_.interface()->serviceOwner(
        QString::fromLatin1(emailService));
    return owner.isValid() ? owner.value() : QString();
}

void DbusEmailConsumerBridge::resolveOrActivateOwner(OwnerResolved completed)
{
    const auto owner = currentOwner();
    if (!owner.isEmpty()) {
        QTimer::singleShot(0, this,
            [completed = std::move(completed), owner]() mutable {
                completed(owner);
            });
        return;
    }
    if (!connection_.isConnected() || !connection_.interface()) {
        QTimer::singleShot(0, this,
            [completed = std::move(completed)]() mutable { completed({}); });
        return;
    }

    // Emaild deliberately is not session-started. Activate only its fixed,
    // installed D-Bus name, then address the resulting unique owner. No
    // caller-controlled destination, executable or unit name enters here.
    auto activation = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("StartServiceByName"));
    activation.setArguments({QString::fromLatin1(emailService),
                             QVariant::fromValue<quint32>(0)});
    auto *watcher = new QDBusPendingCallWatcher(
        connection_.asyncCall(activation, callTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, completed = std::move(completed)]
        (QDBusPendingCallWatcher *) mutable {
            const QDBusPendingReply<quint32> reply = *watcher;
            watcher->deleteLater();
            if (reply.isError() || (reply.value() != 1 && reply.value() != 2)) {
                completed({});
                return;
            }
            completed(currentOwner());
        });
}

void DbusEmailConsumerBridge::ownerChanged(const QString &name, const QString &,
                                           const QString &newOwner)
{
    if (name == QString::fromLatin1(emailService) && !newOwner.isEmpty())
        emit ownerAvailable();
}

void DbusEmailConsumerBridge::reconcile(const QString &requestId,
                                        const EmailConsumerBinding &binding,
                                        const QString &providerId,
                                        const QString &displayName,
                                        BindingCurrent current,
                                        ReconcileCompleted completed)
{
    resolveOrActivateOwner(
        [this, requestId, binding, providerId, displayName, current = std::move(current),
         completed = std::move(completed)](const QString &owner) mutable {
            if (owner.isEmpty()) {
                completed(reconcileFailure(QStringLiteral("emaild-unavailable")));
                return;
            }
            // A grant can change without a new receipt while Emaild activates.
            if (!current(binding)) {
                completed(reconcileFailure(QStringLiteral("binding-changed")));
                return;
            }
            auto message = QDBusMessage::createMethodCall(owner,
                QString::fromLatin1(emailPath), QString::fromLatin1(emailInterface),
                QStringLiteral("ReconcileProfile"));
            message.setArguments({requestId, emailConsumerBindingMap(
                binding, providerId, displayName)});
            auto *watcher = new QDBusPendingCallWatcher(
                connection_.asyncCall(message, callTimeoutMs), this);
            connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [this, watcher, owner, requestId, binding,
                 completed = std::move(completed)]
                (QDBusPendingCallWatcher *) mutable {
                    const QDBusPendingReply<QVariantMap> reply = *watcher;
                    watcher->deleteLater();
                    if (currentOwner() != owner || reply.isError()) {
                        completed(reconcileFailure(
                            QStringLiteral("emaild-unavailable")));
                        return;
                    }
                    completed(validateEmailReconcileAck(
                        reply.value(), requestId, binding));
                });
        });
}

void DbusEmailConsumerBridge::retire(const QString &requestId,
                                     const EmailConsumerBinding &binding,
                                     quint64 pauseGeneration,
                                     const QString &disposition,
                                     RetireCompleted completed)
{
    resolveOrActivateOwner(
        [this, requestId, binding, pauseGeneration, disposition,
         completed = std::move(completed)](const QString &owner) mutable {
            if (owner.isEmpty()) {
                completed(retireFailure(QStringLiteral("emaild-unavailable")));
                return;
            }
            auto message = QDBusMessage::createMethodCall(owner,
                QString::fromLatin1(emailPath), QString::fromLatin1(emailInterface),
                QStringLiteral("RetireProfile"));
            message.setArguments({requestId, binding.profileId,
                binding.bindingReceipt,
                QVariant::fromValue<qulonglong>(pauseGeneration), disposition});
            auto *watcher = new QDBusPendingCallWatcher(
                connection_.asyncCall(message, callTimeoutMs), this);
            connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [this, watcher, owner, requestId, binding, pauseGeneration,
                 disposition, completed = std::move(completed)]
                (QDBusPendingCallWatcher *) mutable {
                    const QDBusPendingReply<QVariantMap> reply = *watcher;
                    watcher->deleteLater();
                    if (currentOwner() != owner || reply.isError()) {
                        completed(retireFailure(
                            QStringLiteral("emaild-unavailable")));
                        return;
                    }
                    completed(validateEmailRetireAck(reply.value(), requestId,
                        binding, pauseGeneration, disposition));
                });
        });
}

void DbusEmailConsumerBridge::preparePause(const QString &requestId,
                                           const EmailConsumerBinding &binding,
                                           quint64 pauseGeneration,
                                           PauseCompleted completed)
{
    resolveOrActivateOwner(
        [this, requestId, binding, pauseGeneration,
         completed = std::move(completed)](const QString &owner) mutable {
            if (owner.isEmpty()) {
                completed(pauseFailure(QStringLiteral("emaild-unavailable")));
                return;
            }
            auto message = QDBusMessage::createMethodCall(owner,
                QString::fromLatin1(emailPath), QString::fromLatin1(emailInterface),
                QStringLiteral("PrepareProfilePause"));
            message.setArguments({requestId, binding.profileId,
                binding.bindingReceipt,
                QVariant::fromValue<qulonglong>(pauseGeneration)});
            auto *watcher = new QDBusPendingCallWatcher(
                connection_.asyncCall(message, callTimeoutMs), this);
            connect(watcher, &QDBusPendingCallWatcher::finished, this,
                [this, watcher, owner, requestId, binding, pauseGeneration,
                 completed = std::move(completed)]
                (QDBusPendingCallWatcher *) mutable {
                    const QDBusPendingReply<QVariantMap> reply = *watcher;
                    watcher->deleteLater();
                    if (currentOwner() != owner || reply.isError()) {
                        completed(pauseFailure(
                            QStringLiteral("emaild-unavailable")));
                        return;
                    }
                    completed(validateEmailPauseAck(reply.value(), requestId,
                        binding, pauseGeneration));
                });
        });
}

} // namespace HyprShelld::Accounts
