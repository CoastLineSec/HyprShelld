#include "emaild/email_engine_service.h"
#include "emaild/email_quiescence_recovery.h"
#include "emaild/email_storage.h"
#include "email_attachment.h"
#include "email_rsvp.h"
#include "email_search.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sqlite3.h>

#include <algorithm>
#include <future>
#include <limits>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace HyprShelld::Emaild;
namespace Attachment = HyprShelld::EmailAttachment;
namespace Identity = HyprShelld::EmailIdentity;

namespace {

[[nodiscard]] QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
}

[[nodiscard]] EmailProfileBinding binding(const QString &profileId = id()) {
  return {.profileId = profileId,
          .accountId = id(),
          .serviceConnectionId = id(),
          .providerId = QStringLiteral("fixture"),
          .displayName = QStringLiteral("Fixture account"),
          .adapterKind = QStringLiteral("imap-smtp"),
          .bindingReceipt = id(),
          .bindingGeneration = 1,
          .activationState = QStringLiteral("active"),
          .backgroundEnabled = true};
}

[[nodiscard]] ImapFolderInventoryEntry imapFolder(
    QStringView name = u"INBOX", const QString &folderId = id()) {
  return {.folderId = folderId,
          .serverIdentity = name.toString(),
          .delimiter = QStringLiteral("/"),
          .attributes = {QStringLiteral("\\HasNoChildren")},
          .selectable = true,
          .subscribed = true,
          .specialUse = name.compare(u"INBOX", Qt::CaseInsensitive) == 0
                            ? QStringLiteral("inbox")
                            : QStringLiteral("none"),
          .uidValidity = 41,
          .uidNext = 100,
          .highestModSequence = 500,
          .totalMessages = quint64(12),
          .unreadMessages = quint64(3)};
}

[[nodiscard]] ImapMessageEnvelope imapMessage(
    const quint64 uid, QStringView subject,
    const qint64 internalDateUtcMs = 1'700'000'000'000LL,
    const QString &messageId = id()) {
  return {.messageId = messageId,
          .uid = uid,
          .modSequence = uid + 100,
          .internalDateUtcMs = internalDateUtcMs,
          .rfcSize = 2048 + uid,
          .rfcMessageId = QStringLiteral("<%1@example.test>").arg(uid),
          .threadId = QStringLiteral("thread-%1").arg(uid),
          .sender = QStringLiteral("Sender <sender@example.test>"),
          .recipients = {QStringLiteral("reader@example.test")},
          .subject = subject.toString(),
          .systemFlags = uid % 2 == 0 ? imapMessageFlagSeen : 0,
          .keywords = {QStringLiteral("project")}};
}

[[nodiscard]] ImapEnvelopeBatch imapBatch(
    const QString &folderId, const QVector<ImapMessageEnvelope> &messages,
    const quint64 uidValidity = 41, QStringView cursor = u"cursor-1") {
  quint64 maximumUid = 0;
  quint64 maximumModSequence = 0;
  for (const auto &message : messages) {
    maximumUid = std::max(maximumUid, message.uid);
    maximumModSequence = std::max(maximumModSequence, message.modSequence);
  }
  return {.folderId = folderId,
          .uidValidity = uidValidity,
          .uidNext = std::max(quint64(100), maximumUid + 10),
          .highestModSequence =
              std::max(quint64(500), maximumModSequence + 10),
          .cursor = cursor.toString(),
          .messages = messages};
}

[[nodiscard]] mode_t mode(const QString &path) {
  struct stat attributes {};
  if (::lstat(QFile::encodeName(path).constData(), &attributes) != 0)
    return 0;
  return attributes.st_mode & 0777;
}

[[nodiscard]] bool execute(sqlite3 *database, const QByteArray &sql) {
  return sqlite3_exec(database, sql.constData(), nullptr, nullptr, nullptr) ==
         SQLITE_OK;
}

[[nodiscard]] int userVersion(const QString &path) {
  sqlite3 *database = nullptr;
  if (sqlite3_open_v2(QFile::encodeName(path).constData(), &database,
                      SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
    if (database)
      sqlite3_close(database);
    return -1;
  }
  sqlite3_stmt *statement = nullptr;
  int result = -1;
  if (sqlite3_prepare_v2(database, "PRAGMA user_version", -1, &statement,
                         nullptr) == SQLITE_OK &&
      sqlite3_step(statement) == SQLITE_ROW)
    result = sqlite3_column_int(statement, 0);
  if (statement)
    sqlite3_finalize(statement);
  sqlite3_close(database);
  return result;
}

[[nodiscard]] qint64 scalar(const QString &path, const QByteArray &sql) {
  sqlite3 *database = nullptr;
  if (sqlite3_open_v2(QFile::encodeName(path).constData(), &database,
                      SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
    if (database)
      sqlite3_close(database);
    return -1;
  }
  sqlite3_stmt *statement = nullptr;
  qint64 result = -1;
  if (sqlite3_prepare_v2(database, sql.constData(), -1, &statement, nullptr) ==
          SQLITE_OK &&
      sqlite3_step(statement) == SQLITE_ROW)
    result = sqlite3_column_int64(statement, 0);
  if (statement)
    sqlite3_finalize(statement);
  sqlite3_close(database);
  return result;
}

[[nodiscard]] bool createLegacyDatabase(const QString &path,
                                        const QByteArray &schema) {
  sqlite3 *database = nullptr;
  if (sqlite3_open_v2(QFile::encodeName(path).constData(), &database,
                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) !=
      SQLITE_OK) {
    if (database)
      sqlite3_close(database);
    return false;
  }
  const bool result = execute(database, schema);
  sqlite3_close(database);
  QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  return result;
}

void requirePrivateTree(const QString &root, const QString &profileId) {
  QCOMPARE(mode(root), mode_t(0700));
  QCOMPARE(mode(root + QStringLiteral("/profiles")), mode_t(0700));
  QCOMPARE(mode(root + QStringLiteral("/catalog.sqlite")), mode_t(0600));
  const auto profile = root + QStringLiteral("/profiles/") + profileId;
  QCOMPARE(mode(profile), mode_t(0700));
  QCOMPARE(mode(profile + QStringLiteral("/mail.sqlite")), mode_t(0600));
  QCOMPARE(mode(profile + QStringLiteral("/content")), mode_t(0700));
  QCOMPARE(mode(profile + QStringLiteral("/attachments")), mode_t(0700));
  QCOMPARE(mode(profile + QStringLiteral("/recovery")), mode_t(0700));
}

[[nodiscard]] bool restoreBeforeSnoozes(const QString &database) {
  return createLegacyDatabase(database, R"SQL(
DROP TRIGGER discard_changed_snooze;
DROP TRIGGER discard_folder_snoozes;
DROP VIEW snoozed_members;
DROP TABLE message_snoozes;
DROP INDEX messages_by_native;
PRAGMA user_version=23;
)SQL");
}

// Undo only the mailbox migration when constructing older draft fixtures.
[[nodiscard]] bool restoreLegacyMailboxSchema(const QString &database) {
  return restoreBeforeSnoozes(database) && createLegacyDatabase(database, R"SQL(
DROP TABLE message_keywords;
DROP INDEX messages_imap_uid;
DROP INDEX messages_recent;
DROP INDEX messages_by_thread;
DROP INDEX messages_by_rfc_id;
DROP INDEX replies_by_parent;
DROP TRIGGER discard_changed_message_text;
DROP TABLE message_text;
ALTER TABLE messages DROP COLUMN native_id;
DROP INDEX messages_page;
ALTER TABLE folders DROP COLUMN display_path;
ALTER TABLE folders DROP COLUMN oldest_uid;
ALTER TABLE folders DROP COLUMN included_in_inbox;
ALTER TABLE messages DROP COLUMN imap_uid;
ALTER TABLE messages DROP COLUMN binding_generation;
ALTER TABLE messages DROP COLUMN mod_sequence;
ALTER TABLE messages DROP COLUMN internal_date_utc_ms;
ALTER TABLE messages DROP COLUMN rfc_size;
ALTER TABLE folders DROP COLUMN binding_generation;
ALTER TABLE folders DROP COLUMN delimiter;
ALTER TABLE folders DROP COLUMN attributes;
ALTER TABLE folders DROP COLUMN selectable;
ALTER TABLE folders DROP COLUMN subscribed;
ALTER TABLE folders DROP COLUMN uid_validity;
ALTER TABLE folders DROP COLUMN uid_next;
ALTER TABLE folders DROP COLUMN highest_mod_sequence;
ALTER TABLE folders DROP COLUMN message_count;
ALTER TABLE folders DROP COLUMN unread_count;
ALTER TABLE folders DROP COLUMN sync_cursor;
ALTER TABLE folders DROP COLUMN updated_utc_ms;
PRAGMA user_version=5;
)SQL");
}

[[nodiscard]] QByteArray allStoredBytes(const QString &root) {
  QByteArray result;
  QDirIterator iterator(root, QDir::Files | QDir::Hidden,
                        QDirIterator::Subdirectories);
  while (iterator.hasNext()) {
    QFile file(iterator.next());
    if (file.open(QIODevice::ReadOnly))
      result += file.readAll();
  }
  return result;
}

} // namespace

class EmaildStorageTest final : public QObject {
  Q_OBJECT

private slots:
  void defaultsAndPrivateLayout();
  void revisionedPreferences();
  void undoSendPreferences();
  void smartMailboxPersistenceAndRetirement();
  void attachmentReminderPreferences();
  void accountConversationPreferences();
  void syncSettingsFollowBackgroundGrant();
  void notificationOptInAfterUpgrade();
  void mailboxOptionsPersistenceAndCache();
  void mailboxAlertHoursAndMute();
  void notificationMessagesRespectScopeAndPreview();
  void mailboxEvidenceUpgrade();
  void snoozeLifecycle();
  void snoozeInboxEligibility();
  void protectsOfflineFastmailNotes();
  void snoozeNativeCopies();
  void arrivalBaselineOnUpgradeAndRestart();
  void imapArrivalsCommitOnce();
  void apiArrivalAliasesAndBackgroundPaging();
  void junkAndRestore_data();
  void junkAndRestore();
  void restoredMailDoesNotAnnounceDelivery();
  void serverJunkSuppressesStaleNativeCopies();
  void draftPersistenceAndPagination();
  void draftSearchFiltersBeforePagination();
  void draftCreatedOrderSurvivesMigrationAndEdits();
  void discardDraftSelectionIsAtomic();
  void draftScopeAndOutboxProtection();
  void reviewedQueueIsAtomicAndReplaySafe();
  void calendarReplyBoundToReviewedEnvelope();
  void queuedSenderRequiresExplicitRetry();
  void outboxPagesAndLegacyRecovery();
  void submissionRequiresUnchangedPrivateEnvelope();
  void scheduledOutboxLifecycle();
  void scheduledSubmissionClaim();
  void scheduledApprovalInvalidation();
  void submissionReservationSurvivesLostOutcome();
  void gmailSubmissionRecovery();
  void graphSubmissionRecovery();
  void graphSubmissionCannotSwitchGrant();
  void smtpSubmissionRecovery_data();
  void smtpSubmissionRecovery();
  void migrateProviderSubmissions_data();
  void migrateProviderSubmissions();
  void fastmailSubmissionRecovery();
  void fastmailDeliveryStatus();
  void migratedQueueCannotAcquireSubmission();
  void draftValidationAndHistory();
  void localAttachmentsFollowTheDraft();
  void attachmentLimitsAndIsolation();
  void attachmentStorageFailureRollsBackText();
  void migratesTextDraftsWithoutChangingRevision();
  void upgradesExistingLocalDrafts();
  void verifiedSendersFollowActiveBindings();
  void templatesFollowLocalProfiles();
  void templateLimitsAndRevisions();
  void recipientHistoryFollowsConfirmedMail();
  void signaturesFollowVerifiedIdentities();
  void signatureRangesFollowDraftRevisions();
  void formattingFollowsDraftRevisions();
  void migratesDraftsWithoutGuessingSenders();
  void interruptedDraftRecovery();
  void draftOutboxQuiescenceRetention();
  void profilePauseRequiresExactReceipt();
  void profilePauseBlocksNewLocalWork();
  void migratesCatalogAndProfileWithoutLosingWork();
  void corruptProfileIsIsolated();
  void committedWalSurvivesAbruptProcessExit();
  void rejectsUnsafeRootAndFutureCatalog();
  void serviceSnapshotAndDisableContract();
  void reconciliationContractIsClosedAndRevisioned();
  void quiescenceBlocksMutationsAndUnknownDisable();
  void bindingIterationFailureCannotAuthorizeDisable();
  void missingPreferenceRowDoesNotAcknowledgeSave();
  void reconciliationPreservesUnavailableStore();
  void reconciliationRespectsProfileIdentityAndPause();
  void emptyProfileRetirementIsReplaySafe();
  void retirementReceiptsRemainBoundedAcrossChurn();
  void retirementQuarantineRecoversAcrossCrash();
  void retainedProfileIsHiddenAndReactivatesInPlace();
  void crashRecoveryFollowsComponentAuthority();
  void publicPreferenceSurfaceRejectsSecretSentinel();
  void imapInventoryEnvelopeQueryAndRestart();
  void migratesProfileV2MailboxRowsWithoutGenerationLeak();
  void migratesProfileV5WithDraftAndAttachments();
  void migratesProfileV10WithoutGuessingReplyHeaders();
  void imapBatchesRollbackAndEnforceBounds();
  void imapAuthorityGenerationAndProfileIsolation();
  void selectedFolderMayRewind_data();
  void selectedFolderMayRewind();
  void imapUidValidityResetIsTransactional();
  void imapInventoryAndPageCommitTogether();
  void pagesLargeMailboxAcrossMigration();
  void cachedTextSurvivesRefreshAndExpiresWithItsSource();
  void upgradedHeadersGainNativeIdsWithoutLosingTheirLocalIds();
  void searchExclusionPreservesSavedFilters();
  void searchCombinesFiltersAndRestrictsCachedText();
  void searchPaginatesAfterLabelDeduplication();
  void searchChecksScopeBeforeAndAfterScan();
  void conversationReferences_data();
  void conversationReferences();
  void conversationNativeIds_data();
  void conversationNativeIds();
  void conversationBounds();
  void conversationIndexesUpgradeExistingCache();
  void cachedLinkReviewFollowsTheMessage();
  void bodyCacheIsBoundedAndIsolated();
  void imapCacheDoesNotBlockExplicitRemoval();
};

void EmaildStorageTest::defaultsAndPrivateLayout() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("data/hyprshelld/emaild"));
  EmailStorage storage(root);
  const auto opened = storage.open();
  QVERIFY2(opened.ok(), qPrintable(opened.detail));
  const auto initial = storage.snapshot();
  QCOMPARE(initial.revision, quint64(1));
  QVERIFY(initial.profiles.isEmpty());
  QVERIFY(!initial.quiesced);
  QCOMPARE(initial.preferences, EmailPreferences{});
  QCOMPARE(initial.preferences.undoSendSeconds, 10);
  QVERIFY(initial.preferences.attachmentReminders);

  const auto profile = binding();
  const auto reconciled = storage.reconcileProfile(profile);
  QVERIFY2(reconciled.ok(), qPrintable(reconciled.detail));
  QCOMPARE(reconciled.revision, quint64(2));
  requirePrivateTree(root, profile.profileId);
  QCOMPARE(userVersion(root + QStringLiteral("/catalog.sqlite")), 10);
  QCOMPARE(userVersion(root + QStringLiteral("/profiles/") + profile.profileId +
                       QStringLiteral("/mail.sqlite")),
           int(emailStorageSchemaVersion));
}

void EmaildStorageTest::syncSettingsFollowBackgroundGrant() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  auto profile = binding();
  const auto other = binding();
  ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const SyncSettings settings{15, true, true, true, QStringLiteral("message")};
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.reconcileProfile(other).ok());
    const auto initial = storage.snapshot();
    QCOMPARE(initial.profiles.first().syncSettings, SyncSettings{});
    for (const auto interval : {-1, 1, 10, 120})
      QCOMPARE(storage.setSyncSettings(scope, {interval}).error, StorageError::InvalidValue);
    QCOMPARE(storage.setSyncSettings({scope.profileId, id(), 1}, settings).error,
             StorageError::Conflict);
    QCOMPARE(storage.setSyncSettings({scope.profileId, scope.bindingReceipt, 2}, settings).error,
             StorageError::Conflict);
    const auto changed = storage.setSyncSettings(scope, settings);
    QVERIFY2(changed.ok(), qPrintable(changed.detail));
    QCOMPARE(changed.revision, initial.revision + 1);
    QCOMPARE(storage.setSyncSettings(scope, settings).revision, changed.revision);
    profile.displayName = QStringLiteral("Renamed");
    QVERIFY(storage.reconcileProfile(profile).ok());
  }
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  const auto current = [&] { return storage.snapshot().profiles.first().syncSettings; };
  QCOMPARE(current(), settings);
  QCOMPARE(storage.snapshot().profiles.last().syncSettings, SyncSettings{});
  for (const auto interval : {0, 5, 15, 30, 60}) {
    QVERIFY(storage.setSyncSettings(scope, {interval}).ok());
    QCOMPARE(current().intervalMinutes, interval);
  }
  QVERIFY(storage.setSyncSettings(scope, settings).ok());
  profile.backgroundEnabled = false;
  QVERIFY(storage.reconcileProfile(profile).ok());
  QCOMPARE(current(), SyncSettings{});
  QCOMPARE(storage.setSyncSettings(scope, settings).error, StorageError::Conflict);
  profile.backgroundEnabled = true;
  QVERIFY(storage.reconcileProfile(profile).ok());
  QCOMPARE(current(), SyncSettings{});
  QVERIFY(storage.setSyncSettings(scope, settings).ok());
  profile.bindingReceipt = id();
  ++profile.bindingGeneration;
  QVERIFY(storage.reconcileProfile(profile).ok());
  QCOMPARE(current(), SyncSettings{});
  QCOMPARE(storage.setSyncSettings(scope, settings).error, StorageError::Conflict);
  scope = {profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  QVERIFY(storage.setSyncSettings(scope, settings).ok());
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 7).ok());
  QCOMPARE(current(), SyncSettings{});
  QCOMPARE(storage.setSyncSettings(scope, settings).error, StorageError::Conflict);
  QCOMPARE(scalar(root + "/catalog.sqlite", "SELECT count(*) FROM sync_settings"), qint64(0));
}

void EmaildStorageTest::notificationOptInAfterUpgrade() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const SyncSettings schedule{30, true, true};
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings(scope, schedule).ok());
  const auto revision = storage.snapshot().revision;
  storage.close();
  const auto catalog = root + "/catalog.sqlite";
  QVERIFY(createLegacyDatabase(catalog,
      "DROP TABLE smart_mailboxes;"
      "ALTER TABLE app_preferences DROP COLUMN attachment_reminders;"
      "ALTER TABLE app_preferences DROP COLUMN undo_send_seconds;"
      "ALTER TABLE profiles DROP COLUMN conversation_view;"
      "ALTER TABLE sync_settings DROP COLUMN notifications_enabled;"
      "ALTER TABLE sync_settings DROP COLUMN preview; PRAGMA user_version=5;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(userVersion(catalog), 10);
  const auto upgraded = storage.snapshot();
  QCOMPARE(upgraded.revision, revision);
  QCOMPARE(upgraded.profiles.first().syncSettings, schedule);
  QCOMPARE(upgraded.profiles.first().syncSettings.preview, u"count");
  QVERIFY(!upgraded.profiles.first().syncSettings.notificationsEnabled);
  QCOMPARE(storage.setSyncSettings(scope, {30, true, true, true, QStringLiteral("unsafe")}).error,
           StorageError::InvalidValue);
  QCOMPARE(storage.setSyncSettings(scope, {0, false, false, true}).error, StorageError::InvalidValue);
  QCOMPARE(storage.snapshot().revision, revision);
  const SyncSettings enabled{30, true, true, true, QStringLiteral("sender")};
  const auto saved = storage.setSyncSettings(scope, enabled);
  QVERIFY(saved.ok());
  QCOMPARE(saved.revision, revision + 1);
  storage.close();
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.snapshot().profiles.first().syncSettings, enabled);
}

void EmaildStorageTest::mailboxEvidenceUpgrade() {
  for (const bool checked : {false, true}) {
    QTemporaryDir temporary;
    constexpr qint64 now = 1'800'000'000'000LL;
    EmailStorage storage(temporary.filePath("emaild"), {}, [] { return now; });
    QVERIFY(storage.open().ok());
    auto profile = binding();
    const ProfileScope original{profile.profileId, profile.bindingReceipt, 1};
    const auto db = storage.rootPath() + "/profiles/" + profile.profileId + "/mail.sqlite";
    const auto inbox = imapFolder();
    const auto item = imapMessage(2, u"Earlier");
    const auto sender = *Identity::make(u"sender", u"me@example.test");
    const auto inventory = [&](const QString &fingerprint) {
      return storage.replaceImapFolderInventory(profile.profileId, profile.bindingReceipt,
          profile.bindingGeneration, {inbox}, {}, fingerprint);
    };
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(inventory({}).ok());
    QVERIFY(storage.applyImapEnvelopeBatch(profile.profileId, profile.bindingReceipt, 1,
                                           imapBatch(inbox.folderId, {item})).ok());
    QVERIFY(storage.setSnooze(original, inbox.folderId, item.messageId, 0, now + 60000).ok());
    QVERIFY(storage.replaceIdentities(original, {sender}, true).ok());
    QVERIFY(storage.setDefaultIdentity(original, sender.id).ok());
    QVERIFY(storage.setSignature(original, sender.id,
        {{"text", "Keep"}, {"newMessages", true}, {"replies", true}, {"placement", "beforeQuote"}}).ok());
    storage.close();
    QVERIFY(createLegacyDatabase(db, "DROP TABLE mailbox_proofs; PRAGMA user_version=28;"));
    QVERIFY(storage.open().ok());
    QCOMPARE(storage.readIdentities(original).defaultId, sender.id);
    QCOMPARE(storage.reconcileSnoozes(original).nextUtcMs, now + 60000);
    const QString fingerprint(64, 'a');
    if (checked) QVERIFY(inventory(fingerprint).ok());

    ++profile.bindingGeneration;
    profile.bindingReceipt = id();
    QVERIFY(storage.reconcileProfile(profile).ok());
    const ProfileScope next{profile.profileId, profile.bindingReceipt, 2};
    QCOMPARE(scalar(db, "SELECT count(*) FROM message_snoozes"), 1);
    QCOMPARE(scalar(db, "SELECT count(*) FROM identity_signatures"), 1);
    QVERIFY(!storage.readIdentities(next).available);
    QVERIFY(!storage.queryImapFolders(original.profileId, original.bindingReceipt, 1).ok());
    QVERIFY(!storage.replaceIdentities(original, {sender}, true, fingerprint).ok());

    // An invalid page cannot consume either the old rows or their evidence.
    auto invalid = imapBatch(inbox.folderId, {item});
    invalid.firstUid = 1;
    invalid.endUid = 1;
    QVERIFY(!storage.applyImapSync(profile.profileId, profile.bindingReceipt, 2,
                                    {inbox}, invalid, {}, QString(64, 'b')).ok());
    QCOMPARE(scalar(db, "SELECT count(*) FROM message_snoozes"), 1);
    QCOMPARE(scalar(db, "SELECT count(*) FROM identity_signatures"), 1);
    QVERIFY(inventory(fingerprint).ok());
    QCOMPARE(scalar(db, "SELECT count(*) FROM message_snoozes"), int(checked));
    QCOMPARE(scalar(db, "SELECT count(*) FROM identity_signatures"), int(checked));
    QVERIFY(!storage.readIdentities(next).available);
    QVERIFY(storage.replaceIdentities(next, {sender}, true, fingerprint).ok());
    const auto directory = storage.readIdentities(next);
    QCOMPARE(directory.defaultId, checked ? sender.id : QString{});
    QCOMPARE(directory.signatures.contains(sender.id), checked);
  }
}

void EmaildStorageTest::snoozeLifecycle() {
  QTemporaryDir temporary;
  qint64 now = 1'800'000'000'000LL;
  const auto due = now + 60'000;
  const auto later = due + 60'000;
  QString fault;
  EmailStorage storage(temporary.filePath("emaild"), [&](QStringView point) {
    return point == fault;
  }, [&] { return now; });
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto path = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  const auto inbox = imapFolder();
  const auto first = imapMessage(1, u"First", 500);
  const auto second = imapMessage(2, u"Second", 400);
  const auto third = imapMessage(3, u"Third", 300);
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox}).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
      imapBatch(inbox.folderId, {first, second, third})).ok());
  const auto before = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 1);
  QVERIFY(before.ok());
  storage.close();
  QVERIFY(restoreBeforeSnoozes(path));
  QVERIFY(storage.open().ok());
  const auto check = [&] { return storage.reconcileSnoozes(scope); };
  const auto set = [&](const auto &message, qint64 expected, qint64 next) {
    return storage.setSnooze(scope, inbox.folderId, message.messageId, expected, next);
  };
  const auto page = [&](QStringView role, qint64 cursor = 0, QStringView id = {}) {
    return storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, {}, 1, cursor, id, role);
  };
  const auto visible = [&](bool mailbox) {
    return storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 1, mailbox);
  };
  QVERIFY(visible(false).ok());
  QCOMPARE(userVersion(path), int(emailStorageSchemaVersion));
  QVERIFY(check().ok());
  QCOMPARE(check().nextUtcMs, 0);
  QCOMPARE(set(first, 0, now).error, StorageError::InvalidValue);
  QCOMPARE(set(first, 0, due + 1).error, StorageError::InvalidValue);
  QCOMPARE(set(first, 0, 0).error, StorageError::InvalidValue);
  QCOMPARE(storage.setSnooze({profile.profileId, id(), 1}, inbox.folderId, first.messageId, 0, due).error,
           StorageError::Conflict);
  QVERIFY(set(first, 0, due).ok());
  QCOMPARE(set(first, 0, later).error, StorageError::Conflict);
  QCOMPARE(set(first, later, 0).error, StorageError::Conflict);
  fault = "snooze-before-commit";
  QVERIFY(!set(first, due, later).ok());
  QCOMPARE(check().nextUtcMs, due);
  fault.clear();
  QVERIFY(set(first, due, later).ok());
  QVERIFY(!set(first, due, 0).ok());
  QVERIFY(set(second, 0, due).ok());
  auto backgroundOff = profile;
  backgroundOff.backgroundEnabled = false;
  QVERIFY(storage.reconcileProfile(backgroundOff).ok());
  QVERIFY(storage.reconcileProfile(profile).ok());

  storage.close();
  QVERIFY(storage.open().ok());
  const auto resumed = check();
  QVERIFY(resumed.ok());
  QCOMPARE(resumed.nextUtcMs, due);
  QCOMPARE(resumed.returned, 0);
  const auto hidden = page(u"snoozed");
  QVERIFY2(hidden.ok(), qPrintable(hidden.detail));
  QCOMPARE(hidden.messages.size(), 1);
  QCOMPARE(hidden.messages.first().messageId, first.messageId);
  QCOMPARE(hidden.messages.first().sourceFolderId, inbox.folderId);
  QCOMPARE(hidden.messages.first().snoozedUntilUtcMs, later);
  const auto next = page(u"snoozed", first.internalDateUtcMs, first.messageId);
  QCOMPARE(next.messages.size(), 1);
  QCOMPARE(next.messages.first().messageId, second.messageId);
  QCOMPARE(next.messages.first().snoozedUntilUtcMs, due);
  const auto active = page(u"inbox");
  QCOMPARE(active.messages.size(), 1);
  QCOMPARE(active.messages.first().messageId, third.messageId);
  const auto local = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, inbox.folderId, 1);
  QCOMPARE(local.messages, QVector<ImapMessageEnvelope>{third});
  QCOMPARE(visible(false).folders, before.folders);
  const auto badges = visible(true);
  QCOMPARE(badges.folders.size(), 1);
  QCOMPARE(badges.folders.first().folder.unreadMessages.value_or(0), 2ULL);
  QVERIFY(set(second, due, 0).ok());
  QCOMPARE(check().nextUtcMs, later);
  now = due;
  QCOMPARE(check().returned, 0);

  storage.close();
  now = later + 1;
  QVERIFY(storage.open().ok());
  const auto overdue = page(u"snoozed");
  QVERIFY(overdue.ok() && overdue.messages.isEmpty());
  const auto restored = page(u"inbox");
  QCOMPARE(restored.messages.size(), 1);
  QCOMPARE(restored.messages.first().messageId, first.messageId);
  QCOMPARE(visible(true).folders, before.folders);
  QVERIFY(!set(first, later, later + 60'000).ok());
  fault = "snooze-return-before-commit";
  const auto interrupted = check();
  QVERIFY(!interrupted.ok());
  QCOMPARE(interrupted.returned, 0);
  fault.clear();
  QCOMPARE(check().returned, 1);
  QCOMPARE(check().returned, 0);
  QCOMPARE(check().nextUtcMs, 0);
  QCOMPARE(visible(false).folders, before.folders);
  QCOMPARE(scalar(path, "SELECT count(*) FROM offline_mutations"), 0);
  QCOMPARE(storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, inbox.folderId, 3).messages,
           (QVector<ImapMessageEnvelope>{first, second, third}));
}

void EmaildStorageTest::protectsOfflineFastmailNotes() {
  QTemporaryDir temporary;
  const qint64 now = 1'800'000'000'000LL;
  EmailStorage storage(temporary.filePath("emaild"), {}, [&] { return now; });
  auto profile = binding();
  profile.providerId = "fastmail";
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto path = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  const auto old = imapFolder(u"old");
  auto nested = imapFolder(u"opaque");
  const auto ordinary = imapFolder(u"MailNotes");
  const auto note = imapMessage(1, u"Trip");
  const auto mail = imapMessage(2, u"Notes");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto replace = [&] {
    return storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1,
                                              {old, nested, ordinary});
  };
  QVERIFY(replace().ok());
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, old.folderId, true).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                        imapBatch(old.folderId, {note})).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                        imapBatch(ordinary.folderId, {mail})).ok());
  QVERIFY(storage.setSnooze(scope, old.folderId, note.messageId, 0, now + 60'000).ok());
  storage.close();
  // An older client had cached a Fastmail server path and a JMAP path.
  // Neither a local alias nor a note-looking message subject is evidence.
  QVERIFY(createLegacyDatabase(path, R"SQL(
    UPDATE folders SET server_name='INBOX.Notes',delimiter='.',local_alias='Trips' WHERE server_name='old';
    UPDATE folders SET display_path='Notes/Home' WHERE server_name='opaque';
    UPDATE folders SET local_alias='Notes' WHERE server_name='MailNotes';
    PRAGMA user_version=27;
  )SQL"));
  QVERIFY(storage.open().ok());
  const auto inventory = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 1);
  QVERIFY(inventory.ok());
  QCOMPARE(inventory.folders.size(), 3);
  for (const auto &row : inventory.folders) {
    QCOMPARE(row.folder.selectable, row.folder.folderId == ordinary.folderId);
    QVERIFY(!row.includedInInbox);
  }
  QCOMPARE(userVersion(path), int(emailStorageSchemaVersion));
  QCOMPARE(scalar(path, "SELECT count(*) FROM messages"), 2);
  QVERIFY(!storage.messageSources(scope, old.folderId, {note.messageId}).ok());
  QVERIFY(!storage.readMessage(scope, old.folderId, note.messageId).ok());
  QVERIFY(!storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, old.folderId, true).ok());
  QVERIFY(!storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, old.folderId, 3).ok());
  const auto snoozed = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1,
                                                 {}, 3, 0, {}, u"snoozed");
  QVERIFY(snoozed.ok() && snoozed.messages.isEmpty());
  QVERIFY(storage.messageSources(scope, ordinary.folderId, {mail.messageId}).ok());
  nested.displayPath = "Notes/Home";
  QVERIFY(!replace().ok());
}

void EmaildStorageTest::snoozeInboxEligibility() {
  QTemporaryDir temporary;
  qint64 now = 1'800'000'000'000LL;
  const auto due = now + 60'000;
  EmailStorage storage(temporary.filePath("emaild"), {}, [&] { return now; });
  auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  auto inbox = imapFolder();
  const auto label = imapFolder(u"Receipts");
  const auto other = imapFolder(u"Other");
  auto sent = imapFolder(u"Sent");
  sent.specialUse = "sent";
  auto candidate = imapMessage(1, u"Candidate");
  auto junk = imapMessage(3, u"Junk");
  junk.systemFlags = imapMessageFlagJunk;
  auto deleted = imapMessage(5, u"Deleted");
  deleted.systemFlags = imapMessageFlagDeleted;
  auto draft = imapMessage(7, u"Draft");
  draft.systemFlags = imapMessageFlagDraft;
  const auto copy = imapMessage(1, u"Other copy");
  const auto outbound = imapMessage(1, u"Outbound");
  const auto inventory = [&] {
    return storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1,
                                              {inbox, label, other, sent});
  };
  const auto save = [&](const auto &folder, const QVector<ImapMessageEnvelope> &messages) {
    return storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                          imapBatch(folder.folderId, messages, folder.uidValidity));
  };
  const auto snooze = [&](const auto &folder, const auto &message) {
    return storage.setSnooze(scope, folder.folderId, message.messageId, 0, due);
  };
  const auto next = [&] { return storage.reconcileSnoozes(scope); };
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(inventory().ok());
  QVERIFY(save(inbox, {candidate, junk, deleted, draft}).ok());
  QVERIFY(save(label, {copy}).ok());
  QVERIFY(save(sent, {outbound}).ok());
  for (const auto &excluded : {junk, deleted, draft})
    QVERIFY(!snooze(inbox, excluded).ok());
  QVERIFY(!snooze(label, copy).ok());
  QVERIFY(!snooze(sent, outbound).ok());
  QVERIFY(!snooze(other, candidate).ok());
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, label.folderId, true).ok());
  QVERIFY(snooze(label, copy).ok());
  QVERIFY(snooze(inbox, candidate).ok());
  ++inbox.uidValidity;
  QVERIFY(inventory().ok());
  const auto pending = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, {},
                                                  5, 0, {}, u"snoozed");
  QCOMPARE(pending.messages.size(), 1);
  QCOMPARE(pending.messages.first().messageId, copy.messageId);
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, label.folderId, false).ok());
  QCOMPARE(next().nextUtcMs, 0);
  candidate.messageId = id();
  QVERIFY(save(inbox, {candidate}).ok());
  QVERIFY(snooze(inbox, candidate).ok());
  candidate.systemFlags = imapMessageFlagJunk;
  QVERIFY(save(inbox, {candidate}).ok());
  now = due;
  const auto status = next();
  QVERIFY(status.ok());
  QCOMPARE(status.returned, 0);
  QCOMPARE(status.nextUtcMs, 0);
}

void EmaildStorageTest::snoozeNativeCopies() {
  QTemporaryDir temporary;
  qint64 now = 1'800'000'000'000LL;
  const auto due = now + 60'000;
  EmailStorage storage(temporary.filePath("emaild"), {}, [&] { return now; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto inbox = imapFolder();
  const auto label = imapFolder(u"Orders");
  auto candidate = imapMessage(1, u"Order details", 1'700'000'000'000LL);
  candidate.nativeId = "provider-1";
  auto copy = candidate;
  copy.messageId = id();
  auto other = imapMessage(3, u"Delivery", 1'700'000'060'000LL);
  other.nativeId = "provider-3";
  other.threadId = candidate.threadId;
  const auto save = [&](const auto &folder, const QVector<ImapMessageEnvelope> &messages) {
    auto batch = imapBatch(folder.folderId, messages, 41, u"api:");
    batch.apiPage = ImapEnvelopeBatch::ApiPage::First;
    return storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox, label}, batch);
  };
  const auto combined = [&](QStringView role) {
    return storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, {}, 10, 0, {}, role, true);
  };
  const auto alerts = [&] { return storage.notificationMessages(scope, {candidate.messageId, copy.messageId}); };
  const auto thread = [&] { return storage.conversations(scope, {other.messageId}); };
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings(scope, {5, false, false, true, QStringLiteral("subject")}).ok());
  QVERIFY(save(inbox, {candidate, other}).ok());
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, label.folderId, true).ok());
  QVERIFY(save(label, {copy}).ok());
  QCOMPARE(thread().groups.size(), 1);
  QVERIFY(!alerts().messages.isEmpty());
  QVERIFY(storage.setSnooze(scope, inbox.folderId, candidate.messageId, 0, due).ok());
  QVERIFY(!storage.setSnooze(scope, label.folderId, copy.messageId, 0, due).ok());
  const auto hidden = combined(u"snoozed");
  QCOMPARE(hidden.messages.size(), 1);
  QCOMPARE(hidden.messages.first().messageId, candidate.messageId);
  const auto visible = combined(u"inbox");
  QCOMPARE(visible.messages.size(), 1);
  QCOMPARE(visible.messages.first().messageId, other.messageId);
  const auto alias = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, label.folderId, 10);
  QVERIFY(alias.ok() && alias.messages.isEmpty());
  const auto suppressed = alerts();
  QVERIFY(suppressed.ok() && suppressed.messages.isEmpty());
  const auto collapsed = thread();
  QVERIFY(collapsed.ok() && collapsed.groups.isEmpty());
  QVERIFY(save(inbox, {candidate, other}).ok());
  // The older source is outside a partial refresh, then absent from a
  // complete result. Only the latter can invalidate the local reminder.
  auto head = imapBatch(inbox.folderId, {other}, 41, u"api:next");
  head.apiPage = ImapEnvelopeBatch::ApiPage::First;
  QVERIFY(storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox, label}, head).ok());
  QCOMPARE(combined(u"snoozed").messages.size(), 1);
  QCOMPARE(storage.reconcileSnoozes(scope).nextUtcMs, due);
  QVERIFY(save(inbox, {other}).ok());
  now = due;
  const auto expired = storage.reconcileSnoozes(scope);
  QVERIFY(expired.ok());
  QCOMPARE(expired.returned, 0);
  QCOMPARE(expired.nextUtcMs, 0);
  QCOMPARE(combined(u"inbox").messages.size(), 2);
}

