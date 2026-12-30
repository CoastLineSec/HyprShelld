#pragma once

#include <atomic>
#include <memory>

#include "email_storage.h"
#include "mail_notifications.h"

#include <QDBusContext>
#include <QDBusServiceWatcher>
#include <QDeadlineTimer>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace HyprShelld::Emaild {

inline constexpr auto emailBusName = "org.hyprshelld.Email1";
inline constexpr auto emailObjectPath = "/org/hyprshelld/Email1";
inline constexpr quint32 emailInterfaceVersion = 1;
inline constexpr uint maximumEmailMailboxPageSize = 200;

enum class CheckTurn { Older, First, NewMail, Refresh };
struct CheckProgress;

struct EmailSyncOutcome final {
  QString state;
  QString errorCode;
  QString plainText;
  QString htmlText;
  QList<ReceivedPart> attachments;
  bool moreAttachments = false;
  std::optional<QByteArray> file;
  QString submissionState;
  QStringList confirmedMessages;
  QVector<MovedMessage> moves;
  QStringList newMessageIds;
  QString previewMessageId;
  QString previewText;
  bool progressed = false;
  QString linksJson;
  std::optional<CheckTurn> nextTurn;
};

struct OutboxOperation final {
  enum class Action { Send, Check };
  QString outboxId;
  Action action;
  QString scheduleId;
  // Shared only by copies of this job. Filing is not part of the upload.
  std::shared_ptr<std::atomic_bool> uploading = std::make_shared<std::atomic_bool>(false);
  friend bool operator==(const OutboxOperation &, const OutboxOperation &) = default;
};

struct FlagOperation final {
  MessageFlagChange change;
  QStringList ids;
  friend bool operator==(const FlagOperation &, const FlagOperation &) = default;
};

struct OrganizationOperation final {
  QString action;
  QStringList ids;
  QString destination;
  QVector<MovedMessage> inverse;
  friend bool operator==(const OrganizationOperation &, const OrganizationOperation &) = default;
};

// Progress belongs to the worker. Dispatch, readiness and deferred
// foreground actions belong to the engine thread.
struct CheckControl final {
  bool yieldRequested = false;
  std::function<void()> interactive;
  std::function<void()> deferred;
  QString deferredProfile;
  bool ready = false;
  QStringList arrivals;
  bool dropped = false;
  std::shared_ptr<CheckProgress> progress;
};

struct MailboxTarget final {
  QString id = QStringLiteral("inbox");
  bool older = false;
  std::optional<MessageSource> read;
  QString attachmentId;
  std::function<void(int)> progress;
  std::optional<OutboxOperation> submission;
  std::optional<FlagOperation> flags;
  std::optional<OrganizationOperation> organization;
  bool background = false;
  bool previewNewest = false;
  std::shared_ptr<CheckControl> check;
  friend bool operator==(const MailboxTarget &a, const MailboxTarget &b) {
    return a.id == b.id && a.older == b.older && a.read == b.read &&
           a.attachmentId == b.attachmentId && a.submission == b.submission &&
           a.flags == b.flags && a.organization == b.organization &&
           a.background == b.background && a.previewNewest == b.previewNewest;
  }
};

class EmailEngineService final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Email1")

public:
  using SyncCompletion = std::function<void(EmailSyncOutcome)>;
  using SyncRequester =
      std::function<bool(EmailProfileBinding, MailboxTarget, SyncCompletion)>;
  using SyncCanceller = std::function<void(std::optional<QString>)>;

  using ApplicationPeerCheck = std::function<bool(const QString &)>;
  explicit EmailEngineService(EmailStorage &storage, QObject *parent = nullptr,
                              ApplicationPeerCheck verifyApplicationPeer = {});
  ~EmailEngineService() override;
  void setAuthorityAvailable(bool available);
  [[nodiscard]] bool authorityAvailable() const;
  void setNotificationRuntime(const QDBusConnection &bus, const QString &server,
                              MailNotifications::PeerCheck trusted, std::function<bool()> launch);
  void setSyncConditions(SyncConditions conditions);
  void setSyncRuntime(SyncRequester requester, SyncCanceller canceller);

