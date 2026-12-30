#pragma once

#include "email_flags.h"
#include "email_identity.h"
#include "outbound_message.h"
#include "received_part.h"

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVariantMap>
#include <QVector>
#include <QtTypes>

#include <functional>
#include <memory>
#include <optional>

namespace HyprShelld::Emaild {

inline constexpr quint32 emailStorageSchemaVersion = 29;
inline constexpr qsizetype maximumEmailProfiles = 64;
inline constexpr qsizetype maximumMailTemplates = 64;
inline constexpr qsizetype maximumTemplateName = 80;
inline constexpr qsizetype maximumTemplateSubject = 998;
inline constexpr qsizetype maximumTemplateBody = 32768;

inline constexpr qsizetype maximumImapFolders = 512;
inline constexpr qsizetype maximumImapFolderAttributes = 32;
inline constexpr qsizetype maximumImapEnvelopesPerBatch = 512;
inline constexpr qsizetype maximumImapMessagesPerQuery = 512;
inline constexpr qsizetype maximumImapKeywordsPerMessage = 64;

inline constexpr quint32 imapMessageFlagAnswered = 1U << 0U;
inline constexpr quint32 imapMessageFlagDeleted = 1U << 1U;
inline constexpr quint32 imapMessageFlagDraft = 1U << 2U;
inline constexpr quint32 imapMessageFlagFlagged = 1U << 3U;
inline constexpr quint32 imapMessageFlagSeen = 1U << 4U;
inline constexpr quint32 imapMessageFlagJunk = 1U << 5U;
inline constexpr quint32 imapMessageFlagNotJunk = 1U << 6U;
inline constexpr quint32 imapMessageFlagRecent = 1U << 7U;
inline constexpr quint32 imapMessageFlagsMask =
    imapMessageFlagSeen | imapMessageFlagAnswered | imapMessageFlagFlagged |
    imapMessageFlagDeleted | imapMessageFlagDraft | imapMessageFlagJunk |
    imapMessageFlagNotJunk | imapMessageFlagRecent;

enum class StorageError {
  None,
  InvalidLocation,
  UnsafeLocation,
  OpenFailed,
  CorruptCatalog,
  UnsupportedCatalog,
  InvalidValue,
  Conflict,
  NotFound,
  ProfileUnavailable,
  StorageFailure,
  GenerationExhausted,
};

enum class ProfileStorageHealth {
  Ready,
  Missing,
  Corrupt,
  Unsupported,
  Unsafe,
};

enum class NotificationPreview {
  CountOnly,
  Sender,
  SenderAndSubject,
};

enum class PreferenceLayout { Original, UndoSend, Current };

struct EmailPreferences final {
  bool backgroundEnabled = true;
  bool remoteImagesDefault = false;
  NotificationPreview notificationPreview = NotificationPreview::Sender;
  QString messageListDensity = QStringLiteral("comfortable");
  QString readingPane = QStringLiteral("right");
  bool conversationView = true;
  int undoSendSeconds = 10;
  bool attachmentReminders = true;

  friend bool operator==(const EmailPreferences &,
                         const EmailPreferences &) = default;
};

struct EmailProfileBinding final {
  QString profileId;
  QString accountId;
  QString serviceConnectionId;
  QString providerId;
  QString displayName;
  QString adapterKind;
  QString bindingReceipt;
  quint64 bindingGeneration = 0;
  QString activationState = QStringLiteral("paused");
  bool backgroundEnabled = false;
  QStringList allowedResourceIds;
  QStringList sendingIdentityIds;
};

struct SyncSettings final {
  int intervalMinutes = 0;
  bool allowMetered = false;
  bool pauseOnBattery = false;
  bool notificationsEnabled = false;
  QString preview = QStringLiteral("count");
  bool operator==(const SyncSettings &) const = default;
};

struct EmailProfileSummary final {
  EmailProfileBinding binding;
  ProfileStorageHealth storageHealth = ProfileStorageHealth::Missing;
  quint64 dirtyDrafts = 0;
  quint64 queuedOutbox = 0;
  quint64 unknownOutbox = 0;
  quint64 pendingMutations = 0;
  SyncSettings syncSettings;
  bool conversationView = true;
  QString colorSlot = QStringLiteral("auto");
};

struct EmailStorageSnapshot final {
  quint64 revision = 0;
  EmailPreferences preferences;
  QVector<EmailProfileSummary> profiles;
  bool quiesced = false;
  quint64 quiesceGeneration = 0;
  // Internal recovery identity for the exact Config1 disable transaction.
  // This value is intentionally not projected on the public Email1 snapshot.
  QString quiesceRequestId;
};

struct StorageResult {
  StorageError error = StorageError::None;
  QString detail;