void EmaildStorageTest::mailboxOptionsPersistenceAndCache() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  bool interrupt = false;
  EmailStorage storage(temporary.filePath("emaild"), [&](QStringView point) {
    return interrupt && point == u"mailbox-options-before-commit";
  });
  const auto profile = binding(), other = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope second{other.profileId, other.bindingReceipt, 1};
  const auto path = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  auto inbox = imapFolder();
  inbox.totalMessages = 18;
  QVector<ImapMessageEnvelope> messages;
  for (int i = 1; i <= 18; ++i)
    messages.append(imapMessage(i, u"Mail"));
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox}).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                         imapBatch(inbox.folderId, messages)).ok());
  const auto read = [&](int index) {
    return storage.readMessage(scope, inbox.folderId, messages[index].messageId);
  };
  for (int i = 0; i < 17; ++i)
    QVERIFY(storage.cacheMessageText(scope, read(i).source, u"Personal", u"<b>Saved</b>").ok());
  storage.close();
  QVERIFY(createLegacyDatabase(path, R"SQL(
DROP TRIGGER limit_message_text;
DROP TABLE mailbox_options;
ALTER TABLE folders DROP COLUMN muted;
CREATE TRIGGER limit_message_text AFTER INSERT ON message_text
BEGIN
  DELETE FROM message_text WHERE rowid IN
    (SELECT rowid FROM message_text ORDER BY rowid DESC LIMIT -1 OFFSET 128);
END;
PRAGMA user_version=24;
)SQL"));
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.snapshot().profiles.first().storageHealth, ProfileStorageHealth::Ready);
  QCOMPARE(userVersion(path), int(emailStorageSchemaVersion));
  const auto current = [&] { return storage.mailboxOptions(scope).value_or(QVariantMap{}); };
  const auto initial = current();
  QCOMPARE(initial["colorSlot"], u"auto"_s);
  QCOMPARE(initial["revision"].toULongLong(), 1ULL);
  QCOMPARE(initial["cacheLimit"], 128);
  QCOMPARE(initial["cachedCount"], 17);
  QCOMPARE(initial["quietStart"], -1);
  QCOMPARE(initial["quietEnd"], -1);
  const ProfileScope stale{scope.profileId, id(), 1};
  QVERIFY(!storage.mailboxOptions(stale));

  QVariantMap folder{{"folderId", inbox.folderId}, {"alias", u"Dispatch"_s}, {"muted", true}};
  QVariantMap options{{"colorSlot", u"#abcdef"_s}, {"cacheLimit", 16}, {"clearCache", false},
                      {"quietStart", 0}, {"quietEnd", 30}, {"folders", QVariantList{folder}}};
  const auto save = [&](quint64 revision) { return storage.setMailboxOptions(scope, revision, options); };
  QCOMPARE(storage.setMailboxOptions(stale, 1, options).error, StorageError::Conflict);
  QCOMPARE(storage.setMailboxOptions(second, 1, options).error, StorageError::Conflict);
  QCOMPARE(save(2).error, StorageError::Conflict);
  for (const auto &bad : QList<QVariantMap>{{{"cacheLimit", 0}}, {{"quietEnd", 0}},
           {{"quietStart", -1}}, {{"quietEnd", 1440}}, {{"clearCache", 1}},
           {{"colorSlot", "other"}}, {{"unknown", true}}, {{"folders", QVariantList{folder, folder}}}}) {
    auto modified = options;
    modified.insert(bad);
    QCOMPARE(storage.setMailboxOptions(scope, 1, modified).error, StorageError::InvalidValue);
  }
  auto invalid = folder;
  invalid["alias"] = u"Two\nlines"_s;
  invalid["folderId"] = id();
  options["folders"] = QVariantList{folder, invalid};
  QCOMPARE(save(1).error, StorageError::InvalidValue);
  invalid["alias"] = u"Another"_s;
  options["folders"] = QVariantList{folder, invalid};
  QCOMPARE(save(1).error, StorageError::Conflict);
  options["folders"] = QVariantList{folder};
  interrupt = true;
  QVERIFY(!save(1).ok());
  interrupt = false;
  QCOMPARE(current(), initial);
  QCOMPARE(read(0).cachedHtml, u"<b>Saved</b>"_s);
  QVERIFY(save(1).ok());
  QVERIFY(!read(0).cachedText);
  QCOMPARE(read(1).cachedHtml, u"<b>Saved</b>"_s);
  QVERIFY(storage.cacheMessageText(scope, read(17).source, u"Latest").ok());
  QVERIFY(!read(1).cachedText);
  QVERIFY(read(17).cachedText.has_value());
  QCOMPARE(save(1).error, StorageError::Conflict);
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox}).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.snapshot().profiles.first().colorSlot, u"#abcdef"_s);
  QCOMPARE(storage.snapshot().profiles.last().colorSlot, u"auto"_s);
  const auto persisted = current();
  QCOMPARE(persisted["revision"].toULongLong(), 2ULL);
  QCOMPARE(persisted["cachedCount"], 16);
  folder["name"] = inbox.serverIdentity;
  QCOMPARE(persisted["folders"].toList(), QVariantList{folder});
  const auto inventory = storage.searchFolders(scope);
  QVERIFY(inventory.ok() && inventory.folders.size() == 1);
  QCOMPARE(inventory.folders.first().localAlias, u"Dispatch"_s);
  QCOMPARE(inventory.folders.first().folder.serverIdentity, inbox.serverIdentity);
  QVERIFY(inventory.folders.first().muted);
  options["folders"] = QVariantList{};
  options["clearCache"] = true;
  interrupt = true;
  QVERIFY(!save(2).ok());
  interrupt = false;
  QCOMPARE(current(), persisted);
  QVERIFY(save(2).ok());
  QCOMPARE(current()["cachedCount"], 0);
  QCOMPARE(current()["folders"], persisted["folders"]);
  QVERIFY(read(17).ok() && !read(17).cachedText);
}

void EmaildStorageTest::mailboxAlertHoursAndMute() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  const auto time = [](int hour, int minute) {
    return QDateTime(QDate(2026, 1, 7), QTime(hour, minute)).toMSecsSinceEpoch();
  };
  auto now = time(21, 59);
  EmailStorage storage(temporary.filePath("emaild"), {}, [&] { return now; });
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto inbox = imapFolder(), alias = imapFolder(u"Orders");
  const auto first = imapMessage(1, u"First"), order = imapMessage(3, u"Order");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings(scope, {5, false, false, true, u"message"_s}).ok());
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox, alias}).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                         imapBatch(inbox.folderId, {first})).ok());
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, alias.folderId, true).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                         imapBatch(alias.folderId, {order})).ok());
  const auto alerts = [&] { return storage.notificationMessages(scope, {first.messageId, order.messageId}); };
  QCOMPARE(alerts().messages.size(), 2);
  const QVariantMap mute{{"folderId", alias.folderId}, {"alias", QString{}}, {"muted", true}};
  QVariantMap options{{"colorSlot", u"secondary"_s}, {"cacheLimit", 256}, {"clearCache", false},
                      {"quietStart", 1320}, {"quietEnd", 420}, {"folders", QVariantList{mute}}};
  QVERIFY(storage.setMailboxOptions(scope, 1, options).ok());
  const auto day = alerts();
  QVERIFY(day.ok() && day.textPreview && day.messages.size() == 1);
  QCOMPARE(day.messages.first().messageId, first.messageId);
  QVERIFY(storage.setSnooze(scope, inbox.folderId, first.messageId, 0, time(22, 0)).ok());
  now = time(22, 0);
  const auto release = storage.reconcileSnoozes(scope);
  QCOMPARE(release.returned, 1);
  QCOMPARE(release.reminders, 0);
  QVERIFY(alerts().ok() && !alerts().textPreview && alerts().messages.isEmpty());
  now = time(6, 59);
  QVERIFY(alerts().messages.isEmpty());
  now = time(7, 0);
  QCOMPARE(alerts().messages.size(), 1);
  const auto due = now + 60000;
  QVERIFY(storage.setSnooze(scope, inbox.folderId, first.messageId, 0, due).ok());
  QVERIFY(storage.setSnooze(scope, alias.folderId, order.messageId, 0, due).ok());
  now = due;
  const auto morning = storage.reconcileSnoozes(scope);
  QCOMPARE(morning.returned, 2);
  QCOMPARE(morning.reminders, 1);
  options["folders"] = QVariantList{};
  options["quietStart"] = 421;
  options["quietEnd"] = 422;
  QVERIFY(storage.setMailboxOptions(scope, 2, options).ok());
  QVERIFY(alerts().messages.isEmpty());
  now = time(7, 2);
  QCOMPARE(alerts().messages.size(), 1);
}

void EmaildStorageTest::notificationMessagesRespectScopeAndPreview() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const auto second = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope other{second.profileId, second.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(second).ok());
  auto inbox = imapFolder();
  auto alias = imapFolder(u"Receipts");
  auto archive = imapFolder(u"Archive");
  archive.specialUse = QStringLiteral("archive");
  QVector<ImapFolderInventoryEntry> folders{inbox, alias, archive};
  auto saveInventory = [&] {
    return storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, folders);
  };
  auto save = [&](const auto &folder, const QVector<ImapMessageEnvelope> &messages) {
    return storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                          imapBatch(folder.folderId, messages));
  };
  QVERIFY(saveInventory().ok());
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, alias.folderId, true).ok());
  QVERIFY(save(inbox, {imapMessage(1, u"Baseline")}).ok());
  QVERIFY(save(alias, {imapMessage(3, u"Other baseline")}).ok());
  auto incoming = imapMessage(5, u"Project status", 1'700'000'000'001LL);
  auto receipt = imapMessage(7, u"Receipt");
  auto seen = imapMessage(8, u"Read");
  auto deleted = imapMessage(9, u"Deleted");
  deleted.systemFlags = imapMessageFlagDeleted;
  auto junk = imapMessage(11, u"Junk");
  junk.systemFlags = imapMessageFlagJunk;
  auto draft = imapMessage(13, u"Draft");
  draft.systemFlags = imapMessageFlagDraft;
  auto archived = imapMessage(15, u"Archived");
  const auto inboxResult = save(inbox, {incoming, seen, deleted, junk, draft});
  const auto aliasResult = save(alias, {receipt});
  QCOMPARE(inboxResult.newMessageIds, QStringList{incoming.messageId});
  QCOMPARE(aliasResult.newMessageIds, QStringList{receipt.messageId});
  QVERIFY(save(archive, {archived}).ok());
  const QStringList ids{receipt.messageId, incoming.messageId, seen.messageId,
                        draft.messageId, deleted.messageId, junk.messageId,
                        archived.messageId, incoming.messageId, id()};
  const auto current = [&] { return storage.notificationMessages(scope, ids); };
  const auto read = storage.readMessage(scope, inbox.folderId, incoming.messageId);
  QVERIFY(read.ok());
  QVERIFY(storage.cacheMessageText(scope, read.source, u"Cached\n  plain text",
                                   u"<b>HTML must not appear</b>").ok());
  QCOMPARE(current().error, StorageError::Conflict);
  QVERIFY(storage.setSyncSettings(scope, {5}).ok());
  QCOMPARE(current().error, StorageError::Conflict);
  for (const auto &preview : {QStringLiteral("count"), QStringLiteral("sender"),
                              QStringLiteral("subject"), QStringLiteral("message")}) {
    QVERIFY(storage.setSyncSettings(scope, {5, false, false, true, preview}).ok());
    const auto result = current();
    QVERIFY2(result.ok(), qPrintable(result.detail));
    QCOMPARE(result.messages.size(), 2);
    const auto &first = result.messages.first();
    QCOMPARE(first.messageId, incoming.messageId);
    QCOMPARE(first.folderId, inbox.folderId);
    QCOMPARE(first.receivedUtcMs, incoming.internalDateUtcMs);
    QCOMPARE(first.sender, preview == u"count" ? QString{} : incoming.sender);
    QCOMPARE(first.subject, preview == u"subject" || preview == u"message" ? incoming.subject : QString{});
    QCOMPARE(first.excerpt, preview == u"message" ? QStringLiteral("Cached plain text") : QString{});
    QVERIFY(first.canArchive);
    QCOMPARE(result.messages.last().messageId, receipt.messageId);
    QVERIFY(result.messages.last().excerpt.isEmpty());
    QVERIFY(result.messages.last().canArchive);
  }

  QCOMPARE(storage.notificationMessages({scope.profileId, id(), 1}, ids).error, StorageError::Conflict);
  QCOMPARE(storage.notificationMessages({scope.profileId, scope.bindingReceipt, 2}, ids).error,
           StorageError::Conflict);
  QCOMPARE(storage.notificationMessages(scope, {QStringLiteral("invalid")}).error,
           StorageError::InvalidValue);
  QVERIFY(storage.setSyncSettings(other, {5, false, false, true}).ok());
  const auto unrelated = storage.notificationMessages(other, ids);
  QVERIFY(unrelated.ok() && unrelated.messages.isEmpty());
  auto extra = imapFolder(u"Other archive");
  extra.specialUse = archive.specialUse;
  folders.append(extra);
  QVERIFY(saveInventory().ok());
  const auto ambiguous = current();
  QCOMPARE(ambiguous.messages.size(), 2);
  QVERIFY(!ambiguous.messages.first().canArchive);
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, alias.folderId, false).ok());
  QCOMPARE(current().messages.size(), 1);
  QVERIFY(storage.applyMessageFlags(scope, {read.source}, {true, true}).ok());
  const auto readBack = current();
  QVERIFY(readBack.ok() && readBack.messages.isEmpty());
  QVERIFY(storage.applyMessageFlags(scope, {read.source}, {true, false}).ok());
  QCOMPARE(current().messages.size(), 1);
  auto settings = storage.snapshot();
  settings.preferences.backgroundEnabled = false;
  QVERIFY(storage.setPreferences(settings.revision, settings.preferences).ok());
  QCOMPARE(current().error, StorageError::Conflict);
  settings.preferences.backgroundEnabled = true;
  QVERIFY(storage.setPreferences(storage.snapshot().revision, settings.preferences).ok());
  QCOMPARE(current().messages.size(), 1);
  QVERIFY(storage.setSyncSettings(scope, {5}).ok());
  QCOMPARE(current().error, StorageError::Conflict);
  QVERIFY(storage.setSyncSettings(scope, {5, false, false, true}).ok());
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 9).ok());
  QCOMPARE(current().error, StorageError::Conflict);
}

void EmaildStorageTest::accountConversationPreferences() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  EmailStorage storage(root);
  auto first = binding(), second = binding();
  second.backgroundEnabled = false;
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(first).ok());
  QVERIFY(storage.reconcileProfile(second).ok());
  auto before = storage.snapshot();
  before.preferences.conversationView = false;
  QVERIFY(storage.setPreferences(before.revision, before.preferences).ok());
  storage.close();
  QVERIFY(createLegacyDatabase(root + "/catalog.sqlite",
      "DROP TABLE smart_mailboxes;"
      "ALTER TABLE app_preferences DROP COLUMN attachment_reminders;"
      "ALTER TABLE app_preferences DROP COLUMN undo_send_seconds;"
      "ALTER TABLE profiles DROP COLUMN conversation_view; PRAGMA user_version=6;"));
  QVERIFY(storage.open().ok());
  const auto initial = storage.snapshot();
  QCOMPARE(initial.profiles.size(), 2);
  QVERIFY(!initial.profiles[0].conversationView && !initial.profiles[1].conversationView);
  auto layout = initial.preferences;
  layout.readingPane = QStringLiteral("hidden");
  const QMap<QString, bool> change{{second.profileId, true}};
  QCOMPARE(storage.setPreferences(before.revision, layout, change).error, StorageError::Conflict);
  QVERIFY(!storage.setPreferences(initial.revision, layout, {{first.profileId, true}, {id(), true}}).ok());
  QCOMPARE(storage.snapshot().revision, initial.revision);
  QCOMPARE(storage.snapshot().preferences, initial.preferences);
  const auto saved = storage.setPreferences(initial.revision, layout, change);
  QVERIFY(saved.ok());
  QCOMPARE(storage.setPreferences(initial.revision, layout, change).revision, saved.revision);
  storage.close();
  QVERIFY(storage.open().ok());
  const auto restored = storage.snapshot();
  QCOMPARE(restored.preferences, layout);
  QVERIFY(!restored.profiles[0].conversationView && restored.profiles[1].conversationView);
  QVERIFY(!restored.profiles[1].binding.backgroundEnabled);
  QVERIFY(storage.prepareProfilePause(second.profileId, second.bindingReceipt, 7).ok());
  QVERIFY(!storage.setPreferences(storage.snapshot().revision, layout, {{second.profileId, false}}).ok());
}

void EmaildStorageTest::revisionedPreferences() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  auto preferences = storage.snapshot().preferences;
  preferences.messageListDensity = QStringLiteral("compact");
  preferences.readingPane = QStringLiteral("hidden");
  preferences.remoteImagesDefault = true;
  const auto saved = storage.setPreferences(1, preferences);
  QVERIFY(saved.ok());
  QCOMPARE(saved.revision, quint64(2));
  QCOMPARE(storage.snapshot().preferences, preferences);

  auto different = preferences;
  different.backgroundEnabled = false;
  const auto stale = storage.setPreferences(1, different);
  QCOMPARE(stale.error, StorageError::Conflict);
  QCOMPARE(stale.revision, quint64(2));
  const auto lostReplyRetry = storage.setPreferences(1, preferences);
  QVERIFY(lostReplyRetry.ok());
  QCOMPARE(lostReplyRetry.revision, quint64(2));
}

void EmaildStorageTest::undoSendPreferences() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  const auto catalog = root + "/catalog.sqlite";
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  auto layout = storage.snapshot().preferences;
  layout.readingPane = QStringLiteral("hidden");
  layout.messageListDensity = QStringLiteral("compact");
  const auto saved = storage.setPreferences(1, layout);
  QVERIFY(saved.ok());
  storage.close();
  QVERIFY(createLegacyDatabase(catalog,
      "DROP TABLE smart_mailboxes;"
      "ALTER TABLE app_preferences DROP COLUMN attachment_reminders;"
      "ALTER TABLE app_preferences DROP COLUMN undo_send_seconds; PRAGMA user_version=7;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(userVersion(catalog), 10);
  QCOMPARE(storage.snapshot().revision, saved.revision);
  QCOMPARE(storage.snapshot().preferences, layout);

  auto revision = saved.revision;
  for (const int delay : {0, 5, 10, 20, 30}) {
    layout.undoSendSeconds = delay;
    const auto update = storage.setPreferences(revision, layout);
    QVERIFY(update.ok());
    QCOMPARE(update.revision, revision + 1);
    QCOMPARE(storage.setPreferences(revision, layout).revision, update.revision);
    revision = update.revision;
    storage.close();
    QVERIFY(storage.open().ok());
    QCOMPARE(storage.snapshot().preferences, layout);
  }
  auto invalid = layout;
  for (const int delay : {-1, 1, 15, 31}) {
    invalid.undoSendSeconds = delay;
    QCOMPARE(storage.setPreferences(revision, invalid).error, StorageError::InvalidValue);
  }
  invalid.undoSendSeconds = 0;
  QCOMPARE(storage.setPreferences(revision - 1, invalid).error, StorageError::Conflict);
  QCOMPARE(storage.snapshot().revision, revision);
  QCOMPARE(storage.snapshot().preferences, layout);

  // An out-of-range integer must never be narrowed to zero and disable Undo.
  storage.close();
  QVERIFY(createLegacyDatabase(catalog,
      "PRAGMA ignore_check_constraints=ON; UPDATE app_preferences SET undo_send_seconds=4294967296;"));
  QCOMPARE(storage.open().error, StorageError::CorruptCatalog);
}

void EmaildStorageTest::smartMailboxPersistenceAndRetirement() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  storage.close();
  const auto catalog = root + "/catalog.sqlite";
  QVERIFY(createLegacyDatabase(catalog, "DROP TABLE smart_mailboxes; PRAGMA user_version=9;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(userVersion(catalog), 10);
  const auto key = id();
  const QVariantMap query{{"profileId", profile.profileId}, {"unread", true}};
  QVERIFY(!storage.saveSmartMailbox(key, 0, u"Bad"_s, {{"profileId", profile.profileId}}).ok());
  QVERIFY(!storage.saveSmartMailbox(key, 0, u"Bad\nName"_s, query).ok());
  QVERIFY(storage.saveSmartMailbox(key, 0, u"Résumé"_s, query).ok());
  QVERIFY(!storage.saveSmartMailbox(id(), 0, u"RÉSUMÉ"_s, query).ok());
  for (int i = 1; i < 64; ++i)
    QVERIFY(storage.saveSmartMailbox(id(), 0, QString::number(i), {{"starred", true}}).ok());
  QVERIFY(!storage.saveSmartMailbox(id(), 0, u"Overflow"_s, query).ok());
  QVERIFY(storage.saveSmartMailbox(key, 1, u"Update"_s, query).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto restored = storage.smartMailboxes();
  QVERIFY(restored && restored->size() == 64);
  QVERIFY(storage.prepareProfilePause(profile.profileId, profile.bindingReceipt, 2).ok());
  const auto paused = storage.smartMailboxes();
  QVERIFY(paused && paused->size() == 63);
  QVERIFY(!storage.saveSmartMailbox(key, 2, u"Moved"_s, {{"starred", true}}).ok());
  QVERIFY(!storage.deleteSmartMailbox(key, 2).ok());
  const auto retired = storage.retireProfile(profile.profileId, profile.bindingReceipt, 2, u"remove-empty");
  QVERIFY(retired.ok() && retired.removed);
  QCOMPARE(scalar(catalog, "SELECT count(*) FROM smart_mailboxes"), 63);
}

void EmaildStorageTest::attachmentReminderPreferences() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  const auto catalog = root + "/catalog.sqlite";
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  auto preferences = storage.snapshot().preferences;
  preferences.undoSendSeconds = 0;
  preferences.readingPane = QStringLiteral("hidden");
  const auto saved = storage.setPreferences(1, preferences);
  QVERIFY(saved.ok());
  storage.close();
  QVERIFY(createLegacyDatabase(catalog,
      "DROP TABLE smart_mailboxes;"
      "ALTER TABLE app_preferences DROP COLUMN attachment_reminders; PRAGMA user_version=8;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(userVersion(catalog), 10);
  QCOMPARE(storage.snapshot().revision, saved.revision);
  QCOMPARE(storage.snapshot().preferences, preferences);
  QVERIFY(storage.snapshot().preferences.attachmentReminders);

  auto revision = saved.revision;
  for (const auto enabled : {false, true}) {
    preferences.attachmentReminders = enabled;
    const auto updated = storage.setPreferences(revision, preferences);
    QVERIFY(updated.ok());
    QCOMPARE(updated.revision, revision + 1);
    QCOMPARE(storage.setPreferences(revision, preferences).revision, updated.revision);
    auto stale = preferences;
    stale.attachmentReminders = !enabled;
    QCOMPARE(storage.setPreferences(revision, stale).error, StorageError::Conflict);
    revision = updated.revision;
    storage.close();
    QVERIFY(storage.open().ok());
    QCOMPARE(storage.snapshot().preferences, preferences);
  }

  storage.close();
  QVERIFY(createLegacyDatabase(catalog,
      "PRAGMA ignore_check_constraints=ON; UPDATE app_preferences SET attachment_reminders=4294967296;"));
  QCOMPARE(storage.open().error, StorageError::CorruptCatalog);
}

void EmaildStorageTest::draftPersistenceAndPagination() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id(),
                   .to = QStringLiteral("Pat <pat@example.test>, another"),
                   .cc = QStringLiteral("Lee"),
                   .bcc = QStringLiteral("private@example.test"),
                   .subject = QStringLiteral("Subject \U0001f4e8"),
                   .plainBody = QStringLiteral("First line\n\t<b>Not HTML</b>"),
                   .interrupted = true};
  const auto saved = storage.saveDraft(scope, draft);
  QVERIFY2(saved.ok(), qPrintable(saved.detail));
  QCOMPARE(saved.revision, quint64(1));
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::Conflict);
  storage.close();
  QVERIFY(storage.open().ok());
  const auto reopened = storage.readDraft(scope, draft.draftId);
  QVERIFY(reopened.ok());
  QCOMPARE(reopened.draft.to, draft.to);
  QCOMPARE(reopened.draft.cc, draft.cc);
  QCOMPARE(reopened.draft.bcc, draft.bcc);
  QCOMPARE(reopened.draft.subject, draft.subject);
  QCOMPARE(reopened.draft.plainBody, draft.plainBody);
  QVERIFY(reopened.draft.interrupted);
  QVERIFY(reopened.draft.updatedUtcMs > 0);
  QCOMPARE(reopened.draft.createdUtcMs, reopened.draft.updatedUtcMs);
  draft = reopened.draft;
  draft.interrupted = false;
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(2));
  QCOMPARE(storage.discardDraft(scope, draft.draftId, 1).error,
           StorageError::Conflict);
  QVERIFY(!storage.readDraft(scope, draft.draftId).draft.interrupted);
  const auto secondId = id();
  QVERIFY(storage.saveDraft(scope, {.draftId = secondId}).ok());
  const auto first = storage.listDrafts(scope, 0, 1);
  const auto second = storage.listDrafts(scope, 1, 1);
  QVERIFY(first.ok() && first.hasMore);
  QVERIFY(second.ok() && !second.hasMore);
  QCOMPARE(first.drafts.size(), 1);
  QCOMPARE(second.drafts.size(), 1);
  QVERIFY(first.drafts.first().updatedUtcMs >= second.drafts.first().updatedUtcMs);
  QVERIFY(first.drafts.first().draftId != second.drafts.first().draftId);
  const auto &summary = first.drafts.first().draftId == draft.draftId
                            ? first.drafts.first() : second.drafts.first();
  QCOMPARE(summary.draftId, draft.draftId);
  QCOMPARE(summary.to, draft.to);
  QCOMPARE(summary.subject, draft.subject);
  QCOMPARE(summary.createdUtcMs, reopened.draft.createdUtcMs);
  QVERIFY(summary.plainBody.isEmpty() && summary.cc.isEmpty() && summary.bcc.isEmpty());
  QVERIFY(storage.listDrafts(scope, 2, 50).drafts.isEmpty());
  QCOMPARE(storage.listDrafts(scope, 0, 0).error, StorageError::InvalidValue);
  QCOMPARE(storage.listDrafts(scope, 0, 51).error, StorageError::InvalidValue);
  QVERIFY(storage.discardDraft(scope, draft.draftId, 2).ok());
  QCOMPARE(storage.readDraft(scope, draft.draftId).error, StorageError::NotFound);
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::Conflict);
  QCOMPARE(storage.listDrafts(scope, 0, 50).drafts.first().draftId, secondId);
}

void EmaildStorageTest::draftSearchFiltersBeforePagination() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const auto other = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const DraftScope another{other.profileId, other.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  LocalDraft draft{.draftId = id(),
                   .to = QStringLiteral("João <joao@example.test>"),
                   .cc = QStringLiteral("Élodie"),
                   .bcc = QStringLiteral("private@example.test"),
                   .subject = QStringLiteral("Travel 50%_off"),
                   .plainBody = QStringLiteral("Body only"),
                   .interrupted = true};
  draft.attachments = QVector<DraftAttachment>{
      {id(), QStringLiteral("Überblick.pdf"), QByteArray("File only")}};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  QVERIFY(storage.saveDraft(another, draft).ok());
  const auto firstId = draft.draftId;
  draft = {.draftId = id(), .subject = QStringLiteral("Travel 500Xoff"),
           .interrupted = true};
  draft.attachments = QVector<DraftAttachment>{
      {id(), QStringLiteral("map.png"), QByteArray("Map")}};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto secondId = draft.draftId;
  draft.draftId = id();
  QVERIFY(storage.saveDraft(scope, draft).ok());
  QVERIFY(storage.queueOutbox(profile.profileId, id(), draft.draftId,
                              profile.bindingReceipt).ok());
  draft.draftId = id();
  draft.interrupted = false;
  QVERIFY(storage.saveDraft(scope, draft).ok());
  draft.draftId = id();
  draft.interrupted = true;
  draft.attachments.reset();
  QVERIFY(storage.saveDraft(scope, draft).ok());

  for (const auto &needle : {u"ÃO <", u"élOD", u"PRIVATE@", u"50%_", u"überBLICK.P"}) {
    const auto page = storage.listDrafts(scope, 0, 1, {.search = QString(needle)});
    QVERIFY(page.ok() && !page.hasMore);
    QCOMPARE(page.drafts.size(), 1);
    const auto &match = page.drafts.front();
    QCOMPARE(match.draftId, firstId);
    QVERIFY(match.cc.isEmpty() && match.bcc.isEmpty() && match.plainBody.isEmpty());
    QVERIFY(!match.attachments);
    QCOMPARE(match.attachmentCount, 1u);
  }
  for (const auto &needle : {u"Body only", u"File only", u"' OR 1=1 --"}) {
    const auto page = storage.listDrafts(scope, 0, 1, {.search = QString(needle)});
    QVERIFY(page.ok() && page.drafts.isEmpty() && !page.hasMore);
  }
  DraftQuery query{.search = QStringLiteral("travel"), .recovered = true, .attachments = true};
  const auto first = storage.listDrafts(scope, 0, 1, query);
  const auto next = storage.listDrafts(scope, 1, 1, query);
  QVERIFY(first.ok() && first.hasMore && next.ok() && !next.hasMore);
  QCOMPARE(first.drafts.size(), 1);
  QCOMPARE(next.drafts.size(), 1);
  QCOMPARE((QSet<QString>{first.drafts.front().draftId, next.drafts.front().draftId}),
           (QSet<QString>{firstId, secondId}));
  QCOMPARE(storage.listDrafts(another, 0, 10, query).drafts.size(), 1);
  QCOMPARE(storage.listDrafts(scope, 0, 10, {.recovered = true}).drafts.size(), 3);
  QCOMPARE(storage.listDrafts(scope, 0, 10, {.attachments = true}).drafts.size(), 3);
  query.search = QString(256, u'x');
  QVERIFY(storage.listDrafts(scope, 0, 10, query).ok());
  for (const auto &bad : {QString(257, u'x'), QStringLiteral("A\nB"), QStringLiteral("\t"),
                          QStringLiteral("\u2028"), QString(1, QChar(0xd800)),
                          QString(1, QChar::Null)})
    QCOMPARE(storage.listDrafts(scope, 0, 1, {.search = bad}).error,
             StorageError::InvalidValue);
}

void EmaildStorageTest::draftCreatedOrderSurvivesMigrationAndEdits() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id(), .subject = QStringLiteral("Older")};
  draft.attachments = QVector<DraftAttachment>{
      {id(), QStringLiteral("map.png"), QByteArray("Map")}};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  draft.attachments.reset();
  draft.revision = 1;
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(2));
  const auto later = id();
  QVERIFY(storage.saveDraft(scope, {.draftId = later}).ok());
  storage.close();
  QVERIFY(restoreLegacyMailboxSchema(database));
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP INDEX drafts_created;
ALTER TABLE drafts DROP COLUMN created_utc_ms;
UPDATE drafts SET updated_utc_ms=CASE revision WHEN 2 THEN 300 ELSE 200 END;
DELETE FROM draft_revisions WHERE subject='';
UPDATE draft_revisions SET updated_utc_ms=CASE revision WHEN 1 THEN 100 ELSE 300 END;
PRAGMA user_version=4;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto latest = storage.listDrafts(scope, 0, 1);
  QVERIFY(latest.ok() && latest.hasMore);
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(latest.drafts.front().draftId, draft.draftId);
  QCOMPARE(latest.drafts.front().createdUtcMs, 100);
  QCOMPARE(latest.drafts.front().updatedUtcMs, 300);
  QCOMPARE(latest.drafts.front().attachmentCount, 1u);
  const auto created = storage.listDrafts(scope, 0, 1, {.created = true});
  QVERIFY(created.ok() && created.hasMore);
  QCOMPARE(created.drafts.front().draftId, later);
  QCOMPARE(created.drafts.front().createdUtcMs, 200);
  draft.createdUtcMs = 999;
  for (draft.revision = 2; draft.revision < 13; ++draft.revision)
    QCOMPARE(storage.saveDraft(scope, draft).revision, draft.revision + 1);
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.createdUtcMs, 100);
  QVERIFY(createLegacyDatabase(
      database, "UPDATE drafts SET updated_utc_ms=400,created_utc_ms=100"));
  for (const auto order : {false, true}) {
    const auto page = storage.listDrafts(scope, 0, 2, {.created = order});
    QCOMPARE(page.drafts.size(), 2);
    QVERIFY(page.drafts.front().draftId < page.drafts.back().draftId);
  }
}

void EmaildStorageTest::discardDraftSelectionIsAtomic() {
  QTemporaryDir temporary;
  bool fail = false;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")), [&](QStringView point) {
    return fail && point == u"discard-before-commit";
  });
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVector<DraftSelection> items;
  for (int i = 0; i < 51; ++i) {
    LocalDraft draft{.draftId = id()};
    draft.attachments = QVector<DraftAttachment>{
        {id(), QStringLiteral("note.txt"), QByteArray("Note")}};
    QVERIFY(storage.saveDraft(scope, draft).ok());
    items.append({draft.draftId, 1});
  }
  QCOMPARE(storage.discardDrafts(scope, {}).error, StorageError::InvalidValue);
  QCOMPARE(storage.discardDrafts(scope, items).error, StorageError::InvalidValue);
  const auto queued = items.takeLast();
  QVERIFY(storage.queueOutbox(profile.profileId, id(), queued.draftId,
                              profile.bindingReceipt).ok());
  const auto first = items.front();
  for (const auto &invalid : QVector<DraftSelection>{
           first, {first.draftId, 2}, {id(), 0}, {id(), std::numeric_limits<quint64>::max()},
           {QStringLiteral("bad id"), 1}})
    QCOMPARE(storage.discardDrafts(scope, {first, invalid}).error, StorageError::InvalidValue);
  for (const auto &conflict :
       QVector<DraftSelection>{queued, {id(), 1}, {items.back().draftId, 2}}) {
    QCOMPARE(storage.discardDrafts(scope, {first, conflict}).error, StorageError::Conflict);
    QVERIFY(storage.readDraft(scope, first.draftId).ok());
  }
  fail = true;
  QCOMPARE(storage.discardDrafts(scope, items).error, StorageError::StorageFailure);
  fail = false;
  storage.close();
  QVERIFY(storage.open().ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM drafts"), 51);
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), 51);
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), 51);
  QVERIFY(storage.discardDrafts(scope, items).ok());
  QVERIFY(storage.listDrafts(scope, 0, 50).drafts.isEmpty());
  QCOMPARE(scalar(database, "SELECT count(*) FROM drafts"), 1);
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), 1);
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), 1);
  QCOMPARE(scalar(database, "SELECT count(*) FROM outbox"), 1);
}

void EmaildStorageTest::draftScopeAndOutboxProtection() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  const auto other = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const DraftScope otherScope{other.profileId, other.bindingReceipt, 1};
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  LocalDraft draft{.draftId = id(), .subject = QStringLiteral("Original")};
  draft.attachments = QVector<DraftAttachment>{{id(), QStringLiteral("note.txt"),
                                                 QByteArray("original")}};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  draft.subject = QStringLiteral("Separate profile");
  QVERIFY(storage.saveDraft(otherScope, draft).ok());
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.subject, u"Original");
  draft.revision = 1;
  draft.attachments->clear();
  const auto blocked = [&](const DraftScope &stale) {
    QVERIFY(!storage.listDrafts(stale, 0, 1).ok());
    QVERIFY(!storage.readDraft(stale, draft.draftId).ok());
    QVERIFY(!storage.saveDraft(stale, draft).ok());
    QVERIFY(!storage.discardDraft(stale, draft.draftId, 1).ok());
  };
  blocked({profile.profileId, other.bindingReceipt, 1});
  blocked({profile.profileId, profile.bindingReceipt, 0});
  blocked({profile.profileId, profile.bindingReceipt, 2});
  QVERIFY(storage.prepareProfilePause(profile.profileId, profile.bindingReceipt, 2).ok());
  blocked(scope);
  QVERIFY(storage.queueOutbox(other.profileId, id(), draft.draftId,
                              other.bindingReceipt).ok());
  QVERIFY(storage.listDrafts(otherScope, 0, 1).drafts.isEmpty());
  QCOMPARE(storage.readDraft(otherScope, draft.draftId).error, StorageError::NotFound);
  QCOMPARE(storage.saveDraft(otherScope, draft).error, StorageError::Conflict);
  QCOMPARE(storage.discardDraft(otherScope, draft.draftId, 1).error, StorageError::Conflict);
  for (const auto &account : {profile, other}) {
    const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                          account.profileId + QStringLiteral("/mail.sqlite");
    QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), qint64(1));
  }
  const auto prepared = storage.prepareDisable(id(), 1);
  QVERIFY(prepared.ok());
  QCOMPARE(prepared.dirtyDrafts, quint64(2));
  QCOMPARE(prepared.queuedOutbox, quint64(1));
  blocked(otherScope);
}

void EmaildStorageTest::reviewedQueueIsAtomicAndReplaySafe() {
  QTemporaryDir temporary;
  QString fail;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")),
                       [&](QStringView point) { return point == fail; });
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto sender = Identity::make(u"smtp", u"me@example.test").value();
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  LocalDraft draft{.draftId = id(), .subject = QStringLiteral("Review"),
                   .plainBody = QStringLiteral("Private"), .interrupted = true,
                   .inReplyTo = QStringLiteral("<reply@example.test>"),
                   .references = QStringLiteral("<reply@example.test>")};
  draft.identityId = sender.id;
  draft.identitySpecified = true;
  draft.attachments = QVector<DraftAttachment>{{id(), QStringLiteral("notes.txt"), QByteArray("Notes")}};
  const auto save = [&] {
    const auto result = storage.saveDraft(scope, draft);
    draft.revision = result.revision;
    return result.ok();
  };
  const auto selection = [&] { return DraftSelection{draft.draftId, draft.revision}; };
  QVERIFY(save());
  QCOMPARE(storage.reviewDraft(scope, selection()).entry.issue, u"missing-recipients");
  draft.to = QStringLiteral("\"Last, First\" <test@example.test>");
  draft.bcc = QStringLiteral("incomplete@");
  QVERIFY(save());
  QCOMPARE(storage.queueDraft(scope, selection()).entry.issue, u"invalid-recipient");
  draft.bcc = QStringLiteral("Test@EXAMPLE.test");
  QVERIFY(save());
  QCOMPARE(storage.queueDraft(scope, selection()).entry.issue, u"duplicate-recipient");
  draft.bcc = QStringLiteral("blind@example.test");
  draft.cc = QStringLiteral("copy@example.test");
  QVERIFY(save());
  const auto reviewed = storage.reviewDraft(scope, selection());
  QCOMPARE(reviewed.entry.state, u"ready");
  QCOMPARE(reviewed.entry.draft.bcc, draft.bcc);
  QVERIFY(reviewed.entry.draft.attachments);
  QCOMPARE(reviewed.entry.draft.attachments->first().data.value(), QByteArray("Notes"));
  const auto stale = selection();
  draft.subject = QStringLiteral("Newer");
  QVERIFY(save());
  QCOMPARE(storage.queueDraft(scope, stale).error, StorageError::Conflict);
  QVERIFY(createLegacyDatabase(database, "UPDATE draft_attachments SET position=2"));
  QCOMPARE(storage.queueDraft(scope, selection()).entry.issue, u"invalid-attachments");
  QVERIFY(createLegacyDatabase(database, "UPDATE draft_attachments SET position=0"));
  fail = QStringLiteral("outbox-queue-before-commit");
  QVERIFY(!storage.queueDraft(scope, selection()).ok());
  QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
  QVERIFY(storage.readDraft(scope, draft.draftId).draft.interrupted);
  fail.clear();
  const auto queued = storage.queueDraft(scope, selection());
  QCOMPARE(queued.entry.state, u"queued");
  const auto key = queued.entry.outboxId;
  QVERIFY(!key.isEmpty());
  QVERIFY(!storage.queueOutbox(scope.profileId, id(), draft.draftId, scope.bindingReceipt).ok());
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  QVERIFY(!storage.discardDraft(scope, draft.draftId, draft.revision).ok());
  QVERIFY(!storage.readDraft(scope, draft.draftId).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.queueDraft(scope, selection()).entry.outboxId, key);
  const auto rows = storage.listOutbox(scope, 0);
  QCOMPARE(rows.entries.size(), 1);
  const auto &summary = rows.entries.first().draft;
  QVERIFY(!summary.interrupted && summary.bcc.isEmpty() && summary.cc.isEmpty());
  QVERIFY(summary.plainBody.isEmpty() && !summary.attachments);
  QCOMPARE(summary.attachmentCount, 1u);
  fail = QStringLiteral("outbox-cancel-before-commit");
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(storage.listDrafts(scope, 0, 50).drafts.isEmpty());
  QCOMPARE(storage.listOutbox(scope, 0).entries.size(), 1);
  fail.clear();
  QCOMPARE(storage.cancelOutbox(scope, key).revision, draft.revision + 1);
  QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
  QVERIFY(!storage.queueDraft(scope, selection()).ok());
  const auto restored = storage.readDraft(scope, draft.draftId);
  QVERIFY(restored.ok() && !restored.draft.interrupted && restored.draft.attachments);
  QCOMPARE(restored.draft.bcc, draft.bcc);
  QCOMPARE(restored.draft.plainBody, draft.plainBody);
  QCOMPARE(restored.draft.references, draft.references);
  QCOMPARE(restored.draft.attachments->first().data.value(), QByteArray("Notes"));
  QCOMPARE(scalar(database, "SELECT max(revision) FROM draft_revisions"),
           qint64(restored.draft.revision));
  draft.revision = restored.draft.revision;
  const auto second = storage.queueDraft(scope, selection()).entry.outboxId;
  QVERIFY(!second.isEmpty() && second != key);
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QCOMPARE(storage.listOutbox(scope, 0).entries.first().outboxId, second);
}