public slots:
  [[nodiscard]] QVariantMap GetSnapshot();
  [[nodiscard]] QVariantMap GetSyncStatus();
  [[nodiscard]] QVariantMap GetInboxPreferences();
  [[nodiscard]] qulonglong SetInboxPreferences(const QString &profileId, const QString &bindingReceipt,
                                              qulonglong generation, uint intervalMinutes, bool allowMetered,
                                              bool pauseOnBattery, bool notificationsEnabled,
                                              const QString &preview);
  [[nodiscard]] qulonglong SetSyncSettings(const QString &profileId, const QString &bindingReceipt,
                                          qulonglong generation, uint intervalMinutes,
                                          bool allowMetered, bool pauseOnBattery);
  [[nodiscard]] QVariantMap GetMailbox(const QString &profileId,
                                       const QString &folderId, uint limit);
  [[nodiscard]] QVariantMap GetUnifiedInbox(uint limit);
  [[nodiscard]] QVariantMap GetMailboxPage(
      const QString &profileId, const QString &folderId, qlonglong beforeUtcMs,
      const QString &beforeMessageId, uint limit);
  [[nodiscard]] QVariantMap GetUnifiedPage(
      const QString &role, qlonglong beforeUtcMs,
      const QString &beforeMessageId, uint limit);
  [[nodiscard]] QVariantMap ListSearchFolders(const QString &profileId, const QString &bindingReceipt,
                                               qulonglong generation);
  [[nodiscard]] QVariantMap SearchMessages(
      const QVariantMap &query, qlonglong beforeUtcMs,
      const QString &beforeMessageId, uint limit);
  [[nodiscard]] bool CancelSearch();
  [[nodiscard]] bool SetVisibleMessage(const QString &profileId, const QString &bindingReceipt,
                                        qulonglong generation, const QString &folderId,
                                        const QString &messageId);
  [[nodiscard]] QVariantMap GetMailboxOptions(
      const QString &profileId, const QString &bindingReceipt, qulonglong generation);
  [[nodiscard]] QVariantMap SetMailboxOptions(
      const QString &profileId, const QString &bindingReceipt, qulonglong generation,
      qulonglong revision, const QVariantMap &options);
  [[nodiscard]] QVariantMap ListSmartMailboxes();
  [[nodiscard]] QVariantMap SaveSmartMailbox(const QString &id, qulonglong revision,
                                              const QString &name, const QVariantMap &query);
  [[nodiscard]] QVariantMap DeleteSmartMailbox(const QString &id, qulonglong revision);
  [[nodiscard]] QVariantMap OrganizeMessages(
      const QString &profileId, const QString &bindingReceipt, qulonglong generation,
      const QString &folderId, const QStringList &messageIds, const QString &action,
      const QString &destinationId, const QString &undoToken);
  [[nodiscard]] QVariantMap SetMessageFlags(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong bindingGeneration, const QString &folderId,
      const QStringList &messageIds, const QString &action);
  [[nodiscard]] QVariantMap ReadMessage(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong bindingGeneration, const QString &folderId,
      const QString &messageId);
  [[nodiscard]] QVariantMap CheckAttachments(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong bindingGeneration, const QString &folderId,
      const QString &messageId);
  [[nodiscard]] QVariantMap DownloadAttachment(
      const QString &requestId, const QString &profileId, const QString &bindingReceipt,
      qulonglong bindingGeneration, const QString &folderId,
      const QString &messageId, const QString &attachmentId);
  [[nodiscard]] bool CancelAttachment(const QString &requestId);
  [[nodiscard]] QVariantMap RequestFolderSync(
      const QString &requestId, const QString &profileId,
      const QString &bindingReceipt, qulonglong bindingGeneration,
      const QString &target, bool older);
  [[nodiscard]] QVariantMap GetRecipientHistory(
      const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration);
  [[nodiscard]] QVariantMap UpdateRecipientHistory(
      const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration,
      const QString &action, const QString &address);
  [[nodiscard]] QVariantMap ListTemplates(
      const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration);
  [[nodiscard]] QVariantMap SaveTemplate(
      const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration,
      const QVariantMap &entry);
  [[nodiscard]] QVariantMap DeleteTemplate(
      const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration,
      const QString &templateId, qulonglong revision);
  [[nodiscard]] QVariantMap GetIdentities(const QString &profileId,
                                           const QString &bindingReceipt,
                                           qulonglong bindingGeneration);
  [[nodiscard]] QVariantMap SetDefaultIdentity(const QString &profileId,
                                                const QString &bindingReceipt,
                                                qulonglong bindingGeneration,
                                                const QString &identityId);
  [[nodiscard]] QVariantMap SetSignature(const QString &profileId,
                                          const QString &bindingReceipt,
                                          qulonglong bindingGeneration,
                                          const QString &identityId,
                                          const QVariantMap &signature);
  [[nodiscard]] bool SetSnooze(
      const QString &profileId, const QString &bindingReceipt, qulonglong generation,
      const QString &folderId, const QString &messageId, qlonglong expectedUntilUtcMs,
      qlonglong untilUtcMs);
  [[nodiscard]] bool SetInboxFolder(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong bindingGeneration, const QString &folderId, bool included);
  [[nodiscard]] QVariantMap RequestSync(const QString &requestId,
                                        const QString &profileId,
                                        const QString &bindingReceipt,
                                        qulonglong bindingGeneration);
  [[nodiscard]] qulonglong SetPreferences(
      const QString &requestId, qulonglong expectedRevision,
      const QVariantMap &preferences);
  [[nodiscard]] QVariantMap ListDrafts(const QString &profileId,
                                       const QString &bindingReceipt,
                                       qulonglong generation, uint offset);
  [[nodiscard]] QVariantMap QueryDrafts(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, uint offset, const QVariantMap &query);
  [[nodiscard]] QVariantMap GetDraft(const QString &profileId,
                                     const QString &bindingReceipt,
                                     qulonglong generation,
                                     const QString &draftId);
  [[nodiscard]] qulonglong SaveDraft(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &draftId,
      qulonglong expectedRevision, const QVariantMap &fields);
  [[nodiscard]] QVariantMap ReviewDraft(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &draftId, qulonglong expectedRevision);
  [[nodiscard]] QVariantMap QueueDraft(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &draftId, qulonglong expectedRevision);
  [[nodiscard]] QVariantMap ListOutbox(const QString &profileId,
                                       const QString &bindingReceipt,
                                       qulonglong generation, uint offset);
  [[nodiscard]] QVariantMap ReviewOutbox(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &outboxId);
  [[nodiscard]] QVariantMap SendOutbox(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &outboxId,
      const QString &confirmation);
  [[nodiscard]] bool ScheduleOutbox(
      const QString &profileId, const QString &bindingReceipt, qulonglong generation,
      const QString &outboxId, const QString &confirmation, const QString &expectedScheduleId,
      qlonglong scheduledUtcMs, const QString &timeZone);
  [[nodiscard]] qulonglong CancelScheduledOutbox(
      const QString &profileId, const QString &bindingReceipt, qulonglong generation,
      const QString &outboxId, const QString &scheduleId);
  [[nodiscard]] QVariantMap CheckSubmission(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &outboxId);
  [[nodiscard]] QVariantMap RetryOutbox(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &outboxId);
  [[nodiscard]] qulonglong CancelOutbox(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &outboxId);
  [[nodiscard]] bool DiscardDraft(const QString &profileId,
                                  const QString &bindingReceipt,
                                  qulonglong generation, const QString &draftId,
                                  qulonglong expectedRevision);
  [[nodiscard]] bool DiscardDrafts(const QString &profileId,
                                   const QString &bindingReceipt,
                                   qulonglong generation,
                                   const QVariantMap &revisions);
  [[nodiscard]] QVariantMap ReconcileProfile(const QString &requestId,
                                             const QVariantMap &binding);
  [[nodiscard]] QVariantMap PrepareDisable(const QString &requestId,
                                           qulonglong componentGeneration);
  [[nodiscard]] QVariantMap CancelDisable(const QString &requestId,
                                          qulonglong componentGeneration);
  [[nodiscard]] QVariantMap PrepareProfilePause(
      const QString &requestId, const QString &profileId,
      const QString &bindingReceipt, qulonglong pauseGeneration);
  [[nodiscard]] QVariantMap RetireProfile(
      const QString &requestId, const QString &profileId,
      const QString &bindingReceipt, qulonglong pauseGeneration,
      const QString &disposition);

