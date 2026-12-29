#pragma once

#include "account_store.h"

#include <QDBusConnection>
#include <QObject>
#include <QVariantMap>
#include <functional>

namespace HyprShelld::Accounts {

struct EmailReconcileResult {
    bool acknowledged = false;
    QString errorCode;
};

struct EmailPauseResult {
    bool acknowledged = false;
    bool safeToPause = false;
    quint64 dirtyDraftCount = 0;
    quint64 queuedOutboxCount = 0;
    quint64 unknownSubmissionCount = 0;
    quint64 pendingMutationCount = 0;
    QString errorCode;
};

struct EmailRetireResult {
    bool acknowledged = false;
    bool removed = false;
    QString state;
    quint64 dirtyDraftCount = 0;
    quint64 queuedOutboxCount = 0;
    quint64 unknownSubmissionCount = 0;
    quint64 pendingMutationCount = 0;
    quint64 storedItemCount = 0;
    quint64 cacheObjectCount = 0;
    QString errorCode;
};

// Internal first-party protocol helpers. These maps contain authorization
// receipts and bounded presentation labels, never credential generations,
// mailbox addresses, authority derived from labels, or secret material.
QVariantMap emailConsumerBindingMap(const EmailConsumerBinding &binding,
                                    const QString &providerId,
                                    const QString &displayName);
EmailReconcileResult validateEmailReconcileAck(const QVariantMap &ack,
                                               const QString &requestId,
                                               const EmailConsumerBinding &binding);
EmailPauseResult validateEmailPauseAck(const QVariantMap &ack,
                                       const QString &requestId,
                                       const EmailConsumerBinding &binding,
                                       quint64 pauseGeneration);
EmailRetireResult validateEmailRetireAck(const QVariantMap &ack,
                                         const QString &requestId,
                                         const EmailConsumerBinding &binding,
                                         quint64 pauseGeneration,
                                         const QString &disposition);

class EmailConsumerBridge : public QObject {
    Q_OBJECT
public:
    using BindingCurrent = std::function<bool(const EmailConsumerBinding &)>;
    using ReconcileCompleted = std::function<void(EmailReconcileResult)>;
    using PauseCompleted = std::function<void(EmailPauseResult)>;
    using RetireCompleted = std::function<void(EmailRetireResult)>;

    explicit EmailConsumerBridge(QObject *parent = nullptr) : QObject(parent) {}
    ~EmailConsumerBridge() override = default;

    virtual void reconcile(const QString &requestId,
                           const EmailConsumerBinding &binding,
                           const QString &providerId,
                           const QString &displayName,
                           BindingCurrent current,
                           ReconcileCompleted completed) = 0;
    virtual void preparePause(const QString &requestId,
                              const EmailConsumerBinding &binding,
                              quint64 pauseGeneration,
                              PauseCompleted completed) = 0;
    virtual void retire(const QString &requestId,
                        const EmailConsumerBinding &binding,
                        quint64 pauseGeneration,
                        const QString &disposition,
                        RetireCompleted completed) = 0;

signals:
    void ownerAvailable();
};

class DbusEmailConsumerBridge final : public EmailConsumerBridge {
    Q_OBJECT
public:
    explicit DbusEmailConsumerBridge(QDBusConnection connection,
                                     QObject *parent = nullptr);

    void reconcile(const QString &requestId,
                   const EmailConsumerBinding &binding,
                   const QString &providerId,
                   const QString &displayName,
                   BindingCurrent current,
                   ReconcileCompleted completed) override;
    void preparePause(const QString &requestId,
                      const EmailConsumerBinding &binding,
                      quint64 pauseGeneration,
                      PauseCompleted completed) override;
    void retire(const QString &requestId,
                const EmailConsumerBinding &binding,
                quint64 pauseGeneration,
                const QString &disposition,
                RetireCompleted completed) override;

private slots:
    void ownerChanged(const QString &name, const QString &oldOwner,
                      const QString &newOwner);
    void authorityChanged(bool available);

private:
    using OwnerResolved = std::function<void(QString)>;
    void resolveOrActivateOwner(OwnerResolved completed);
    QString currentOwner() const;
    QDBusConnection connection_;
};

} // namespace HyprShelld::Accounts