void EmaildStorageTest::calendarReplyBoundToReviewedEnvelope() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto alias = Identity::make(u"store", u"sales@example.test").value();
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  LocalDraft draft{.draftId = id()};
  draft.to = QStringLiteral("host@example.test");
  draft.identityId = alias.id;
  draft.identitySpecified = true;
  draft.subject = QStringLiteral("Accepted");
  const auto data = HyprShelld::EmailRsvp::encode(QStringLiteral("dinner@example.test"), 3, draft.to,
      alias.address, QStringLiteral("ACCEPTED"), QDateTime::currentDateTimeUtc());
  const auto file = HyprShelld::EmailRsvp::attachmentId(data);
  draft.attachments = QVector<DraftAttachment>{{file, HyprShelld::EmailRsvp::fileName.toString(), data}};
  QCOMPARE(storage.saveDraft(scope, draft).revision, 1ULL);
  storage.close();
  QVERIFY(storage.open().ok());
  const auto first = storage.reviewDraft(scope, {draft.draftId, 1});
  QCOMPARE(first.entry.state, u"ready");
  QCOMPARE(first.entry.draft.attachments->first().data.value(), data);
  draft.attachments = QVector<DraftAttachment>{{file, {}, std::nullopt}};
  draft.revision = 1;
  draft.bcc = QStringLiteral("other@example.test");
  QCOMPARE(storage.saveDraft(scope, draft).revision, 2ULL);
  QCOMPARE(storage.reviewDraft(scope, {draft.draftId, 2}).entry.issue, u"invalid-calendar-reply");
  QCOMPARE(storage.queueDraft(scope, {draft.draftId, 2}).entry.issue, u"invalid-calendar-reply");
  draft.revision = 2;
  draft.bcc.clear();
  draft.to = QStringLiteral("another@example.test");
  QCOMPARE(storage.saveDraft(scope, draft).revision, 3ULL);
  QCOMPARE(storage.queueDraft(scope, {draft.draftId, 3}).entry.issue, u"invalid-calendar-reply");
  QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
}

void EmaildStorageTest::queuedSenderRequiresExplicitRetry() {
  QTemporaryDir temporary;
  bool fail = false;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")),
                       [&](QStringView point) { return fail && point == u"outbox-retry-before-commit"; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  auto other = binding();
  const ProfileScope foreign{other.profileId, other.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  const auto alias = Identity::make(u"store", u"sales@example.test").value();
  LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("blind@example.test")};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  QCOMPARE(storage.reviewDraft(scope, {draft.draftId, 1}).entry.issue, u"unavailable-identity");
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  QCOMPARE(storage.reviewDraft(scope, {draft.draftId, 1}).entry.issue, u"missing-identity");
  draft.revision = 1;
  draft.identityId = alias.id;
  draft.identitySpecified = true;
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const DraftSelection selection{draft.draftId, 2};
  QCOMPARE(storage.reviewDraft(scope, selection).entry.draft.identityAddress, alias.address);
  QVERIFY(storage.replaceIdentities(scope, {}, true).ok());
  QCOMPARE(storage.queueDraft(scope, selection).entry.issue, u"invalid-identity");
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  const auto key = storage.queueDraft(scope, selection).entry.outboxId;
  QVERIFY(!key.isEmpty());
  QVERIFY(!storage.retryOutbox(foreign, key).ok());
  QVERIFY(!storage.cancelOutbox(foreign, key).ok());
  QVERIFY(storage.replaceIdentities(scope, {}, false).ok());
  QCOMPARE(storage.listOutbox(scope, 0).entries.first().state, u"retryable");
  QCOMPARE(storage.retryOutbox(scope, key).entry.issue, u"unavailable-identity");
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  fail = true;
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  fail = false;
  storage.close();
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.queueDraft(scope, selection).entry.state, u"retryable");
  QCOMPARE(storage.retryOutbox(scope, key).entry.state, u"queued");
  QVERIFY(storage.replaceIdentities(scope, {}, true).ok());
  QCOMPARE(storage.listOutbox(scope, 0).entries.first().state, u"user-action");
  QCOMPARE(storage.retryOutbox(scope, key).entry.issue, u"invalid-identity");
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  QCOMPARE(storage.retryOutbox(scope, key).entry.state, u"queued");
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  profile.bindingGeneration = 3;
  profile.bindingReceipt = id();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  QVERIFY(!storage.listOutbox(scope, 0).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QCOMPARE(storage.listOutbox(fresh, 0).entries.first().issue, u"changed-binding");
  QVERIFY(!storage.retryOutbox(fresh, key).ok());
  QVERIFY(!storage.queueDraft(fresh, selection).ok());
  QCOMPARE(storage.cancelOutbox(fresh, key).revision, quint64(3));
  QCOMPARE(storage.readDraft(fresh, draft.draftId).draft.identityAddress, alias.address);
}

void EmaildStorageTest::submissionRequiresUnchangedPrivateEnvelope() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto alias = Identity::make(u"shop", u"shop@example.test").value();
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  LocalDraft draft{.to = QStringLiteral("team@example.test"),
                   .bcc = QStringLiteral("private@example.test"),
                   .attachments = QVector<DraftAttachment>{
                       {id(), QStringLiteral("proof.pdf"), QByteArray("file")}},
                   .identityId = alias.id, .identitySpecified = true};

  // Changing only a blind address would not alter the MIME. The private
  // envelope must still match, including during an explicit recheck.
  for (const auto *alter : {"UPDATE drafts SET recipients_bcc='another@example.test'",
                            "UPDATE draft_attachments SET data=X'0001'",
                            "UPDATE drafts SET subject='Changed'"}) {
    draft.draftId = id();
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(!key.isEmpty());
    QCOMPARE(scalar(database, "SELECT length(digest) FROM outbox_preparations"), 32);
    QVERIFY(createLegacyDatabase(database, alter));
    const auto blocked = storage.beginSubmission(scope, key);
    QVERIFY(!blocked.ok() && blocked.attemptId.isEmpty() && blocked.message.mime.isEmpty());
    const auto rechecked = storage.retryOutbox(scope, key);
    QCOMPARE(rechecked.entry.issue, u"changed-message");
    QVERIFY(!storage.retryOutbox(scope, key).ok());
    QVERIFY(storage.cancelOutbox(scope, key).ok());
    QCOMPARE(scalar(database, "SELECT count(*) FROM outbox_preparations"), 0);
  }

  draft.draftId = id();
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());
  QVERIFY(!storage.beginSubmission({scope.profileId, id(), 1}, key).ok());
  QVERIFY(!storage.beginSubmission({scope.profileId, scope.bindingReceipt, 2}, key).ok());
  QVERIFY(storage.replaceIdentities(scope, {}, true).ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
  QCOMPARE(storage.retryOutbox(scope, key).entry.state, u"queued");
  const auto request = id();
  QVERIFY(storage.prepareDisable(request, 42).ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
  QVERIFY(storage.cancelDisable(request, 42).ok());
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
  profile.bindingGeneration = 3;
  profile.bindingReceipt = id();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  QVERIFY(!storage.beginSubmission(fresh, key).ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
  QVERIFY(storage.cancelOutbox(fresh, key).ok());
}

void EmaildStorageTest::scheduledOutboxLifecycle() {
  QTemporaryDir temporary;
  qint64 now = 1'800'000'000'000LL;
  QString fail;
  EmailStorage storage(temporary.filePath("emaild"),
                       [&](QStringView point) { return point == fail; }, [&] { return now; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto db = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  const auto sender = Identity::make(u"gmail", u"me@example.test").value();
  LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("private@example.test"),
                   .identityId = sender.id, .identitySpecified = true};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());

  // An upgrade must not grant delivery rights to an ordinary Outbox item.
  storage.close();
  QVERIFY(createLegacyDatabase(db, "DROP TABLE outbox_schedules; PRAGMA user_version=22;"));
  QVERIFY(storage.open().ok());
  const auto initial = storage.listOutbox(scope, 0);
  QVERIFY(initial.ok() && initial.entries.size() == 1);
  QCOMPARE(userVersion(db), int(emailStorageSchemaVersion));
  QVERIFY(initial.entries.first().canSend && initial.entries.first().scheduleId.isEmpty());
  const auto empty = storage.nextScheduledSend(scope);
  QVERIFY(empty.ok() && !empty.next);
  const auto zone = QStringLiteral("America/New_York");
  const auto due = now + 120000;
  for (const qint64 invalid : {now - 60000, now, now + 1, qint64{253402300800000LL}})
    QVERIFY(!storage.scheduleOutbox(scope, key, {}, invalid, zone).ok());
  for (const QString &invalid : {QString{}, QStringLiteral("Mars/Moon"), QStringLiteral("UTC+01:00")})
    QVERIFY(!storage.scheduleOutbox(scope, key, {}, due, invalid).ok());
  QVERIFY(!storage.scheduleOutbox({scope.profileId, id(), 1}, key, {}, due, zone).ok());
  QVERIFY(!storage.scheduleOutbox(scope, key, id(), due, zone).ok());
  fail = QStringLiteral("schedule-before-commit");
  QVERIFY(!storage.scheduleOutbox(scope, key, {}, due, zone).ok());
  QCOMPARE(scalar(db, "SELECT count(*) FROM outbox_schedules"), 0);
  fail.clear();
  QVERIFY(storage.scheduleOutbox(scope, key, {}, due, zone).ok());
  QVERIFY(!storage.scheduleOutbox(scope, key, {}, due, zone).ok());
  const auto approved = storage.reviewOutbox(scope, key);
  QVERIFY(approved.ok() && !approved.entry.scheduleId.isEmpty());
  QCOMPARE(approved.entry.draft.bcc, draft.bcc);
  const auto first = approved.entry.scheduleId;
  storage.close();
  QVERIFY(storage.open().ok());
  const auto saved = storage.listOutbox(scope, 0).entries.first();
  QCOMPARE(saved.scheduleId, first);
  QCOMPARE(saved.scheduledUtcMs, due);
  QCOMPARE(saved.timeZone, zone);
  QVERIFY(saved.canSend && !saved.scheduleHeld && saved.draft.bcc.isEmpty());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(!storage.beginSubmission(scope, key, true, first).ok());

  // A later-created message can be due first. Holding it must not block
  // subsequent work for this account.
  draft.draftId = id();
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto other = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(storage.scheduleOutbox(scope, other, {}, now + 60000, "UTC").ok());
  const auto next = storage.nextScheduledSend(scope).next;
  QVERIFY(next && next->outboxId == other && next->scheduledUtcMs == now + 60000);
  now = due;
  QVERIFY(!storage.beginSubmission(scope, other, true, next->scheduleId).ok());
  QVERIFY(storage.holdScheduledSend(scope, other, next->scheduleId).ok());
  QVERIFY(storage.reviewOutbox(scope, other).entry.scheduleHeld);
  const auto ready = storage.nextScheduledSend(scope).next;
  QVERIFY(ready && ready->scheduleId == first && ready->scheduledUtcMs == due);

  // Rescheduling rotates the approval, even if the new time later matches.
  QVERIFY(storage.scheduleOutbox(scope, key, first, now + 60000, "UTC").ok());
  const auto changed = storage.nextScheduledSend(scope).next;
  QVERIFY(changed && changed->scheduleId != first);
  QVERIFY(!storage.holdScheduledSend(scope, key, first).ok());
  QVERIFY(!storage.cancelOutbox(scope, key, first).ok());
  QVERIFY(!storage.scheduleOutbox(scope, key, first, now + 120000, zone).ok());
  now = changed->scheduledUtcMs;
  QVERIFY(!storage.beginSubmission(scope, key, true, first).ok());
  fail = QStringLiteral("outbox-cancel-before-commit");
  QVERIFY(!storage.cancelOutbox(scope, key, changed->scheduleId).ok());
  QVERIFY(storage.nextScheduledSend(scope).next.has_value());
  fail.clear();
  QCOMPARE(storage.cancelOutbox(scope, key, changed->scheduleId).revision, 2u);
  QVERIFY(!storage.beginSubmission(scope, key, true, changed->scheduleId).ok());
  QVERIFY(!storage.nextScheduledSend(scope).next);
  QVERIFY(storage.cancelOutbox(scope, other, next->scheduleId).ok());
  QCOMPARE(scalar(db, "SELECT count(*) FROM outbox_schedules"), 0);
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.bcc, draft.bcc);
}

void EmaildStorageTest::scheduledSubmissionClaim() {
  QTemporaryDir temporary;
  qint64 now = 1'800'000'000'000LL;
  const auto root = temporary.filePath("emaild");
  bool fail = false;
  EmailStorage storage(root, [&](QStringView point) {
    return fail && point == u"submission-start-before-commit";
  }, [&] { return now; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto sender = Identity::make(u"gmail", u"me@example.test").value();
  const LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("private@example.test"),
                         .identityId = sender.id, .identitySpecified = true};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(storage.scheduleOutbox(scope, key, {}, now + 60000, "UTC").ok());
  const auto due = storage.nextScheduledSend(scope).next;
  QVERIFY(due);
  now = due->scheduledUtcMs - 1;
  QVERIFY(!storage.beginSubmission(scope, key, true, due->scheduleId).ok());
  ++now;
  QVERIFY(!storage.beginSubmission(scope, key, false, due->scheduleId).ok());
  fail = true;
  QVERIFY(!storage.beginSubmission(scope, key, true, due->scheduleId).ok());
  fail = false;
  storage.close();
  QVERIFY(storage.open().ok());
  const auto recovered = storage.nextScheduledSend(scope).next;
  QVERIFY(recovered && recovered->scheduleId == due->scheduleId);

  EmailStorage second(root, {}, [&] { return now; });
  QVERIFY(second.open().ok());
  auto concurrent = std::async(std::launch::async, [&] {
    return second.beginSubmission(scope, key, true, due->scheduleId);
  });
  const auto first = storage.beginSubmission(scope, key, true, due->scheduleId);
  const auto other = concurrent.get();
  second.close();
  QVERIFY(first.ok() != other.ok());
  const auto &winner = first.ok() ? first : other;
  QVERIFY(!winner.attemptId.isEmpty() && !winner.message.mime.contains("private@example.test"));
  QVERIFY(storage.checkpointSubmission(scope, key, winner.attemptId).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto pending = storage.nextScheduledSend(scope);
  QVERIFY(pending.ok() && !pending.next);
  const auto queued = storage.listOutbox(scope, 0).entries.first();
  QCOMPARE(queued.state, u"unknown");
  QVERIFY(queued.scheduleId.isEmpty() && queued.canCheck);
  QVERIFY(!storage.beginSubmission(scope, key, true, due->scheduleId).ok());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(!storage.scheduleOutbox(scope, key, {}, now + 60000, "UTC").ok());
  QVERIFY(!storage.cancelOutbox(scope, key, due->scheduleId).ok());
}

void EmaildStorageTest::scheduledApprovalInvalidation() {
  QTemporaryDir temporary;
  qint64 now = 1'800'000'000'000LL;
  EmailStorage storage(temporary.filePath("emaild"), {}, [&] { return now; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto db = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  const auto sender = Identity::make(u"alias", u"me@example.test").value();
  LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("private@example.test"),
                   .identityId = sender.id, .identitySpecified = true};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QString approval;
  const auto approve = [&] {
    QVERIFY(storage.scheduleOutbox(scope, key, approval, now + 60000, "UTC").ok());
    const auto due = storage.nextScheduledSend(scope).next;
    QVERIFY(due && due->scheduleId != approval);
    approval = due->scheduleId;
    now = due->scheduledUtcMs;
  };
  const auto blocked = [&] {
    QVERIFY(!storage.beginSubmission(scope, key, true, approval).ok());
    QVERIFY(!storage.beginSubmission(scope, key, true).ok());
    QVERIFY(!storage.nextScheduledSend(scope).next);
    QVERIFY(storage.listOutbox(scope, 0).entries.first().scheduleHeld);
  };

  approve();
  profile.backgroundEnabled = false;
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(!storage.scheduleOutbox(scope, key, approval, now + 60000, "UTC").ok());
  blocked();
  profile.backgroundEnabled = true;
  QVERIFY(storage.reconcileProfile(profile).ok());
  blocked();
  approve();
  auto preferences = storage.snapshot().preferences;
  preferences.backgroundEnabled = false;
  QVERIFY(storage.setPreferences(storage.snapshot().revision, preferences).ok());
  blocked();
  preferences.backgroundEnabled = true;
  QVERIFY(storage.setPreferences(storage.snapshot().revision, preferences).ok());
  blocked();

  approve();
  QVERIFY(createLegacyDatabase(db, "UPDATE drafts SET recipients_bcc='changed@example.test'"));
  QVERIFY(!storage.beginSubmission(scope, key, true, approval).ok());
  QVERIFY(!storage.scheduleOutbox(scope, key, approval, now + 60000, "UTC").ok());
  QVERIFY(storage.holdScheduledSend(scope, key, approval).ok());
  blocked();
  QVERIFY(createLegacyDatabase(db, "UPDATE drafts SET recipients_bcc='private@example.test'"));
  approve();
  QVERIFY(storage.replaceIdentities(scope, {}, true).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  blocked();
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(storage.cancelOutbox(scope, key, approval).ok());

  draft.draftId = id();
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto paused = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(storage.scheduleOutbox(scope, paused, {}, now + 60000, "UTC").ok());
  const auto scheduled = storage.nextScheduledSend(scope).next;
  QVERIFY(scheduled);
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  now = scheduled->scheduledUtcMs;
  QVERIFY(!storage.beginSubmission(scope, paused, true, scheduled->scheduleId).ok());
  profile.bindingReceipt = id();
  profile.bindingGeneration = 3;
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  QVERIFY(!storage.beginSubmission(fresh, paused, true, scheduled->scheduleId).ok());
  QVERIFY(!storage.nextScheduledSend(fresh).next);
  QVERIFY(storage.cancelOutbox(fresh, paused, scheduled->scheduleId).ok());
}

void EmaildStorageTest::submissionReservationSurvivesLostOutcome() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto sender = Identity::make(u"shop", u"shop@example.test").value();
  const LocalDraft draft{.draftId = id(), .to = QStringLiteral("team@example.test"),
                         .identityId = sender.id, .identitySpecified = true};
  QString fail;
  EmailStorage storage(root, [&](QStringView point) { return point == fail; });
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());
  fail = QStringLiteral("submission-start-before-commit");
  const auto failed = storage.beginSubmission(scope, key);
  QVERIFY(!failed.ok() && failed.attemptId.isEmpty() && failed.message.mime.isEmpty());
  QCOMPARE(storage.listOutbox(scope, 0).entries.first().state, u"queued");
  fail.clear();
  EmailStorage second(root);
  QVERIFY(second.open().ok());
  auto concurrent = std::async(std::launch::async, [&] {
    return second.beginSubmission(scope, key);
  });
  const auto first = storage.beginSubmission(scope, key);
  const auto other = concurrent.get();
  second.close();
  QVERIFY(first.ok() != other.ok());
  const auto &winner = first.ok() ? first : other;
  QVERIFY(!winner.attemptId.isEmpty() && !winner.message.mime.isEmpty());
  QVERIFY(!storage.finishSubmission(scope, key, id(), SubmissionOutcome::Accepted).ok());
  QVERIFY(!storage.finishSubmission({scope.profileId, id(), 1}, key, winner.attemptId,
                                    SubmissionOutcome::TemporaryFailure).ok());
  fail = QStringLiteral("submission-finish-before-commit");
  QVERIFY(!storage.finishSubmission(scope, key, winner.attemptId, SubmissionOutcome::Accepted).ok());
  storage.close();
  fail.clear();
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.listOutbox(scope, 0).entries.first().state, u"unknown");
  QVERIFY(!storage.listOutbox(scope, 0).entries.first().canCheck);
  QVERIFY(!storage.recoverSubmission(scope, key).ok());
  QVERIFY(!storage.setOutboxState(scope.profileId, key, u"queued").ok());
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
  const auto disable = storage.prepareDisable(id(), 43);
  QVERIFY(!disable.safeToStop && disable.unknownOutbox == 1);
  QVERIFY(storage.finishSubmission(scope, key, winner.attemptId, SubmissionOutcome::Unknown).ok());
  QVERIFY(!storage.finishSubmission(scope, key, winner.attemptId, SubmissionOutcome::TemporaryFailure).ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
}

void EmaildStorageTest::gmailSubmissionRecovery() {
  QTemporaryDir temporary;
  QString fail;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")),
                       [&](QStringView point) { return point == fail; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope stale{scope.profileId, scope.bindingReceipt, 2};
  const auto sender = Identity::make(u"work", u"work@example.test").value();
  const LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("private@example.test"),
                         .subject = QStringLiteral("Private copy"),
                         .identityId = sender.id, .identitySpecified = true};
  const DraftSelection selection{draft.draftId, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, selection).entry.outboxId;
  QVERIFY(!key.isEmpty());
  const auto row = storage.listOutbox(scope, 0).entries.first();
  QVERIFY(row.canSend && !row.canCheck && row.draft.bcc.isEmpty());
  QCOMPARE(storage.reviewOutbox(scope, key).entry.draft.bcc, draft.bcc);

  // Both sides of the Gmail send boundary can have an empty provider ID.
  const auto local = storage.beginSubmission(scope, key, true);
  QVERIFY(local.ok() && !local.checkpointed && !local.message.mime.contains("private@example.test"));
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId, u"unexpected").ok());
  QVERIFY(!storage.finishSubmission(scope, key, local.attemptId, SubmissionOutcome::Accepted,
                                     false, u"1abc").ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto released = storage.recoverSubmission(scope, key);
  QVERIFY(released.ok() && !released.checkpointed && released.emailId.isEmpty());
  QCOMPARE(storage.listOutbox(scope, 0).entries.first().state, u"retryable");
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(storage.retryOutbox(scope, key).ok());
  const auto rejected = storage.beginSubmission(scope, key, true);
  QVERIFY(rejected.ok());
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId).ok());
  QVERIFY(storage.checkpointSubmission(scope, key, rejected.attemptId).ok());
  QVERIFY(storage.finishSubmission(scope, key, rejected.attemptId,
                                    SubmissionOutcome::TemporaryFailure).ok());
  QVERIFY(storage.retryOutbox(scope, key).ok());

  const auto send = storage.beginSubmission(scope, key, true);
  QVERIFY(send.ok());
  QCOMPARE(send.message.messageId, local.message.messageId);
  QVERIFY(!storage.checkpointSubmission(stale, key, send.attemptId).ok());
  QVERIFY(storage.checkpointSubmission(scope, key, send.attemptId).ok());
  QVERIFY(!storage.checkpointSubmission(scope, key, send.attemptId).ok());
  QVERIFY(!storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Accepted).ok());
  fail = QStringLiteral("submission-finish-before-commit");
  QVERIFY(!storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Accepted,
                                     false, u"1abc").ok());
  fail.clear();
  storage.close();
  QVERIFY(storage.open().ok());
  QVERIFY(!storage.recoverSubmission(stale, key).ok());
  const auto pending = storage.recoverSubmission(scope, key);
  QVERIFY(pending.ok() && pending.checkpointed && !pending.accepted && pending.emailId.isEmpty());
  QCOMPARE(pending.attemptId, send.attemptId);
  QCOMPARE(pending.message.sender, sender.address);
  QCOMPARE(pending.message.messageId, send.message.messageId);
  QVERIFY(pending.message.recipients.isEmpty() && pending.message.mime.isEmpty());
  const auto status = storage.listOutbox(scope, 0).entries.first();
  QVERIFY(status.canCheck && !status.canSend && status.state == u"unknown");
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(!storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Rejected).ok());
  QVERIFY(!storage.finishSubmission(stale, key, send.attemptId, SubmissionOutcome::Accepted,
                                     false, u"1abc").ok());
  QVERIFY(storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Accepted,
                                    false, u"1abc").ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto accepted = storage.recoverSubmission(scope, key);
  QVERIFY(accepted.ok() && accepted.checkpointed && accepted.accepted);
  QCOMPARE(accepted.emailId, u"1abc");
  QVERIFY(!storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Accepted,
                                     true, u"wrong-id").ok());
  QVERIFY(!storage.completeSubmission(stale, key, send.attemptId).ok());
  QVERIFY(storage.completeSubmission(scope, key, send.attemptId).ok());
  const auto privateCopy = storage.readRecipientHistory(scope);
  QVERIFY(privateCopy.ok() && privateCopy.enabled && privateCopy.recipients.isEmpty());
  QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
  QVERIFY(!storage.queueDraft(scope, selection).ok());
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::Conflict);
}

void EmaildStorageTest::graphSubmissionRecovery() {
  QTemporaryDir temporary;
  QString fail;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")),
                       [&](QStringView point) { return point == fail; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("microsoft-graph-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto sender = Identity::make(u"graph", u"me@example.test").value();
  const LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("private@example.test"),
                         .attachments = QVector<DraftAttachment>{
                             {id(), QStringLiteral("proof.txt"), QByteArray("proof")}},
                         .identityId = sender.id, .identitySpecified = true};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());
  const auto review = storage.reviewOutbox(scope, key);
  QVERIFY(review.ok() && review.entry.canSend);
  QCOMPARE(review.entry.draft.bcc, draft.bcc);
  const auto local = storage.beginSubmission(scope, key, true);
  QVERIFY(local.ok() && !local.message.mime.contains("private@example.test"));
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId).ok());
  QVERIFY(!storage.finishSubmission(scope, key, local.attemptId,
                                     SubmissionOutcome::Accepted, false, u"draft").ok());
  fail = QStringLiteral("submission-checkpoint-before-commit");
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId, u"draft").ok());
  fail.clear();
  storage.close();
  QVERIFY(storage.open().ok());
  const auto interrupted = storage.recoverSubmission(scope, key);
  QVERIFY(interrupted.ok() && !interrupted.checkpointed);
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId, u"draft").ok());
  QVERIFY(storage.retryOutbox(scope, key).ok());

  // A definitive refusal permits a new review. A lost response after the
  // next checkpoint must preserve the exact, case-sensitive draft ID.
  const auto refused = storage.beginSubmission(scope, key, true);
  QVERIFY(refused.ok());
  QVERIFY(storage.checkpointSubmission(scope, key, refused.attemptId, u"refused").ok());
  QVERIFY(storage.finishSubmission(scope, key, refused.attemptId,
                                    SubmissionOutcome::TemporaryFailure).ok());
  QVERIFY(storage.retryOutbox(scope, key).ok());
  const auto send = storage.beginSubmission(scope, key, true);
  QVERIFY(send.ok());
  const auto immutableId = QStringLiteral("AAMkAb_c-9==");
  QVERIFY(storage.checkpointSubmission(scope, key, send.attemptId, immutableId).ok());
  QVERIFY(!storage.checkpointSubmission(scope, key, send.attemptId, u"changed").ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto pending = storage.recoverSubmission(scope, key);
  QVERIFY(pending.ok() && pending.checkpointed && !pending.accepted);
  QCOMPARE(pending.emailId, immutableId);
  QCOMPARE(pending.attemptId, send.attemptId);
  QCOMPARE(pending.message.sender, sender.address);
  QVERIFY(pending.message.mime.isEmpty() && pending.message.recipients.isEmpty());
  const auto list = storage.listOutbox(scope, 0);
  QCOMPARE(list.entries.size(), 1);
  const auto &row = list.entries.first();
  QVERIFY(row.canCheck && !row.canSend && row.draft.bcc.isEmpty());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Rejected).ok());
  QVERIFY(!storage.finishSubmission(scope, key, send.attemptId,
                                     SubmissionOutcome::Accepted, false, immutableId.toLower()).ok());
  QVERIFY(storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Accepted).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto accepted = storage.recoverSubmission(scope, key);
  QVERIFY(accepted.ok() && accepted.accepted);
  QCOMPARE(accepted.emailId, immutableId);
  QVERIFY(storage.completeSubmission(scope, key, send.attemptId).ok());
  QVERIFY(storage.readRecipientHistory(scope).recipients.isEmpty());
  QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::Conflict);
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), 0);
  QCOMPARE(scalar(database, "SELECT count(*) FROM provider_submissions"), 0);
}

void EmaildStorageTest::graphSubmissionCannotSwitchGrant() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("microsoft-graph-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto sender = Identity::make(u"graph", u"me@example.test").value();
  const LocalDraft draft{.draftId = id(), .to = QStringLiteral("team@example.test"),
                         .identityId = sender.id, .identitySpecified = true};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  const auto send = storage.beginSubmission(scope, key, true);
  QVERIFY(send.ok());
  QVERIFY(storage.checkpointSubmission(scope, key, send.attemptId, u"immutable").ok());
  QVERIFY(storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Unknown).ok());
  const auto paused = storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2);
  QVERIFY(paused.ok());
  QCOMPARE(paused.unknownOutbox, 1u);
  profile.bindingGeneration = 3;
  profile.bindingReceipt = id();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  QVERIFY(!storage.recoverSubmission(scope, key).ok());
  QVERIFY(!storage.recoverSubmission(fresh, key).ok());
  QVERIFY(!storage.finishSubmission(fresh, key, send.attemptId, SubmissionOutcome::Accepted).ok());
  QVERIFY(!storage.retryOutbox(fresh, key).ok());
  QVERIFY(!storage.cancelOutbox(fresh, key).ok());
  const auto list = storage.listOutbox(fresh, 0);
  QCOMPARE(list.entries.size(), 1);
  const auto &row = list.entries.first();
  QVERIFY(!row.canCheck && !row.canSend && row.state == u"unknown");
}

void EmaildStorageTest::smtpSubmissionRecovery_data() {
  QTest::addColumn<QString>("adapter");
  QTest::addColumn<bool>("lostReply");
  QTest::newRow("imap") << QStringLiteral("imap-smtp") << false;
  QTest::newRow("bridge") << QStringLiteral("proton-mail-bridge") << false;
  QTest::newRow("imap-lost-reply") << QStringLiteral("imap-smtp") << true;
  QTest::newRow("bridge-lost-reply") << QStringLiteral("proton-mail-bridge") << true;
}

void EmaildStorageTest::smtpSubmissionRecovery() {
  QFETCH(QString, adapter);
  QFETCH(bool, lostReply);
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  QString fail;
  EmailStorage storage(root, [&](QStringView point) { return point == fail; });
  auto profile = binding();
  profile.adapterKind = adapter;
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope stale{profile.profileId, profile.bindingReceipt, 2};
  const auto sender = Identity::make(u"smtp", u"me@example.test").value();
  LocalDraft draft{.draftId = id(), .to = QStringLiteral("team@example.test"),
                   .bcc = QStringLiteral("blind@example.test"), .plainBody = QStringLiteral("Body"),
                   .identityId = sender.id, .identitySpecified = true};
  draft.attachments = QVector<DraftAttachment>{{id(), QStringLiteral("notes.txt"), QByteArray("Notes")}};
  if (lostReply)
    draft.formatting = QStringLiteral("[[0,4,3]]");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());

  const auto local = storage.beginSubmission(scope, key, true);
  QVERIFY(local.ok());
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId).ok());
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId, u"<other@example.test>").ok());
  QVERIFY(!storage.finishSubmission(scope, key, local.attemptId, SubmissionOutcome::Accepted).ok());
  const auto interrupted = storage.recoverSubmission(scope, key);
  QVERIFY(interrupted.ok() && !interrupted.checkpointed);
  QVERIFY(storage.retryOutbox(scope, key).ok());

  const auto send = storage.beginSubmission(scope, key, true);
  QVERIFY(send.ok() && send.attemptId != local.attemptId);
  QCOMPARE(send.message.mime, local.message.mime);
  QCOMPARE(send.identityId, sender.id);
  QVERIFY(send.message.hasAttachments && send.message.recipients.contains(draft.bcc));
  const auto &attempt = send.attemptId;
  const auto &messageId = send.message.messageId;
  QVERIFY(!storage.checkpointSubmission(scope, key, local.attemptId, messageId).ok());
  QVERIFY(storage.checkpointSubmission(scope, key, attempt, messageId).ok());
  if (lostReply) {
    QVERIFY(send.message.mime.contains("multipart/alternative"));
    storage.close();
    QVERIFY(storage.open().ok());
    const auto unknown = storage.recoverSubmission(scope, key);
    QVERIFY(unknown.ok() && unknown.checkpointed && !unknown.accepted && !unknown.appendClaimed);
    QCOMPARE(unknown.message.sender, sender.address);
    QCOMPARE(unknown.message.messageId, messageId);
    QVERIFY(unknown.message.mime.isEmpty() && unknown.message.recipients.isEmpty());
    QVERIFY(!storage.claimSentAppend(scope, key, attempt).ok());
    QVERIFY(!storage.finishSubmission(scope, key, attempt, SubmissionOutcome::TemporaryFailure).ok());
    QVERIFY(!storage.retryOutbox(scope, key).ok());
    QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  }

  QVERIFY(storage.finishSubmission(scope, key, attempt, SubmissionOutcome::Accepted).ok());
  QVERIFY(storage.replaceIdentities(scope, {}, false).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  QVERIFY(!storage.recoverSubmission(stale, key).ok());
  const auto accepted = storage.recoverSubmission(scope, key);
  QVERIFY(accepted.ok() && accepted.accepted);
  QCOMPARE(accepted.appendClaimed, lostReply);
  QCOMPARE(accepted.message.mime, send.message.mime);
  QVERIFY(accepted.message.recipients.isEmpty() && accepted.message.blindCount == 0);
  QVERIFY(!accepted.message.mime.contains(draft.bcc.toUtf8()));
  QVERIFY(!storage.claimSentAppend(stale, key, attempt).ok());
  QVERIFY(!storage.claimSentAppend(scope, key, local.attemptId).ok());
  if (lostReply || adapter == u"proton-mail-bridge") {
    // A found copy or a Bridge account must never authorize an APPEND,
    // even after a crash between recording the match and local cleanup.
    fail = QStringLiteral("submission-complete-before-commit");
    QVERIFY(!storage.completeSubmission(scope, key, attempt).ok());
    fail.clear();
    storage.close();
    QVERIFY(storage.open().ok());
    QVERIFY(!storage.claimSentAppend(scope, key, attempt).ok());
    const auto found = storage.recoverSubmission(scope, key);
    QVERIFY(found.ok() && found.accepted);
    QCOMPARE(found.appendClaimed, lostReply);
    QVERIFY(storage.completeSubmission(scope, key, attempt).ok());
    QCOMPARE(storage.readRecipientHistory(scope).recipients, QStringList{draft.to});
    return;
  }
  fail = QStringLiteral("sent-append-before-commit");
  QVERIFY(!storage.claimSentAppend(scope, key, attempt).ok());
  fail.clear();

  EmailStorage second(root);
  QVERIFY(second.open().ok());
  auto concurrent = std::async(std::launch::async, [&] {
    return second.claimSentAppend(scope, key, attempt);
  });
  const auto first = storage.claimSentAppend(scope, key, attempt);
  QVERIFY(first.ok() != concurrent.get().ok());
  second.close();
  storage.close();
  QVERIFY(storage.open().ok());
  const auto pending = storage.recoverSubmission(scope, key);
  QVERIFY(pending.ok() && pending.accepted && pending.appendClaimed);
  QVERIFY(!storage.claimSentAppend(scope, key, attempt).ok());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(createLegacyDatabase(database, "UPDATE drafts SET plain_body='Changed'"));
  const auto changed = storage.recoverSubmission(scope, key);
  QVERIFY(!changed.ok() && changed.message.mime.isEmpty());
  QVERIFY(createLegacyDatabase(database, "UPDATE drafts SET plain_body='Body'"));
  QVERIFY(storage.completeSubmission(scope, key, attempt).ok());
  QCOMPARE(storage.readRecipientHistory(scope).recipients, QStringList{draft.to});
  QVERIFY(!storage.recoverSubmission(scope, key).ok());
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM provider_submissions"), 0);
}

void EmaildStorageTest::migrateProviderSubmissions_data() {
  QTest::addColumn<QString>("adapter");
  QTest::addColumn<bool>("accepted");
  QTest::addColumn<int>("version");
  QTest::newRow("gmail-unknown") << QStringLiteral("gmail-api") << false << 16;
  QTest::newRow("gmail-accepted") << QStringLiteral("gmail-api") << true << 16;
  QTest::newRow("fastmail-unknown") << QStringLiteral("fastmail-jmap-mail") << false << 16;
  QTest::newRow("fastmail-accepted") << QStringLiteral("fastmail-jmap-mail") << true << 16;
  QTest::newRow("v17-gmail-unknown") << QStringLiteral("gmail-api") << false << 17;
  QTest::newRow("v17-gmail-accepted") << QStringLiteral("gmail-api") << true << 17;
  QTest::newRow("v17-fastmail-unknown") << QStringLiteral("fastmail-jmap-mail") << false << 17;
  QTest::newRow("v17-fastmail-accepted") << QStringLiteral("fastmail-jmap-mail") << true << 17;
  QTest::newRow("v17-graph-unknown") << QStringLiteral("microsoft-graph-mail") << false << 17;
  QTest::newRow("v17-graph-accepted") << QStringLiteral("microsoft-graph-mail") << true << 17;
}