  [[nodiscard]] bool ok() const { return error == StorageError::None; }
};

struct CachedFlags final : StorageResult {
  QMap<quint64, quint32> byUid;
};

struct RevisionResult final : StorageResult {
  quint64 revision = 0;
};

struct DraftResult final : StorageResult {
  quint64 revision = 0;
};

struct ProfileScope final {
  QString profileId;
  QString bindingReceipt;
  quint64 generation = 0;
};

using DraftScope = ProfileScope;

struct IdentityResult final : StorageResult {
  QList<SendingIdentity> identities;
  QString defaultId;
  bool available = false;
  QMap<QString, QVariantMap> signatures;
};

struct RecipientHistoryResult final : StorageResult {
  bool enabled = true;
  QStringList recipients;
};

struct MailTemplate final {
  QString id;
  quint64 revision = 0;
  QString name;
  QString subject;
  QString plainBody;
};

struct TemplateListResult final : StorageResult {
  QList<MailTemplate> templates;
};

struct DraftQuery final {
  QString search;
  bool recovered = false;
  bool attachments = false;
  bool created = false;
};

struct DraftSelection final {
  QString draftId;
  quint64 revision = 0;
};

struct DraftAttachment final {
  QString id;
  // On save, an ID alone retains a file from this draft. An empty file has
  // a name and a present, zero-length byte array.
  QString name;
  std::optional<QByteArray> data;
};

struct LocalDraft final {
  QString draftId;
  QString to;
  QString cc;
  QString bcc;
  QString subject;
  QString plainBody;
  quint64 revision = 0;
  qint64 updatedUtcMs = 0;
  qint64 createdUtcMs = 0;
  // Set by autosave and cleared when the user finishes editing.
  bool interrupted = false;
  quint32 attachmentCount = 0;
  // Summaries expose only the count. Omitting attachments on a text-only
  // update preserves the files. An explicit empty selection removes them.
  std::optional<QVector<DraftAttachment>> attachments;
  // Fixed at creation, independent of the lifetime of the original header.
  QString inReplyTo;
  QString references;
  // The address is a recovery snapshot. Only an explicit ID can change it.
  QString identityId;
  QString identityAddress;
  bool identitySpecified = false;
  // Offsets into the saved plain text. Only the editor interprets them.
  QVariantMap signatureRange;
  // Formatting belongs to this exact body revision. Empty means plain text.
  QString formatting;
};

struct DraftListResult final : StorageResult {
  QVector<LocalDraft> drafts;
  bool hasMore = false;
};

struct DraftReadResult final : StorageResult {
  LocalDraft draft;
};

struct OutboxEntry final {
  QString outboxId;
  LocalDraft draft;
  QString state;
  QString issue;
  bool canSend = false;
  bool canCheck = false;
  QString scheduleId;
  qint64 scheduledUtcMs = 0;
  QString timeZone;
  bool scheduleHeld = false;
};

struct ScheduledSend final {
  QString outboxId;
  QString scheduleId;
  qint64 scheduledUtcMs = 0;
};

struct ScheduledSendResult final : StorageResult {
  std::optional<ScheduledSend> next;
};

struct OutboxResult final : StorageResult {
  OutboxEntry entry;
};

struct SubmissionResult final : StorageResult {
  QString attemptId;
  OutboundMessage message;
  QString identityId;
  QString emailId;
  bool accepted = false;
  bool deliveryFailed = false;
  // Gmail learns the provider ID only after submission. An empty ID alone
  // cannot distinguish a local interruption from a lost server response.
  bool checkpointed = false;
  // A lost IMAP APPEND response permits another Sent lookup only.
  bool appendClaimed = false;
};

struct OutboxListResult final : StorageResult {
  QVector<OutboxEntry> entries;
  bool hasMore = false;
};

struct QuiescenceSnapshot final : StorageResult {
  quint64 generation = 0;
  quint64 storageRevision = 0;
  quint64 profileCount = 0;
  quint64 dirtyDrafts = 0;
  quint64 queuedOutbox = 0;
  quint64 unknownOutbox = 0;
  quint64 pendingMutations = 0;
  bool safeToStop = false;
};

struct ProfileRetirementSnapshot final : StorageResult {
  quint64 generation = 0;
  quint64 storageRevision = 0;
  quint64 dirtyDrafts = 0;
  quint64 queuedOutbox = 0;
  quint64 unknownOutbox = 0;
  quint64 pendingMutations = 0;
  quint64 storedItems = 0;
  quint64 cacheObjects = 0;
  bool removed = false;
};

struct ImapFolderInventoryEntry final {
  QString folderId;
  QString serverIdentity;
  QString delimiter;
  QStringList attributes;
  bool selectable = true;
  bool subscribed = false;
  QString specialUse = QStringLiteral("none");
  quint64 uidValidity = 0;
  quint64 uidNext = 0;
  quint64 highestModSequence = 0;
  std::optional<quint64> totalMessages;
  std::optional<quint64> unreadMessages;
  QString displayPath;