signals:
  void SyncStatusChanged();
  void OutboxChanged();
  void SnoozedChanged();
  void SnapshotChanged(qulonglong revision);
  void AuthorityChanged(bool available);
  void MailboxChanged(const QString &profileId, const QString &state,
                      const QString &errorCode);

private:
  QSet<QString> pausing_;
  QVariantMap finishPause(const QString &requestId, const QString &profileId,
                          const QString &bindingReceipt, qulonglong pauseGeneration,
                          QString &error);
  [[nodiscard]] bool validRequestId(QStringView requestId) const;
  [[nodiscard]] bool admitMutation();
  [[nodiscard]] bool admitApplicationAccess();
  [[nodiscard]] bool verifiedApplication(const QDBusConnection &bus,
                                         const QString &sender) const;
  void watchApplication();
  struct SendReview {
    ProfileScope scope;
    QString owner;
    QString outboxId;
    QString confirmation;
    QDeadlineTimer expiry;
    QString scheduleId;
  };
  std::optional<SendReview> sendReview_;
  bool takeSendReview(const ProfileScope &scope, const QString &outboxId,
                      const QString &confirmation, const QString &expectedScheduleId);
  qulonglong returnToDraft(const ProfileScope &scope, const QString &outboxId,
                           const QString &scheduleId);
  struct UndoGroup {
    QString owner;
    ProfileScope scope;
    QString token;
    QVector<MovedMessage> moves;
  };
  QList<UndoGroup> undoGroups_;
  QVariantMap requestChange(const ProfileScope &scope, MailboxTarget target);
  QString rememberMoves(const QString &owner, const ProfileScope &scope,
                        const QVector<MovedMessage> &moves);
  QVariantMap requestSubmission(const ProfileScope &scope, OutboxOperation operation);
  struct SearchRequest;
  void cancelSearch();
  std::shared_ptr<SearchRequest> search_;
  QThreadPool searchPool_;
  struct ReadRequest;
  bool canStartCheck(const QString &id) const;
  std::shared_ptr<CheckControl> yieldingCheck(const QString &id) const;
  bool foregroundAvailable(const QString &id) const;
  void afterPage(const QString &id, std::function<void()> start);
  bool readBlocksChecks() const;
  void dispatchRead(const QString &profileId);
  void completeRead(const std::shared_ptr<ReadRequest> &read,
                    EmailSyncOutcome outcome);
  QVariantMap requestRead(const QString &profileId, const QString &bindingReceipt,
                          qulonglong bindingGeneration, const QString &folderId,
                          const QString &messageId, const QString &requestId,
                          const QString &attachmentId, bool refresh = false);
  void cancelReads(const QString &profileId = {}, const QString &owner = {});
  [[nodiscard]] bool admitConfigMutation();
  [[nodiscard]] bool authorizedCaller(QStringView wellKnownService) const;
  void fail(const QString &name, const QString &message);
  [[nodiscard]] QVariantMap draftPage(const DraftListResult &result,
                                      bool includeCreated);
  [[nodiscard]] QVariantMap projectSnapshot(
      const EmailStorageSnapshot &snapshot) const;
  [[nodiscard]] std::optional<EmailProfileBinding>
  profileBinding(QStringView profileId, bool requireActive) const;
  [[nodiscard]] QVariantMap projectMailbox(
      const EmailProfileBinding &binding, QStringView requestedFolderId,
      uint limit, qint64 beforeUtcMs, QStringView beforeMessageId);
  void completeSync(const EmailProfileBinding &binding,
                    EmailSyncOutcome outcome);
  [[nodiscard]] bool syncing(const EmailProfileBinding &binding) const;

  EmailStorage &storage_;
  ApplicationPeerCheck verifyApplicationPeer_;
  struct WaitingCheck {
    EmailProfileBinding binding;
    MailboxTarget target;
    QString owner;
    CheckTurn turn;
    qint64 due = 0;
  };
  QMap<CheckTurn, QString> lastTurn_;
  QList<WaitingCheck> waitingChecks_;
  QTimer turnTimer_;
  bool hasCheck(const QString &id, bool blockingOnly = false) const;
  void discardChecks(const QString &id = {}, const QString &owner = {});
  void dispatchCheck();
  bool beginTurn(const EmailProfileBinding &binding, const MailboxTarget &job,
                 const QString &owner);
  bool startSync(const EmailProfileBinding &binding, const MailboxTarget &selection,
                 const QString &owner);
  void reconcileSchedules();
  void notificationAction(ProfileScope scope, MailNotifications::Action action,
                          const QVector<NotificationMessage> &messages);
  struct NotificationChange {
    ProfileScope scope;
    QList<MailboxTarget> targets;
  };
  void dispatchNotificationChange(const std::shared_ptr<NotificationChange> &change);
  std::unique_ptr<MailNotifications> notifications_;
  std::function<bool()> launchWindow_;
  struct OpenRequest {
    ProfileScope scope;
    QString id;
    QString folder;
    QString message;
    QDeadlineTimer expiry;
    QString owner;
  };
  std::optional<OpenRequest> openRequest_;
  void scheduleNext();
  void runScheduledSync();
  QTimer syncTimer_;
  [[nodiscard]] bool deliveryBusy(const QString &profileId) const;
  void armDeliveries();
  void runScheduledSends();
  QTimer deliveryTimer_;
  void reconcileSnoozes(const EmailStorageSnapshot &snapshot);
  void armSnoozes();
  qint64 snoozeDeadline_ = 0;
  QTimer snoozeTimer_;
  QMap<QString, ScheduledSend> deliveries_;
  QMap<QString, QString> attemptedDeliveries_;
  qint64 deliveryCutoff_ = 0;
  SyncConditions conditions_;
  QMap<QString, SyncSchedule> schedules_;
  bool schedulesEnabled_ = false;
  bool authorityAvailable_ = true;
  SyncRequester syncRequester_;
  SyncCanceller syncCanceller_;
  QHash<QString, QPair<QString, quint64>> pendingSyncProfiles_;
  QHash<QString, MailboxTarget> pendingTargets_;
  QDBusServiceWatcher applicationWatcher_;
  QString visibleOwner_;
  QHash<QString, QString> foregroundOwners_;
  struct MailStatus {
    QString state;
    QString reason;
    bool operator==(const MailStatus &) const = default;
  };
  struct SyncHistory {
    QMap<QPair<QString, bool>, MailStatus> results;
    QString sendFailure;
    MailStatus reported;
    bool interrupted = false;
  };
  QHash<QString, SyncHistory> syncHistory_;
  MailStatus mailStatus(const EmailProfileBinding &binding) const;
  void publishStatus(const EmailProfileBinding &binding, bool answer = false);
  void remember(const QString &id, const MailboxTarget &target, MailStatus result);
  void reportInterruptions();
  QHash<QString, std::shared_ptr<ReadRequest>> activeReads_;
  QHash<QString, std::shared_ptr<ReadRequest>> queuedReads_;
};

} // namespace HyprShelld::Emaild