void EmaildStorageTest::migrateProviderSubmissions() {
  QFETCH(int, version);
  QFETCH(QString, adapter);
  QFETCH(bool, accepted);
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  auto profile = binding();
  profile.adapterKind = adapter;
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto sender = Identity::make(u"primary", u"me@example.test").value();
  const LocalDraft draft{.draftId = id(), .to = QStringLiteral("team@example.test"),
                         .identityId = sender.id, .identitySpecified = true};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  const auto send = storage.beginSubmission(scope, key, true);
  QVERIFY(send.ok());
  const bool gmail = adapter == u"gmail-api";
  const auto remote = QStringLiteral("remote");
  QVERIFY(storage.checkpointSubmission(scope, key, send.attemptId, gmail ? QString{} : remote).ok());
  QVERIFY(storage.finishSubmission(scope, key, send.attemptId,
                                    accepted ? SubmissionOutcome::Accepted : SubmissionOutcome::Unknown,
                                    false, gmail && accepted ? remote : QString{}).ok());
  storage.close();
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  QByteArray prior = R"SQL(
ALTER TABLE provider_submissions RENAME TO saved;
CREATE TABLE provider_submissions (
  outbox_id TEXT PRIMARY KEY REFERENCES outbox_preparations(outbox_id) ON DELETE CASCADE,
  adapter TEXT NOT NULL CHECK(adapter IN ('fastmail-jmap-mail','gmail-api')),
  message_id TEXT NOT NULL, email_id TEXT NOT NULL DEFAULT '',
  checkpointed INTEGER NOT NULL DEFAULT 0, uncertain INTEGER NOT NULL DEFAULT 0
);
INSERT INTO provider_submissions
SELECT outbox_id,adapter,message_id,email_id,checkpointed,uncertain FROM saved;
DROP TABLE saved;
PRAGMA user_version=16;
)SQL";
  if (version == 17) {
    prior.replace("'gmail-api'", "'gmail-api','microsoft-graph-mail'");
    prior.replace("user_version=16", "user_version=17");
  }
  QVERIFY(createLegacyDatabase(database, prior));
  QVERIFY(storage.open().ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(scalar(database, "SELECT uncertain FROM provider_submissions"), accepted ? 0 : 1);
  const auto restored = storage.recoverSubmission(scope, key);
  QVERIFY(restored.ok() && restored.checkpointed);
  QCOMPARE(restored.accepted, accepted);
  QCOMPARE(restored.attemptId, send.attemptId);
  QCOMPARE(restored.message.messageId, send.message.messageId);
  QCOMPARE(restored.emailId, gmail && !accepted ? QString{} : remote);
  QVERIFY(!restored.appendClaimed && restored.message.mime.isEmpty());
  QVERIFY(!storage.claimSentAppend(scope, key, send.attemptId).ok());
  if (!accepted)
    QVERIFY(storage.finishSubmission(scope, key, send.attemptId, SubmissionOutcome::Accepted,
                                      false, gmail ? remote : QString{}).ok());
  QVERIFY(storage.completeSubmission(scope, key, send.attemptId).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM provider_submissions"), 0);
}

void EmaildStorageTest::fastmailSubmissionRecovery() {
  QTemporaryDir temporary;
  QString fail;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")),
                       [&](QStringView point) { return point == fail; });
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope stale{scope.profileId, id(), 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  const auto sender = Identity::make(u"shop", u"shop@example.test").value();
  LocalDraft draft{.draftId = id(), .to = QStringLiteral("to@example.test"),
                   .cc = QStringLiteral("copy@example.test"),
                   .bcc = QStringLiteral("private@example.test"),
                   .subject = QStringLiteral("Approved copy"),
                   .attachments = QVector<DraftAttachment>{
                       {id(), QStringLiteral("proof.pdf"), QByteArray("file")}},
                   .identityId = sender.id, .identitySpecified = true};
  const DraftSelection selection{draft.draftId, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, selection).entry.outboxId;
  QVERIFY(!key.isEmpty());
  storage.close();
  QVERIFY(createLegacyDatabase(database, "DROP TABLE provider_submissions;"
                                        "DROP TABLE sent_drafts; PRAGMA user_version=14;"));
  QVERIFY(storage.open().ok());
  const auto list = storage.listOutbox(scope, 0);
  QCOMPARE(list.entries.size(), 1);
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QVERIFY(list.entries.first().canSend && !list.entries.first().canCheck);
  QVERIFY(list.entries.first().draft.bcc.isEmpty());
  QVERIFY(!storage.reviewOutbox(stale, key).ok());
  const auto review = storage.reviewOutbox(scope, key);
  QVERIFY(review.ok() && review.entry.canSend);
  QCOMPARE(review.entry.draft.to, draft.to);
  QCOMPARE(review.entry.draft.cc, draft.cc);
  QCOMPARE(review.entry.draft.bcc, draft.bcc);
  QCOMPARE(review.entry.draft.subject, draft.subject);
  QCOMPARE(review.entry.draft.identityAddress, sender.address);
  QCOMPARE(review.entry.draft.attachmentCount, 1u);
  QVERIFY(!storage.recoverSubmission(scope, key).ok());

  // No provider request may pass a failed checkpoint, even if the
  // interrupted worker resumes after recovery starts a new attempt.
  const auto first = storage.beginSubmission(scope, key, true);
  QVERIFY(first.ok());
  QCOMPARE(first.identityId, sender.id);
  QVERIFY(!storage.reviewOutbox(scope, key).ok());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(!storage.finishSubmission(scope, key, first.attemptId, SubmissionOutcome::Accepted).ok());
  fail = QStringLiteral("submission-checkpoint-before-commit");
  QVERIFY(!storage.checkpointSubmission(scope, key, first.attemptId, u"M1").ok());
  storage.close();
  fail.clear();
  QVERIFY(storage.open().ok());
  const auto local = storage.recoverSubmission(scope, key);
  QVERIFY(local.ok() && local.emailId.isEmpty());
  QCOMPARE(storage.listOutbox(scope, 0).entries.first().state, u"retryable");
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(storage.retryOutbox(scope, key).ok());
  const auto second = storage.beginSubmission(scope, key, true);
  QVERIFY(second.ok() && second.attemptId != first.attemptId);
  QCOMPARE(second.message.mime, first.message.mime);
  QVERIFY(!storage.checkpointSubmission(scope, key, first.attemptId, u"M1").ok());
  QVERIFY(!storage.checkpointSubmission(stale, key, second.attemptId, u"M2").ok());
  QVERIFY(!storage.checkpointSubmission(scope, key, second.attemptId, u"").ok());
  QVERIFY(storage.checkpointSubmission(scope, key, second.attemptId, u"M2").ok());
  QVERIFY(!storage.checkpointSubmission(scope, key, second.attemptId, u"M3").ok());

  // Upgrade a schema 15 Fastmail attempt after a possible acceptance.
  storage.close();
  QVERIFY(createLegacyDatabase(database, R"SQL(
CREATE TABLE fastmail_submissions AS
SELECT outbox_id,message_id,email_id,uncertain FROM provider_submissions;
DROP TABLE provider_submissions;
PRAGMA user_version=15;
)SQL"));
  QVERIFY(storage.open().ok());
  QVERIFY(!storage.recoverSubmission(stale, key).ok());
  auto pending = storage.listOutbox(scope, 0).entries.first();
  QVERIFY(pending.canCheck && !pending.canSend);
  QCOMPARE(pending.state, u"unknown");
  const auto recovered = storage.recoverSubmission(scope, key);
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QVERIFY(recovered.ok() && recovered.checkpointed && !recovered.accepted && !recovered.deliveryFailed);
  QCOMPARE(recovered.attemptId, second.attemptId);
  QCOMPARE(recovered.emailId, u"M2");
  QCOMPARE(recovered.message.messageId, second.message.messageId);
  QVERIFY(recovered.message.mime.isEmpty() && recovered.message.recipients.isEmpty());
  QVERIFY(!storage.finishSubmission(scope, key, second.attemptId, SubmissionOutcome::TemporaryFailure).ok());
  QVERIFY(!storage.completeSubmission(scope, key, second.attemptId).ok());
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(storage.finishSubmission(scope, key, second.attemptId, SubmissionOutcome::Accepted).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  pending = storage.listOutbox(scope, 0).entries.first();
  QVERIFY(pending.canCheck && !pending.canSend);
  QCOMPARE(pending.state, u"accepted");
  QVERIFY(storage.recoverSubmission(scope, key).accepted);
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
  QVERIFY(!storage.queueDraft(scope, selection).ok());
  QVERIFY(!storage.completeSubmission(stale, key, second.attemptId).ok());
  QVERIFY(!storage.completeSubmission(scope, key, first.attemptId).ok());
  fail = QStringLiteral("submission-complete-before-commit");
  QVERIFY(!storage.completeSubmission(scope, key, second.attemptId).ok());
  QVERIFY(storage.readRecipientHistory(scope).recipients.isEmpty());
  fail.clear();
  QVERIFY(storage.recoverSubmission(scope, key).accepted);
  QVERIFY(storage.completeSubmission(scope, key, second.attemptId).ok());
  QCOMPARE(storage.readRecipientHistory(scope).recipients, (QStringList{draft.to, draft.cc}));
  QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
  QVERIFY(!storage.recoverSubmission(scope, key).ok());
  QVERIFY(!storage.queueDraft(scope, selection).ok());
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::Conflict);
  draft.revision = 1;
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::Conflict);
  QCOMPARE(scalar(database, "SELECT count(*) FROM drafts"), 0);
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), 0);
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), 0);
  QCOMPARE(scalar(database, "SELECT count(*) FROM provider_submissions"), 0);
  // Disposable suggestions must not retain an otherwise empty account.
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  const auto retired = storage.retireProfile(scope.profileId, scope.bindingReceipt, 2, u"remove-empty");
  QVERIFY(retired.ok() && retired.removed);
}

void EmaildStorageTest::fastmailDeliveryStatus() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto sender = Identity::make(u"shop", u"shop@example.test").value();
  const LocalDraft draft{.draftId = id(), .to = QStringLiteral("team@example.test"),
                         .identityId = sender.id, .identitySpecified = true};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());

  const auto rejected = storage.beginSubmission(scope, key, true);
  QVERIFY(rejected.ok());
  QVERIFY(storage.checkpointSubmission(scope, key, rejected.attemptId, u"M1").ok());
  QVERIFY(storage.finishSubmission(scope, key, rejected.attemptId, SubmissionOutcome::TemporaryFailure).ok());
  QVERIFY(storage.retryOutbox(scope, key).ok());
  const auto pending = storage.beginSubmission(scope, key, true);
  QVERIFY(pending.ok());
  QVERIFY(storage.checkpointSubmission(scope, key, pending.attemptId, u"M2").ok());
  QVERIFY(storage.finishSubmission(scope, key, pending.attemptId, SubmissionOutcome::Unknown).ok());
  QVERIFY(!storage.finishSubmission(scope, key, pending.attemptId, SubmissionOutcome::Rejected).ok());
  QVERIFY(!storage.finishSubmission(scope, key, rejected.attemptId, SubmissionOutcome::Accepted).ok());
  QVERIFY(storage.finishSubmission(scope, key, pending.attemptId, SubmissionOutcome::Accepted).ok());
  QVERIFY(storage.finishSubmission(scope, key, pending.attemptId, SubmissionOutcome::Accepted, true).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto status = storage.recoverSubmission(scope, key);
  QVERIFY(status.ok() && status.accepted && status.deliveryFailed);
  const auto entry = storage.listOutbox(scope, 0).entries.first();
  QCOMPARE(entry.state, u"accepted");
  QCOMPARE(entry.issue, u"delivery-failed");
  QVERIFY(entry.canCheck && !entry.canSend);
  QVERIFY(!storage.finishSubmission(scope, key, pending.attemptId, SubmissionOutcome::Accepted).ok());
  QVERIFY(!storage.completeSubmission(scope, key, pending.attemptId).ok());
  QVERIFY(storage.readRecipientHistory(scope).recipients.isEmpty());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QVERIFY(!storage.cancelOutbox(scope, key).ok());
  QVERIFY(!storage.retryOutbox(scope, key).ok());
}

void EmaildStorageTest::migratedQueueCannotAcquireSubmission() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  profile.adapterKind = QStringLiteral("gmail-api");
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto alias = Identity::make(u"studio", u"studio@example.test").value();
  QVERIFY(storage.replaceIdentities(scope, {alias}, true).ok());
  const LocalDraft draft{.draftId = id(), .to = QStringLiteral("team@example.test"),
                         .identityId = alias.id, .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
  QVERIFY(!key.isEmpty());
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  storage.close();
  QVERIFY(createLegacyDatabase(database,
          "DROP TABLE outbox_preparations; PRAGMA user_version=13;"));
  QVERIFY(storage.open().ok());
  QVERIFY(!storage.beginSubmission(scope, key).ok());
  QVERIFY(!storage.reviewOutbox(scope, key).ok());
  QVERIFY(!storage.beginSubmission(scope, key, true).ok());
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(storage.retryOutbox(scope, key).entry.issue, u"changed-message");
  QCOMPARE(storage.cancelOutbox(scope, key).revision, quint64(2));
  const auto reviewed = storage.queueDraft(scope, {draft.draftId, 2}).entry.outboxId;
  QVERIFY(!reviewed.isEmpty() && reviewed != key);
  QVERIFY(storage.listOutbox(scope, 0).entries.first().canSend);
  QVERIFY(storage.reviewOutbox(scope, reviewed).ok());
  const auto attempt = storage.beginSubmission(scope, reviewed);
  QVERIFY(attempt.ok());
  QVERIFY(storage.finishSubmission(scope, reviewed, attempt.attemptId,
                                   SubmissionOutcome::Accepted).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM outbox WHERE state='accepted'"), 1);
  QVERIFY(!storage.beginSubmission(scope, reviewed).ok());

  auto imap = binding();
  imap.displayName = QStringLiteral("not-a-sender@example.test");
  const ProfileScope account{imap.profileId, imap.bindingReceipt, 1};
  QVERIFY(storage.reconcileProfile(imap).ok());
  const LocalDraft local{.draftId = id(), .to = draft.to};
  QVERIFY(storage.saveDraft(account, local).ok());
  QCOMPARE(storage.queueDraft(account, {local.draftId, 1}).entry.issue, u"unavailable-identity");

  // Before SMTP support a reviewed IMAP queue had neither sender nor
  // preparation. Learning the login must not authorize those old messages.
  const auto localKey = id();
  QVERIFY(storage.queueOutbox(account.profileId, localKey, local.draftId, account.bindingReceipt).ok());
  storage.close();
  const auto imapDatabase = storage.rootPath() + QStringLiteral("/profiles/") +
                            account.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(createLegacyDatabase(imapDatabase, R"SQL(
INSERT INTO outbox_reviews(outbox_id,binding_generation,draft_revision)
SELECT outbox_id,1,1 FROM outbox;
PRAGMA user_version=17;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto sender = Identity::make(u"smtp", u"me@example.test").value();
  QVERIFY(storage.replaceIdentities(account, {sender}, true).ok());
  QVERIFY(!storage.listOutbox(account, 0).entries.first().canSend);
  QVERIFY(!storage.beginSubmission(account, localKey, true).ok());
  QCOMPARE(storage.retryOutbox(account, localKey).entry.issue, u"missing-identity");
  QVERIFY(storage.cancelOutbox(account, localKey).ok());
  auto restored = storage.readDraft(account, local.draftId).draft;
  QCOMPARE(restored.to, local.to);
  QVERIFY(restored.identityId.isEmpty());
  QCOMPARE(storage.queueDraft(account, {local.draftId, restored.revision}).entry.issue, u"missing-identity");
  restored.identityId = sender.id;
  restored.identitySpecified = true;
  const auto saved = storage.saveDraft(account, restored);
  QVERIFY(saved.ok());
  QVERIFY(!storage.queueDraft(account, {local.draftId, saved.revision}).entry.outboxId.isEmpty());
}

void EmaildStorageTest::outboxPagesAndLegacyRecovery() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto draftId = id();
  const auto legacy = id();
  QVERIFY(storage.saveDraft(scope, {.draftId = draftId}).ok());
  QVERIFY(storage.queueOutbox(scope.profileId, legacy, draftId, scope.bindingReceipt).ok());
  storage.close();
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP TABLE outbox_reviews;
DROP TRIGGER prevent_duplicate_queue;
DROP INDEX outbox_recent;
PRAGMA user_version=12;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto rows = storage.listOutbox(scope, 0);
  QCOMPARE(rows.entries.size(), 1);
  QCOMPARE(rows.entries.first().issue, u"changed-binding");
  QVERIFY(!storage.retryOutbox(scope, legacy).ok());
  QCOMPARE(storage.cancelOutbox(scope, legacy).revision, quint64(2));
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  const auto sender = Identity::make(u"smtp", u"me@example.test").value();
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  QSet<QString> keys;
  for (int i = 0; i < 51; ++i) {
    LocalDraft draft{.draftId = id(), .to = QStringLiteral("test@example.test"),
                     .identityId = sender.id, .identitySpecified = true};
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto item = storage.queueDraft(scope, {draft.draftId, 1});
    QVERIFY(item.ok() && !item.entry.outboxId.isEmpty());
    keys.insert(item.entry.outboxId);
  }
  const auto first = storage.listOutbox(scope, 0);
  const auto last = storage.listOutbox(scope, 50);
  QVERIFY(first.hasMore && !last.hasMore);
  QCOMPARE(first.entries.size(), 50);
  QCOMPARE(last.entries.size(), 1);
  for (const auto &item : first.entries + last.entries)
    QVERIFY(keys.remove(item.outboxId));
  // The legacy writer can only change entries without a prepared message.
  QVERIFY(!storage.setOutboxState(scope.profileId, first.entries.first().outboxId, u"complete").ok());
  const auto unprepared = id();
  QVERIFY(storage.queueOutbox(scope.profileId, unprepared, draftId, scope.bindingReceipt).ok());
  for (const auto state : {u"preparing", u"unknown", u"submitting", u"accepted", u"filing", u"complete"}) {
    QVERIFY(storage.setOutboxState(scope.profileId, unprepared, state).ok());
    QVERIFY(!storage.retryOutbox(scope, unprepared).ok());
    QVERIFY(!storage.cancelOutbox(scope, unprepared).ok());
    QVERIFY(!storage.queueDraft(scope, {draftId, 2}).ok());
  }
}

void EmaildStorageTest::draftValidationAndHistory() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id()};
  for (const auto &invalid : {QString(4097, u'a'), QStringLiteral("A\nB"),
                              QStringLiteral("A\rB"), QStringLiteral("A\u2028B"),
                              QStringLiteral("A\tB"), QString(1, QChar::Null)}) {
    draft.to = invalid;
    QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  }
  draft.to = QStringLiteral("to");
  draft.subject = QString(999, u'b');
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  draft.subject.clear();
  draft.plainBody = QString(1024 * 1024 + 1, u'x');
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  for (int i = 1; i <= 12; ++i) {
    draft.bcc = QString::number(i);
    draft.plainBody = QStringLiteral("Body %1").arg(i);
    const auto saved = storage.saveDraft(scope, draft);
    QVERIFY(saved.ok());
    QCOMPARE(saved.revision, quint64(i));
    draft.revision = saved.revision;
  }
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), qint64(8));
  QCOMPARE(scalar(database, "SELECT min(revision) FROM draft_revisions"), qint64(5));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions WHERE "
                            "recipients_bcc='11' AND plain_body='Body 11'"), qint64(1));
  QVERIFY(storage.discardDraft(scope, draft.draftId, 12).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM drafts"), qint64(0));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), qint64(0));
}

void EmaildStorageTest::localAttachmentsFollowTheDraft() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto first = id(), second = id();
  const auto name = QStringLiteral("Notes \U0001F4E8.txt");
  const QByteArray bytes = QByteArray::fromHex("00ff7f000102");
  LocalDraft draft{.draftId = id(), .interrupted = true};
  draft.attachments = QVector<DraftAttachment>{{first, name, bytes},
                                               {second, name, QByteArray{}}};
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(1));
  storage.close();
  QVERIFY(storage.open().ok());
  const auto page = storage.listDrafts(scope, 0, 10);
  QVERIFY(page.ok() && page.drafts.size() == 1);
  QCOMPARE(page.drafts.first().attachmentCount, quint32(2));
  QVERIFY(!page.drafts.first().attachments);
  const auto loaded = storage.readDraft(scope, draft.draftId);
  QVERIFY(loaded.ok() && loaded.draft.interrupted);
  QCOMPARE(loaded.draft.attachmentCount, quint32(2));
  QVERIFY(loaded.draft.attachments && loaded.draft.attachments->size() == 2);
  const auto &files = *loaded.draft.attachments;
  QCOMPARE(files[0].id, first);
  QCOMPARE(files[0].name, name);
  QCOMPARE(files[0].data.value(), bytes);
  QCOMPARE(files[1].id, second);
  QVERIFY(files[1].data && files[1].data->isEmpty());

  // Repeated text edits must not rewrite either payload.
  QVERIFY(createLegacyDatabase(database, R"SQL(
CREATE TRIGGER no_file_update BEFORE UPDATE ON draft_attachments
BEGIN SELECT RAISE(ABORT, 'unexpected file update'); END;
)SQL"));
  QCOMPARE(storage.saveDraft(scope, loaded.draft).revision, quint64(2));
  draft.attachments = QVector<DraftAttachment>{{first}, {second}};
  draft.revision = 2;
  for (int i = 0; i < 10; ++i) {
    draft.subject = QString::number(i);
    const auto saved = storage.saveDraft(scope, draft);
    QVERIFY(saved.ok());
    draft.revision = saved.revision;
  }
  draft.attachments.reset();
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(13));
  QCOMPARE(storage.saveDraft(profile.profileId, draft.draftId, 13, u"Edited", u"Body")
               .revision, quint64(14));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), qint64(8));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), qint64(2));
  QCOMPARE(scalar(database, "SELECT sum(length(data)) FROM draft_attachments"), bytes.size());
  QVERIFY(createLegacyDatabase(database, "DROP TRIGGER no_file_update"));

  draft.attachments = QVector<DraftAttachment>{{second}, {first}};
  draft.revision = 14;
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(15));
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.attachments.value().first().id,
           second);
  draft.attachments->removeLast();
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::Conflict);
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), qint64(2));
  draft.revision = 15;
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(16));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), qint64(1));
  QCOMPARE(scalar(database, "SELECT length(data) FROM draft_attachments"), qint64(0));
  draft.revision = 16;
  draft.attachments->clear();
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(17));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), qint64(0));
  draft.revision = 17;
  draft.attachments->append({id(), name, bytes});
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(18));
  QVERIFY(storage.discardDraft(scope, draft.draftId, 18).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_attachments"), qint64(0));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), qint64(0));
}

void EmaildStorageTest::attachmentLimitsAndIsolation() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding(), other = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const DraftScope another{other.profileId, other.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  LocalDraft draft{.draftId = id()};
  auto &files = draft.attachments.emplace();
  const auto first = id(), second = id(), third = id();
  const auto name = QStringLiteral("image.png");
  const auto data = QByteArray("data");
  for (const auto &bad : {QString{}, QStringLiteral("../secret"), QStringLiteral("."),
                          QStringLiteral(".."), QStringLiteral("folder\\file"),
                          QStringLiteral("x\ny"), QStringLiteral("x\u202Ey"),
                          QString(128, QChar(0x00e9))}) {
    files = {{first, bad, data}};
    QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  }
  files = {{QStringLiteral("bad"), name, data}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files = {{first, name, data}, {first, name, data}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files = {{first, name, QByteArray(Attachment::maxFileBytes + 1, 'x')}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files.clear();
  for (int i = 0; i < Attachment::maxFiles; ++i)
    files.append({id(), name, data});
  files.append({id(), name, data});
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files.removeLast();
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(1));
  const QByteArray large(Attachment::maxFileBytes, 'x');
  const int rest = Attachment::maxTotalBytes - 2 * Attachment::maxFileBytes;
  files = {{first, name, large}, {second, name, large},
           {third, name, QByteArray(rest, 'y')}};
  draft.revision = 1;
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(2));
  draft.revision = 2;
  files = {{first}, {second}, {third}, {id(), name, QByteArray("z")}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files = {{first, name, data}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files = {{first}, {first}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files = {{first, name}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  files = {{id()}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  const auto loaded = storage.readDraft(scope, draft.draftId);
  QVERIFY(loaded.ok() && loaded.draft.attachments && loaded.draft.attachments->size() == 3);
  QCOMPARE(loaded.draft.revision, quint64(2));
  QCOMPARE(loaded.draft.attachments->first().data.value(), large);
  QCOMPARE(loaded.draft.attachments->last().data->size(), rest);
  draft.revision = 0;
  files = {{first}};
  QCOMPARE(storage.saveDraft(another, draft).error, StorageError::InvalidValue);
  draft.draftId = id();
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  QVERIFY(storage.listDrafts(another, 0, 10).drafts.isEmpty());
  QCOMPARE(storage.listDrafts(scope, 0, 10).drafts.size(), 1);
}

void EmaildStorageTest::attachmentStorageFailureRollsBackText() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id(), .plainBody = QStringLiteral("Before")};
  const auto first = id();
  draft.attachments = QVector<DraftAttachment>{{first, QStringLiteral("A"), QByteArray("A")}};
  QCOMPARE(storage.saveDraft(scope, draft).revision, quint64(1));
  QVERIFY(createLegacyDatabase(database, R"SQL(
CREATE TRIGGER refuse_removal BEFORE DELETE ON draft_attachments
BEGIN SELECT RAISE(ABORT, 'simulated failure'); END;
)SQL"));
  draft.revision = 1;
  draft.plainBody = QStringLiteral("After");
  draft.attachments = QVector<DraftAttachment>{{id(), QStringLiteral("B"), QByteArray("B")}};
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::StorageFailure);
  QCOMPARE(storage.discardDraft(scope, draft.draftId, 1).error, StorageError::StorageFailure);
  storage.close();
  QVERIFY(storage.open().ok());
  const auto loaded = storage.readDraft(scope, draft.draftId);
  QVERIFY(loaded.ok() && loaded.draft.attachments && loaded.draft.attachments->size() == 1);
  QCOMPARE(loaded.draft.attachments->first().id, first);
  QCOMPARE(loaded.draft.plainBody, u"Before");
  QCOMPARE(loaded.draft.revision, quint64(1));
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), qint64(1));
}

void EmaildStorageTest::migratesTextDraftsWithoutChangingRevision() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("Pat"),
                   .plainBody = QStringLiteral("Keep me"), .interrupted = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  storage.close();
  QVERIFY(restoreLegacyMailboxSchema(database));
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP INDEX drafts_created;
ALTER TABLE drafts DROP COLUMN created_utc_ms;
DROP TABLE draft_attachments;
PRAGMA user_version=3;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto loaded = storage.readDraft(scope, draft.draftId);
  QVERIFY(loaded.ok() && loaded.draft.attachments && loaded.draft.attachments->isEmpty());
  QVERIFY(loaded.draft.interrupted);
  QCOMPARE(loaded.draft.revision, quint64(1));
  QCOMPARE(loaded.draft.bcc, draft.bcc);
  QCOMPARE(loaded.draft.plainBody, draft.plainBody);
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
}

void EmaildStorageTest::upgradesExistingLocalDrafts() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto draftId = id();
  QVERIFY(storage.saveDraft(profile.profileId, draftId, 0, u"Before", u"Legacy body").ok());
  storage.close();
  // Restore the exact pre-composer columns while preserving the draft and
  // the profile's original cascading foreign key.
  QVERIFY(restoreLegacyMailboxSchema(database));
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP INDEX drafts_created;
ALTER TABLE drafts DROP COLUMN created_utc_ms;
DROP TABLE draft_attachments;
DROP INDEX drafts_recent;
DROP INDEX outbox_draft;
ALTER TABLE drafts DROP COLUMN recipients_to;
ALTER TABLE drafts DROP COLUMN recipients_cc;
ALTER TABLE drafts DROP COLUMN recipients_bcc;
ALTER TABLE drafts DROP COLUMN interrupted;
ALTER TABLE draft_revisions DROP COLUMN recipients_to;
ALTER TABLE draft_revisions DROP COLUMN recipients_cc;
ALTER TABLE draft_revisions DROP COLUMN recipients_bcc;
PRAGMA user_version=2;
)SQL"));
  QVERIFY(storage.open().ok());
  auto loaded = storage.readDraft(scope, draftId);
  QVERIFY(loaded.ok());
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(loaded.draft.subject, u"Before");
  QCOMPARE(loaded.draft.plainBody, u"Legacy body");
  QVERIFY(loaded.draft.to.isEmpty() && loaded.draft.cc.isEmpty() &&
          loaded.draft.bcc.isEmpty() && !loaded.draft.interrupted);
  loaded.draft.cc = QStringLiteral("Pat");
  QCOMPARE(storage.saveDraft(scope, loaded.draft).revision, quint64(2));
  QCOMPARE(storage.saveDraft(profile.profileId, draftId, 2, u"After", u"Body").revision,
           quint64(3));
  QCOMPARE(storage.readDraft(scope, draftId).draft.cc, u"Pat");
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), qint64(3));
}

void EmaildStorageTest::verifiedSendersFollowActiveBindings() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const auto other = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope second{other.profileId, other.bindingReceipt, 1};
  const auto primary = Identity::make(u"gmail", u"me@example.test", u"Avery", true).value();
  const auto alias = Identity::make(u"gmail", u"work@example.test").value();
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  QVERIFY(!storage.readIdentities(scope).available);
  QVERIFY(storage.replaceIdentities(scope, {primary, alias}, true).ok());
  QVERIFY(storage.setDefaultIdentity(scope, alias.id).ok());
  QVERIFY(storage.snapshot().profiles.first().binding.sendingIdentityIds.isEmpty());
  QVERIFY(!storage.readIdentities(second).available);
  QVERIFY(!storage.setDefaultIdentity(second, alias.id).ok());
  QVERIFY(!storage.setDefaultIdentity(scope, id()).ok());
  QVERIFY(!storage.replaceIdentities(scope, {primary, primary}, true).ok());
  QVERIFY(!storage.replaceIdentities(scope, {alias}, false).ok());
  auto malformed = alias;
  malformed.address = QStringLiteral("private@example.test\nBcc: hidden@example.test");
  QVERIFY(!storage.replaceIdentities(scope, {malformed}, true).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto restored = storage.readIdentities(scope);
  QVERIFY(restored.ok() && restored.available && restored.identities.size() == 2);
  QVERIFY(restored.identities.first() == primary && restored.identities.last() == alias);
  QCOMPARE(restored.defaultId, alias.id);

  // A failed local write cannot partially replace a complete directory.
  QVERIFY(createLegacyDatabase(database, R"SQL(
CREATE TRIGGER reject_sender BEFORE INSERT ON verified_senders WHEN NEW.preferred=1
BEGIN SELECT RAISE(ABORT,'fixture'); END;
)SQL"));
  QVERIFY(!storage.replaceIdentities(scope, {alias, primary}, true).ok());
  QVERIFY(storage.readIdentities(scope).identities == restored.identities);
  QCOMPARE(storage.readIdentities(scope).defaultId, alias.id);
  QVERIFY(createLegacyDatabase(database, "DROP TRIGGER reject_sender"));

  QVERIFY(storage.replaceIdentities(scope, {}, false).ok());
  const auto unavailable = storage.readIdentities(scope);
  QVERIFY(unavailable.ok() && !unavailable.available && unavailable.identities.isEmpty());
  QVERIFY(unavailable.defaultId.isEmpty());
  QVERIFY(!storage.setDefaultIdentity(scope, primary.id).ok());
  QVERIFY(storage.replaceIdentities(scope, {alias, primary}, true).ok());
  QCOMPARE(storage.readIdentities(scope).defaultId, alias.id);
  QVERIFY(storage.setDefaultIdentity(scope, {}).ok());
  QVERIFY(storage.readIdentities(scope).defaultId.isEmpty());
  QVERIFY(storage.setDefaultIdentity(scope, alias.id).ok());
  QVERIFY(storage.replaceIdentities(scope, {primary}, true).ok());
  QVERIFY(storage.readIdentities(scope).defaultId.isEmpty());
  QVERIFY(storage.replaceIdentities(scope, {}, true).ok());
  QVERIFY(storage.readIdentities(scope).available);
  QVERIFY(storage.replaceIdentities(scope, {primary}, true).ok());
  QVERIFY(storage.setDefaultIdentity(scope, primary.id).ok());

  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  QVERIFY(!storage.readIdentities(scope).ok());
  profile.bindingReceipt = id();
  profile.bindingGeneration = 3;
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  QVERIFY(!storage.readIdentities(fresh).available);
  QVERIFY(!storage.setDefaultIdentity(fresh, primary.id).ok());
  QVERIFY(!storage.replaceIdentities(scope, {alias}, true).ok());
  QVERIFY(storage.replaceIdentities(fresh, {primary}, true).ok());
  QVERIFY(storage.readIdentities(fresh).defaultId.isEmpty());
  QVERIFY(!storage.setDefaultIdentity(scope, primary.id).ok());
  // A downloaded address book alone must not retain a retired account.
  QVERIFY(storage.prepareProfilePause(fresh.profileId, fresh.bindingReceipt, 4).ok());
  const auto retired = storage.retireProfile(fresh.profileId, fresh.bindingReceipt, 4,
                                             QStringLiteral("remove-empty"));
  QVERIFY(retired.ok() && retired.removed);
}

void EmaildStorageTest::templatesFollowLocalProfiles() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  auto profile = binding();
  const auto other = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope second{other.profileId, other.bindingReceipt, 1};
  const auto database = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());

  // Upgrading must never turn a private draft into reusable content.
  const LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("private@example.test"),
                         .subject = QStringLiteral("Limited distribution"),
                         .plainBody = QStringLiteral("Private draft text")};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  storage.close();
  QVERIFY(createLegacyDatabase(database, "DROP TABLE mail_templates; PRAGMA user_version=21;"));
  QVERIFY(storage.open().ok());
  const auto empty = storage.listTemplates(scope);
  QVERIFY(empty.ok() && empty.templates.isEmpty());
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.bcc, draft.bcc);

  MailTemplate item{id(), 0, "Welcome", "The studio", QStringLiteral("Hello 🌿\n\nStudio\tEast")};
  QVERIFY(storage.saveTemplate(scope, item).ok());
  QVERIFY(storage.listTemplates(second).templates.isEmpty());
  QCOMPARE(storage.deleteTemplate(second, item.id, 1).error, StorageError::Conflict);
  const MailTemplate different{item.id, 0, item.name, {}, "Other account"};
  QVERIFY(storage.saveTemplate(second, different).ok());
  QCOMPARE(storage.listDrafts(second, 0, 1).drafts.size(), 0);
  storage.close();
  QVERIFY(storage.open().ok());
  requirePrivateTree(storage.rootPath(), scope.profileId);
  const auto saved = storage.listTemplates(scope);
  QVERIFY(saved.ok());
  QCOMPARE(saved.templates.size(), 1);
  QCOMPARE(saved.templates.first().id, item.id);
  QCOMPARE(saved.templates.first().revision, 1ULL);
  QCOMPARE(saved.templates.first().subject, item.subject);
  QCOMPARE(saved.templates.first().plainBody, item.plainBody);
  QCOMPARE(storage.listTemplates(second).templates.first().plainBody, different.plainBody);

  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  QVERIFY(!storage.listTemplates(scope).ok());
  QVERIFY(!storage.deleteTemplate(scope, item.id, 1).ok());
  profile.bindingReceipt = id();
  profile.bindingGeneration = 3;
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  item.revision = 1;
  for (const auto &stale : {scope, ProfileScope{profile.profileId, profile.bindingReceipt, 1}}) {
    QVERIFY(!storage.listTemplates(stale).ok());
    QVERIFY(!storage.saveTemplate(stale, item).ok());
    QVERIFY(!storage.deleteTemplate(stale, item.id, 1).ok());
  }
  QCOMPARE(storage.listTemplates(fresh).templates.first().plainBody, item.plainBody);
  QVERIFY(storage.deleteTemplate(fresh, item.id, 1).ok());
  QCOMPARE(storage.readDraft(fresh, draft.draftId).draft.plainBody, draft.plainBody);

  // The second profile holds just a template. It is still local work.
  QVERIFY(storage.prepareProfilePause(second.profileId, second.bindingReceipt, 2).ok());
  const auto retired = storage.retireProfile(second.profileId, second.bindingReceipt, 2, u"remove-empty");
  QVERIFY(retired.ok() && !retired.removed);
  QCOMPARE(retired.storedItems, 1ULL);
}

void EmaildStorageTest::templateLimitsAndRevisions() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());

  MailTemplate item{id(), 0, QStringLiteral("Résumé"), "Summary", {}};
  const auto malformed = [&](const MailTemplate &bad) {
    const auto rejected = storage.saveTemplate(scope, bad);
    QCOMPARE(rejected.error, StorageError::InvalidValue);
    QCOMPARE(rejected.detail, u"invalid-template");
  };
  malformed({"00000000-0000-0000-0000-000000000000", 0, item.name, item.subject, {}});
  malformed({item.id, 0, item.name, " ", "\n\t"});
  malformed({item.id, 0, item.name, "Two\nlines", {}});
  malformed({item.id, 0, item.name, QString(999, u'a'), {}});
  malformed({item.id, 0, item.name, {}, QString(32769, u'a')});
  malformed({item.id, 0, item.name, {}, QString(1, QChar(0xd800))});
  malformed({item.id, 0, item.name, "Subject", QString(1, QChar(1))});
  for (const auto &name : {QString{}, QStringLiteral(" leading"), QStringLiteral("trailing "),
                           QStringLiteral("Line\nbreak"), QString(81, u'a')})
    malformed({item.id, 0, name, item.subject, {}});
  QVERIFY(storage.listTemplates(scope).templates.isEmpty());

  QVERIFY(storage.saveTemplate(scope, item).ok());
  QCOMPARE(storage.saveTemplate(scope, item).error, StorageError::Conflict);
  MailTemplate duplicate{id(), 0, QStringLiteral("RÉSUMÉ"), {}, "Other"};
  QCOMPARE(storage.saveTemplate(scope, duplicate).detail, u"duplicate-template-name");
  item.revision = 1;
  item.name = QString(80, u'a');
  item.subject = QString(998, u's');
  item.plainBody = QString(32768, u'b');
  QVERIFY(storage.saveTemplate(scope, item).ok());
  QCOMPARE(storage.saveTemplate(scope, item).detail, u"template-conflict");
  QCOMPARE(storage.deleteTemplate(scope, item.id, 0).error, StorageError::InvalidValue);
  QCOMPARE(storage.deleteTemplate(scope, item.id, 1).error, StorageError::Conflict);
  QVERIFY(storage.saveTemplate(scope, duplicate).ok());
  duplicate.revision = 1;
  duplicate.name = item.name;
  QCOMPARE(storage.saveTemplate(scope, duplicate).detail, u"duplicate-template-name");
  const auto updated = storage.listTemplates(scope);
  QCOMPARE(updated.templates.size(), 2);
  QCOMPARE(updated.templates.first().revision, 2ULL);
  QCOMPARE(updated.templates.first().plainBody, item.plainBody);
  QCOMPARE(updated.templates.last().name, QStringLiteral("RÉSUMÉ"));

  for (int n = 2; n < maximumMailTemplates; ++n)
    QVERIFY(storage.saveTemplate(scope, {id(), 0, QString::number(n), "Subject", {}}).ok());
  const MailTemplate extra{id(), 0, "Extra", "Subject", {}};
  QCOMPARE(storage.saveTemplate(scope, extra).detail, u"template-limit");
  item.revision = 2;
  QVERIFY(storage.saveTemplate(scope, item).ok());
  QVERIFY(storage.deleteTemplate(scope, item.id, 3).ok());
  QCOMPARE(storage.deleteTemplate(scope, item.id, 3).error, StorageError::Conflict);
  QCOMPARE(storage.saveTemplate(scope, item).error, StorageError::Conflict);
  QVERIFY(storage.saveTemplate(scope, extra).ok());
  QCOMPARE(storage.listTemplates(scope).templates.size(), maximumMailTemplates);

  // A malformed row must not return a partial list to the editor.
  QVERIFY(createLegacyDatabase(database, "UPDATE mail_templates SET name_key='zzz' WHERE name='Extra'"));
  const auto corrupt = storage.listTemplates(scope);
  QVERIFY(!corrupt.ok() && corrupt.templates.isEmpty());
}