  friend bool operator==(const ImapFolderInventoryEntry &,
                         const ImapFolderInventoryEntry &) = default;
};

struct ImapFolderSnapshot final {
  ImapFolderInventoryEntry folder;
  QString localAlias;
  QString syncCursor;
  quint64 bindingGeneration = 0;
  quint64 oldestUid = 0;
  bool includedInInbox = false;
  std::optional<qint64> oldestHeaderUtcMs;
  bool muted = false;

  bool matchesRole(QStringView role) const {
    return folder.selectable && (folder.specialUse == role ||
        (role == u"inbox" && folder.specialUse == u"none" && includedInInbox));
  }
  bool canFetchOlder() const {
    if (syncCursor.startsWith(u"api:"))
      return syncCursor.size() > 4;
    return oldestUid > 1 && folder.totalMessages != 0;
  }

  friend bool operator==(const ImapFolderSnapshot &,
                         const ImapFolderSnapshot &) = default;
};

struct ReplyHeaders final {
  QStringList to;
  QStringList cc;
  QStringList replyTo;
  QStringList references;

  friend bool operator==(const ReplyHeaders &, const ReplyHeaders &) = default;
};

struct ImapMessageEnvelope final {
  QString messageId;
  quint64 uid = 0;
  quint64 modSequence = 0;
  qint64 internalDateUtcMs = 0;
  quint64 rfcSize = 0;
  QString rfcMessageId;
  QString threadId;
  QString sender;
  QStringList recipients;
  QString subject;
  quint32 systemFlags = 0;
  QStringList keywords;
  QString sourceFolderId;
  QString nativeId;
  std::optional<ReplyHeaders> replyHeaders;
  qint64 snoozedUntilUtcMs = 0;

  friend bool operator==(const ImapMessageEnvelope &,
                         const ImapMessageEnvelope &) = default;
};

struct MessageSource final {
  QString messageId;
  QString folderId;
  QString serverIdentity;
  quint64 uidValidity = 0;
  quint64 uid = 0;
  quint64 rfcSize = 0;
  QString nativeId;

