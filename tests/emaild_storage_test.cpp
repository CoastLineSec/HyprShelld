#include "emaild/email_engine_service.h"
#include "emaild/email_quiescence_recovery.h"
#include "emaild/email_storage.h"
#include "email_attachment.h"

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

#include <limits>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace HyprShelld::Emaild;
namespace Attachment = HyprShelld::EmailAttachment;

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
  void draftPersistenceAndPagination();
  void draftSearchFiltersBeforePagination();
  void draftCreatedOrderSurvivesMigrationAndEdits();
  void discardDraftSelectionIsAtomic();
  void draftScopeAndOutboxProtection();
  void draftValidationAndHistory();
  void localAttachmentsFollowTheDraft();
  void attachmentLimitsAndIsolation();
  void attachmentStorageFailureRollsBackText();
  void migratesTextDraftsWithoutChangingRevision();
  void upgradesExistingLocalDrafts();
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

  const auto profile = binding();
  const auto reconciled = storage.reconcileProfile(profile);
  QVERIFY2(reconciled.ok(), qPrintable(reconciled.detail));
  QCOMPARE(reconciled.revision, quint64(2));
  requirePrivateTree(root, profile.profileId);
  QCOMPARE(userVersion(root + QStringLiteral("/catalog.sqlite")), 4);
  QCOMPARE(userVersion(root + QStringLiteral("/profiles/") + profile.profileId +
                       QStringLiteral("/mail.sqlite")),
           5);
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
  QCOMPARE(userVersion(database), 5);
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
  QCOMPARE(userVersion(database), 5);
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
  QCOMPARE(userVersion(database), 5);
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

void EmaildStorageTest::interruptedDraftRecovery() {
  QTemporaryDir temporary;
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  const auto profile = binding();
  const DraftScope scope{profile.profileId, profile.bindingReceipt, 1};
  LocalDraft draft{.draftId = id(), .plainBody = QStringLiteral("Keep this"),
                   .interrupted = true};
  const auto attachmentId = id();
  draft.attachments = QVector<DraftAttachment>{
      {attachmentId, QStringLiteral("original.txt"), QByteArray("Keep this file")}};
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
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
  QCOMPARE(userVersion(root + QStringLiteral("/catalog.sqlite")), 4);
  QCOMPARE(userVersion(profileRoot + QStringLiteral("/mail.sqlite")), 5);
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
  const auto draft = id();
  {
    EmailStorage storage(root);
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
  }

  const pid_t child = ::fork();
  QVERIFY(child >= 0);
  if (child == 0) {
    EmailStorage storage(root);
    if (!storage.open().ok() ||
        !storage.saveDraft(profile.profileId, draft, 0, u"crash subject",
                           u"crash body")
             .ok() ||
        !storage.queueOutbox(profile.profileId, id(), draft,
                             profile.bindingReceipt)
             .ok())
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
  QCOMPARE(service.SetPreferences(id(), storage.snapshot().revision, preferences),
           qulonglong(0));
  QVERIFY(!allStoredBytes(root).contains(sentinel));
  const auto projected = service.GetSnapshot();
  const auto serialized = QJsonDocument::fromVariant(projected).toJson();
  QVERIFY(!serialized.contains(sentinel));
}

QTEST_GUILESS_MAIN(EmaildStorageTest)
#include "emaild_storage_test.moc"