void EmaildStorageTest::recipientHistoryFollowsConfirmedMail() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const auto other = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope second{other.profileId, other.bindingReceipt, 1};
  const ProfileScope stale{profile.profileId, id(), 1};
  const auto database = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  const auto sender = Identity::make(u"sender", u"me@example.test").value();
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());

  // Migration cannot mine pre-existing drafts, even when they are valid.
  const LocalDraft unsent{.draftId = id(), .to = QStringLiteral("unsent@example.test"),
                          .bcc = QStringLiteral("private@example.test")};
  QVERIFY(storage.saveDraft(scope, unsent).ok());
  storage.close();
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP TABLE recipient_settings;
DROP TABLE recipient_history;
PRAGMA user_version=20;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto initial = storage.readRecipientHistory(scope);
  QVERIFY(initial.ok() && initial.enabled && initial.recipients.isEmpty());
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(storage.readDraft(scope, unsent.draftId).draft.bcc, unsent.bcc);
  QVERIFY(!storage.readRecipientHistory(stale).ok());

  const auto submit = [&](const QString &to, const QString &cc = {}) {
    const LocalDraft draft{.draftId = id(), .to = to, .cc = cc, .bcc = unsent.bcc,
                           .identityId = sender.id, .identitySpecified = true};
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(!key.isEmpty());
    const auto attempt = storage.beginSubmission(scope, key, true);
    QVERIFY(attempt.ok());
    QVERIFY(storage.checkpointSubmission(scope, key, attempt.attemptId).ok());
    QVERIFY(storage.finishSubmission(scope, key, attempt.attemptId, SubmissionOutcome::Accepted,
                                      false, u"1abc").ok());
    const auto before = storage.readRecipientHistory(scope);
    QVERIFY(before.ok() && !before.recipients.contains(to));
    QVERIFY(storage.completeSubmission(scope, key, attempt.attemptId).ok());
    QVERIFY(!storage.completeSubmission(scope, key, attempt.attemptId).ok());
  };
  const auto first = QStringLiteral("\"Lee, Avery\" <Avery@example.test>");
  const auto copy = QStringLiteral("team@example.test");
  submit(first, copy);
  storage.close();
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.readRecipientHistory(scope).recipients, (QStringList{first, copy}));
  QVERIFY(storage.readRecipientHistory(second).recipients.isEmpty());
  QVERIFY(!storage.updateRecipientHistory(stale, "clear", {}).ok());
  QVERIFY(!storage.updateRecipientHistory(scope, "forget", first).ok());
  QVERIFY(!storage.updateRecipientHistory(scope, "clear", copy).ok());
  QVERIFY(!storage.updateRecipientHistory(scope, "unknown", {}).ok());
  const auto recent = QStringLiteral("Print studio <TEAM@example.test>");
  submit(recent);
  QCOMPARE(storage.readRecipientHistory(scope).recipients, (QStringList{recent, first}));
  QVERIFY(storage.updateRecipientHistory(scope, "forget", copy).ok());
  QCOMPARE(storage.readRecipientHistory(scope).recipients, QStringList{first});
  QVERIFY(storage.updateRecipientHistory(scope, "disable", {}).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto hidden = storage.readRecipientHistory(scope);
  QVERIFY(hidden.ok() && !hidden.enabled && hidden.recipients.isEmpty());
  QVERIFY(storage.readRecipientHistory(second).enabled);
  submit(QStringLiteral("hidden@example.test"));
  QVERIFY(storage.updateRecipientHistory(scope, "enable", {}).ok());
  QCOMPARE(storage.readRecipientHistory(scope).recipients, QStringList{first});

  // A cache write failure cannot undo the send or leave half a group.
  QVERIFY(createLegacyDatabase(database, R"SQL(
CREATE TRIGGER reject_cache BEFORE INSERT ON recipient_history
WHEN NEW.recipient_key='reject@example.test' BEGIN SELECT RAISE(ABORT,'fixture'); END;
)SQL"));
  submit(QStringLiteral("reject@example.test"), copy);
  QCOMPARE(storage.readRecipientHistory(scope).recipients, QStringList{first});
  QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
  QVERIFY(createLegacyDatabase(database, "DROP TRIGGER reject_cache"));

  QStringList group;
  for (int i = 0; i < 200; ++i)
    group.append(QStringLiteral("r%1@x.test").arg(i));
  submit(group.join(u','));
  QCOMPARE(storage.readRecipientHistory(scope).recipients, group);
  submit(QString(513, u'x') + QStringLiteral(" <long@example.test>"));
  group.removeLast();
  group.prepend(QStringLiteral("long@example.test"));
  QCOMPARE(storage.readRecipientHistory(scope).recipients, group);
  QCOMPARE(scalar(database, "SELECT count(*) FROM recipient_history"), 200);
  QVERIFY(storage.updateRecipientHistory(scope, "disable", {}).ok());
  QVERIFY(storage.updateRecipientHistory(scope, "clear", {}).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM recipient_history"), 0);

  QVERIFY(storage.updateRecipientHistory(scope, "enable", {}).ok());
  submit(copy);
  for (const auto enabled : {false, true}) {
    profile.backgroundEnabled = enabled;
    QVERIFY(storage.reconcileProfile(profile).ok());
    QCOMPARE(storage.readRecipientHistory(scope).recipients, QStringList{copy});
  }
  QVERIFY(storage.updateRecipientHistory(scope, "disable", {}).ok());
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  profile.bindingReceipt = id();
  profile.bindingGeneration = 3;
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  QVERIFY(!storage.readRecipientHistory(scope).ok());
  QVERIFY(!storage.readRecipientHistory(fresh).enabled);
  QVERIFY(storage.updateRecipientHistory(fresh, "enable", {}).ok());
  QVERIFY(storage.readRecipientHistory(fresh).recipients.isEmpty());
  QCOMPARE(scalar(database, "SELECT count(*) FROM recipient_history"), 0);
}

void EmaildStorageTest::signaturesFollowVerifiedIdentities() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  auto profile = binding();
  const auto other = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const ProfileScope second{other.profileId, other.bindingReceipt, 1};
  const auto primary = Identity::make(u"sender", u"me@example.test", {}, true).value();
  const auto alias = Identity::make(u"sender", u"alias@example.test").value();
  const auto database = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(other).ok());
  QVERIFY(storage.replaceIdentities(scope, {primary, alias}, true).ok());
  QVERIFY(storage.replaceIdentities(second, {alias}, true).ok());
  QVERIFY(storage.setDefaultIdentity(scope, alias.id).ok());
  storage.close();
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP TABLE identity_signatures;
DROP TABLE draft_signature_ranges;
INSERT INTO sending_identities VALUES('legacy','Work','alias@example.test','Legacy');
PRAGMA user_version=19;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto migrated = storage.readIdentities(scope);
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(migrated.defaultId, alias.id);
  QVERIFY(migrated.signatures.isEmpty());
  QCOMPARE(scalar(database, "SELECT count(*) FROM sending_identities WHERE signature='Legacy'"), 1);

  QVariantMap signature{{"text", QStringLiteral("Alex ☕\nStudio\tEast")},
                        {"newMessages", true}, {"replies", false},
                        {"placement", QStringLiteral("beforeQuote")}};
  QVERIFY(!storage.setSignature(scope, id(), signature).ok());
  QVERIFY(storage.setSignature(scope, alias.id, signature).ok());
  for (const auto &invalid : {QString(4097, u'a'), QString(1, QChar(0xd800)),
                              QStringLiteral("\n\t"), QStringLiteral("x\ry")}) {
    auto fields = signature;
    fields["text"] = invalid;
    QVERIFY(!storage.setSignature(scope, alias.id, fields).ok());
  }
  auto fields = signature;
  fields["placement"] = QStringLiteral("unknown");
  QVERIFY(!storage.setSignature(scope, alias.id, fields).ok());
  fields = signature;
  fields["address"] = primary.address;
  QVERIFY(!storage.setSignature(scope, alias.id, fields).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto restored = storage.readIdentities(scope);
  QCOMPARE(restored.signatures.size(), 1);
  QCOMPARE(restored.signatures.value(alias.id), signature);
  QVERIFY(storage.readIdentities(second).signatures.isEmpty());
  QVERIFY(storage.replaceIdentities(scope, {}, false).ok());
  QVERIFY(storage.readIdentities(scope).signatures.isEmpty());
  QVERIFY(!storage.setSignature(scope, alias.id, signature).ok());
  QVERIFY(storage.replaceIdentities(scope, {alias, primary}, true).ok());
  QCOMPARE(storage.readIdentities(scope).signatures.value(alias.id), signature);

  // A failed refresh must preserve both the address and its local signature.
  QVERIFY(createLegacyDatabase(database, R"SQL(
CREATE TRIGGER reject_prune BEFORE DELETE ON identity_signatures
BEGIN SELECT RAISE(ABORT,'fixture'); END;
)SQL"));
  QVERIFY(!storage.replaceIdentities(scope, {primary}, true).ok());
  QCOMPARE(storage.readIdentities(scope).signatures.value(alias.id), signature);
  QVERIFY(createLegacyDatabase(database, "DROP TRIGGER reject_prune"));
  QVERIFY(storage.replaceIdentities(scope, {primary}, true).ok());
  QVERIFY(storage.replaceIdentities(scope, {primary, alias}, true).ok());
  QVERIFY(storage.readIdentities(scope).signatures.isEmpty());
  QVERIFY(storage.setSignature(scope, primary.id, signature).ok());
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  profile.bindingReceipt = id();
  profile.bindingGeneration = 3;
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope fresh{profile.profileId, profile.bindingReceipt, 3};
  QVERIFY(!storage.setSignature(scope, primary.id, signature).ok());
  QVERIFY(!storage.setSignature(fresh, primary.id, signature).ok());
  QVERIFY(storage.replaceIdentities(fresh, {primary}, true).ok());
  QVERIFY(storage.readIdentities(fresh).signatures.isEmpty());

  // User-written text alone prevents automatic removal of this other profile.
  QVERIFY(storage.setSignature(second, alias.id, signature).ok());
  QVERIFY(storage.prepareProfilePause(second.profileId, second.bindingReceipt, 2).ok());
  const auto retired = storage.retireProfile(second.profileId, second.bindingReceipt, 2, u"remove-empty");
  QVERIFY(retired.ok() && !retired.removed);
  QCOMPARE(retired.storedItems, 1ULL);
}

void EmaildStorageTest::formattingFollowsDraftRevisions() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto db = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id(), .plainBody = QStringLiteral("🌻 Hello"), .interrupted = true};
  QCOMPARE(storage.saveDraft(scope, draft).revision, 1ULL);
  storage.close();
  QVERIFY(createLegacyDatabase(db, R"SQL(
ALTER TABLE drafts DROP COLUMN formatting;
ALTER TABLE draft_revisions DROP COLUMN formatting;
PRAGMA user_version=26;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto initial = storage.readDraft(scope, draft.draftId);
  QVERIFY(initial.ok() && initial.draft.formatting.isEmpty());
  QCOMPARE(initial.draft.plainBody, draft.plainBody);
  QCOMPARE(initial.draft.revision, 1ULL);
  QCOMPARE(userVersion(db), int(emailStorageSchemaVersion));

  draft.revision = 1;
  draft.formatting = QStringLiteral("[[3,6,1]]");
  QCOMPARE(storage.saveDraft(scope, draft).error, StorageError::InvalidValue);
  draft.formatting = QStringLiteral("[[3,5,7]]");
  QCOMPARE(storage.saveDraft(scope, draft).revision, 2ULL);
  const auto stale = draft;
  storage.close();
  QVERIFY(storage.open().ok());
  const auto saved = storage.readDraft(scope, draft.draftId);
  QVERIFY(saved.ok() && saved.draft.interrupted);
  QCOMPARE(saved.draft.formatting, draft.formatting);
  QCOMPARE(saved.draft.plainBody, draft.plainBody);
  const auto list = storage.listDrafts(scope, 0, 50);
  QCOMPARE(list.drafts.size(), 1);
  QVERIFY(list.drafts.first().formatting.isEmpty());
  draft.revision = 2;
  draft.formatting.clear();
  QCOMPARE(storage.saveDraft(scope, draft).revision, 3ULL);
  QCOMPARE(storage.saveDraft(scope, stale).error, StorageError::Conflict);
  const auto plain = storage.readDraft(scope, draft.draftId);
  QVERIFY(plain.ok() && plain.draft.formatting.isEmpty());
  QCOMPARE(scalar(db, "SELECT count(*) FROM draft_revisions WHERE formatting=''"), 2);
  QCOMPARE(scalar(db, "SELECT count(*) FROM draft_revisions WHERE revision=2 "
                      "AND formatting='[[3,5,7]]'"), 1);
}

void EmaildStorageTest::signatureRangesFollowDraftRevisions() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  const auto sender = Identity::make(u"sender", u"me@example.test").value();
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  const QVariantMap range{{"start", 2}, {"length", 10}, {"quote", 2}};
  LocalDraft draft{.draftId = id(), .plainBody = QStringLiteral("🌻\n\n-- \nAlex\n\n> Hello"),
                   .interrupted = true, .signatureRange = range};
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  draft.identityId = sender.id;
  draft.identitySpecified = true;
  draft.signatureRange["length"] = 2000;
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  draft.signatureRange = range;
  QCOMPARE(storage.saveDraft(scope, draft).revision, 1ULL);
  storage.close();
  QVERIFY(storage.open().ok());
  const auto saved = storage.readDraft(scope, draft.draftId);
  QVERIFY(saved.ok() && saved.draft.interrupted);
  QCOMPARE(saved.draft.signatureRange, range);
  QCOMPARE(saved.draft.plainBody, draft.plainBody);
  const auto list = storage.listDrafts(scope, 0, 50);
  QCOMPARE(list.drafts.size(), 1);
  QVERIFY(list.drafts.first().signatureRange.isEmpty());

  draft.signatureRange.clear();
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.signatureRange, range);
  draft.revision = 1;
  QCOMPARE(storage.saveDraft(scope, draft).revision, 2ULL);
  QVERIFY(storage.readDraft(scope, draft.draftId).draft.signatureRange.isEmpty());
  draft.revision = 2;
  draft.signatureRange = range;
  QCOMPARE(storage.saveDraft(scope, draft).revision, 3ULL);
  QVERIFY(createLegacyDatabase(database, "UPDATE draft_signature_ranges SET block_start=4"));
  const auto recovered = storage.readDraft(scope, draft.draftId);
  QVERIFY(recovered.ok() && recovered.draft.signatureRange.isEmpty());
  QCOMPARE(recovered.draft.plainBody, draft.plainBody);
  QVERIFY(storage.discardDraft(scope, draft.draftId, 3).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_signature_ranges"), 0);
}

void EmaildStorageTest::migratesDraftsWithoutGuessingSenders() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id(), .plainBody = QStringLiteral("In progress"),
                   .interrupted = true, .inReplyTo = QStringLiteral("<parent@example.test>"),
                   .references = QStringLiteral("<parent@example.test>")};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  storage.close();
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP TABLE sender_settings;
DROP TABLE verified_senders;
DROP TABLE draft_senders;
INSERT INTO sending_identities VALUES('legacy','Account','legacy@example.test','Keep this');
PRAGMA user_version=11;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto old = storage.readDraft(scope, draft.draftId);
  QVERIFY(old.ok() && old.draft.interrupted && old.draft.identityId.isEmpty());
  QCOMPARE(old.draft.inReplyTo, draft.inReplyTo);
  QVERIFY(!storage.readIdentities(scope).available);
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  const auto first = Identity::make(u"jmap-id", u"studio@example.test").value();
  const auto replacement = Identity::make(u"jmap-id", u"other@example.test").value();
  QVERIFY(storage.replaceIdentities(scope, {first}, true).ok());
  QVERIFY(storage.setDefaultIdentity(scope, first.id).ok());
  QVERIFY(storage.readDraft(scope, draft.draftId).draft.identityId.isEmpty());
  draft.identitySpecified = true;
  draft.revision = 1;
  draft.identityId = replacement.id;
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.revision, quint64(1));
  draft.identityId = first.id;
  draft.identityAddress = QStringLiteral("forged@example.test");
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto stored = storage.readDraft(scope, draft.draftId);
  QVERIFY(stored.ok() && stored.draft.identitySpecified);
  QCOMPARE(stored.draft.identityId, first.id);
  QCOMPARE(stored.draft.identityAddress, first.address);
  const auto list = storage.listDrafts(scope, 0, 10);
  QVERIFY(list.ok() && list.drafts.size() == 1);
  QVERIFY(list.drafts.first().identityAddress.isEmpty() && list.drafts.first().identityId.isEmpty());
  QVERIFY(storage.replaceIdentities(scope, {replacement}, true).ok());
  draft.revision = 2;
  draft.plainBody = QStringLiteral("More edits");
  QVERIFY(storage.saveDraft(scope, draft).ok());
  draft.revision = 3;
  draft.identitySpecified = false;
  draft.identityId.clear();
  QVERIFY(storage.saveDraft(scope, draft).ok());
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.identityAddress, first.address);
  draft.revision = 4;
  draft.identitySpecified = true;
  QVERIFY(!storage.saveDraft(scope, draft).ok());
  draft.identityId = replacement.id;
  QVERIFY(storage.saveDraft(scope, draft).ok());
  QCOMPARE(storage.readDraft(scope, draft.draftId).draft.identityAddress, replacement.address);
  QVERIFY(storage.discardDraft(scope, draft.draftId, 5).ok());
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_senders"), qint64(0));
  QCOMPARE(scalar(database, "SELECT count(*) FROM sending_identities WHERE signature='Keep this'"), qint64(1));
}

void EmaildStorageTest::interruptedDraftRecovery() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const auto first = Identity::make(u"gmail", u"me@example.test").value();
  const auto second = Identity::make(u"gmail", u"alias@example.test").value();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  LocalDraft draft{.draftId = id(), .plainBody = QStringLiteral("Keep this"),
                   .interrupted = true,
                   .inReplyTo = QStringLiteral("<parent@example.test>"),
                   .references = QStringLiteral("<root@example.test> <parent@example.test>"),
                   .identityId = first.id, .identitySpecified = true};
  const auto attachmentId = id();
  draft.attachments = QVector<DraftAttachment>{
      {attachmentId, QStringLiteral("original.txt"), QByteArray("Keep this file")}};
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.replaceIdentities(scope, {first, second}, true).ok());
  }
  // Exit abruptly after one complete autosave, during an edit, then during
  // discard. Neither incomplete transaction may replace the complete save.
  for (int stage = 0; stage < 3; ++stage) {
    const pid_t child = ::fork();
    QVERIFY(child >= 0);
    if (!child) {
      EmailStorage storage(root, [stage](QStringView point) {
        if ((stage == 1 && point == u"draft-before-commit") ||
            (stage == 2 && point == u"discard-before-commit"))
          ::_exit(73);
        return false;
      });
      if (!storage.open().ok())
        ::_exit(1);
      if (stage == 0 && storage.saveDraft(scope, draft).ok())
        ::_exit(73);
      if (stage == 1) {
        draft.revision = 1;
        draft.plainBody = QStringLiteral("Interrupted update");
        draft.identityId = second.id;
        draft.interrupted = false;
        draft.attachments = QVector<DraftAttachment>{
            {id(), QStringLiteral("new.txt"), QByteArray("Lost change")}};
        static_cast<void>(storage.saveDraft(scope, draft));
      }
      if (stage == 2)
        static_cast<void>(storage.discardDraft(scope, draft.draftId, 1));
      ::_exit(2);
    }
    int status = 0;
    QCOMPARE(::waitpid(child, &status, 0), child);
    QVERIFY(WIFEXITED(status));
    QCOMPARE(WEXITSTATUS(status), 73);
    EmailStorage recovered(root);
    QVERIFY(recovered.open().ok());
    const auto result = recovered.readDraft(scope, draft.draftId);
    QVERIFY(result.ok());
    QCOMPARE(result.draft.revision, quint64(1));
    QCOMPARE(result.draft.plainBody, draft.plainBody);
    QCOMPARE(result.draft.inReplyTo, draft.inReplyTo);
    QCOMPARE(result.draft.references, draft.references);
    QCOMPARE(result.draft.identityId, first.id);
    QCOMPARE(result.draft.identityAddress, first.address);
    QVERIFY(result.draft.interrupted);
    QVERIFY(result.draft.attachments && result.draft.attachments->size() == 1);
    QCOMPARE(result.draft.attachments->first().id, attachmentId);
    QCOMPARE(result.draft.attachments->first().data.value(), QByteArray("Keep this file"));
  }
}

void EmaildStorageTest::draftOutboxQuiescenceRetention() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profile = binding();
  const auto draftId = id();
  const auto outboxId = id();
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto first = storage.saveDraft(profile.profileId, draftId, 0,
                                         u"First subject", u"First body");
    QVERIFY(first.ok());
    QCOMPARE(first.revision, quint64(1));
    const auto second = storage.saveDraft(profile.profileId, draftId, 1,
                                          u"Second subject", u"Second body");
    QVERIFY(second.ok());
    QCOMPARE(second.revision, quint64(2));
    QCOMPARE(storage.saveDraft(profile.profileId, draftId, 1, u"stale", u"stale")
                 .error,
             StorageError::Conflict);
    QVERIFY(storage.queueOutbox(profile.profileId, outboxId, draftId,
                                profile.bindingReceipt)
                .ok());
    QVERIFY(storage.addPendingMutation(profile.profileId, id(), u"mark-read")
                .ok());
    const auto disableRequest = id();
    const auto prepared = storage.prepareDisable(disableRequest, 41);
    QVERIFY2(prepared.ok(), qPrintable(prepared.detail));
    QVERIFY(prepared.safeToStop);
    QCOMPARE(prepared.dirtyDrafts, quint64(1));
    QCOMPARE(prepared.queuedOutbox, quint64(1));
    QCOMPARE(prepared.unknownOutbox, quint64(0));
    QCOMPARE(prepared.pendingMutations, quint64(1));
  }
  EmailStorage reopened(root);
  QVERIFY(reopened.open().ok());
  const auto snapshot = reopened.snapshot();
  QVERIFY(snapshot.quiesced);
  QCOMPARE(snapshot.quiesceGeneration, quint64(41));
  QVERIFY(EmailStorage::validOpaqueId(snapshot.quiesceRequestId));
  QCOMPARE(snapshot.profiles.size(), 1);
  QCOMPARE(snapshot.profiles.front().dirtyDrafts, quint64(1));
  QCOMPARE(snapshot.profiles.front().queuedOutbox, quint64(1));
  QCOMPARE(snapshot.profiles.front().pendingMutations, quint64(1));
  QCOMPARE(reopened.cancelDisable(id(), 41).error, StorageError::Conflict);
  QCOMPARE(reopened.cancelDisable(snapshot.quiesceRequestId, 40).error,
           StorageError::Conflict);
  QVERIFY(reopened.cancelDisable(snapshot.quiesceRequestId, 41).ok());
  QVERIFY(!reopened.snapshot().quiesced);

  const auto database = root + QStringLiteral("/profiles/") + profile.profileId +
                        QStringLiteral("/mail.sqlite");
  QCOMPARE(scalar(database, "SELECT count(*) FROM draft_revisions"), qint64(2));
  QCOMPARE(scalar(database, "SELECT count(*) FROM outbox"), qint64(1));
}

void EmaildStorageTest::profilePauseRequiresExactReceipt() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto draft = id();
  QVERIFY(storage.saveDraft(profile.profileId, draft, 0, u"subject", u"body").ok());
  QVERIFY(storage.queueOutbox(profile.profileId, id(), draft,
                              profile.bindingReceipt)
              .ok());
  QCOMPARE(storage.prepareProfilePause(profile.profileId, id(), 7).error,
           StorageError::Conflict);
  const auto prepared = storage.prepareProfilePause(
      profile.profileId, profile.bindingReceipt, 7);
  QVERIFY(prepared.ok());
  QCOMPARE(prepared.dirtyDrafts, quint64(1));
  QCOMPARE(prepared.queuedOutbox, quint64(1));
  QVERIFY(prepared.safeToStop);
  const auto replay = storage.prepareProfilePause(
      profile.profileId, profile.bindingReceipt, 7);
  QVERIFY(replay.ok());
  QCOMPARE(storage.prepareProfilePause(profile.profileId,
                                        profile.bindingReceipt, 8)
               .error,
           StorageError::Conflict);
}

void EmaildStorageTest::profilePauseBlocksNewLocalWork() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto draft = id();
  const auto outbox = id();
  QVERIFY(storage.saveDraft(profile.profileId, draft, 0, u"subject", u"body")
              .ok());
  QVERIFY(storage.queueOutbox(profile.profileId, outbox, draft,
                              profile.bindingReceipt)
              .ok());
  QVERIFY(storage.addPendingMutation(profile.profileId, id(), u"mark-read")
              .ok());
  const auto paused = storage.prepareProfilePause(
      profile.profileId, profile.bindingReceipt, 9);
  QVERIFY2(paused.ok(), qPrintable(paused.detail));
  QVERIFY(paused.safeToStop);

  const auto blockedDraft =
      storage.saveDraft(profile.profileId, id(), 0, u"blocked", u"blocked");
  QCOMPARE(blockedDraft.error, StorageError::Conflict);
  QCOMPARE(blockedDraft.detail, QStringLiteral("profile-not-active"));
  const auto blockedOutbox = storage.queueOutbox(
      profile.profileId, id(), draft, profile.bindingReceipt);
  QCOMPARE(blockedOutbox.error, StorageError::Conflict);
  QCOMPARE(blockedOutbox.detail, QStringLiteral("profile-not-active"));
  const auto blockedState =
      storage.setOutboxState(profile.profileId, outbox, u"complete");
  QCOMPARE(blockedState.error, StorageError::Conflict);
  QCOMPARE(blockedState.detail, QStringLiteral("profile-not-active"));
  const auto blockedMutation =
      storage.addPendingMutation(profile.profileId, id(), u"mark-read");
  QCOMPARE(blockedMutation.error, StorageError::Conflict);
  QCOMPARE(blockedMutation.detail, QStringLiteral("profile-not-active"));

  auto resumed = profile;
  resumed.bindingReceipt = id();
  resumed.bindingGeneration = 2;
  QVERIFY(storage.reconcileProfile(resumed).ok());
  QVERIFY(storage.saveDraft(resumed.profileId, id(), 0, u"resumed", u"body")
              .ok());
}

void EmaildStorageTest::migratesCatalogAndProfileWithoutLosingWork() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profiles = root + QStringLiteral("/profiles");
  const auto profile = binding();
  const auto profileRoot = profiles + u'/' + profile.profileId;
  QVERIFY(QDir().mkpath(profileRoot + QStringLiteral("/content")));
  QVERIFY(QDir().mkpath(profileRoot + QStringLiteral("/attachments")));
  QVERIFY(QDir().mkpath(profileRoot + QStringLiteral("/recovery")));
  for (const auto &path : {root, profiles, profileRoot,
                           profileRoot + QStringLiteral("/content"),
                           profileRoot + QStringLiteral("/attachments"),
                           profileRoot + QStringLiteral("/recovery")})
    QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner |
                                           QFileDevice::WriteOwner |
                                           QFileDevice::ExeOwner));

  const auto catalogSql = QString::fromLatin1(R"SQL(
CREATE TABLE engine_state(singleton INTEGER PRIMARY KEY,revision INTEGER NOT NULL,quiesced INTEGER NOT NULL,quiesce_generation INTEGER NOT NULL);
INSERT INTO engine_state VALUES(1,9,0,0);
CREATE TABLE app_preferences(singleton INTEGER PRIMARY KEY,background_enabled INTEGER NOT NULL,remote_images_default INTEGER NOT NULL,notification_preview TEXT NOT NULL);
INSERT INTO app_preferences VALUES(1,1,0,'sender');
CREATE TABLE profiles(profile_id TEXT PRIMARY KEY,account_id TEXT NOT NULL,connection_id TEXT NOT NULL,provider_id TEXT NOT NULL,display_name TEXT NOT NULL,adapter_kind TEXT NOT NULL,binding_receipt TEXT NOT NULL,binding_generation INTEGER NOT NULL,consumer_enabled INTEGER NOT NULL,background_enabled INTEGER NOT NULL,UNIQUE(account_id,connection_id));
INSERT INTO profiles VALUES('%1','%2','%3','fixture','Legacy','imap-smtp','%4',4,1,1);
PRAGMA user_version=1;
)SQL")
                              .arg(profile.profileId, profile.accountId,
                                   profile.serviceConnectionId,
                                   profile.bindingReceipt)
                              .toUtf8();
  QVERIFY(createLegacyDatabase(root + QStringLiteral("/catalog.sqlite"),
                               catalogSql));
  const auto draftId = id();
  const auto outboxId = id();
  const auto profileSql = QString::fromLatin1(R"SQL(
CREATE TABLE drafts(draft_id TEXT PRIMARY KEY,revision INTEGER NOT NULL,subject TEXT NOT NULL,plain_body TEXT NOT NULL,dirty INTEGER NOT NULL,updated_utc_ms INTEGER NOT NULL);
CREATE TABLE draft_revisions(draft_id TEXT NOT NULL,revision INTEGER NOT NULL,subject TEXT NOT NULL,plain_body TEXT NOT NULL,updated_utc_ms INTEGER NOT NULL,PRIMARY KEY(draft_id,revision));
CREATE TABLE outbox(outbox_id TEXT PRIMARY KEY,draft_id TEXT NOT NULL,binding_receipt TEXT NOT NULL,state TEXT NOT NULL,created_utc_ms INTEGER NOT NULL,updated_utc_ms INTEGER NOT NULL);
INSERT INTO drafts VALUES('%1',1,'Legacy subject','Legacy body',1,1);
INSERT INTO draft_revisions VALUES('%1',1,'Legacy subject','Legacy body',1);
INSERT INTO outbox VALUES('%2','%1','%3','queued',1,1);
PRAGMA user_version=1;
)SQL")
                              .arg(draftId, outboxId, profile.bindingReceipt)
                              .toUtf8();
  QVERIFY(createLegacyDatabase(profileRoot + QStringLiteral("/mail.sqlite"),
                               profileSql));

  EmailStorage storage(root);
  const auto opened = storage.open();
  QVERIFY2(opened.ok(), qPrintable(opened.detail));
  const auto snapshot = storage.snapshot();
  QCOMPARE(snapshot.revision, quint64(9));
  QCOMPARE(snapshot.profiles.size(), 1);
  QCOMPARE(snapshot.profiles.front().storageHealth,
           ProfileStorageHealth::Ready);
  QCOMPARE(snapshot.profiles.front().dirtyDrafts, quint64(1));
  QCOMPARE(snapshot.profiles.front().queuedOutbox, quint64(1));
  QCOMPARE(snapshot.preferences.messageListDensity,
           QStringLiteral("comfortable"));
  QCOMPARE(snapshot.preferences.readingPane, QStringLiteral("right"));
  QCOMPARE(snapshot.preferences.undoSendSeconds, 10);
  QVERIFY(snapshot.preferences.attachmentReminders);
  QCOMPARE(userVersion(root + QStringLiteral("/catalog.sqlite")), 10);
  QCOMPARE(userVersion(profileRoot + QStringLiteral("/mail.sqlite")), int(emailStorageSchemaVersion));
  QCOMPARE(scalar(profileRoot + QStringLiteral("/mail.sqlite"),
                  "SELECT count(*) FROM pragma_table_info('folders') WHERE "
                  "name IN ('binding_generation','uid_validity','message_count',"
                  "'unread_count','sync_cursor')"),
           qint64(5));
  QCOMPARE(scalar(profileRoot + QStringLiteral("/mail.sqlite"),
                  "SELECT count(*) FROM pragma_table_info('messages') WHERE "
                  "name IN ('binding_generation','imap_uid','mod_sequence',"
                  "'internal_date_utc_ms','rfc_size')"),
           qint64(5));
  QCOMPARE(scalar(profileRoot + QStringLiteral("/mail.sqlite"),
                  "SELECT count(*) FROM pragma_table_info('message_keywords')"),
           qint64(2));
}

void EmaildStorageTest::corruptProfileIsIsolated() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto good = binding();
  const auto bad = binding();
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(good).ok());
    QVERIFY(storage.reconcileProfile(bad).ok());
  }
  const auto badDatabase = root + QStringLiteral("/profiles/") + bad.profileId +
                           QStringLiteral("/mail.sqlite");
  QFile::remove(badDatabase + QStringLiteral("-wal"));
  QFile::remove(badDatabase + QStringLiteral("-shm"));
  QFile file(badDatabase);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(file.write("not a sqlite database"), qint64(21));
  file.close();
  QVERIFY(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner));

  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  const auto snapshot = storage.snapshot();
  QCOMPARE(snapshot.profiles.size(), 2);
  ProfileStorageHealth goodHealth = ProfileStorageHealth::Missing;
  ProfileStorageHealth badHealth = ProfileStorageHealth::Missing;
  for (const auto &profile : snapshot.profiles) {
    if (profile.binding.profileId == good.profileId)
      goodHealth = profile.storageHealth;
    if (profile.binding.profileId == bad.profileId)
      badHealth = profile.storageHealth;
  }
  QCOMPARE(goodHealth, ProfileStorageHealth::Ready);
  QCOMPARE(badHealth, ProfileStorageHealth::Corrupt);
  QVERIFY(storage.saveDraft(good.profileId, id(), 0, u"safe", u"safe").ok());
  QCOMPARE(storage.saveDraft(bad.profileId, id(), 0, u"bad", u"bad").error,
           StorageError::ProfileUnavailable);
}

void EmaildStorageTest::committedWalSurvivesAbruptProcessExit() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto sender = Identity::make(u"smtp", u"me@example.test").value();
  const LocalDraft draft{.draftId = id(), .to = QStringLiteral("test@example.test"),
                         .subject = QStringLiteral("crash subject"),
                         .plainBody = QStringLiteral("crash body"),
                         .identityId = sender.id, .identitySpecified = true};
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.replaceIdentities(scope, {sender}, true).ok());
  }

  const pid_t child = ::fork();
  QVERIFY(child >= 0);
  if (child == 0) {
    EmailStorage storage(root);
    if (!storage.open().ok() || !storage.saveDraft(scope, draft).ok() ||
        storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId.isEmpty())
      ::_exit(91);
    ::_exit(0);
  }
  int status = 0;
  QCOMPARE(::waitpid(child, &status, 0), child);
  QVERIFY(WIFEXITED(status));
  QCOMPARE(WEXITSTATUS(status), 0);

  EmailStorage reopened(root);
  QVERIFY(reopened.open().ok());
  const auto snapshot = reopened.snapshot();
  QCOMPARE(snapshot.profiles.size(), 1);
  QCOMPARE(snapshot.profiles.front().dirtyDrafts, quint64(1));
  QCOMPARE(snapshot.profiles.front().queuedOutbox, quint64(1));
  const auto recovered = reopened.listOutbox(scope, 0);
  QCOMPARE(recovered.entries.size(), 1);
  const auto outboxId = recovered.entries.first().outboxId;
  QCOMPARE(reopened.queueDraft(scope, {draft.draftId, 1}).entry.outboxId, outboxId);
  QVERIFY(reopened.cancelOutbox(scope, outboxId).ok());
  QCOMPARE(reopened.readDraft(scope, draft.draftId).draft.plainBody, draft.plainBody);
}

void EmaildStorageTest::rejectsUnsafeRootAndFutureCatalog() {
  QTemporaryDir temporary;
  const auto target = temporary.filePath(QStringLiteral("target"));
  QVERIFY(QDir().mkpath(target));
  const auto link = temporary.filePath(QStringLiteral("link"));
  QVERIFY(QFile::link(target, link));
  EmailStorage unsafe(link);
  QCOMPARE(unsafe.open().error, StorageError::UnsafeLocation);

  const auto future = temporary.filePath(QStringLiteral("future"));
  QVERIFY(QDir().mkpath(future));
  QVERIFY(QFile::setPermissions(future, QFileDevice::ReadOwner |
                                           QFileDevice::WriteOwner |
                                           QFileDevice::ExeOwner));
  QVERIFY(createLegacyDatabase(future + QStringLiteral("/catalog.sqlite"),
                               "PRAGMA user_version=99;"));
  EmailStorage futureStorage(future);
  QCOMPARE(futureStorage.open().error, StorageError::UnsupportedCatalog);
}

void EmaildStorageTest::serviceSnapshotAndDisableContract() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto draft = id();
  QVERIFY(storage.saveDraft(profile.profileId, draft, 0, u"subject", u"body").ok());
  QVERIFY(storage.queueOutbox(profile.profileId, id(), draft,
                              profile.bindingReceipt)
              .ok());
  EmailEngineService service(storage);
  QSignalSpy changed(&service, &EmailEngineService::SnapshotChanged);
  const auto snapshot = service.GetSnapshot();
  QCOMPARE(snapshot.value(QStringLiteral("version")).toUInt(), quint32(1));
  QCOMPARE(snapshot.value(QStringLiteral("mailState")).toString(),
           QStringLiteral("not-synchronized"));
  QCOMPARE(snapshot.value(QStringLiteral("profiles")).toList().size(), 1);
  const auto preferences = snapshot.value(QStringLiteral("preferences")).toMap();
  QCOMPARE(preferences.value(QStringLiteral("messageListDensity")).toString(),
           QStringLiteral("comfortable"));
  QCOMPARE(preferences.value(QStringLiteral("readingPane")).toString(),
           QStringLiteral("right"));
  QCOMPARE(preferences.value(QStringLiteral("undoSendSeconds")).typeId(), QMetaType::Int);
  QCOMPARE(preferences.value(QStringLiteral("undoSendSeconds")).toInt(), 10);
  QCOMPARE(preferences.value(QStringLiteral("attachmentReminders")).typeId(), QMetaType::Bool);
  QVERIFY(preferences.value(QStringLiteral("attachmentReminders")).toBool());

  const auto request = id();
  const auto prepared = service.PrepareDisable(request, 73);
  QCOMPARE(prepared.size(), 8);
  QCOMPARE(prepared.value(QStringLiteral("version")).toUInt(), quint32(1));
  QCOMPARE(prepared.value(QStringLiteral("requestId")).toString(), request);
  QCOMPARE(prepared.value(QStringLiteral("componentGeneration")).toULongLong(),
           qulonglong(73));
  QCOMPARE(prepared.value(QStringLiteral("state")).toString(),
           QStringLiteral("prepared"));
  QVERIFY(prepared.value(QStringLiteral("safeToDisable")).toBool());
  QVERIFY(prepared.value(QStringLiteral("draftsRetained")).toBool());
  QVERIFY(prepared.value(QStringLiteral("outboxRetained")).toBool());
  QCOMPARE(prepared.value(QStringLiteral("unknownSubmissionCount")).toULongLong(),
           qulonglong(0));
  QCOMPARE(changed.size(), 1);
  QVERIFY(service.CancelDisable(id(), 73).isEmpty());
  QVERIFY(storage.snapshot().quiesced);
  const auto cancelled = service.CancelDisable(request, 73);
  QCOMPARE(cancelled.size(), 4);
  QCOMPARE(cancelled.value(QStringLiteral("componentGeneration")).toULongLong(),
           qulonglong(73));
  QCOMPARE(cancelled.value(QStringLiteral("state")).toString(),
           QStringLiteral("cancelled"));
  QCOMPARE(changed.size(), 2);
}