  friend bool operator==(const MessageSource &, const MessageSource &) = default;
};

struct MovedMessage final {
  MessageSource from;
  MessageSource to;
  QStringList before;
  QStringList after;
  friend bool operator==(const MovedMessage &, const MovedMessage &) = default;
};

struct MessageSources final : StorageResult {
  QVector<MessageSource> messages;
};

struct MessageReadResult final : StorageResult {
  MessageSource source;
  std::optional<QString> cachedText;
  QString cachedHtml;
  QString cachedLinksJson;
  QString cachedState;
  QVariantMap replyHeaders;
  QList<ReceivedPart> attachments;
  bool moreAttachments = false;
};

struct ImapEnvelopeBatch final {
  QString folderId;
  quint64 uidValidity = 0;
  quint64 uidNext = 0;
  quint64 highestModSequence = 0;
  QString cursor;
  QVector<ImapMessageEnvelope> messages;
  // A complete fetch covers [firstUid, endUid). Incremental updates that
  // have no authority over missing messages leave both bounds at zero.
  quint64 firstUid = 0;
  quint64 endUid = 0;
  enum class ApiPage { None, First, Older };
  ApiPage apiPage = ApiPage::None;
  // A targeted Sent lookup is independent of both paging directions.
  bool exactLookup = false;
  bool background = false;
  bool older = false;
};

struct ImapFolderInventoryResult final : StorageResult {
  quint64 folderCount = 0;
};

struct ImapEnvelopeBatchResult final : StorageResult {
  quint64 storedMessages = 0;
  quint64 duplicateMessages = 0;
  QString cursor;
  bool uidValidityReset = false;
  QStringList newMessageIds;
};

struct ImapFolderQueryResult final : StorageResult {
  QVector<ImapFolderSnapshot> folders;
};

struct ImapMessageQueryResult final : StorageResult {
  QVector<ImapMessageEnvelope> messages;
};

struct SnoozeStatus final : StorageResult {
  qint64 nextUtcMs = 0;
  int returned = 0;
  int reminders = 0;
};

struct Conversation final {
  QVector<ImapMessageEnvelope> messages;
  bool truncated = false;
  QString preview;
};

struct ConversationResult final : StorageResult {
  QVector<Conversation> groups;
};

struct NotificationMessage final {
  QString messageId;
  QString folderId;
  QString sender;
  QString subject;
  QString excerpt;
  qint64 receivedUtcMs = 0;
  bool canArchive = false;
  bool canTrash = false;
};

struct NotificationMessages final : StorageResult {
  QVector<NotificationMessage> messages;
  bool textPreview = false;
};

struct MessageSearch final {
  QString text;
  QString exclude;
  QString sender;
  QString recipient;
  QString subject;
  QString folderId;
  qint64 fromUtcMs = 0;
  qint64 untilUtcMs = 0;
  bool unread = false;
  bool starred = false;
  bool attachments = false;
  bool includeBody = true;
};

struct MessageSearchHit final {
  ImapMessageEnvelope message;
  QString snippet;
  bool hasAttachments = false;
};

struct MessageSearchResult final : StorageResult {
  QVector<MessageSearchHit> hits;
  QVector<ImapFolderSnapshot> folders;
};

class EmailStorage final {
public:
  // The optional hook is an internal deterministic crash/failure seam used by
  // storage tests. Production constructs EmailStorage without it.
  using FailureInjection = std::function<bool(QStringView)>;
  using CancellationCheck = std::function<bool()>;
  explicit EmailStorage(QString rootPath,
                        FailureInjection failureInjection = {},
                        std::function<qint64()> scheduleClock = {});
  ~EmailStorage();

  EmailStorage(const EmailStorage &) = delete;
  EmailStorage &operator=(const EmailStorage &) = delete;

  [[nodiscard]] static QString defaultRootPath();
  [[nodiscard]] static bool validOpaqueId(QStringView value);
  [[nodiscard]] static bool validBindingReceipt(QStringView value);

  [[nodiscard]] StorageResult open();
  void close();
  [[nodiscard]] bool isOpen() const;
  [[nodiscard]] QString rootPath() const;

  [[nodiscard]] EmailStorageSnapshot snapshot() const;
  [[nodiscard]] RevisionResult setSyncSettings(const ProfileScope &scope,
                                               const SyncSettings &settings);
  [[nodiscard]] RevisionResult setPreferences(
      quint64 expectedRevision, EmailPreferences preferences,
      const QMap<QString, bool> &conversationChanges = {},
      PreferenceLayout layout = PreferenceLayout::Current);

  // Accountsd is the binding authority. This internal operation consumes one
  // already-validated, non-secret binding projection and never accepts a
  // credential, token, password, or provider session.
  [[nodiscard]] RevisionResult
  reconcileProfile(const EmailProfileBinding &binding);

  [[nodiscard]] IdentityResult readIdentities(const ProfileScope &scope) const;
  [[nodiscard]] StorageResult replaceIdentities(
      const ProfileScope &scope, const QList<SendingIdentity> &identities,
      bool available, QStringView mailboxFingerprint = {});
  [[nodiscard]] StorageResult setDefaultIdentity(const ProfileScope &scope,
                                                 const QString &id);
  [[nodiscard]] StorageResult setSignature(const ProfileScope &scope,
                                          const QString &id,
                                          const QVariantMap &signature);

  [[nodiscard]] RecipientHistoryResult
  readRecipientHistory(const ProfileScope &scope) const;
  [[nodiscard]] StorageResult updateRecipientHistory(
      const ProfileScope &scope, const QString &action, const QString &address);

  // A template belongs to the local profile. Revision zero creates it.
  [[nodiscard]] TemplateListResult listTemplates(const ProfileScope &scope) const;
  [[nodiscard]] StorageResult saveTemplate(const ProfileScope &scope,
                                           const MailTemplate &item);
  [[nodiscard]] StorageResult deleteTemplate(const ProfileScope &scope,
                                             QStringView id,
                                             quint64 expectedRevision);

  // Summaries omit the body, Cc and Bcc. Saving a new draft requires revision
  // zero. Changes and discards must match the last committed revision.
  [[nodiscard]] DraftListResult listDrafts(
      const DraftScope &scope, quint32 offset, quint32 limit,
      const DraftQuery &query = {}) const;
  [[nodiscard]] DraftReadResult readDraft(const DraftScope &scope,
                                          QStringView draftId) const;
  [[nodiscard]] DraftResult saveDraft(const DraftScope &scope,
                                       const LocalDraft &draft);
  [[nodiscard]] StorageResult discardDraft(const DraftScope &scope,
                                            QStringView draftId,
                                            quint64 expectedRevision);
  [[nodiscard]] StorageResult discardDrafts(
      const DraftScope &scope, const QVector<DraftSelection> &selection);
  [[nodiscard]] DraftResult saveDraft(QStringView profileId,
                                      QStringView draftId,
                                      quint64 expectedRevision,
                                      QStringView subject,
                                      QStringView plainBody);
  // A review is tied to one saved version. The queue owns that draft until
  // cancellation returns it to the editor with a fresh revision.
  [[nodiscard]] OutboxResult reviewDraft(const ProfileScope &scope,
                                         const DraftSelection &selection);
  [[nodiscard]] OutboxResult queueDraft(const ProfileScope &scope,
                                        const DraftSelection &selection);
  [[nodiscard]] OutboxListResult listOutbox(const ProfileScope &scope,
                                            quint32 offset);
  [[nodiscard]] OutboxResult retryOutbox(const ProfileScope &scope,
                                         QStringView outboxId);
  [[nodiscard]] DraftResult cancelOutbox(const ProfileScope &scope,
                                         QStringView outboxId,
                                         QStringView scheduleId = {});

  // A new approval replaces exactly the schedule the user reviewed.
  // A held schedule requires a new approval, even if access returns.
  [[nodiscard]] qint64 scheduleNowMs() const;
  [[nodiscard]] ScheduledSendResult nextScheduledSend(const ProfileScope &scope) const;
  [[nodiscard]] StorageResult scheduleOutbox(const ProfileScope &scope, QStringView outboxId,
                                             QStringView expectedScheduleId, qint64 scheduledUtcMs,
                                             const QString &timeZone);
  [[nodiscard]] StorageResult holdScheduledSend(const ProfileScope &scope, QStringView outboxId,
                                                QStringView scheduleId);