void EmaildStorageTest::reconciliationContractIsClosedAndRevisioned() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  EmailEngineService service(storage);
  const auto value = binding();
  const QVariantMap projection{
      {QStringLiteral("version"), QVariant::fromValue<quint32>(1)},
      {QStringLiteral("profileId"), value.profileId},
      {QStringLiteral("accountId"), value.accountId},
      {QStringLiteral("serviceConnectionId"), value.serviceConnectionId},
      {QStringLiteral("providerId"), value.providerId},
      {QStringLiteral("displayName"), value.displayName},
      {QStringLiteral("adapterKind"), value.adapterKind},
      {QStringLiteral("bindingReceipt"), value.bindingReceipt},
      {QStringLiteral("generation"),
       QVariant::fromValue<qulonglong>(value.bindingGeneration)},
      {QStringLiteral("activationState"), value.activationState},
      {QStringLiteral("backgroundEnabled"), value.backgroundEnabled},
      {QStringLiteral("allowedResourceIds"), QStringList{}},
      {QStringLiteral("sendingIdentityIds"), QStringList{}},
  };
  const auto requestId = id();
  const auto ack = service.ReconcileProfile(requestId, projection);
  QCOMPARE(ack.size(), 6);
  QCOMPARE(ack.value(QStringLiteral("version")).metaType().id(),
           QMetaType::UInt);
  QCOMPARE(ack.value(QStringLiteral("requestId")).toString(), requestId);
  QCOMPARE(ack.value(QStringLiteral("profileId")).toString(), value.profileId);
  QCOMPARE(ack.value(QStringLiteral("bindingReceipt")).toString(),
           value.bindingReceipt);
  QCOMPARE(ack.value(QStringLiteral("generation")).toULongLong(),
           value.bindingGeneration);
  QCOMPARE(ack.value(QStringLiteral("state")).toString(),
           QStringLiteral("reconciled"));

  const auto projectedProfile = service.GetSnapshot()
                                    .value(QStringLiteral("profiles"))
                                    .toList()
                                    .front()
                                    .toMap();
  QCOMPARE(projectedProfile.value(QStringLiteral("providerId")).toString(),
           value.providerId);
  QCOMPARE(projectedProfile.value(QStringLiteral("displayName")).toString(),
           value.displayName);
  QCOMPARE(projectedProfile.value(QStringLiteral("activationState")).toString(),
           QStringLiteral("active"));

  auto extra = projection;
  extra.insert(QStringLiteral("credentialGeneration"), id());
  QVERIFY(service.ReconcileProfile(id(), extra).isEmpty());
  auto invalidAdapter = projection;
  invalidAdapter[QStringLiteral("adapterKind")] =
      QStringLiteral("proton-bridge");
  QVERIFY(service.ReconcileProfile(id(), invalidAdapter).isEmpty());
  QCOMPARE(storage.snapshot().profiles.size(), 1);

  const auto revision = storage.snapshot().revision;
  QSignalSpy authorityChanged(&service, &EmailEngineService::AuthorityChanged);
  QSignalSpy snapshotChanged(&service, &EmailEngineService::SnapshotChanged);
  service.setAuthorityAvailable(false);
  QCOMPARE(authorityChanged.size(), 1);
  QVERIFY(!service.authorityAvailable());
  auto preferences = storage.snapshot().preferences;
  preferences.readingPane = QStringLiteral("hidden");
  QCOMPARE(service.SetPreferences(id(), revision,
                                  preferencesToVariantMap(preferences)),
           qulonglong(0));
  const auto second = binding();
  auto blockedProjection = projection;
  blockedProjection[QStringLiteral("profileId")] = second.profileId;
  blockedProjection[QStringLiteral("accountId")] = second.accountId;
  blockedProjection[QStringLiteral("serviceConnectionId")] =
      second.serviceConnectionId;
  blockedProjection[QStringLiteral("bindingReceipt")] = second.bindingReceipt;
  QVERIFY(service.ReconcileProfile(id(), blockedProjection).isEmpty());
  QCOMPARE(storage.snapshot().revision, revision);
  QCOMPARE(storage.snapshot().profiles.size(), 1);

  const auto bootstrapRequest = id();
  const auto bootstrapPrepared = service.PrepareDisable(bootstrapRequest, 333);
  QCOMPARE(bootstrapPrepared.value(QStringLiteral("state")).toString(),
           QStringLiteral("prepared"));
  const auto bootstrapCancelled =
      service.CancelDisable(bootstrapRequest, 333);
  QCOMPARE(bootstrapCancelled.value(QStringLiteral("state")).toString(),
           QStringLiteral("cancelled"));
  service.setAuthorityAvailable(true);
  QVERIFY(service.authorityAvailable());
  QCOMPARE(authorityChanged.size(), 2);
  QVERIFY(snapshotChanged.size() >= 3);
}

void EmaildStorageTest::quiescenceBlocksMutationsAndUnknownDisable() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto draft = id();
  const auto outbox = id();
  QVERIFY(storage.saveDraft(profile.profileId, draft, 0, u"subject \U0001f4e8",
                            u"body")
              .ok());
  QVERIFY(storage.queueOutbox(profile.profileId, outbox, draft,
                              profile.bindingReceipt)
              .ok());
  QVERIFY(storage.setOutboxState(profile.profileId, outbox, u"unknown").ok());
  const auto disableRequest = id();
  const auto unsafe = storage.prepareDisable(disableRequest, 90);
  QCOMPARE(unsafe.error, StorageError::Conflict);
  QCOMPARE(unsafe.unknownOutbox, quint64(1));
  QVERIFY(!storage.snapshot().quiesced);

  QVERIFY(storage.setOutboxState(profile.profileId, outbox, u"queued").ok());
  QVERIFY(storage.prepareDisable(disableRequest, 90).ok());
  auto preferences = storage.snapshot().preferences;
  preferences.readingPane = QStringLiteral("hidden");
  QCOMPARE(storage.setPreferences(storage.snapshot().revision, preferences).error,
           StorageError::Conflict);
  QCOMPARE(storage.saveDraft(profile.profileId, id(), 0, u"blocked", u"blocked")
               .error,
           StorageError::Conflict);
  QCOMPARE(storage.reconcileProfile(profile).error, StorageError::Conflict);
  QCOMPARE(storage.addPendingMutation(profile.profileId, id(), u"mark-read")
               .error,
           StorageError::Conflict);
  QCOMPARE(storage.cancelDisable(id(), 90).error, StorageError::Conflict);
  QVERIFY(storage.cancelDisable(disableRequest, 90).ok());
  const auto resumed = storage.snapshot();
  QVERIFY(!resumed.quiesced);
  QCOMPARE(resumed.quiesceGeneration, quint64(0));
}

void EmaildStorageTest::bindingIterationFailureCannotAuthorizeDisable() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto first = binding();
  const auto second = binding();
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(first).ok());
    QVERIFY(storage.reconcileProfile(second).ok());
  }

  {
    EmailStorage storage(root, [](QStringView point) {
      return point == u"read-bindings-after-row";
    });
    QVERIFY(storage.open().ok());
    EmailEngineService service(storage);
    QVERIFY(service.GetSnapshot().isEmpty());
    const auto failed = storage.prepareDisable(id(), 91);
    QCOMPARE(failed.error, StorageError::StorageFailure);
    QCOMPARE(failed.detail,
             QStringLiteral("profile-binding-enumeration-failed"));
    QVERIFY(!failed.safeToStop);
    QCOMPARE(failed.profileCount, quint64(0));
  }

  EmailStorage reopened(root);
  QVERIFY(reopened.open().ok());
  const auto snapshot = reopened.snapshot();
  QVERIFY(!snapshot.quiesced);
  QCOMPARE(snapshot.profiles.size(), 2);
}

void EmaildStorageTest::missingPreferenceRowDoesNotAcknowledgeSave() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  EmailEngineService service(storage);
  const auto snapshot = storage.snapshot();
  auto changed = snapshot.preferences;
  changed.readingPane = QStringLiteral("hidden");
  QVERIFY(createLegacyDatabase(root + QStringLiteral("/catalog.sqlite"),
                               "DELETE FROM app_preferences"));
  QCOMPARE(storage.setPreferences(snapshot.revision, changed).error,
           StorageError::StorageFailure);
  QCOMPARE(storage.setPreferences(snapshot.revision, snapshot.preferences).error,
           StorageError::StorageFailure);
  QVERIFY(service.GetSnapshot().isEmpty());
}

void EmaildStorageTest::reconciliationPreservesUnavailableStore() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.saveDraft(profile.profileId, id(), 0, u"Recovered", u"Body").ok());
  const auto revision = storage.snapshot().revision;
  const auto database = root + QStringLiteral("/profiles/") + profile.profileId +
                        QStringLiteral("/mail.sqlite");
  const auto backup = database + QStringLiteral(".backup");
  QVERIFY(QFile::rename(database, backup));
  QCOMPARE(storage.reconcileProfile(profile).error,
           StorageError::ProfileUnavailable);
  profile.displayName = QStringLiteral("Renamed");
  QCOMPARE(storage.reconcileProfile(profile).error,
           StorageError::ProfileUnavailable);
  QVERIFY(!QFile::exists(database));
  QCOMPARE(storage.snapshot().revision, revision);
  QFile empty(database);
  QVERIFY(empty.open(QIODevice::WriteOnly));
  empty.close();
  QCOMPARE(storage.snapshot().profiles.first().storageHealth,
           ProfileStorageHealth::Corrupt);
  QVERIFY(!storage.prepareDisable(id(), 45).ok());
  QVERIFY(empty.remove());
  QVERIFY(QFile::rename(backup, database));
  QVERIFY(storage.reconcileProfile(profile).ok());
  QCOMPARE(storage.snapshot().profiles.first().dirtyDrafts, quint64(1));
}

void EmaildStorageTest::reconciliationRespectsProfileIdentityAndPause() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.saveDraft(profile.profileId, id(), 0, u"Local draft", u"Body").ok());
  const auto paused = storage.prepareProfilePause(
      profile.profileId, profile.bindingReceipt, 2);
  QVERIFY(paused.safeToStop);
  // A delayed replay from before the pause cannot restart local work.
  QCOMPARE(storage.reconcileProfile(profile).error, StorageError::Conflict);
  QCOMPARE(storage.saveDraft(profile.profileId, id(), 0, u"Paused", u"Body").error,
           StorageError::Conflict);
  auto otherAccount = binding(profile.profileId);
  otherAccount.bindingGeneration = 3;
  QCOMPARE(storage.reconcileProfile(otherAccount).error, StorageError::Conflict);
  const auto snapshot = storage.snapshot();
  QCOMPARE(snapshot.revision, paused.storageRevision);
  QCOMPARE(snapshot.profiles.first().binding.accountId, profile.accountId);
  QCOMPARE(snapshot.profiles.first().dirtyDrafts, quint64(1));

  // The final paused projection has a new receipt. An older generation
  // remains stale after that projection is saved.
  auto finalized = profile;
  finalized.bindingGeneration = 2;
  finalized.bindingReceipt = id();
  finalized.activationState = QStringLiteral("paused");
  finalized.backgroundEnabled = false;
  QVERIFY(storage.reconcileProfile(finalized).ok());
  QCOMPARE(storage.reconcileProfile(profile).error, StorageError::Conflict);

  auto last = binding();
  last.bindingGeneration = std::numeric_limits<quint32>::max();
  QVERIFY(storage.reconcileProfile(last).ok());
  auto first = last;
  first.bindingGeneration = 1;
  first.bindingReceipt = id();
  QVERIFY(storage.reconcileProfile(first).ok());
  QCOMPARE(storage.reconcileProfile(last).error, StorageError::Conflict);
}

void EmaildStorageTest::emptyProfileRetirementIsReplaySafe() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.prepareProfilePause(profile.profileId,
                                      profile.bindingReceipt, 12)
              .ok());
  EmailEngineService service(storage);
  const auto requestId = id();
  const auto ack = service.RetireProfile(
      requestId, profile.profileId, profile.bindingReceipt, 12,
      QStringLiteral("remove-empty"));
  QCOMPARE(ack.size(), 14);
  QCOMPARE(ack.value(QStringLiteral("version")).metaType().id(),
           QMetaType::UInt);
  QCOMPARE(ack.value(QStringLiteral("requestId")).toString(), requestId);
  QCOMPARE(ack.value(QStringLiteral("profileId")).toString(), profile.profileId);
  QCOMPARE(ack.value(QStringLiteral("bindingReceipt")).toString(),
           profile.bindingReceipt);
  QCOMPARE(ack.value(QStringLiteral("pauseGeneration")).toULongLong(),
           qulonglong(12));
  QCOMPARE(ack.value(QStringLiteral("disposition")).toString(),
           QStringLiteral("remove-empty"));
  QCOMPARE(ack.value(QStringLiteral("state")).toString(),
           QStringLiteral("removed"));
  QVERIFY(ack.value(QStringLiteral("removed")).toBool());
  QCOMPARE(ack.value(QStringLiteral("storedItemCount")).toULongLong(),
           qulonglong(0));
  QCOMPARE(ack.value(QStringLiteral("cacheObjectCount")).toULongLong(),
           qulonglong(0));
  QVERIFY(storage.snapshot().profiles.isEmpty());
  QVERIFY(!QFileInfo::exists(root + QStringLiteral("/profiles/") +
                             profile.profileId));

  const auto replay = service.RetireProfile(
      id(), profile.profileId, profile.bindingReceipt, 12,
      QStringLiteral("remove-empty"));
  QVERIFY(replay.value(QStringLiteral("removed")).toBool());
  QCOMPARE(replay.value(QStringLiteral("state")).toString(),
           QStringLiteral("removed"));

  QCOMPARE(storage.reconcileProfile(profile).error, StorageError::Conflict);
  QVERIFY(storage.snapshot().profiles.isEmpty());

  auto replacement = profile;
  replacement.profileId = id();
  replacement.bindingReceipt = id();
  replacement.bindingGeneration = 2;
  replacement.activationState = QStringLiteral("active");
  replacement.backgroundEnabled = true;
  QVERIFY(storage.reconcileProfile(replacement).ok());
  QCOMPARE(storage.snapshot().profiles.size(), 1);
  QCOMPARE(storage.snapshot().profiles.front().binding.profileId,
           replacement.profileId);
}

void EmaildStorageTest::retirementReceiptsRemainBoundedAcrossChurn() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto catalog = root + QStringLiteral("/catalog.sqlite");
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());

  EmailProfileBinding first;
  EmailProfileBinding latest;
  constexpr quint64 pauseGeneration = 19;
  for (qsizetype index = 0; index < maximumEmailProfiles + 8; ++index) {
    auto profile = binding();
    if (index == 0)
      first = profile;
    latest = profile;
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto paused = storage.prepareProfilePause(
        profile.profileId, profile.bindingReceipt, pauseGeneration);
    QVERIFY2(paused.ok(), qPrintable(paused.detail));
    const auto retired = storage.retireProfile(
        profile.profileId, profile.bindingReceipt, pauseGeneration,
        QStringLiteral("remove-empty"));
    QVERIFY2(retired.ok(), qPrintable(retired.detail));
    QVERIFY(retired.removed);
  }

  QCOMPARE(scalar(catalog, "SELECT count(*) FROM profile_retirements"),
           qint64(maximumEmailProfiles));
  storage.close();
  const auto reopened = storage.open();
  QVERIFY2(reopened.ok(), qPrintable(reopened.detail));

  const auto recentReplay = storage.retireProfile(
      latest.profileId, latest.bindingReceipt, pauseGeneration,
      QStringLiteral("remove-empty"));
  QVERIFY2(recentReplay.ok(), qPrintable(recentReplay.detail));
  QVERIFY(recentReplay.removed);

  const auto expiredReplay = storage.retireProfile(
      first.profileId, first.bindingReceipt, pauseGeneration,
      QStringLiteral("remove-empty"));
  QCOMPARE(expiredReplay.error, StorageError::NotFound);

  auto replacement = binding(first.profileId);
  QVERIFY(storage.reconcileProfile(replacement).ok());
  const auto staleReplay = storage.retireProfile(
      first.profileId, first.bindingReceipt, pauseGeneration,
      QStringLiteral("remove-empty"));
  QCOMPARE(staleReplay.error, StorageError::Conflict);
  QCOMPARE(storage.snapshot().profiles.size(), 1);
  QCOMPARE(storage.snapshot().profiles.front().binding.bindingReceipt,
           replacement.bindingReceipt);

  storage.close();
  QVERIFY(storage.open().ok());
}

void EmaildStorageTest::retirementQuarantineRecoversAcrossCrash() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profile = binding();
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(storage.prepareProfilePause(profile.profileId,
                                        profile.bindingReceipt, 44)
                .ok());
  }

  // A deterministic failure immediately before commit must roll back the SQL
  // transaction and restore the quarantined directory in the same process.
  {
    EmailStorage storage(
        root, [](QStringView point) {
          return point == u"retire-before-commit";
        });
    QVERIFY(storage.open().ok());
    const auto failed = storage.retireProfile(
        profile.profileId, profile.bindingReceipt, 44, u"remove-empty");
    QCOMPARE(failed.error, StorageError::StorageFailure);
    QCOMPARE(storage.snapshot().profiles.size(), 1);
    QCOMPARE(storage.snapshot().profiles.front().storageHealth,
             ProfileStorageHealth::Ready);
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/profiles/") +
                              profile.profileId));
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/profiles/.retiring-") +
                               profile.profileId));
  }

  const auto crashAt = [&](QStringView failpoint, int exitCode) {
    const pid_t child = ::fork();
    QVERIFY(child >= 0);
    if (child == 0) {
      EmailStorage storage(
          root, [failpoint, exitCode](QStringView point) {
            if (point == failpoint)
              ::_exit(exitCode);
            return false;
          });
      if (!storage.open().ok())
        ::_exit(90);
      const auto retired = storage.retireProfile(
          profile.profileId, profile.bindingReceipt, 44, u"remove-empty");
      ::_exit(retired.ok() ? 0 : 91);
    }
    int status = 0;
    QCOMPARE(::waitpid(child, &status, 0), child);
    QVERIFY(WIFEXITED(status));
    QCOMPARE(WEXITSTATUS(status), exitCode);
  };

  // A crash with a live catalog transaction leaves the row authoritative;
  // reopen restores the quarantined profile and SQLite rolls back the row
  // changes.
  crashAt(u"retire-before-commit", 71);
  {
    EmailStorage recovered(root);
    const auto opened = recovered.open();
    QVERIFY2(opened.ok(), qPrintable(opened.detail));
    const auto snapshot = recovered.snapshot();
    QCOMPARE(snapshot.profiles.size(), 1);
    QCOMPARE(snapshot.profiles.front().storageHealth,
             ProfileStorageHealth::Ready);
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/profiles/") +
                              profile.profileId));
  }

  // A crash after catalog commit leaves only cleanup work. Reopen removes the
  // quarantine, preserves the retirement receipt, and exposes no ghost row.
  crashAt(u"retire-during-cleanup", 72);
  {
    EmailStorage recovered(root);
    const auto opened = recovered.open();
    QVERIFY2(opened.ok(), qPrintable(opened.detail));
    QVERIFY(recovered.snapshot().profiles.isEmpty());
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/profiles/") +
                               profile.profileId));
    QVERIFY(!QFileInfo::exists(root + QStringLiteral("/profiles/.retiring-") +
                               profile.profileId));
    const auto replay = recovered.retireProfile(
        profile.profileId, profile.bindingReceipt, 44, u"remove-empty");
    QVERIFY(replay.ok());
    QVERIFY(replay.removed);
  }
}

void EmaildStorageTest::retainedProfileIsHiddenAndReactivatesInPlace() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.saveDraft(profile.profileId, id(), 0, u"Retain me", u"Body")
              .ok());
  QVERIFY(storage.prepareProfilePause(profile.profileId,
                                      profile.bindingReceipt, 19)
              .ok());
  EmailEngineService service(storage);
  const auto retained = service.RetireProfile(
      id(), profile.profileId, profile.bindingReceipt, 19,
      QStringLiteral("remove-empty"));
  QCOMPARE(retained.size(), 14);
  QVERIFY(!retained.value(QStringLiteral("removed")).toBool());
  QCOMPARE(retained.value(QStringLiteral("state")).toString(),
           QStringLiteral("retained"));
  QVERIFY(retained.value(QStringLiteral("storedItemCount")).toULongLong() > 0);
  QCOMPARE(service.GetSnapshot().value(QStringLiteral("profiles")).toList().size(),
           0);
  const auto internal = storage.snapshot();
  QCOMPARE(internal.profiles.size(), 1);
  QCOMPARE(internal.profiles.front().binding.activationState,
           QStringLiteral("off-retained"));
  QCOMPARE(internal.profiles.front().dirtyDrafts, quint64(1));

  // Accounts replays the retained binding on startup with the generation
  // acknowledged by PrepareProfilePause. A subsequent remove must still work.
  profile.bindingGeneration = 19;
  profile.activationState = QStringLiteral("off-retained");
  profile.backgroundEnabled = false;
  storage.close();
  QVERIFY(storage.open().ok());
  auto wrongGeneration = profile;
  wrongGeneration.bindingGeneration = 18;
  QCOMPARE(storage.reconcileProfile(wrongGeneration).error,
           StorageError::Conflict);
  QVERIFY(storage.reconcileProfile(profile).ok());
  // A catalog written by a previous replay might have lost the checkpoint.
  QVERIFY(createLegacyDatabase(storage.rootPath() + QStringLiteral("/catalog.sqlite"),
                               "UPDATE profiles SET pause_generation=0"));
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto replay = storage.retireProfile(
      profile.profileId, profile.bindingReceipt, 19, u"remove-empty");
  QVERIFY2(replay.ok(), qPrintable(replay.detail));
  QVERIFY(!replay.removed);
  QCOMPARE(replay.dirtyDrafts, quint64(1));
  QCOMPARE(storage.retireProfile(
               profile.profileId, profile.bindingReceipt, 18, u"remove-empty")
               .error,
           StorageError::Conflict);

  profile.bindingReceipt = id();
  profile.bindingGeneration = 20;
  profile.activationState = QStringLiteral("active");
  profile.backgroundEnabled = true;
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto active = storage.snapshot();
  QCOMPARE(active.profiles.size(), 1);
  QCOMPARE(active.profiles.front().binding.profileId, profile.profileId);
  QCOMPARE(active.profiles.front().dirtyDrafts, quint64(1));
  QCOMPARE(active.profiles.front().binding.activationState,
           QStringLiteral("active"));
  QCOMPARE(service.GetSnapshot().value(QStringLiteral("profiles")).toList().size(),
           1);
}

void EmaildStorageTest::crashRecoveryFollowsComponentAuthority() {
  EmailStorageSnapshot normal;
  normal.revision = 4;
  const ComponentAuthorityProjection enabled{.available = true,
                                             .enabled = true,
                                             .revision = 11};
  QCOMPARE(decideQuiescenceRecovery(normal, enabled),
           QuiescenceRecoveryAction::Operate);

  auto prepared = normal;
  prepared.quiesced = true;
  prepared.quiesceGeneration = 18;
  const ComponentAuthorityProjection inFlight{.available = true,
                                              .enabled = true,
                                              .revision = 17};
  QCOMPARE(decideQuiescenceRecovery(prepared, inFlight),
           QuiescenceRecoveryAction::ServeQuiesced);
  QCOMPARE(decideQuiescenceRecovery(prepared, inFlight, true),
           QuiescenceRecoveryAction::ResumeAndOperate);
  QCOMPARE(decideQuiescenceRecovery(
               prepared,
               {.available = true, .enabled = false, .revision = 18}),
           QuiescenceRecoveryAction::ExitDisabled);
  QCOMPARE(decideQuiescenceRecovery(
               prepared,
               {.available = true, .enabled = true, .revision = 19}),
           QuiescenceRecoveryAction::ResumeAndOperate);
  QCOMPARE(decideQuiescenceRecovery(prepared, {}),
           QuiescenceRecoveryAction::FailClosed);
}

void EmaildStorageTest::publicPreferenceSurfaceRejectsSecretSentinel() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  EmailEngineService service(storage);
  auto preferences = preferencesToVariantMap(storage.snapshot().preferences);
  const QByteArray sentinel("HSD_EMAILD_SECRET_SENTINEL_b718dc7a");
  preferences.insert(QStringLiteral("password"), QString::fromLatin1(sentinel));
  EmailPreferences parsed;
  QString error;
  QVERIFY(!preferencesFromVariantMap(preferences, parsed, error));
  QCOMPARE(service.SetPreferences(id(), storage.snapshot().revision, preferences),
           qulonglong(0));
  QVERIFY(!allStoredBytes(root).contains(sentinel));
  const auto projected = service.GetSnapshot();
  const auto serialized = QJsonDocument::fromVariant(projected).toJson();
  QVERIFY(!serialized.contains(sentinel));
}

void EmaildStorageTest::arrivalBaselineOnUpgradeAndRestart() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  auto profile = binding();
  const auto inbox = imapFolder();
  const auto database = root + "/profiles/" + profile.profileId + "/mail.sqlite";
  const auto save = [&](EmailStorage &storage, quint64 uid) {
    auto page = imapBatch(inbox.folderId, {imapMessage(uid, u"Delivery")});
    page.firstUid = uid;
    page.endUid = uid + 1;
    return storage.applyImapSync(profile.profileId, profile.bindingReceipt,
                                 profile.bindingGeneration, {inbox}, page);
  };
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QVERIFY(save(storage, 1).ok());
  }
  QVERIFY(createLegacyDatabase(root + "/catalog.sqlite",
      "DROP TABLE smart_mailboxes;"
      "ALTER TABLE app_preferences DROP COLUMN attachment_reminders;"
      "ALTER TABLE app_preferences DROP COLUMN undo_send_seconds;"
      "ALTER TABLE profiles DROP COLUMN conversation_view;"
      "DROP TRIGGER reset_sync_settings; DROP TABLE sync_settings; PRAGMA user_version=4;"));
  QVERIFY(createLegacyDatabase(database, "DROP TABLE recent_arrivals;"
      "ALTER TABLE folders DROP COLUMN arrival_mark; PRAGMA user_version=18;"));
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QCOMPARE(storage.snapshot().profiles.first().syncSettings, SyncSettings{});
    const auto initial = save(storage, 3);
    QVERIFY2(initial.ok(), qPrintable(initial.detail));
    QVERIFY(initial.newMessageIds.isEmpty());
    QCOMPARE(save(storage, 5).newMessageIds.size(), 1);
  }
  EmailStorage reopened(root);
  QVERIFY(reopened.open().ok());
  const auto replay = save(reopened, 5);
  QVERIFY(replay.ok() && replay.newMessageIds.isEmpty());
  QCOMPARE(save(reopened, 7).newMessageIds.size(), 1);
  profile.bindingReceipt = id();
  ++profile.bindingGeneration;
  QVERIFY(reopened.reconcileProfile(profile).ok());
  const auto replaced = save(reopened, 9);
  QVERIFY(replaced.ok() && replaced.newMessageIds.isEmpty());
  QCOMPARE(save(reopened, 11).newMessageIds.size(), 1);
}

void EmaildStorageTest::imapArrivalsCommitOnce() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  auto inbox = imapFolder();
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto save = [&](ImapEnvelopeBatch batch, EmailStorage::CancellationCheck cancel = {}) {
    batch.uidValidity = inbox.uidValidity;
    return storage.applyImapSync(profile.profileId, profile.bindingReceipt, 1,
                                 {inbox}, batch, cancel);
  };
  auto page = imapBatch(inbox.folderId, {});
  page.firstUid = 1;
  page.endUid = 10;
  const auto empty = save(page);
  QVERIFY(empty.ok() && empty.newMessageIds.isEmpty());
  page.firstUid = 10;
  page.endUid = 20;
  auto incoming = imapMessage(11, u"New");
  auto deleted = imapMessage(13, u"Deleted");
  deleted.systemFlags = imapMessageFlagDeleted;
  auto draft = imapMessage(15, u"Draft");
  draft.systemFlags = imapMessageFlagDraft;
  auto junk = imapMessage(17, u"Junk");
  junk.systemFlags = imapMessageFlagJunk;
  page.messages = {incoming, imapMessage(12, u"Read"), deleted, draft, junk};
  page.background = true;
  int checks = 0;
  const auto cancelled = save(page, [&] { return ++checks == 4; });
  QCOMPARE(cancelled.error, StorageError::Conflict);
  QVERIFY(cancelled.newMessageIds.isEmpty());
  const auto delivered = save(page);
  QVERIFY2(delivered.ok(), qPrintable(delivered.detail));
  QCOMPARE(delivered.newMessageIds, QStringList{incoming.messageId});
  for (auto &message : page.messages)
    message.systemFlags = 0;
  page.messages.append(imapMessage(19, u"Previously skipped UID"));
  page.background = false;
  const auto flags = save(page);
  QVERIFY(flags.ok() && flags.newMessageIds.isEmpty());
  page.firstUid = 20;
  page.endUid = 30;
  auto moved = imapMessage(21, u"Moved");
  moved.rfcMessageId = incoming.rfcMessageId;
  page.messages = {moved};
  const auto repeat = save(page);
  QVERIFY(repeat.ok() && repeat.newMessageIds.isEmpty());
  page.older = true;
  page.firstUid = 1;
  page.endUid = 10;
  page.messages = {imapMessage(1, u"Historical")};
  const auto history = save(page);
  QVERIFY(history.ok() && history.newMessageIds.isEmpty());
  ++inbox.uidValidity;
  page.older = false;
  page.firstUid = 30;
  page.endUid = 40;
  page.messages = {imapMessage(31, u"Reindexed")};
  const auto reset = save(page);
  QVERIFY(reset.ok() && reset.uidValidityReset && reset.newMessageIds.isEmpty());
  page.firstUid = 40;
  page.endUid = 50;
  page.messages = {imapMessage(41, u"After reset")};
  QCOMPARE(save(page).newMessageIds, QStringList{page.messages.first().messageId});
}

void EmaildStorageTest::junkAndRestore_data() {
  QTest::addColumn<QString>("adapter");
  for (const auto &name : {"imap-smtp", "gmail-api", "fastmail-jmap-mail", "microsoft-graph-mail"})
    QTest::newRow(name) << QString::fromLatin1(name);
}

void EmaildStorageTest::junkAndRestore() {
  QFETCH(QString, adapter);
  const bool native = !Identity::usesSmtp(adapter);
  const bool gmail = adapter == u"gmail-api";
  const bool jmap = adapter == u"fastmail-jmap-mail";
  const bool labels = gmail || jmap;
  QTemporaryDir temporary;
  bool reject = false;
  EmailStorage storage(temporary.filePath("emaild"), [&](QStringView point) {
    return reject && point == u"moves-before-commit";
  });
  auto profile = binding();
  profile.adapterKind = adapter;
  ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings(scope, {5, false, false, true}).ok());

  auto inbox = imapFolder();
  auto junk = imapFolder(gmail ? u"SPAM" : u"Courrier indésirable");
  auto alias = imapFolder(u"Label_1");
  auto retained = imapFolder(u"Label_2");
  junk.specialUse = QStringLiteral("junk");
  junk.totalMessages = junk.unreadMessages = 0;
  inbox.totalMessages = inbox.unreadMessages = 1;
  QVector<ImapFolderInventoryEntry> inventory{inbox, junk};
  if (labels)
    inventory << alias << retained;
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, inventory).ok());
  auto message = imapMessage(3, u"Misclassified");
  message.systemFlags = imapMessageFlagFlagged | imapMessageFlagNotJunk;
  message.keywords << QStringLiteral("$notjunk");
  if (native)
    message.nativeId = QStringLiteral("provider-id");
  QStringList originals;
  for (const auto &folder : inventory) {
    if (folder.specialUse == u"junk")
      continue;
    if (folder.specialUse == u"none")
      QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, folder.folderId, true).ok());
    message.messageId = EmailStorage::messageIdFor(scope.profileId, folder.folderId, 41, message.uid);
    originals.append(message.messageId);
    QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                           imapBatch(folder.folderId, {message})).ok());
  }
  auto unified = [&](QStringView role) {
    return storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, {}, 10, 0, {}, role, native);
  };
  QCOMPARE(unified(u"inbox").messages.size(), 1);
  QCOMPARE(storage.notificationMessages(scope, originals).messages.size(), originals.size());
  const auto &source = labels ? alias : inbox;
  auto original = storage.readMessage(scope, source.folderId, originals.at(labels ? 1 : 0));
  QVERIFY(original.ok());
  const auto links = QStringLiteral("[{\"label\":\"Example\",\"url\":\"https://example.test/\"}]");
  QVERIFY(storage.cacheMessageText(scope, original.source, u"Read offline", {}, {}, false,
                                   u"loaded", links).ok());

  const auto target = [&](const auto &box, quint64 uid) {
    return MessageSource{{}, box.folderId, box.serverIdentity, 41,
                         native ? message.uid : uid, message.rfcSize, message.nativeId};
  };
  QVector<MovedMessage> moves{{original.source, target(junk, 101), {}, {}}};
  if (labels) {
    // The Inbox copy has already disappeared on the provider.
    moves.first().before = {alias.serverIdentity, retained.serverIdentity};
    moves.first().after = {retained.serverIdentity, junk.serverIdentity};
    if (gmail)
      moves.first().after.append(alias.serverIdentity);
  }
  reject = true;
  QCOMPARE(storage.applyMoves(scope, moves).error, StorageError::StorageFailure);
  QCOMPARE(unified(u"inbox").messages.size(), 1);
  QVERIFY(unified(u"junk").messages.isEmpty());
  reject = false;
  QVERIFY(storage.applyMoves(scope, moves).ok());
  QVERIFY(!storage.applyMoves(scope, moves).ok());
  const auto page = unified(u"junk");
  QVERIFY2(page.ok(), qPrintable(page.detail));
  QCOMPARE(page.messages.size(), 1);
  const auto &filed = page.messages.first();
  QCOMPARE(filed.sourceFolderId, junk.folderId);
  QCOMPARE(filed.systemFlags, imapMessageFlagFlagged | imapMessageFlagJunk);
  QVERIFY(filed.keywords.contains(QStringLiteral("$Junk")));
  QVERIFY(!filed.keywords.contains(QStringLiteral("$notjunk")));
  QVERIFY(unified(u"inbox").messages.isEmpty());
  QVERIFY(!storage.readMessage(scope, inbox.folderId, originals.first()).ok());
  if (labels)
    QCOMPARE(storage.readMessage(scope, retained.folderId, originals.last()).ok(), jmap);
  QVERIFY(storage.notificationMessages(scope, originals + QStringList{filed.messageId}).messages.isEmpty());
  auto cached = storage.readMessage(scope, junk.folderId, filed.messageId);
  QVERIFY(cached.ok());
  QCOMPARE(cached.cachedText.value_or(QString{}), QStringLiteral("Read offline"));
  QCOMPARE(cached.cachedLinksJson, links);

  QVector<MovedMessage> restore{{cached.source, target(inbox, 111), moves.first().after, {}}};
  if (labels) {
    restore.first().after = {inbox.serverIdentity, retained.serverIdentity};
    if (gmail)
      restore.first().after.append(alias.serverIdentity);
  }
  QVERIFY(storage.applyMoves(scope, restore).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  QVERIFY(unified(u"junk").messages.isEmpty());
  const auto restored = unified(u"inbox");
  QCOMPARE(restored.messages.size(), 1);
  const auto &mail = restored.messages.first();
  QCOMPARE(mail.sourceFolderId, inbox.folderId);
  QCOMPARE(mail.systemFlags, imapMessageFlagFlagged | imapMessageFlagNotJunk);
  QVERIFY(mail.keywords.contains(QStringLiteral("$NotJunk")));
  QVERIFY(!mail.keywords.contains(QStringLiteral("$Junk")));
  if (labels) {
    const auto copies = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1,
                                                  retained.folderId, 10);
    QCOMPARE(copies.messages.size(), 1);
    QCOMPARE(copies.messages.first().systemFlags, mail.systemFlags);
  }
  const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 1);
  QVERIFY(folders.ok());
  for (const auto &row : folders.folders) {
    if (row.folder.specialUse == u"none")
      continue;
    const quint64 expected = row.folder.specialUse == u"inbox" ? 1 : 0;
    QCOMPARE(row.folder.totalMessages.value_or(99), expected);
    QCOMPARE(row.folder.unreadMessages.value_or(99), expected);
  }
}

void EmaildStorageTest::serverJunkSuppressesStaleNativeCopies() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto inbox = imapFolder();
  auto junk = imapFolder(u"SPAM");
  junk.specialUse = QStringLiteral("junk");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings(scope, {5, false, false, true}).ok());
  auto stale = imapMessage(3, u"Already moved");
  auto other = imapMessage(5, u"Unrelated");
  stale.nativeId = QStringLiteral("native-one");
  other.nativeId = QStringLiteral("native-two");
  other.rfcMessageId = stale.rfcMessageId;
  auto sync = [&](const auto &folder, const QVector<ImapMessageEnvelope> &rows) {
    auto page = imapBatch(folder.folderId, rows);
    page.apiPage = ImapEnvelopeBatch::ApiPage::First;
    return storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox, junk}, page);
  };
  QVERIFY(sync(inbox, {stale, other}).ok());
  auto classified = stale;
  classified.messageId = id();
  classified.systemFlags = imapMessageFlagJunk;
  QVERIFY(sync(junk, {classified}).ok());
  const auto remaining = storage.notificationMessages(scope, {stale.messageId, other.messageId});
  QVERIFY(remaining.ok());
  QCOMPARE(remaining.messages.size(), 1);
  QCOMPARE(remaining.messages.first().messageId, other.messageId);
  auto page = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, {}, 10, 0, {}, u"inbox", true);
  QCOMPARE(page.messages.size(), 1);
  QCOMPARE(page.messages.first().messageId, other.messageId);
}

void EmaildStorageTest::restoredMailDoesNotAnnounceDelivery() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto inbox = imapFolder();
  auto junk = imapFolder(u"Spam");
  junk.specialUse = QStringLiteral("junk");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox, junk}).ok());
  const auto apply = [&](const auto &box, const QVector<ImapMessageEnvelope> &rows) {
    return storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                          imapBatch(box.folderId, rows));
  };
  QVERIFY(apply(inbox, {imapMessage(3, u"Baseline")}).ok());
  auto spam = imapMessage(5, u"Old mail");
  QVERIFY(apply(junk, {spam}).newMessageIds.isEmpty());
  const auto source = storage.readMessage(scope, junk.folderId, spam.messageId);
  QVERIFY(source.ok());
  // Model mail whose original arrival fingerprint aged out before restoration.
  const auto path = storage.rootPath() + "/profiles/" + profile.profileId + "/mail.sqlite";
  QVERIFY(createLegacyDatabase(path, "DELETE FROM recent_arrivals;"));
  MessageSource target{{}, inbox.folderId, inbox.serverIdentity, 41, 15, spam.rfcSize, {}};
  QVector<MovedMessage> restore{{source.source, target, {}, {}}};
  QVERIFY(storage.applyMoves(scope, restore).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  // A plain IMAP MOVE can carry $Junk back to Inbox. The flag still
  // blocks an alert, but the confirmed Inbox membership must remain visible.
  auto restored = spam;
  restored.uid = 15;
  restored.systemFlags = imapMessageFlagJunk;
  restored.messageId = restore.first().to.messageId;
  auto copy = spam;
  copy.uid = 17;
  copy.messageId = id();
  auto genuine = imapMessage(11, u"Genuine new mail");
  const auto result = apply(inbox, {genuine, restored, copy});
  QVERIFY2(result.ok(), qPrintable(result.detail));
  QCOMPARE(result.newMessageIds, QStringList{genuine.messageId});
  QVERIFY(apply(inbox, {genuine, restored, copy}).newMessageIds.isEmpty());
  const auto combined = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1,
                                                 {}, 10, 0, {}, u"inbox", false);
  QVERIFY(combined.ok());
  QVERIFY(std::ranges::any_of(combined.messages, [&](const auto &row) {
    return row.messageId == restored.messageId;
  }));
}

void EmaildStorageTest::conversationReferences_data() {
  QTest::addColumn<QString>("adapter");
  for (const auto &name : QStringList{"imap-smtp", "proton-mail-bridge", "fastmail-jmap-mail"})
    QTest::newRow(qPrintable(name)) << name;
}

void EmaildStorageTest::conversationReferences() {
  QFETCH(QString, adapter);
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  auto profile = binding();
  profile.adapterKind = adapter;
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  auto inbox = imapFolder();
  auto sent = imapFolder(u"Sent");
  sent.specialUse = "sent";
  auto junk = imapFolder(u"Spam");
  junk.specialUse = "junk";
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1,
                                              {inbox, sent, junk}).ok());

  const auto mail = [&](quint64 uid, QStringList refs = {}) {
    auto row = imapMessage(uid, u"Weekly update", 1000 + uid);
    row.threadId.clear();
    row.replyHeaders = ReplyHeaders{.references = refs};
    if (adapter == u"fastmail-jmap-mail") {
      row.nativeId = QStringLiteral("id-%1").arg(uid);
      row.rfcMessageId = QStringLiteral("%1@example.test").arg(uid);
    }
    return row;
  };
  const auto root = mail(1);
  auto reply = mail(2, {"<1@example.test>"});
  reply.subject = "Updated title";
  auto latest = mail(3, {"<1@example.test>", "<2@example.test>"});
  auto sameSubject = mail(4);
  auto orphan = mail(5, {"<missing@example.test>"});
  auto another = mail(6, {"<missing@example.test>"});
  auto collision = mail(7);
  auto duplicate = mail(8);
  duplicate.rfcMessageId = collision.rfcMessageId;
  const auto ambiguous = mail(9, {"<7@example.test>"});
  auto firstLoop = mail(10, {"<11@example.test>"});
  auto lastLoop = mail(11, {"<10@example.test>"});
  auto bad = mail(12, {"malformed", "<1@example.test>"});
  auto hidden = mail(13, {"<1@example.test>"});
  auto deleted = mail(14, {"<1@example.test>"});
  deleted.systemFlags |= imapMessageFlagDeleted;
  const auto save = [&](const auto &folder, const QVector<ImapMessageEnvelope> &rows) {
    return storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                            imapBatch(folder.folderId, rows));
  };
  QVERIFY(save(inbox, {root, latest, sameSubject, orphan, another, collision, duplicate,
                       ambiguous, firstLoop, lastLoop, bad, deleted}).ok());
  QVERIFY(save(sent, {reply}).ok());
  QVERIFY(save(junk, {hidden}).ok());
  for (const auto &key : {root.messageId, reply.messageId, latest.messageId}) {
    const auto result = storage.conversations(scope, {key});
    QVERIFY2(result.ok(), qPrintable(result.detail));
    QCOMPARE(result.groups.size(), 1);
    const auto &group = result.groups.first();
    QVERIFY(!group.truncated);
    QCOMPARE(group.messages.size(), 3);
    QCOMPARE(group.messages[0].messageId, latest.messageId);
    QCOMPARE(group.messages[1].messageId, reply.messageId);
    QCOMPARE(group.messages[1].sourceFolderId, sent.folderId);
    QCOMPARE(group.messages[2].messageId, root.messageId);
    QCOMPARE(group.messages[2].sourceFolderId, inbox.folderId);
  }
  const auto noMatch = storage.conversations(scope, {sameSubject.messageId, orphan.messageId,
      another.messageId, collision.messageId, duplicate.messageId, ambiguous.messageId,
      firstLoop.messageId, lastLoop.messageId, bad.messageId, hidden.messageId, deleted.messageId});
  QVERIFY(noMatch.ok() && noMatch.groups.isEmpty());

  const auto snapshot = storage.snapshot();
  QVERIFY(storage.setPreferences(snapshot.revision, snapshot.preferences,
                                  {{profile.profileId, false}}).ok());
  const auto disabled = storage.conversations(scope, {root.messageId});
  QVERIFY(disabled.ok() && disabled.groups.isEmpty());
  QCOMPARE(storage.conversations({profile.profileId, id(), 1}, {root.messageId}).error,
           StorageError::Conflict);
  QCOMPARE(storage.conversations({profile.profileId, scope.bindingReceipt, 2},
                                 {root.messageId}).error, StorageError::Conflict);
  QCOMPARE(storage.conversations(scope, {root.messageId, root.messageId}).error,
           StorageError::InvalidValue);
}

void EmaildStorageTest::conversationNativeIds_data() {
  QTest::addColumn<QString>("adapter");
  for (const auto &name : QStringList{"gmail-api", "microsoft-graph-mail", "fastmail-jmap-mail"})
    QTest::newRow(qPrintable(name)) << name;
}

void EmaildStorageTest::conversationNativeIds() {
  QFETCH(QString, adapter);
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  auto profile = binding();
  profile.adapterKind = adapter;
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto inbox = imapFolder();
  auto sent = imapFolder(u"SENT");
  sent.specialUse = "sent";
  auto alias = imapFolder(u"Label_4");
  auto trash = imapFolder(u"TRASH");
  trash.specialUse = "trash";
  auto drafts = imapFolder(u"DRAFT");
  drafts.specialUse = "drafts";
  auto important = imapFolder(u"IMPORTANT");
  important.specialUse = "important";
  auto category = imapFolder(u"CATEGORY_SOCIAL");
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1,
      {inbox, sent, alias, trash, drafts, important, category}).ok());
  const auto mail = [](quint64 uid) {
    auto row = imapMessage(uid, u"Same subject", 1000 + uid);
    row.nativeId = QStringLiteral("provider-%1").arg(uid);
    row.threadId = "Thread";
    return row;
  };
  auto first = mail(1);
  auto copy = first;
  copy.messageId = id();
  auto response = mail(2);
  auto other = mail(3);
  other.threadId = "thread";
  other.replyHeaders = ReplyHeaders{.references = {first.rfcMessageId}};
  auto legacy = mail(4);
  legacy.threadId.clear();
  legacy.replyHeaders = other.replyHeaders;
  auto junk = mail(5);
  junk.systemFlags |= imapMessageFlagJunk;
  auto draft = mail(6);
  draft.systemFlags |= imapMessageFlagDraft;
  const auto save = [&](const auto &folder, const QVector<ImapMessageEnvelope> &rows) {
    return storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                            imapBatch(folder.folderId, rows));
  };
  QVERIFY(save(inbox, {first, other, legacy, junk, draft}).ok());
  QVERIFY(save(sent, {response}).ok());
  QVERIFY(save(alias, {copy}).ok());
  QVERIFY(save(trash, {mail(7)}).ok());
  QVERIFY(save(drafts, {mail(8)}).ok());
  QVERIFY(save(important, {mail(9)}).ok());
  if (adapter == u"gmail-api")
    QVERIFY(save(category, {mail(10)}).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  for (const auto &key : {first.messageId, copy.messageId}) {
    const auto result = storage.conversations(scope, {key, other.messageId, legacy.messageId});
    QVERIFY2(result.ok(), qPrintable(result.detail));
    QCOMPARE(result.groups.size(), 1);
    const auto &group = result.groups.first();
    QCOMPARE(group.messages.size(), 2);
    QCOMPARE(group.messages[0].messageId, response.messageId);
    QCOMPARE(group.messages[1].messageId, key);
    QVERIFY(!group.truncated);
  }
}

void EmaildStorageTest::conversationBounds() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  auto profile = binding();
  profile.adapterKind = "gmail-api";
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  auto inbox = imapFolder();
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox}).ok());
  QVector<ImapMessageEnvelope> messages;
  QStringList ids;
  for (quint64 i = 1; i <= 220; ++i) {
    auto message = imapMessage(i, u"Meeting", 1000 + i);
    message.nativeId = QStringLiteral("server-%1").arg(i);
    message.threadId = i <= 140 ? "first" : "second";
    messages.append(message);
    ids.append(message.messageId);
  }
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                          imapBatch(inbox.folderId, messages)).ok());
  const auto small = storage.conversations(scope, {ids.at(0), ids.at(140)});
  QVERIFY2(small.ok(), qPrintable(small.detail));
  QCOMPARE(small.groups.size(), 2);
  QCOMPARE(small.groups[0].messages.size(), 100);
  QCOMPARE(small.groups[0].messages.first().messageId, ids.at(139));
  QCOMPARE(small.groups[0].messages.last().messageId, ids.at(0));
  QCOMPARE(small.groups[1].messages.size(), 2);
  QCOMPARE(small.groups[1].messages.first().messageId, ids.last());
  QCOMPARE(small.groups[1].messages.last().messageId, ids.at(140));
  QVERIFY(small.groups[0].truncated && small.groups[1].truncated);
  const auto large = storage.conversations(scope, ids.first(200));
  QVERIFY2(large.ok(), qPrintable(large.detail));
  QCOMPARE(large.groups.size(), 2);
  QCOMPARE(large.groups[0].messages.size(), 140);
  QVERIFY(large.groups[0].truncated);
  QCOMPARE(large.groups[1].messages.size(), 80);
  QVERIFY(!large.groups[1].truncated);
  QCOMPARE(storage.conversations(scope, ids.first(201)).error, StorageError::InvalidValue);
}

void EmaildStorageTest::conversationIndexesUpgradeExistingCache() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto inbox = imapFolder();
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox}).ok());
  QVector<ImapMessageEnvelope> rows;
  for (quint64 uid = 1; uid <= 120; ++uid) {
    auto row = imapMessage(uid, u"Long discussion", 1000 + uid);
    row.threadId.clear();
    if (!rows.isEmpty())
      row.replyHeaders = ReplyHeaders{.references = {rows.last().rfcMessageId}};
    rows.append(row);
  }
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                          imapBatch(inbox.folderId, rows)).ok());
  const auto path = storage.rootPath() + "/profiles/" + profile.profileId + "/mail.sqlite";
  storage.close();
  QVERIFY(createLegacyDatabase(path, "DROP INDEX messages_by_thread; DROP INDEX messages_by_rfc_id;"
                                     "DROP INDEX replies_by_parent; PRAGMA user_version=19;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(storage.snapshot().profiles.size(), 1);
  QCOMPARE(scalar(path, "SELECT count(*) FROM sqlite_master WHERE type='index' AND "
                        "name IN ('messages_by_thread','messages_by_rfc_id','replies_by_parent')"), 3);
  const auto result = storage.conversations(scope, {rows.last().messageId});
  QVERIFY2(result.ok(), qPrintable(result.detail));
  QCOMPARE(result.groups.size(), 1);
  const auto &group = result.groups.first();
  QVERIFY(group.truncated);
  QCOMPARE(group.messages.size(), 100);
  QCOMPARE(group.messages.first().messageId, rows.last().messageId);
  QCOMPARE(group.messages.last().messageId, rows.at(20).messageId);
}

void EmaildStorageTest::apiArrivalAliasesAndBackgroundPaging() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath("emaild");
  EmailStorage storage(root);
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto inbox = imapFolder();
  const auto alias = imapFolder(u"Orders");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto native = [](quint64 uid, qint64 date) {
    auto message = imapMessage(uid, u"Mail", date);
    message.nativeId = QStringLiteral("private-%1").arg(uid);
    return message;
  };
  const auto save = [&](const ImapEnvelopeBatch &page) {
    return storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox, alias}, page);
  };
  const auto first = native(91, 300);
  const auto missing = native(81, 400);
  auto page = imapBatch(inbox.folderId, {first, missing}, 41, u"api:first");
  page.apiPage = ImapEnvelopeBatch::ApiPage::First;
  const auto initial = save(page);
  QVERIFY(initial.ok() && initial.newMessageIds.isEmpty());
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, alias.folderId, true).ok());
  auto label = imapBatch(alias.folderId, {native(77, 100)}, 41, u"api:");
  label.apiPage = ImapEnvelopeBatch::ApiPage::First;
  const auto baseline = save(label);
  QVERIFY(baseline.ok() && baseline.newMessageIds.isEmpty());

  const auto old = native(61, 200);
  page.apiPage = ImapEnvelopeBatch::ApiPage::Older;
  page.older = true;
  page.messages = {old};
  page.cursor = QStringLiteral("api:older");
  const auto older = save(page);
  QVERIFY(older.ok() && older.newMessageIds.isEmpty());
  const auto read = [&] { return storage.readMessage(scope, inbox.folderId, old.messageId); };
  QVERIFY(read().ok());
  QVERIFY(storage.cacheMessageText(scope, read().source, u"Retained body").ok());

  const auto incoming = native(5, 500);
  const auto sameTime = native(7, 500);
  page.apiPage = ImapEnvelopeBatch::ApiPage::First;
  page.older = false;
  page.background = true;
  page.messages = {first, incoming, sameTime, native(11, 350)};
  page.cursor = QStringLiteral("api:head");
  const auto refreshed = save(page);
  QVERIFY2(refreshed.ok(), qPrintable(refreshed.detail));
  QCOMPARE(refreshed.newMessageIds, (QStringList{incoming.messageId, sameTime.messageId}));
  QCOMPARE(refreshed.cursor, QStringLiteral("api:older"));
  QVERIFY(!storage.readMessage(scope, inbox.folderId, missing.messageId).ok());
  QCOMPARE(read().cachedText.value_or(QString{}), QStringLiteral("Retained body"));
  const auto repeated = save(page);
  QVERIFY(repeated.ok() && repeated.newMessageIds.isEmpty());

  auto copy = incoming;
  copy.messageId = id();
  const auto second = native(9, 600);
  label.messages = {copy, second};
  const auto labeled = save(label);
  QVERIFY2(labeled.ok(), qPrintable(labeled.detail));
  QCOMPARE(labeled.newMessageIds, QStringList{second.messageId});
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, 1, alias.folderId, false).ok());
  label.messages = {native(13, 700)};
  const auto excluded = save(label);
  QVERIFY(excluded.ok() && excluded.newMessageIds.isEmpty());
  label.messages = {native(15, 800)};
  const auto excludedAgain = save(label);
  QVERIFY(excludedAgain.ok() && excludedAgain.newMessageIds.isEmpty());

  page.messages = {native(21, 1000)};
  const auto burst = save(page);
  QCOMPARE(burst.cursor, QStringLiteral("api:head"));
  QCOMPARE(burst.newMessageIds, QStringList{page.messages.first().messageId});
  QCOMPARE(read().cachedText.value_or(QString{}), QStringLiteral("Retained body"));
  page.cursor = QStringLiteral("api:");
  const auto full = save(page);
  QVERIFY(full.ok() && full.newMessageIds.isEmpty());
  QVERIFY(!read().ok());
}

void EmaildStorageTest::imapInventoryEnvelopeQueryAndRestart() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profile = binding();
  const auto inbox = imapFolder();
  auto archive = imapFolder(u"Archive");
  archive.specialUse = QStringLiteral("archive");
  archive.uidValidity = 92;
  archive.uidNext = 0;
  archive.highestModSequence = 0;
  archive.totalMessages.reset();
  archive.unreadMessages.reset();
  const auto older = imapMessage(7, u"Older", 1'700'000'000'000LL);
  const auto newer = imapMessage(8, u"Newer", 1'700'000'100'000LL);
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto inventory = storage.replaceImapFolderInventory(
        profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
        {inbox, archive});
    QVERIFY2(inventory.ok(), qPrintable(inventory.detail));
    QCOMPARE(inventory.folderCount, quint64(2));

    const auto applied = storage.applyImapEnvelopeBatch(
        profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
        imapBatch(inbox.folderId, {older, newer, newer}));
    QVERIFY2(applied.ok(), qPrintable(applied.detail));
    QCOMPARE(applied.storedMessages, quint64(2));
    QCOMPARE(applied.duplicateMessages, quint64(1));
    QCOMPARE(applied.cursor, QStringLiteral("cursor-1"));

    const auto folders = storage.queryImapFolders(
        profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
    QVERIFY2(folders.ok(), qPrintable(folders.detail));
    QCOMPARE(folders.folders.size(), 2);
    const auto inboxSnapshot = std::ranges::find_if(
        folders.folders, [&inbox](const ImapFolderSnapshot &candidate) {
          return candidate.folder.folderId == inbox.folderId;
        });
    QVERIFY(inboxSnapshot != folders.folders.cend());
    QCOMPARE(inboxSnapshot->folder.serverIdentity, QStringLiteral("INBOX"));
    QCOMPARE(inboxSnapshot->folder.totalMessages, std::optional<quint64>(12));
    QCOMPARE(inboxSnapshot->folder.unreadMessages, std::optional<quint64>(3));
    QCOMPARE(inboxSnapshot->syncCursor, QStringLiteral("cursor-1"));
    QCOMPARE(inboxSnapshot->bindingGeneration, quint64(1));
    const auto archiveSnapshot = std::ranges::find_if(
        folders.folders, [&archive](const ImapFolderSnapshot &candidate) {
          return candidate.folder.folderId == archive.folderId;
        });
    QVERIFY(archiveSnapshot != folders.folders.cend());
    QVERIFY(!archiveSnapshot->folder.totalMessages);
    QVERIFY(!archiveSnapshot->folder.unreadMessages);

    const auto messages = storage.queryImapMessages(
        profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
        inbox.folderId, 2);
    QVERIFY2(messages.ok(), qPrintable(messages.detail));
    QCOMPARE(messages.messages.size(), 2);
    QCOMPARE(messages.messages.at(0).messageId, newer.messageId);
    QCOMPARE(messages.messages.at(1).messageId, older.messageId);
    QCOMPARE(messages.messages.at(0).keywords,
             QStringList{QStringLiteral("project")});

    auto repeated = imapMessage(8, u"Updated subject", newer.internalDateUtcMs,
                                id());
    repeated.keywords = {QStringLiteral("later"), QStringLiteral("project")};
    const auto updated = storage.applyImapEnvelopeBatch(
        profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
        imapBatch(inbox.folderId, {repeated}, 41, u"cursor-2"));
    QVERIFY2(updated.ok(), qPrintable(updated.detail));
    QCOMPARE(updated.storedMessages, quint64(1));
    const auto afterUpdate = storage.queryImapMessages(
        profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
        inbox.folderId, 2);
    QVERIFY(afterUpdate.ok());
    QCOMPARE(afterUpdate.messages.size(), 2);
    QCOMPARE(afterUpdate.messages.at(0).messageId, newer.messageId);
    QCOMPARE(afterUpdate.messages.at(0).subject,
             QStringLiteral("Updated subject"));
    QCOMPARE(afterUpdate.messages.at(0).keywords,
             (QStringList{QStringLiteral("later"),
                          QStringLiteral("project")}));
  }

  EmailStorage reopened(root);
  QVERIFY(reopened.open().ok());
  const auto folders = reopened.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY2(folders.ok(), qPrintable(folders.detail));
  QCOMPARE(folders.folders.size(), 2);
  const auto messages = reopened.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      inbox.folderId, maximumImapMessagesPerQuery);
  QVERIFY2(messages.ok(), qPrintable(messages.detail));
  QCOMPARE(messages.messages.size(), 2);
  const auto database = root + QStringLiteral("/profiles/") + profile.profileId +
                        QStringLiteral("/mail.sqlite");
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QCOMPARE(scalar(database, "SELECT count(*) FROM message_keywords"), qint64(3));
}

void EmaildStorageTest::pagesLargeMailboxAcrossMigration() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profile = binding();
  auto inbox = imapFolder();
  constexpr quint64 count = 4096 + 128;
  inbox.totalMessages = count;
  inbox.uidNext = count + 1;
  inbox.highestModSequence = count + 100;
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    for (quint64 start = 1; start <= count; start += 128) {
      auto batch = imapBatch(inbox.folderId, {});
      batch.firstUid = start;
      batch.endUid = start + 128;
      batch.uidNext = inbox.uidNext;
      batch.highestModSequence = inbox.highestModSequence;
      for (auto uid = start; uid < batch.endUid; ++uid)
        batch.messages.append(imapMessage(uid, u"Same timestamp"));
      const auto saved = storage.applyImapSync(
          profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
          {inbox}, batch);
      QVERIFY2(saved.ok(), qPrintable(saved.detail));
      QCOMPARE(saved.storedMessages, quint64(128));
      QCOMPARE(saved.newMessageIds.size(), start == 1 ? 0 : 64);
    }
  }
  const auto database = root + QStringLiteral("/profiles/") + profile.profileId +
                        QStringLiteral("/mail.sqlite");
  QCOMPARE(scalar(database, "SELECT count(*) FROM recent_arrivals"), qint64(4096));
  QVERIFY(restoreBeforeSnoozes(database));
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP TRIGGER discard_changed_message_text;
DROP TABLE message_text;
ALTER TABLE messages DROP COLUMN native_id;
DROP INDEX messages_page;
ALTER TABLE folders DROP COLUMN display_path;
ALTER TABLE folders DROP COLUMN oldest_uid;
ALTER TABLE folders DROP COLUMN included_in_inbox;
PRAGMA user_version=6;
)SQL"));
  EmailStorage reopened(root);
  QVERIFY(reopened.open().ok());
  const auto inventory = reopened.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(inventory.ok());
  QCOMPARE(inventory.folders.size(), 1);
  QCOMPARE(inventory.folders.front().oldestUid, quint64(1));
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  QSet<quint64> seen;
  QString lastId;
  qint64 lastDate = 0;
  for (;;) {
    const auto page = reopened.queryImapMessages(
        profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
        {}, 100, lastDate, lastId, u"inbox");
    QVERIFY2(page.ok(), qPrintable(page.detail));
    QVERIFY(page.messages.size() <= 100);
    if (page.messages.isEmpty())
      break;
    for (const auto &message : page.messages) {
      QVERIFY(message.uid > 0 && message.uid <= count);
      QVERIFY(!seen.contains(message.uid));
      QVERIFY(message.messageId > lastId);
      seen.insert(message.uid);
      lastId = message.messageId;
      lastDate = message.internalDateUtcMs;
    }
  }
  QCOMPARE(seen.size(), qsizetype(count));
  const auto oversized = reopened.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      inbox.folderId, maximumImapMessagesPerQuery + 1);
  QCOMPARE(oversized.error, StorageError::InvalidValue);
}

void EmaildStorageTest::cachedTextSurvivesRefreshAndExpiresWithItsSource() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto inbox = imapFolder();
  auto header = imapMessage(3, u"Private");
  header.nativeId = QStringLiteral("original");
  auto page = imapBatch(inbox.folderId, {header});
  page.apiPage = ImapEnvelopeBatch::ApiPage::First;
  const auto apply = [&] {
    return storage.applyImapSync(profile.profileId, profile.bindingReceipt, 1, {inbox}, page);
  };
  const auto read = [&] { return storage.readMessage(scope, inbox.folderId, header.messageId); };
  QVERIFY(apply().ok());
  const auto initial = read();
  QVERIFY(initial.ok() && !initial.cachedText);
  QCOMPARE(initial.source.nativeId, header.nativeId);
  QVERIFY(storage.cacheMessageText(scope, initial.source, u"Offline 📨\n<literal>").ok());
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  storage.close();
  QVERIFY(createLegacyDatabase(database,
      "ALTER TABLE message_text DROP COLUMN attachment_info; ALTER TABLE message_text DROP COLUMN html_text; PRAGMA user_version=8;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(read().cachedText.value_or(QString{}), QStringLiteral("Offline 📨\n<literal>"));
  QVERIFY(read().cachedHtml.isEmpty());
  QVERIFY(read().cachedState.isEmpty());
  QVERIFY(storage.cacheMessageText(scope, initial.source, u"Offline 📨\n<literal>", u"<em>Offline</em>").ok());
  storage.close();
  QVERIFY(createLegacyDatabase(database,
      "ALTER TABLE message_text DROP COLUMN attachment_info; PRAGMA user_version=9;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(read().cachedHtml, QStringLiteral("<em>Offline</em>"));
  QVERIFY(read().cachedState.isEmpty());
  const auto part = receivedPart(u"key", u"Résumé.pdf", u"application/pdf", 192);
  const auto unsafe = receivedPart(u"key", u"../file", u"not a media type", 11000000);
  QVERIFY(!unsafe.downloadable);
  QCOMPARE(unsafe.name, QStringLiteral("Attachment"));
  QCOMPARE(unsafe.mimeType, QStringLiteral("application/octet-stream"));
  QVERIFY(!storage.cacheMessageText(scope, initial.source, u"duplicate", {}, {part, part}).ok());
  QVERIFY(storage.cacheMessageText(scope, initial.source, u"Offline 📨\n<literal>", u"<em>Offline</em>",
                                   {part, unsafe}, true).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  page.messages.first().systemFlags = imapMessageFlagFlagged;
  QVERIFY(apply().ok());
  QCOMPARE(read().cachedText.value_or(QString{}), QStringLiteral("Offline 📨\n<literal>"));
  QCOMPARE(read().cachedHtml, QStringLiteral("<em>Offline</em>"));
  QCOMPARE(read().cachedState, QStringLiteral("loaded"));
  QVERIFY(read().attachments == QList<ReceivedPart>({part, unsafe}));
  QVERIFY(read().moreAttachments);
  page.messages.first().nativeId = QStringLiteral("changed");
  QVERIFY(apply().ok());
  QVERIFY(!read().cachedText);
  QCOMPARE(storage.cacheMessageText(scope, initial.source, u"Late").error, StorageError::Conflict);
  QVERIFY(read().attachments.isEmpty());
  const auto changed = read().source;
  QVERIFY(storage.cacheMessageText(scope, changed, {}, {}, {part}, false, u"no-plain-text").ok());
  QCOMPARE(read().cachedState, QStringLiteral("no-plain-text"));
  QVERIFY(storage.cacheMessageText(scope, changed, QString{}).ok());
  QVERIFY(read().cachedText && read().cachedText->isEmpty());
  page.messages.clear();
  QVERIFY(apply().ok());
  QCOMPARE(read().error, StorageError::NotFound);
  QVERIFY(!storage.cacheMessageText(scope, changed, u"Late").ok());
  page.messages.append(header);
  QVERIFY(apply().ok());
  QVERIFY(!read().cachedText);
}

void EmaildStorageTest::migratesProfileV10WithoutGuessingReplyHeaders() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto folder = imapFolder();
  const auto message = imapMessage(3, u"Cached message");
  auto batch = imapBatch(folder.folderId, {message});
  batch.firstUid = 1;
  batch.endUid = batch.uidNext;
  const auto sync = [&] {
    return storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {folder}, batch);
  };
  const auto read = [&] {
    return storage.readMessage(scope, folder.folderId, message.messageId);
  };
  QVERIFY(sync().ok());
  const auto part = receivedPart(u"file", u"photo.png", u"image/png", 32);
  QVERIFY(storage.cacheMessageText(scope, read().source, u"Saved", u"<p>Saved</p>", {part}).ok());
  LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("private@example.test"),
                   .plainBody = QStringLiteral("Original"), .interrupted = true};
  draft.attachments = QVector<DraftAttachment>{{id(), QStringLiteral("notes"), QByteArray("Keep")}};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  storage.close();
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP TABLE message_reply_headers;
DROP TABLE draft_threads;
UPDATE folders SET sync_cursor='api:https://graph.microsoft.com/v1.0/me/messages?$skip=5';
PRAGMA user_version=10;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto migrated = read();
  QVERIFY(migrated.ok());
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 1);
  QVERIFY(folders.ok() && folders.folders.size() == 1);
  QCOMPARE(folders.folders.first().syncCursor, QStringLiteral("api:"));
  // Older projections combined recipients and could not distinguish To from Cc.
  QVERIFY(migrated.replyHeaders.isEmpty());
  QCOMPARE(migrated.cachedText.value_or(QString{}), QStringLiteral("Saved"));
  QCOMPARE(migrated.cachedHtml, QStringLiteral("<p>Saved</p>"));
  QVERIFY(migrated.attachments == QList<ReceivedPart>{part});
  const auto saved = storage.readDraft(scope, draft.draftId);
  QVERIFY(saved.ok() && saved.draft.interrupted);
  QCOMPARE(saved.draft.revision, quint64(1));
  QCOMPARE(saved.draft.bcc, draft.bcc);
  QCOMPARE(saved.draft.plainBody, draft.plainBody);
  QVERIFY(saved.draft.inReplyTo.isEmpty() && saved.draft.references.isEmpty());
  QVERIFY(saved.draft.attachments && saved.draft.attachments->size() == 1);
  QCOMPARE(saved.draft.attachments->first().data, draft.attachments->first().data);

  batch.messages.first().replyHeaders = ReplyHeaders{
      .to = message.recipients, .cc = {QStringLiteral("copy@example.test")},
      .replyTo = {QStringLiteral("reply@example.test")}};
  QVERIFY(sync().ok());
  const auto updated = read();
  QVERIFY(updated.ok());
  QCOMPARE(updated.replyHeaders.value("messageId").toString(), message.rfcMessageId);
  QCOMPARE(updated.replyHeaders.value("cc").toStringList(), batch.messages.first().replyHeaders->cc);
  QCOMPARE(updated.cachedText, migrated.cachedText);
  QVERIFY(updated.attachments == migrated.attachments);
  batch.messages.first().replyHeaders->to << QStringLiteral("unsafe\nheader");
  QVERIFY(!sync().ok());
  QCOMPARE(read().replyHeaders, updated.replyHeaders);
  batch.messages.first().replyHeaders.reset();
  QVERIFY(sync().ok());
  QVERIFY(read().replyHeaders.isEmpty());
}

void EmaildStorageTest::upgradedHeadersGainNativeIdsWithoutLosingTheirLocalIds() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  profile.adapterKind = QStringLiteral("gmail-api");
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto inbox = imapFolder();
  const auto original = imapMessage(2, u"Existing mail");
  auto batch = imapBatch(inbox.folderId, {original});
  batch.apiPage = ImapEnvelopeBatch::ApiPage::First;
  const auto sync = [&] {
    return storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox}, batch);
  };
  QVERIFY(sync().ok());
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        scope.profileId + QStringLiteral("/mail.sqlite");
  storage.close();
  QVERIFY(restoreBeforeSnoozes(database));
  QVERIFY(createLegacyDatabase(database, R"SQL(
DROP TRIGGER discard_changed_message_text;
DROP TABLE message_text;
ALTER TABLE messages DROP COLUMN native_id;
PRAGMA user_version=7;
)SQL"));
  QVERIFY(storage.open().ok());
  const auto read = [&] { return storage.readMessage(scope, inbox.folderId, original.messageId); };
  const auto migrated = read();
  QVERIFY(migrated.ok() && !migrated.cachedText);
  QVERIFY(migrated.source.nativeId.isEmpty());
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  batch.messages.first().messageId = id();
  batch.messages.first().nativeId = QStringLiteral("opaque-provider-id");
  QVERIFY(sync().ok());
  const auto refreshed = read();
  QVERIFY(refreshed.ok());
  QCOMPARE(refreshed.source.nativeId, batch.messages.first().nativeId);
  QCOMPARE(refreshed.source.messageId, original.messageId);
}

void EmaildStorageTest::searchExclusionPreservesSavedFilters() {
  using namespace Qt::StringLiterals;
  using HyprShelld::MailSearch::parse;
  const auto old = parse({{"unread", true}});
  const auto blank = parse({{"unread", true}, {"exclude", "  "}});
  QVERIFY(old && blank && !old->fields.contains("exclude"));
  QCOMPARE(blank->fields, old->fields);
  const auto exclude = parse({{"exclude", "  Orders  "}});
  QVERIFY(exclude);
  QCOMPARE(exclude->fields["exclude"], u"Orders"_s);
  QCOMPARE(exclude->fields["includeBody"], true);
  const auto headers = parse({{"exclude", "Only"}, {"includeBody", false}});
  QVERIFY(headers && !headers->fields["includeBody"].toBool());
  QVERIFY(!parse({{"exclude", true}}));
  QVERIFY(!parse({{"exclude", "  "}}));
  QVERIFY(!parse({{"exclude", "First\nSecond"}}));
  QVERIFY(!parse({{"exclude", QString(257, u'a')}}));

  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(binding()).ok());
  QVERIFY(storage.saveSmartMailbox(id(), 0, u"Before"_s, old->fields).ok());
  QVERIFY(storage.saveSmartMailbox(id(), 0, u"Exclude"_s, exclude->fields).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  const auto saved = storage.smartMailboxes();
  QVERIFY(saved && saved->size() == 2);
  QCOMPARE(saved->first().toMap()["query"].toMap(), old->fields);
  QCOMPARE(saved->last().toMap()["query"].toMap(), exclude->fields);
}

void EmaildStorageTest::searchCombinesFiltersAndRestrictsCachedText() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());

  const auto inbox = imapFolder();
  auto order = imapMessage(3, u"Résumé for 20%_off", 100);
  order.sender = QStringLiteral("Hélène <hello@example.test>");
  order.recipients << QStringLiteral("\"Office\" <work@example.test>");
  order.systemFlags = imapMessageFlagFlagged;
  const auto earlier = imapMessage(4, u"Résumé for 20xxoff", 99);
  const auto later = imapMessage(5, u"Résumé ending soon", 101);
  auto batch = imapBatch(inbox.folderId, {order, earlier, later});
  batch.firstUid = 1;
  batch.endUid = batch.uidNext;
  QVERIFY(storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox}, batch).ok());
  const auto source = storage.readMessage(scope, inbox.folderId, order.messageId);
  QVERIFY(source.ok());
  const auto part = receivedPart(u"key", u"private.pdf", u"application/pdf", 30);
  const auto body = QStringLiteral("📫").repeated(300) +
                    QStringLiteral("\n<item> PRÜFUNG 📨 </item>\t") +
                    QStringLiteral("📄").repeated(300);
  QVERIFY(storage.cacheMessageText(scope, source.source, body, u"<b>html-only</b>", {part}).ok());

  MessageSearch query{.text = QStringLiteral("prüfung 📨"),
                      .sender = QStringLiteral("HÉLÈNE"),
                      .recipient = QStringLiteral("\"office\""),
                      .subject = QStringLiteral("RÉSUMÉ"),
                      .folderId = inbox.folderId,
                      .fromUtcMs = 100, .untilUtcMs = 101,
                      .unread = true, .starred = true, .attachments = true};
  QCOMPARE(storage.searchMessages(scope, {.text = query.text}, 10).hits.size(), 1);
  QCOMPARE(storage.searchMessages(scope, {.sender = query.sender}, 10).hits.size(), 1);
  QCOMPARE(storage.searchMessages(scope, {.recipient = query.recipient}, 10).hits.size(), 1);
  QCOMPARE(storage.searchMessages(scope, {.attachments = true}, 10).hits.size(), 1);
  const auto page = storage.searchMessages(scope, query, 10);
  QVERIFY2(page.ok(), qPrintable(page.detail));
  QCOMPARE(page.folders.size(), 1);
  QCOMPARE(page.hits.size(), 1);
  const auto &hit = page.hits.first();
  QCOMPARE(hit.message.sourceFolderId, inbox.folderId);
  QCOMPARE(hit.message.messageId, order.messageId);
  QVERIFY(hit.hasAttachments);
  QVERIFY(hit.snippet.contains(u"<item> PRÜFUNG 📨 </item>"));
  QVERIFY(hit.snippet.size() <= 320 && hit.snippet.isValidUtf16());
  QVERIFY(!hit.snippet.contains(u'\n') && !hit.snippet.contains(u'\t'));
  query.includeBody = false;
  const auto headers = storage.searchMessages(scope, query, 10);
  QVERIFY(headers.ok() && headers.hits.isEmpty());

  const auto results = [&](const MessageSearch &request, qsizetype expected) {
    const auto matches = storage.searchMessages(scope, request, 10);
    QVERIFY2(matches.ok(), qPrintable(matches.detail));
    QCOMPARE(matches.hits.size(), expected);
    for (const auto &row : matches.hits)
      QVERIFY(row.snippet.isEmpty());
  };
  results({.text = QStringLiteral("%_")}, 1);
  results({.exclude = QStringLiteral("%_")}, 2);
  results({.exclude = QStringLiteral("HÉLÈNE")}, 2);
  results({.exclude = QStringLiteral("work@example")}, 2);
  results({.exclude = query.text}, 2);
  results({.exclude = query.text, .includeBody = false}, 3);
  results({.exclude = QStringLiteral("html-only")}, 3);
  results({.exclude = QStringLiteral("private.pdf")}, 3);
  results({.text = QStringLiteral("Résumé"), .exclude = query.text}, 2);
  results({.text = query.text, .exclude = QStringLiteral("HELLO@example")}, 0);
  results({.text = QStringLiteral("Résumé"), .exclude = QStringLiteral("résumé")}, 0);
  results({.exclude = QStringLiteral("20%_off"), .unread = true}, 1);
  results({.text = QStringLiteral("html-only")}, 0);
  results({.text = QStringLiteral("private.pdf")}, 0);
  results({.text = QStringLiteral("work@example")}, 1);
  results({.text = QStringLiteral("hello@example")}, 1);
  results({.text = QStringLiteral("' OR 1=1 --")}, 0);
  results({.recipient = QStringLiteral("\",\"")}, 0);
  results({.sender = QStringLiteral("Hélène"), .recipient = QStringLiteral("missing")}, 0);
  results({.subject = QStringLiteral("résumé")}, 3);
  results({.fromUtcMs = 100, .untilUtcMs = 101}, 1);
  results({.starred = true}, 1);
  results({.unread = true}, 2);
  results({.attachments = true}, 1);
  QVERIFY(storage.cacheMessageText(scope, source.source, u"replacement").ok());
  results({.attachments = true}, 0);
  results({.text = query.text}, 0);
}

void EmaildStorageTest::searchPaginatesAfterLabelDeduplication() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  for (const bool native : {true, false}) {
    auto profile = binding();
    if (native)
      profile.adapterKind = QStringLiteral("gmail-api");
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto inbox = imapFolder();
    const auto label = imapFolder(u"Orders");
    auto first = imapMessage(1, u"Order 1", 300);
    auto also = first;
    first.messageId = QStringLiteral("11111111-1111-4111-8111-111111111111");
    also.messageId = QStringLiteral("22222222-2222-4222-8222-222222222222");
    auto next = imapMessage(2, u"Order 2", 300,
                            QStringLiteral("33333333-3333-4333-8333-333333333333"));
    if (native) {
      first.nativeId = also.nativeId = QStringLiteral("private-order");
      next.nativeId = QStringLiteral("private-next");
    }
    auto batch = imapBatch(inbox.folderId, {first, next});
    if (native) {
      batch.apiPage = ImapEnvelopeBatch::ApiPage::First;
    } else {
      batch.firstUid = 1;
      batch.endUid = batch.uidNext;
    }
    QVERIFY(storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1,
                                  {inbox, label}, batch).ok());
    QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                           imapBatch(label.folderId, {also})).ok());
    const auto copy = storage.readMessage(scope, label.folderId, also.messageId);
    QVERIFY(copy.ok());
    QVERIFY(storage.cacheMessageText(scope, copy.source, u"Stored only in Orders").ok());

    const MessageSearch all{.text = QStringLiteral("order")};
    const auto page = storage.searchMessages(scope, all, 1);
    QVERIFY2(page.ok(), qPrintable(page.detail));
    QCOMPARE(page.hits.size(), 1);
    QCOMPARE(page.hits.first().message.messageId, first.messageId);
    QVERIFY(page.hits.first().message.nativeId.isEmpty());
    const auto older = storage.searchMessages(scope, all, 10, 300, first.messageId);
    QVERIFY2(older.ok(), qPrintable(older.detail));
    QCOMPARE(older.hits.size(), native ? 1 : 2);
    QCOMPARE(older.hits.last().message.messageId, next.messageId);
    const auto body = storage.searchMessages(scope, {.text = QStringLiteral("stored only")}, 10);
    QVERIFY(body.ok());
    QCOMPARE(body.hits.size(), 1);
    QCOMPARE(body.hits.first().message.sourceFolderId, label.folderId);
    const MessageSearch filtered{.text = QStringLiteral("order"), .exclude = QStringLiteral("STORED ONLY")};
    const auto excluded = storage.searchMessages(scope, filtered, 1);
    QVERIFY2(excluded.ok(), qPrintable(excluded.detail));
    QCOMPARE(excluded.hits.size(), 1);
    QCOMPARE(excluded.hits.first().message.messageId, native ? next.messageId : first.messageId);
    auto scopedExclude = filtered;
    scopedExclude.folderId = inbox.folderId;
    QCOMPARE(storage.searchMessages(scope, scopedExclude, 5).hits.size(), 2);
    scopedExclude.folderId = label.folderId;
    const auto missing = storage.searchMessages(scope, scopedExclude, 5);
    QVERIFY(missing.ok() && missing.hits.isEmpty());
    auto folder = all;
    folder.folderId = label.folderId;
    const auto scoped = storage.searchMessages(scope, folder, 10);
    QVERIFY(scoped.ok());
    QCOMPARE(scoped.hits.size(), 1);
    QCOMPARE(scoped.hits.first().message.messageId, also.messageId);
    folder.folderId = id();
    QCOMPARE(storage.searchMessages(scope, folder, 10).error, StorageError::NotFound);
  }
}