  // Engine only. An attempt is exclusive across processes and restarts.
  [[nodiscard]] OutboxResult reviewOutbox(const ProfileScope &scope,
                                          QStringView outboxId);
  [[nodiscard]] SubmissionResult beginSubmission(const ProfileScope &scope,
                                                QStringView outboxId,
                                                bool providerSubmission = false,
                                                QStringView scheduleId = {});
  // Persist the checkpoint before the only request that can send mail.
  // Graph and Fastmail provide a stable draft ID here. Gmail only supplies
  // its message ID on acceptance. SMTP uses the reviewed Message-ID.
  [[nodiscard]] StorageResult checkpointSubmission(
      const ProfileScope &scope, QStringView outboxId, QStringView attemptId,
      QStringView emailId = {});
  [[nodiscard]] SubmissionResult recoverSubmission(const ProfileScope &scope,
                                                    QStringView outboxId);
  [[nodiscard]] StorageResult claimSentAppend(
      const ProfileScope &scope, QStringView outboxId, QStringView attemptId,
      std::function<void()> *releaseIncomplete = nullptr);
  [[nodiscard]] StorageResult completeSubmission(
      const ProfileScope &scope, QStringView outboxId, QStringView attemptId);
  [[nodiscard]] StorageResult finishSubmission(
      const ProfileScope &scope, QStringView outboxId, QStringView attemptId,
      SubmissionOutcome outcome, bool deliveryFailed = false,
      QStringView emailId = {});

  [[nodiscard]] StorageResult queueOutbox(QStringView profileId,
                                          QStringView outboxId,
                                          QStringView draftId,
                                          QStringView bindingReceipt);
  [[nodiscard]] StorageResult setOutboxState(QStringView profileId,
                                             QStringView outboxId,
                                             QStringView state);
  [[nodiscard]] StorageResult addPendingMutation(QStringView profileId,
                                                 QStringView mutationId,
                                                 QStringView kind);

  // One server response replaces the inventory and the fetched UID range
  // atomically. A failed or cancelled response keeps the previous snapshot.
  [[nodiscard]] ImapEnvelopeBatchResult applyImapSync(
      QStringView profileId, QStringView bindingReceipt,
      quint64 bindingGeneration,
      const QVector<ImapFolderInventoryEntry> &folders,
      const ImapEnvelopeBatch &batch, CancellationCheck cancelled = {},
      QStringView mailboxFingerprint = {});
  [[nodiscard]] ImapFolderInventoryResult replaceImapFolderInventory(
      QStringView profileId, QStringView bindingReceipt,
      quint64 bindingGeneration,
      const QVector<ImapFolderInventoryEntry> &folders,
      CancellationCheck cancelled = {},
      QStringView mailboxFingerprint = {});
  [[nodiscard]] ImapEnvelopeBatchResult applyImapEnvelopeBatch(
      QStringView profileId, QStringView bindingReceipt,
      quint64 bindingGeneration, const ImapEnvelopeBatch &batch,
      CancellationCheck cancelled = {});
  [[nodiscard]] ImapFolderQueryResult queryImapFolders(
      QStringView profileId, QStringView bindingReceipt,
      quint64 bindingGeneration, bool mailboxView = false) const;
  [[nodiscard]] ImapMessageQueryResult queryImapMessages(
      QStringView profileId, QStringView bindingReceipt,
      quint64 bindingGeneration, QStringView folderId,
      qsizetype limit, qint64 beforeUtcMs = 0,
      QStringView beforeMessageId = {}, QStringView unifiedRole = {},
      bool nativeIds = false) const;
  [[nodiscard]] StorageResult setSnooze(const ProfileScope &scope, QStringView folderId,
                                         QStringView messageId, qint64 expectedUntilUtcMs,
                                         qint64 untilUtcMs);
  [[nodiscard]] SnoozeStatus reconcileSnoozes(const ProfileScope &scope);
  [[nodiscard]] ConversationResult conversations(const ProfileScope &scope,
                                                  const QStringList &anchors) const;
  [[nodiscard]] std::optional<QVector<EmailProfileBinding>> activeSearchProfiles() const;
  [[nodiscard]] std::optional<QVariantMap> mailboxOptions(const ProfileScope &scope) const;
  [[nodiscard]] StorageResult setMailboxOptions(const ProfileScope &scope,
                                                quint64 expectedRevision,
                                                const QVariantMap &options);
  [[nodiscard]] std::optional<QVariantList> smartMailboxes() const;
  [[nodiscard]] StorageResult saveSmartMailbox(const QString &id, quint64 expectedRevision,
                                                const QString &name, const QVariantMap &query);
  [[nodiscard]] StorageResult deleteSmartMailbox(const QString &id, quint64 expectedRevision);
  [[nodiscard]] ImapFolderQueryResult searchFolders(const ProfileScope &scope) const;
  [[nodiscard]] MessageSearchResult searchMessages(
      const ProfileScope &scope, const MessageSearch &search, qsizetype limit,
      qint64 beforeUtcMs = 0, QStringView beforeMessageId = {},
      CancellationCheck cancelled = {}) const;
  [[nodiscard]] StorageResult setInboxFolder(
      QStringView profileId, QStringView bindingReceipt, quint64 bindingGeneration,
      QStringView folderId, bool included);
  [[nodiscard]] static QString messageIdFor(const QString &profileId, const QString &folder,
                                            quint64 uidValidity, quint64 uid);
  [[nodiscard]] MessageSources messageSources(
      const ProfileScope &scope, QStringView folderId, const QStringList &ids) const;
  [[nodiscard]] StorageResult applyMoves(
      const ProfileScope &scope, QVector<MovedMessage> &moves);
  [[nodiscard]] CachedFlags cachedFlags(const ProfileScope &scope, const ImapFolderInventoryEntry &folder,
                                        quint64 after, quint64 through) const;
  [[nodiscard]] StorageResult refreshFlags(const ProfileScope &scope, const ImapFolderInventoryEntry &folder,
      const QMap<quint64, quint32> &before, const QMap<quint64, quint32> &confirmed,
      CancellationCheck cancelled);
  [[nodiscard]] StorageResult applyMessageFlags(
      const ProfileScope &scope, const QVector<MessageSource> &confirmed,
      MessageFlagChange change);
  // Resolve committed arrivals again before display and before each action.
  [[nodiscard]] bool setVisibleMessage(const ProfileScope &scope, const QString &folderId,
                                       const QString &messageId);
  void clearVisibleMessage();
  [[nodiscard]] NotificationMessages notificationMessages(
      const ProfileScope &scope, const QStringList &ids) const;
  [[nodiscard]] MessageReadResult readMessage(
      const ProfileScope &scope, QStringView folderId, QStringView messageId) const;
  [[nodiscard]] StorageResult cacheMessageText(
      const ProfileScope &scope, const MessageSource &source, QStringView text,
      QStringView html = {}, const QList<ReceivedPart> &attachments = {},
      bool moreAttachments = false, QStringView state = u"loaded",
      const QString &linksJson = {});