void EmaildStorageTest::searchChecksScopeBeforeAndAfterScan() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const MessageSearch query{.subject = QStringLiteral("match")};
  QVERIFY(!storage.activeSearchProfiles());
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  const auto active = storage.activeSearchProfiles();
  QVERIFY(active && active->size() == 1);
  QCOMPARE(active->first().bindingReceipt, scope.bindingReceipt);

  auto inbox = imapFolder();
  QVector<ImapMessageEnvelope> messages;
  for (quint64 uid = 1; uid < 200; ++uid)
    messages.append(imapMessage(uid, u"Match"));
  auto batch = imapBatch(inbox.folderId, messages);
  inbox.totalMessages = messages.size();
  inbox.uidNext = batch.uidNext;
  batch.firstUid = 1;
  batch.endUid = batch.uidNext;
  QVERIFY(storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox}, batch).ok());

  QCOMPARE(storage.searchMessages({scope.profileId, id(), 1}, query, 10).error,
           StorageError::Conflict);
  QCOMPARE(storage.searchMessages({scope.profileId, scope.bindingReceipt, 2}, query, 10).error,
           StorageError::Conflict);
  QCOMPARE(storage.searchMessages(scope, {}, 10).error, StorageError::InvalidValue);
  QCOMPARE(storage.searchMessages(scope, {.text = QString(257, u'a')}, 1).error,
           StorageError::InvalidValue);
  QCOMPARE(storage.searchMessages(scope, {.exclude = QString(257, u'a')}, 1).error,
           StorageError::InvalidValue);
  QCOMPARE(storage.searchMessages(scope, {.exclude = QStringLiteral("  ")}, 1).error,
           StorageError::InvalidValue);
  QCOMPARE(storage.searchMessages(scope, {.fromUtcMs = 20, .untilUtcMs = 20}, 1).error,
           StorageError::InvalidValue);
  QCOMPARE(storage.searchMessages(scope, query, 0).error, StorageError::InvalidValue);
  QCOMPARE(storage.searchMessages(scope, query, maximumImapMessagesPerQuery + 1).error,
           StorageError::InvalidValue);
  QCOMPARE(storage.searchMessages(scope, query, 1, 500).error, StorageError::InvalidValue);
  int checks = 0;
  const auto cancelled = storage.searchMessages(scope, query, 100, 0, {},
                                                [&] { return ++checks == 2; });
  QCOMPARE(cancelled.error, StorageError::Conflict);
  QVERIFY(cancelled.hits.isEmpty() && cancelled.folders.isEmpty());

  // The progress callback runs on the reader. A concurrent pause can complete
  // while SQLite is scanning, and the old grant cannot release the results.
  checks = 0;
  bool paused = false;
  const auto stale = storage.searchMessages(scope, query, 100, 0, {}, [&] {
    if (++checks == 2)
      paused = storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok();
    return false;
  });
  QVERIFY(paused && checks > 2);
  QCOMPARE(stale.error, StorageError::Conflict);
  QVERIFY(stale.hits.isEmpty() && stale.folders.isEmpty());
  const auto remaining = storage.activeSearchProfiles();
  QVERIFY(remaining && remaining->isEmpty());
  QCOMPARE(storage.searchMessages(scope, query, 1).error, StorageError::Conflict);
}

void EmaildStorageTest::cachedLinkReviewFollowsTheMessage() {
  using namespace Qt::StringLiterals;
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto inbox = imapFolder();
  const auto item = imapMessage(7, u"Newsletter");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {inbox}).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                         imapBatch(inbox.folderId, {item})).ok());
  const auto read = [&] { return storage.readMessage(scope, inbox.folderId, item.messageId); };
  const auto source = read().source;
  const auto write = [&](const QString &json) {
    return storage.cacheMessageText(scope, source, u"Example", u"<p>Example</p>", {}, false,
                                    u"loaded", json);
  };
  QVERIFY(write({}).ok());
  const auto path = storage.rootPath() + "/profiles/" + scope.profileId + "/mail.sqlite";
  storage.close();
  QVERIFY(createLegacyDatabase(path,
      "ALTER TABLE message_text DROP COLUMN links_json; PRAGMA user_version=25;"));
  QVERIFY(storage.open().ok());
  QCOMPARE(read().cachedHtml, u"<p>Example</p>"_s);
  QVERIFY(read().cachedLinksJson.isEmpty());
  QCOMPARE(userVersion(path), int(emailStorageSchemaVersion));

  const auto links = QStringLiteral("[{\"label\":\"Example\",\"url\":\"https://example.test/\"}]");
  QVERIFY(write(links).ok());
  storage.close();
  QVERIFY(storage.open().ok());
  QCOMPARE(read().cachedLinksJson, links);
  for (const auto &bad : {u"{"_s, u"{}"_s, u"[null]"_s, links + QString(65536, u' '),
                          QStringLiteral("[{\"label\":\"Example\",\"url\":\"file:///tmp/local\"}]")})
    QCOMPARE(write(bad).error, StorageError::InvalidValue);
  QCOMPARE(read().cachedLinksJson, links);

  // Ignore damaged link metadata without losing the offline text.
  storage.close();
  QVERIFY(createLegacyDatabase(path, "UPDATE message_text SET links_json='[null]'"));
  QVERIFY(storage.open().ok());
  QVERIFY(read().cachedLinksJson.isEmpty());
  QCOMPARE(read().cachedText.value_or(QString{}), u"Example"_s);
  QVERIFY(write(links).ok());
  QVERIFY(storage.cacheMessageText(scope, source, u"Replacement").ok());
  QVERIFY(read().cachedLinksJson.isEmpty());
  QVERIFY(write(links).ok());
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt, 1,
                                         imapBatch(inbox.folderId, {item}, 42)).ok());
  QVERIFY(read().cachedLinksJson.isEmpty());
  QCOMPARE(write(links).error, StorageError::Conflict);
}

void EmaildStorageTest::bodyCacheIsBoundedAndIsolated() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.reconcileProfile(profile).ok());
  auto inbox = imapFolder();
  inbox.uidNext = 150;
  auto page = imapBatch(inbox.folderId, {});
  page.firstUid = 1;
  page.endUid = page.uidNext = inbox.uidNext;
  for (quint64 uid = 1; uid <= 129; ++uid)
    page.messages.append(imapMessage(uid, u"Test"));
  inbox.totalMessages = page.messages.size();
  const auto applied = storage.applyImapSync(scope.profileId, scope.bindingReceipt,
                                            1, {inbox}, page);
  QVERIFY2(applied.ok(), qPrintable(applied.detail));
  const auto read = [&](int index) {
    return storage.readMessage(scope, inbox.folderId, page.messages.at(index).messageId);
  };
  const auto source = read(0).source;
  QVERIFY(!storage.readMessage(scope, id(), source.messageId).ok());
  QVERIFY(!storage.readMessage({id(), scope.bindingReceipt, 1}, inbox.folderId,
                               source.messageId).ok());
  QVERIFY(!storage.cacheMessageText({scope.profileId, id(), 1}, source, u"wrong").ok());
  QVERIFY(!storage.cacheMessageText({scope.profileId, scope.bindingReceipt, 2},
                                    source, u"wrong").ok());
  QVERIFY(!storage.cacheMessageText(scope, source, QString(262145, u'é')).ok());
  QVERIFY(!storage.cacheMessageText(scope, source, QString(8, QChar::Null)).ok());
  QVERIFY(!storage.cacheMessageText(scope, source, u"text", QString(262145, u'é')).ok());
  QVERIFY(!storage.cacheMessageText(scope, source, {}, u"<b>no fallback</b>").ok());
  QVERIFY(storage.cacheMessageText(scope, source, QString(262144, u'é')).ok());
  QCOMPARE(read(0).cachedText.value_or(QString{}).size(), 262144);
  for (int i = 1; i < 129; ++i)
    QVERIFY(storage.cacheMessageText(scope, read(i).source, u"Body").ok());
  QVERIFY(read(0).ok() && !read(0).cachedText);
  QVERIFY(read(1).cachedText.has_value());
  const auto newest = read(128).source;
  auto replacement = imapBatch(inbox.folderId, {page.messages.last()}, 42);
  QVERIFY(storage.applyImapEnvelopeBatch(scope.profileId, scope.bindingReceipt,
                                        1, replacement).ok());
  QVERIFY(!read(128).cachedText);
  QVERIFY(!storage.cacheMessageText(scope, newest, u"stale UID").ok());
  const auto current = read(128).source;
  QVERIFY(storage.cacheMessageText(scope, current, u"retire me").ok());
  QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 2).ok());
  QVERIFY(!read(128).ok());
  QVERIFY(!storage.cacheMessageText(scope, current, u"late").ok());
  const auto retired = storage.retireProfile(scope.profileId, scope.bindingReceipt, 2,
                                             QStringLiteral("remove-empty"));
  QVERIFY2(retired.ok() && retired.removed, qPrintable(retired.detail));
}

void EmaildStorageTest::migratesProfileV2MailboxRowsWithoutGenerationLeak() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profile = binding();
  const auto profileRoot = root + QStringLiteral("/profiles/") +
                           profile.profileId;
  const auto databasePath = profileRoot + QStringLiteral("/mail.sqlite");
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
  }
  for (const auto &suffix : {QString{}, QStringLiteral("-wal"),
                             QStringLiteral("-shm")})
    QFile::remove(databasePath + suffix);

  const auto oldFolder = id();
  const auto oldMessage = id();
  const auto schema = QString::fromLatin1(R"SQL(
CREATE TABLE sending_identities(identity_id TEXT PRIMARY KEY,display_name TEXT NOT NULL,address TEXT NOT NULL,signature TEXT NOT NULL DEFAULT '');
CREATE TABLE folders(folder_id TEXT PRIMARY KEY,provider_id TEXT NOT NULL,server_name TEXT NOT NULL,local_alias TEXT NOT NULL DEFAULT '',special_use TEXT NOT NULL DEFAULT 'none');
CREATE TABLE messages(message_id TEXT PRIMARY KEY,provider_id TEXT NOT NULL,folder_id TEXT,thread_id TEXT NOT NULL DEFAULT '',rfc_message_id TEXT NOT NULL DEFAULT '',sender TEXT NOT NULL DEFAULT '',recipients TEXT NOT NULL DEFAULT '',subject TEXT NOT NULL DEFAULT '',received_utc_ms INTEGER NOT NULL DEFAULT 0,flags INTEGER NOT NULL DEFAULT 0,junk_origin TEXT NOT NULL DEFAULT 'unclassified',notification_state TEXT NOT NULL DEFAULT 'none');
CREATE TABLE mime_parts(part_id TEXT PRIMARY KEY,message_id TEXT NOT NULL,parent_part_id TEXT,media_type TEXT NOT NULL,content_object TEXT NOT NULL DEFAULT '',attachment_name TEXT NOT NULL DEFAULT '');
CREATE TABLE sync_state(resource_id TEXT PRIMARY KEY,cursor TEXT NOT NULL DEFAULT '',capabilities TEXT NOT NULL DEFAULT '',updated_utc_ms INTEGER NOT NULL DEFAULT 0);
CREATE TABLE drafts(draft_id TEXT PRIMARY KEY,revision INTEGER NOT NULL,subject TEXT NOT NULL,plain_body TEXT NOT NULL,dirty INTEGER NOT NULL,updated_utc_ms INTEGER NOT NULL);
CREATE TABLE draft_revisions(draft_id TEXT NOT NULL,revision INTEGER NOT NULL,subject TEXT NOT NULL,plain_body TEXT NOT NULL,updated_utc_ms INTEGER NOT NULL,PRIMARY KEY(draft_id,revision));
CREATE TABLE outbox(outbox_id TEXT PRIMARY KEY,draft_id TEXT NOT NULL,binding_receipt TEXT NOT NULL,state TEXT NOT NULL,created_utc_ms INTEGER NOT NULL,updated_utc_ms INTEGER NOT NULL);
CREATE TABLE outbox_recipients(outbox_id TEXT NOT NULL,recipient_id TEXT NOT NULL,state TEXT NOT NULL,PRIMARY KEY(outbox_id,recipient_id));
CREATE TABLE offline_mutations(mutation_id TEXT PRIMARY KEY,kind TEXT NOT NULL,state TEXT NOT NULL,created_utc_ms INTEGER NOT NULL,updated_utc_ms INTEGER NOT NULL);
INSERT INTO folders VALUES('%1','fixture','Legacy/Inbox','','inbox');
INSERT INTO messages VALUES('%2','fixture','%1','','','legacy@example.test','','Legacy envelope',1,0,'unclassified','none');
PRAGMA user_version=2;
)SQL")
                          .arg(oldFolder, oldMessage)
                          .toUtf8();
  QVERIFY(createLegacyDatabase(databasePath, schema));

  EmailStorage migrated(root);
  const auto opened = migrated.open();
  QVERIFY2(opened.ok(), qPrintable(opened.detail));
  const auto hidden = migrated.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY2(hidden.ok(), qPrintable(hidden.detail));
  QVERIFY(hidden.folders.isEmpty());
  QCOMPARE(userVersion(databasePath), int(emailStorageSchemaVersion));
  QCOMPARE(scalar(databasePath, "SELECT count(*) FROM folders"), qint64(1));
  QCOMPARE(scalar(databasePath,
                  "SELECT count(*) FROM messages WHERE subject='Legacy envelope'"),
           qint64(1));
  QCOMPARE(scalar(databasePath,
                  "SELECT count(*) FROM folders WHERE binding_generation=0"),
           qint64(1));

  const auto replacement = imapFolder();
  const auto replaced = migrated.replaceImapFolderInventory(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      {replacement});
  QVERIFY2(replaced.ok(), qPrintable(replaced.detail));
  QCOMPARE(scalar(databasePath, "SELECT count(*) FROM folders"), qint64(1));
  QCOMPARE(scalar(databasePath, "SELECT count(*) FROM messages"), qint64(0));
  QCOMPARE(scalar(databasePath,
                  "SELECT count(*) FROM folders WHERE binding_generation=1"),
           qint64(1));
}

void EmaildStorageTest::imapBatchesRollbackAndEnforceBounds() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  const auto inbox = imapFolder();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceImapFolderInventory(
                     profile.profileId, profile.bindingReceipt,
                     profile.bindingGeneration, {inbox})
              .ok());
  const auto baseline = imapMessage(10, u"Baseline");
  QVERIFY(storage.applyImapEnvelopeBatch(
                     profile.profileId, profile.bindingReceipt,
                     profile.bindingGeneration,
                     imapBatch(inbox.folderId, {baseline}, 41, u"baseline"))
              .ok());

  const auto splitLine = imapMessage(11, u"Bad\nheader");
  QCOMPARE(storage.applyImapEnvelopeBatch(
                       profile.profileId, profile.bindingReceipt,
                       profile.bindingGeneration, imapBatch(inbox.folderId, {splitLine}))
               .error, StorageError::InvalidValue);
  auto malformed = imapMessage(11, u"Malformed");
  malformed.keywords = {QStringLiteral("not a keyword")};
  const auto malformedResult = storage.applyImapEnvelopeBatch(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      imapBatch(inbox.folderId, {malformed}, 41, u"malformed"));
  QCOMPARE(malformedResult.error, StorageError::InvalidValue);

  int cancellationChecks = 0;
  const auto cancelled = storage.applyImapEnvelopeBatch(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      imapBatch(inbox.folderId,
                {imapMessage(12, u"First partial"),
                 imapMessage(13, u"Second partial")},
                41, u"cancelled"),
      [&cancellationChecks]() { return ++cancellationChecks == 3; });
  QCOMPARE(cancelled.error, StorageError::Conflict);
  QCOMPARE(cancelled.detail, QStringLiteral("imap-sync-cancelled"));

  const auto afterRollback = storage.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      inbox.folderId, maximumImapMessagesPerQuery);
  QVERIFY(afterRollback.ok());
  QCOMPARE(afterRollback.messages.size(), 1);
  QCOMPARE(afterRollback.messages.front().messageId, baseline.messageId);
  const auto foldersAfterRollback = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(foldersAfterRollback.ok());
  QCOMPARE(foldersAfterRollback.folders.front().syncCursor,
           QStringLiteral("baseline"));

  QVector<ImapFolderInventoryEntry> tooManyFolders;
  tooManyFolders.resize(maximumImapFolders + 1);
  QCOMPARE(storage.replaceImapFolderInventory(
                       profile.profileId, profile.bindingReceipt,
                       profile.bindingGeneration, tooManyFolders)
               .error,
           StorageError::InvalidValue);
  QVector<ImapMessageEnvelope> tooManyMessages;
  tooManyMessages.resize(maximumImapEnvelopesPerBatch + 1);
  QCOMPARE(storage.applyImapEnvelopeBatch(
                       profile.profileId, profile.bindingReceipt,
                       profile.bindingGeneration,
                       imapBatch(inbox.folderId, tooManyMessages))
               .error,
           StorageError::InvalidValue);
  QCOMPARE(storage.queryImapMessages(
                       profile.profileId, profile.bindingReceipt,
                       profile.bindingGeneration, inbox.folderId,
                       maximumImapMessagesPerQuery + 1)
               .error,
           StorageError::InvalidValue);
  auto invalidCounts = inbox;
  invalidCounts.totalMessages = 1;
  invalidCounts.unreadMessages = 2;
  QCOMPARE(storage.replaceImapFolderInventory(
                       profile.profileId, profile.bindingReceipt,
                       profile.bindingGeneration, {invalidCounts})
               .error,
           StorageError::InvalidValue);
  QCOMPARE(storage.queryImapMessages(
                       profile.profileId, profile.bindingReceipt,
                       profile.bindingGeneration, inbox.folderId, 0)
               .error,
           StorageError::InvalidValue);
}

void EmaildStorageTest::imapAuthorityGenerationAndProfileIsolation() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  auto first = binding();
  const auto second = binding();
  const auto sharedFolderId = id();
  const auto firstInbox = imapFolder(u"INBOX", sharedFolderId);
  const auto secondInbox = imapFolder(u"INBOX", sharedFolderId);
  QVERIFY(storage.reconcileProfile(first).ok());
  QVERIFY(storage.reconcileProfile(second).ok());
  QVERIFY(storage.replaceImapFolderInventory(
                     first.profileId, first.bindingReceipt,
                     first.bindingGeneration, {firstInbox})
              .ok());
  QVERIFY(storage.replaceImapFolderInventory(
                     second.profileId, second.bindingReceipt,
                     second.bindingGeneration, {secondInbox})
              .ok());
  QVERIFY(storage.applyImapEnvelopeBatch(
                     first.profileId, first.bindingReceipt,
                     first.bindingGeneration,
                     imapBatch(sharedFolderId,
                               {imapMessage(1, u"First profile")}, 41,
                               u"first"))
              .ok());
  QVERIFY(storage.applyImapEnvelopeBatch(
                     second.profileId, second.bindingReceipt,
                     second.bindingGeneration,
                     imapBatch(sharedFolderId,
                               {imapMessage(1, u"Second profile")}, 41,
                               u"second"))
              .ok());
  const auto firstMessages = storage.queryImapMessages(
      first.profileId, first.bindingReceipt, first.bindingGeneration,
      sharedFolderId, 10);
  const auto secondMessages = storage.queryImapMessages(
      second.profileId, second.bindingReceipt, second.bindingGeneration,
      sharedFolderId, 10);
  QVERIFY(firstMessages.ok());
  QVERIFY(secondMessages.ok());
  QCOMPARE(firstMessages.messages.front().subject,
           QStringLiteral("First profile"));
  QCOMPARE(secondMessages.messages.front().subject,
           QStringLiteral("Second profile"));

  QCOMPARE(storage.queryImapFolders(first.profileId, id(),
                                    first.bindingGeneration)
               .error,
           StorageError::Conflict);
  QCOMPARE(storage.queryImapFolders(first.profileId, first.bindingReceipt, 2)
               .error,
           StorageError::Conflict);
  QCOMPARE(storage.applyImapEnvelopeBatch(
                       first.profileId, id(), first.bindingGeneration,
                       imapBatch(sharedFolderId,
                                 {imapMessage(2, u"Stale receipt")}))
               .error,
           StorageError::Conflict);

  QVERIFY(storage.prepareProfilePause(first.profileId, first.bindingReceipt, 9)
              .ok());
  QVERIFY(storage.queryImapMessages(first.profileId, first.bindingReceipt,
                                   first.bindingGeneration, sharedFolderId, 10)
              .ok());
  QCOMPARE(storage.applyImapEnvelopeBatch(
                       first.profileId, first.bindingReceipt,
                       first.bindingGeneration,
                       imapBatch(sharedFolderId,
                                 {imapMessage(2, u"Paused write")}))
               .error,
           StorageError::Conflict);

  const auto oldReceipt = first.bindingReceipt;
  first.bindingReceipt = id();
  first.bindingGeneration = 2;
  first.activationState = QStringLiteral("active");
  first.backgroundEnabled = true;
  QVERIFY(storage.reconcileProfile(first).ok());
  QCOMPARE(storage.queryImapFolders(first.profileId, oldReceipt, 1).error,
           StorageError::Conflict);
  const auto newGenerationBeforeInventory = storage.queryImapFolders(
      first.profileId, first.bindingReceipt, first.bindingGeneration);
  QVERIFY(newGenerationBeforeInventory.ok());
  QVERIFY(newGenerationBeforeInventory.folders.isEmpty());
  auto replacementInbox = imapFolder();
  QVERIFY(storage.replaceImapFolderInventory(
                     first.profileId, first.bindingReceipt,
                     first.bindingGeneration, {replacementInbox})
              .ok());
  QVERIFY(storage.applyImapEnvelopeBatch(
                     first.profileId, first.bindingReceipt,
                     first.bindingGeneration,
                     imapBatch(replacementInbox.folderId,
                               {imapMessage(1, u"New generation")}, 41,
                               u"generation-2"))
              .ok());
  const auto firstDatabase = root + QStringLiteral("/profiles/") +
                             first.profileId + QStringLiteral("/mail.sqlite");
  QCOMPARE(scalar(firstDatabase, "SELECT count(*) FROM folders"), qint64(1));
  QCOMPARE(scalar(firstDatabase, "SELECT count(*) FROM messages"), qint64(1));
  const auto secondStillPresent = storage.queryImapMessages(
      second.profileId, second.bindingReceipt, second.bindingGeneration,
      sharedFolderId, 10);
  QVERIFY(secondStillPresent.ok());
  QCOMPARE(secondStillPresent.messages.front().subject,
           QStringLiteral("Second profile"));
  QVERIFY(storage.prepareProfilePause(second.profileId, second.bindingReceipt,
                                      12)
              .ok());
  const auto retained = storage.retireProfile(
      second.profileId, second.bindingReceipt, 12, u"retain");
  QVERIFY2(retained.ok(), qPrintable(retained.detail));
  QVERIFY(!retained.removed);
  QCOMPARE(storage.queryImapFolders(second.profileId, second.bindingReceipt,
                                    second.bindingGeneration)
               .error,
           StorageError::Conflict);
}

void EmaildStorageTest::selectedFolderMayRewind_data() {
  QTest::addColumn<QString>("mode");
  for (const auto *mode : {"forward", "background", "older", "exact", "modseq", "listing", "unconfirmed"})
    QTest::newRow(mode) << QString::fromLatin1(mode);
}

void EmaildStorageTest::selectedFolderMayRewind() {
  QFETCH(QString, mode);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  auto folder = imapFolder();
  const auto key = folder.folderId;
  auto lower = imapMessage(71, u"lower");
  auto upper = imapMessage(99, u"upper");
  auto batch = imapBatch(key, {lower, upper}, 41, u"100");
  batch.firstUid = 71;
  batch.uidNext = batch.endUid = 100;
  const auto commit = [&] {
    return storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {folder}, batch);
  };
  QVERIFY(commit().ok());
  const auto read = [&](const auto &item) { return storage.readMessage(scope, key, item.messageId); };
  const auto due = (QDateTime::currentMSecsSinceEpoch() / 60000 + 5) * 60000;
  for (const auto &item : {lower, upper}) {
    QVERIFY(storage.cacheMessageText(scope, read(item).source, u"cached").ok());
    QVERIFY(storage.setSnooze(scope, key, item.messageId, 0, due).ok());
  }
  const auto state = [&] {
    return storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 1).folders.first();
  };
  folder.uidNext = mode == "modseq" ? 101 : 80;
  folder.highestModSequence = 250;
  if (mode == "listing") {
    folder.totalMessages = folder.unreadMessages = 0;
    QVERIFY(storage.replaceImapFolderInventory(scope.profileId, scope.bindingReceipt, 1, {folder}).ok());
    QCOMPARE(state().syncCursor, QStringLiteral("100"));
    QVERIFY(read(upper).cachedText.has_value());
    return;
  }
  if (mode == "unconfirmed") {
    batch.uidNext = 0;
    batch.endUid = 80;
    batch.cursor = QStringLiteral("80");
    batch.messages = {lower};
    QVERIFY(commit().ok());
    QCOMPARE(state().syncCursor, QStringLiteral("100"));
    QVERIFY(read(upper).cachedText.has_value());
    QCOMPARE(storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, {}, 20,
        0, {}, u"snoozed").messages.size(), 2);
    return;
  }
  batch.older = mode == "older";
  batch.exactLookup = mode == "exact";
  batch.background = mode == "background";
  batch.firstUid = mode == "modseq" ? 100 : 79;
  batch.uidNext = batch.endUid = folder.uidNext;
  batch.cursor = batch.older ? QStringLiteral("100") : QString::number(batch.endUid);
  batch.highestModSequence = folder.highestModSequence;
  batch.messages = {imapMessage(batch.firstUid, u"fresh")};
  QVERIFY(commit().ok());
  QCOMPARE(state().folder.highestModSequence, 250ULL);
  QCOMPARE(state().syncCursor, QString::number(batch.uidNext));
  QVERIFY(read(lower).cachedText.has_value());
  QVERIFY(storage.queryImapMessages(scope.profileId, scope.bindingReceipt, 1, {}, 20,
      0, {}, u"snoozed").messages.size() == (mode == "modseq" ? 2 : 1));
  if (mode == "modseq") {
    QVERIFY(read(upper).cachedText.has_value());
    return;
  }
  QVERIFY(!read(upper).ok());
  auto reused = upper;
  reused.rfcMessageId = QStringLiteral("<replacement@example.test>");
  auto duplicate = imapMessage(81, u"duplicate");
  duplicate.rfcMessageId = upper.rfcMessageId;
  folder.uidNext = 100;
  batch = imapBatch(key, {duplicate, reused}, 41, u"100");
  batch.background = true;
  batch.firstUid = 80;
  batch.uidNext = batch.endUid = 100;
  const auto restored = commit();
  QVERIFY(restored.ok());
  QCOMPARE(restored.newMessageIds, QStringList{reused.messageId});
  QVERIFY(read(reused).ok() && !read(reused).cachedText);
  QVERIFY(commit().newMessageIds.isEmpty());
}

void EmaildStorageTest::imapUidValidityResetIsTransactional() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  const auto inbox = imapFolder();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.replaceImapFolderInventory(
                     profile.profileId, profile.bindingReceipt,
                     profile.bindingGeneration, {inbox})
              .ok());
  auto regressiveInventory = inbox;
  regressiveInventory.uidNext = 90;
  regressiveInventory.highestModSequence = 400;
  QVERIFY(storage.replaceImapFolderInventory(
                     profile.profileId, profile.bindingReceipt,
                     profile.bindingGeneration, {regressiveInventory})
              .ok());
  auto folders = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(folders.ok());
  QCOMPARE(folders.folders.front().folder.uidNext, quint64(100));
  QCOMPARE(folders.folders.front().folder.highestModSequence, quint64(500));
  QVERIFY(storage.applyImapEnvelopeBatch(
                     profile.profileId, profile.bindingReceipt,
                     profile.bindingGeneration,
                     imapBatch(inbox.folderId,
                               {imapMessage(70, u"Old one"),
                                imapMessage(71, u"Old two")},
                               41, u"old-cursor"))
              .ok());

  int cancellationChecks = 0;
  const auto cancelledReset = storage.applyImapEnvelopeBatch(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      imapBatch(inbox.folderId, {imapMessage(1, u"Cancelled reset")}, 42,
                u"cancelled-reset"),
      [&cancellationChecks]() { return ++cancellationChecks == 3; });
  QCOMPARE(cancelledReset.error, StorageError::Conflict);
  auto messages = storage.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      inbox.folderId, 10);
  QVERIFY(messages.ok());
  QCOMPARE(messages.messages.size(), 2);
  folders = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(folders.ok());
  QCOMPARE(folders.folders.front().folder.uidValidity, quint64(41));
  QCOMPARE(folders.folders.front().syncCursor, QStringLiteral("old-cursor"));

  const auto reset = storage.applyImapEnvelopeBatch(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      imapBatch(inbox.folderId, {imapMessage(1, u"New validity")}, 42,
                u"new-cursor"));
  QVERIFY2(reset.ok(), qPrintable(reset.detail));
  QVERIFY(reset.uidValidityReset);
  messages = storage.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      inbox.folderId, 10);
  QVERIFY(messages.ok());
  QCOMPARE(messages.messages.size(), 1);
  QCOMPARE(messages.messages.front().subject, QStringLiteral("New validity"));

  ImapEnvelopeBatch emptyReset{.folderId = inbox.folderId,
                               .uidValidity = 43,
                               .uidNext = 1,
                               .highestModSequence = 0,
                               .cursor = QStringLiteral("must-not-advance")};
  const auto resetWithoutRows = storage.applyImapEnvelopeBatch(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      emptyReset);
  QVERIFY2(resetWithoutRows.ok(), qPrintable(resetWithoutRows.detail));
  QVERIFY(resetWithoutRows.uidValidityReset);
  QVERIFY(resetWithoutRows.cursor.isEmpty());
  messages = storage.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      inbox.folderId, 10);
  QVERIFY(messages.ok());
  QVERIFY(messages.messages.isEmpty());
  folders = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(folders.ok());
  QCOMPARE(folders.folders.front().folder.uidValidity, quint64(43));
  QCOMPARE(folders.folders.front().folder.uidNext, quint64(1));
  QCOMPARE(folders.folders.front().folder.highestModSequence, quint64(0));
  QVERIFY(folders.folders.front().syncCursor.isEmpty());

  ImapEnvelopeBatch emptySameValidity{.folderId = inbox.folderId,
                                      .uidValidity = 43,
                                      .uidNext = 2,
                                      .highestModSequence = 0,
                                      .cursor = QStringLiteral("still-no")};
  QVERIFY(storage.applyImapEnvelopeBatch(
                     profile.profileId, profile.bindingReceipt,
                     profile.bindingGeneration, emptySameValidity)
              .ok());
  folders = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(folders.ok());
  QCOMPARE(folders.folders.front().folder.uidNext, quint64(2));
  QCOMPARE(folders.folders.front().folder.highestModSequence, quint64(0));
  QVERIFY(folders.folders.front().syncCursor.isEmpty());

  auto inventoryReset = inbox;
  inventoryReset.uidValidity = 44;
  inventoryReset.uidNext = 0;
  inventoryReset.highestModSequence = 0;
  QVERIFY(storage.replaceImapFolderInventory(
                     profile.profileId, profile.bindingReceipt,
                     profile.bindingGeneration, {inventoryReset})
              .ok());
  folders = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(folders.ok());
  QCOMPARE(folders.folders.front().folder.uidValidity, quint64(44));
  QCOMPARE(folders.folders.front().folder.uidNext, quint64(0));
  QCOMPARE(folders.folders.front().folder.highestModSequence, quint64(0));
  QVERIFY(folders.folders.front().syncCursor.isEmpty());
}

void EmaildStorageTest::migratesProfileV5WithDraftAndAttachments() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                        profile.profileId + QStringLiteral("/mail.sqlite");
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  LocalDraft draft{.draftId = id(), .bcc = QStringLiteral("Private"),
                   .plainBody = QStringLiteral("Saved text"), .interrupted = true};
  draft.attachments = QVector<DraftAttachment>{
      {id(), QStringLiteral("note.txt"), QByteArray("Saved attachment")}};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto created = storage.readDraft(scope, draft.draftId).draft.createdUtcMs;
  storage.close();
  QVERIFY(restoreLegacyMailboxSchema(database));
  QCOMPARE(userVersion(database), 5);
  QVERIFY(storage.open().ok());
  const auto inbox = imapFolder();
  auto batch = imapBatch(inbox.folderId, {imapMessage(95, u"New arrival")});
  batch.firstUid = 90;
  batch.endUid = batch.uidNext;
  const auto saved = storage.applyImapSync(profile.profileId, profile.bindingReceipt,
                                           1, {inbox}, batch);
  QVERIFY2(saved.ok(), qPrintable(saved.detail));
  QCOMPARE(userVersion(database), int(emailStorageSchemaVersion));
  const auto loaded = storage.readDraft(scope, draft.draftId);
  QVERIFY(loaded.ok() && loaded.draft.interrupted);
  QCOMPARE(loaded.draft.revision, quint64(1));
  QCOMPARE(loaded.draft.createdUtcMs, created);
  QCOMPARE(loaded.draft.bcc, draft.bcc);
  QCOMPARE(loaded.draft.plainBody, draft.plainBody);
  QVERIFY(loaded.draft.attachments && loaded.draft.attachments->size() == 1);
  QCOMPARE(loaded.draft.attachments->front().data, draft.attachments->front().data);
}

void EmaildStorageTest::imapInventoryAndPageCommitTogether() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  const auto profile = binding();
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  auto inbox = imapFolder();
  const auto archive = imapFolder(u"Archive");
  const auto snapshot = [&] {
    return storage.queryImapFolders(profile.profileId, profile.bindingReceipt, 1);
  };
  const auto messages = [&] {
    return storage.queryImapMessages(profile.profileId, profile.bindingReceipt,
                                     1, inbox.folderId, 50);
  };
  const auto save = [&](const ImapEnvelopeBatch &batch) {
    return storage.applyImapSync(profile.profileId, profile.bindingReceipt,
                                  1, {inbox}, batch);
  };
  const auto older = imapMessage(2, u"Older");
  auto newer = imapMessage(8, u"Newer 🌍", 1'700'000'100'000LL);
  newer.recipients.append(newer.recipients.front());
  auto page = imapBatch(inbox.folderId, {older, imapMessage(7, u"Deleted"), newer});
  page.firstUid = 1;
  page.endUid = 100;
  QVERIFY(storage.applyImapSync(profile.profileId, profile.bindingReceipt, 1,
                                {inbox, archive}, page).ok());
  const auto before = snapshot();
  QVERIFY(before.ok());
  QCOMPARE(before.folders.size(), 2);

  // The returned UID lies outside the authoritative window. Even the
  // folder deletion and UIDVALIDITY change must roll back on this failure.
  page.firstUid = 7;
  page.uidValidity = inbox.uidValidity = 42;
  QCOMPARE(save(page).error, StorageError::InvalidValue);
  QCOMPARE(snapshot().folders, before.folders);
  QCOMPARE(messages().messages.size(), 3);
  page.messages = {newer};
  int checks = 0;
  const auto cancelled = storage.applyImapSync(
      profile.profileId, profile.bindingReceipt, 1, {inbox}, page,
      [&checks] { return ++checks == 4; });
  QCOMPARE(cancelled.error, StorageError::Conflict);
  QCOMPARE(snapshot().folders, before.folders);
  QCOMPARE(messages().messages.size(), 3);

  page.uidValidity = inbox.uidValidity = 41;
  QVERIFY(save(page).ok());
  QCOMPARE(snapshot().folders.size(), 1);
  QCOMPARE(messages().messages, (QVector<ImapMessageEnvelope>{newer, older}));
  page.messages.clear();
  page.cursor = QStringLiteral("100");
  QVERIFY(save(page).ok());
  QCOMPARE(messages().messages, QVector<ImapMessageEnvelope>{older});
  QCOMPARE(snapshot().folders.front().syncCursor, page.cursor);
  inbox.totalMessages = inbox.unreadMessages = 0;
  QVERIFY(save(page).ok());
  QVERIFY(messages().messages.isEmpty());
  inbox.totalMessages = 1;
  page.messages = {newer};
  QVERIFY(save(page).ok());
  page.uidValidity = inbox.uidValidity = 43;
  page.messages = {imapMessage(9, u"Different mailbox")};
  const auto reset = save(page);
  QVERIFY(reset.ok() && reset.uidValidityReset);
  QCOMPARE(messages().messages, page.messages);
}

void EmaildStorageTest::imapCacheDoesNotBlockExplicitRemoval() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  for (bool withDraft : {false, true}) {
    auto profile = binding();
    if (withDraft)
      profile.adapterKind = QStringLiteral("proton-mail-bridge");
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto inbox = imapFolder();
    auto page = imapBatch(inbox.folderId, {imapMessage(3, u"Cached")});
    page.firstUid = 1;
    page.endUid = 100;
    QVERIFY(storage.applyImapSync(profile.profileId, profile.bindingReceipt, 1,
                                  {inbox}, page).ok());
    if (withDraft)
      QVERIFY(storage.saveDraft(profile.profileId, id(), 0, u"Local", u"Keep").ok());
    QVERIFY(storage.prepareProfilePause(profile.profileId, profile.bindingReceipt, 5).ok());
    const auto database = storage.rootPath() + QStringLiteral("/profiles/") +
                          profile.profileId + QStringLiteral("/mail.sqlite");
    QCOMPARE(scalar(database, "SELECT count(*) FROM messages"), qint64(1));
    const auto removed = storage.retireProfile(profile.profileId,
                                               profile.bindingReceipt, 5,
                                               u"remove-empty");
    QVERIFY2(removed.ok(), qPrintable(removed.detail));
    QCOMPARE(removed.removed, !withDraft);
    QCOMPARE(removed.storedItems > 0, withDraft);
    QCOMPARE(QFileInfo::exists(database), withDraft);
    if (withDraft) {
      QCOMPARE(scalar(database, "SELECT count(*) FROM drafts"), qint64(1));
      QCOMPARE(scalar(database, "SELECT count(*) FROM messages"), qint64(1));
    }
  }
}

QTEST_GUILESS_MAIN(EmaildStorageTest)
#include "emaild_storage_test.moc"