  [[nodiscard]] QuiescenceSnapshot prepareDisable(QStringView requestId,
                                                   quint64 generation);
  [[nodiscard]] QuiescenceSnapshot
  prepareProfilePause(QStringView profileId, QStringView bindingReceipt,
                      quint64 generation);
  [[nodiscard]] ProfileRetirementSnapshot retireProfile(
      QStringView profileId, QStringView bindingReceipt, quint64 generation,
      QStringView disposition);
  [[nodiscard]] RevisionResult cancelDisable(QStringView requestId,
                                             quint64 generation);

private:
  friend class ImapSyncCoordinator;
  // Only the worker that actually submitted the message may settle its
  // original attempt after the account changes. Checks use the active binding.
  [[nodiscard]] StorageResult recordSubmission(
      const ProfileScope &scope, QStringView outboxId, QStringView attemptId,
      SubmissionOutcome outcome, bool deliveryFailed, QStringView emailId,
      QStringView sendingAdapter);
  [[nodiscard]] StorageResult changeAppendClaim(
      const ProfileScope &scope, QStringView outboxId, QStringView attemptId, bool claim);
  class Impl;
  std::unique_ptr<Impl> impl_;
};

[[nodiscard]] QString notificationPreviewName(NotificationPreview value);
[[nodiscard]] QString profileStorageHealthName(ProfileStorageHealth value);
[[nodiscard]] QVariantMap preferencesToVariantMap(
    const EmailPreferences &preferences);
[[nodiscard]] bool preferencesFromVariantMap(const QVariantMap &values,
                                             EmailPreferences &preferences,
                                             QString &error);

} // namespace HyprShelld::Emaild
