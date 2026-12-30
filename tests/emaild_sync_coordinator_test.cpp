#include <QElapsedTimer>
#include "emaild/imap_sync_coordinator.h"

#ifdef signals
#undef signals
#endif
#include <gio/gio.h>

#include <QDBusPendingCallWatcher>
#include <QDBusArgument>
#include <QDirIterator>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <atomic>

using namespace HyprShelld::Emaild;
namespace EmailCredentialLease = HyprShelld::EmailCredentialLease;

namespace {

constexpr auto secretSentinel = "HSD_EMAILD_COORDINATOR_SECRET_9125";

[[nodiscard]] QString id() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces).toLower();
}

[[nodiscard]] EmailProfileBinding binding() {
  return {
      .profileId = id(),
      .accountId = id(),
      .serviceConnectionId = id(),
      .providerId = QStringLiteral("fixture"),
      .displayName = QStringLiteral("Fixture mailbox"),
      .adapterKind = QStringLiteral("imap-smtp"),
      .bindingReceipt = id(),
      .bindingGeneration = 7,
      .activationState = QStringLiteral("active"),
      .backgroundEnabled = true,
  };
}

[[nodiscard]] EmailCredentialLeaseResult
leaseFor(const EmailCredentialLease::Request &request) {
  EmailCredentialLeaseResult result;
  result.granted = true;
  result.requestId = request.requestId;
  result.profileId = request.profileId;
  result.role = request.role;
  result.bindingReceipt = request.bindingReceipt;
  result.bindingGeneration = request.bindingGeneration;
  result.credentialGeneration = id();
  result.loginName = QStringLiteral("reader@example.test");
  result.endpoint = {
      .protocol = QStringLiteral("imap"),
      .host = QStringLiteral("imap.example.test"),
      .port = 993,
      .transportSecurity = QStringLiteral("tls"),
  };
  result.audience = EmailCredentialLease::canonicalEndpointAuthority(
      result.endpoint, request.role);
  result.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 60'000;
  result.secret = SecureLeaseBytes(QByteArray(secretSentinel));
  return result;
}

[[nodiscard]] ImapFolderMetadata inbox(const quint64 uidNext = 16) {
  return {
      .serverIdentity = QStringLiteral("INBOX"),
      .displayName = QStringLiteral("Inbox"),
      .delimiter = QStringLiteral("/"),
      .attributes = {QStringLiteral("\\HasNoChildren")},
      .specialUse = ImapSpecialUse::Inbox,
      .selectable = true,
      .subscribed = true,
      .uidValidity = 777,
      .uidNext = uidNext,
      .highestModSequence = 25,
      .totalMessages = uidNext > 1 ? std::optional<quint64>(uidNext - 1)
                                  : std::optional<quint64>(0),
      .unreadMessages = quint64(1),
  };
}

[[nodiscard]] ImapEnvelopeMetadata message(const quint64 uid) {
  return {
      .uid = uid,
      .systemFlags = uid % 2 == 0 ? ImapMessageSeen : ImapMessageFlagged,
      .keywords = {QStringLiteral("fixture")},
      .internalDateUtcMs = 1'700'000'000'000LL + static_cast<qint64>(uid),
      .rfcSize = 1024 + uid,
      .rfcMessageId = QStringLiteral("<%1@example.test>").arg(uid),
      .sender = QStringLiteral("Avery <avery@example.test>"),
      .recipients = {QStringLiteral("reader@example.test")},
      .subject = QStringLiteral("Message %1").arg(uid),
  };
}

[[nodiscard]] ImapSyncResult page(const quint64 uid,
                                  const quint64 nextFirstUid) {
  const auto selected = inbox(nextFirstUid);
  return {
      .status = ImapSyncStatus::Ready,
      .diagnosticCode = QStringLiteral("ready"),
      .authenticationMechanism = QStringLiteral("PLAIN"),
      .capabilities = {QStringLiteral("IMAP4REV1")},
      .folders = {selected},
      .selectedFolder = selected,
      .messages = {message(uid)},
      .nextFirstUid = nextFirstUid,
      .pageComplete = true,
      .checkedUtc = QDateTime::currentDateTimeUtc(),
      .firstFetchedUid = uid,
  };
}

[[nodiscard]] QByteArray storedBytes(const QString &root) {
  QByteArray result;
  QDirIterator iterator(root, QDir::Files | QDir::Hidden,
                        QDirIterator::Subdirectories);
  while (iterator.hasNext()) {
    QFile file(iterator.next());
    if (file.open(QIODevice::ReadOnly))
      result.append(file.readAll());
  }
  return result;
}

} // namespace

class EmaildSyncCoordinatorTest final : public QObject {
  Q_OBJECT

private slots:
  void persistsBoundedNewestMetadataWithoutCredentialMaterial();
  void emptyInboxRequiresConfirmation_data();
  void emptyInboxRequiresConfirmation();
  void checkDeadlineExcludesWaiting();
  void catchUp_data();
  void catchUp();
  void refreshOlder_data();
  void refreshOlder();
  void failedRefreshSkipsOnlyThatFolder_data();
  void failedRefreshSkipsOnlyThatFolder();
  void newestAndRotatingFlags();
  void syncAllResumesBetweenAccounts();
  void readTakesPriority();
  void inventoryConflictIsRetryable();
  void resumesFromThePersistedNumericCursor();
  void opaqueMailboxIdentity_data();
  void opaqueMailboxIdentity();
  void mailboxProof_data();
  void mailboxProof();
  void backgroundChecksAreIncomingOnly();
  void backgroundPreviewUsesCurrentConsent();
  void backgroundArrivalsSurviveLaterFolderFailure();
  void olderPagesDoNotRewindTheForwardCursor();
  void nativeAliasFoldersRefreshTogetherAndSurviveRestart();
  void messageFlagChanges_data();
  void messageFlagChanges();
  void organizeMessages_data();
  void organizeMessages();
  void staleBindingCannotCommitWorkerResults();
};

void EmaildSyncCoordinatorTest::
    persistsBoundedNewestMetadataWithoutCredentialMaterial() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  const auto root = temporary.filePath(QStringLiteral("emaild"));
  EmailStorage storage(root);
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());

  ImapPageRequest observedPage;
  MailEndpoint observedEndpoint;
  QByteArray observedSecret;
  bool completed = false;
  EmailSyncOutcome outcome;
  ImapSyncCoordinator coordinator(
      storage,
      {
          .acquireLease = [](EmailCredentialLease::Request request, int) {
            if (request.role != QStringLiteral("incoming") ||
                request.challenge.size() != EmailCredentialLease::challengeSize)
              return EmailCredentialLeaseResult{};
            return leaseFor(request);
          },
          .sync = [&](const MailEndpoint &endpoint, QByteArray password,
                      const ImapPageRequest &request, GCancellable *) {
            observedEndpoint = endpoint;
            observedSecret = password;
            observedPage = request;
            password.fill('\0');
            auto output = page(15, 16);
            output.messages.front().threadId = QStringLiteral("not-native");
            return output;
          },
      },
      {.maximumActiveProfiles = 2,
       .workerThreads = 1,
       .leaseTimeoutMs = 1000,
       .pageSize = 25});

  QVERIFY(coordinator.request(profile, [&](EmailSyncOutcome value) {
    outcome = std::move(value);
    completed = true;
  }));
  QTRY_VERIFY_WITH_TIMEOUT(completed, 5000);
  QCOMPARE(outcome.state, QStringLiteral("metadata-ready"));
  QVERIFY(outcome.errorCode.isEmpty());
  QCOMPARE(observedEndpoint.host, QStringLiteral("imap.example.test"));
  QCOMPARE(observedEndpoint.port, quint16(993));
  QCOMPARE(observedEndpoint.security, ImapTransportSecurity::ImplicitTls);
  QCOMPARE(observedSecret, QByteArray(secretSentinel));
  QCOMPARE(observedPage.mode, ImapPageMode::Newest);
  QCOMPARE(observedPage.folderServerIdentity, QStringLiteral("INBOX"));
  QCOMPARE(observedPage.maximumMessages, quint16(25));

  const auto folders = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY2(folders.ok(), qPrintable(folders.detail));
  QCOMPARE(folders.folders.size(), 1);
  QCOMPARE(folders.folders.front().syncCursor, QStringLiteral("16"));
  const auto messages = storage.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      folders.folders.front().folder.folderId, 10);
  QVERIFY2(messages.ok(), qPrintable(messages.detail));
  QCOMPARE(messages.messages.size(), 1);
  QCOMPARE(messages.messages.front().uid, quint64(15));
  QCOMPARE(messages.messages.front().subject, QStringLiteral("Message 15"));
  QVERIFY(messages.messages.front().threadId.isEmpty());
  QVERIFY(!storedBytes(root).contains(secretSentinel));
}

void EmaildSyncCoordinatorTest::backgroundChecksAreIncomingOnly() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings({profile.profileId, profile.bindingReceipt, 7},
                                  {15, false, false}).ok());
  QStringList roles;
  QList<ImapPageRequest> requests;
  ImapSyncCoordinator coordinator(storage, {
    .acquireLease = [&](EmailCredentialLease::Request request, int) {
      roles << request.role;
      return leaseFor(request);
    },
    .sync = [&](const MailEndpoint &, QByteArray, const ImapPageRequest &request, GCancellable *) {
      requests << request;
      return requests.size() == 1 ? page(15, 16) : page(17, 18);
    },
  }, {});
  MailboxTarget target;
  target.background = true;
  profile.backgroundEnabled = false;
  QVERIFY(!coordinator.request(profile, [](auto) {}, target));
  profile.backgroundEnabled = true;
  target.older = true;
  QVERIFY(!coordinator.request(profile, [](auto) {}, target));
  target.older = false;
  target.id = QStringLiteral("sent");
  QVERIFY(!coordinator.request(profile, [](auto) {}, target));
  target.id = QStringLiteral("inbox");
  for (int i = 0; i < 2; ++i) {
    std::optional<EmailSyncOutcome> outcome;
    QVERIFY(coordinator.request(profile, [&](auto value) { outcome = std::move(value); }, target));
    QTRY_VERIFY(outcome.has_value());
    QCOMPARE(outcome->state, QStringLiteral("metadata-ready"));
    QCOMPARE(outcome->newMessageIds.size(), i);
    QVERIFY(!requests.last().discoverIdentities);
    QVERIFY(!requests.last().body);
    QVERIFY(!requests.last().sent);
  }
  QCOMPARE(roles, QStringList({QStringLiteral("incoming"), QStringLiteral("incoming")}));
  QCOMPARE(requests.last().firstUid, 16ULL);
}

void EmaildSyncCoordinatorTest::backgroundPreviewUsesCurrentConsent() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  const SyncSettings preview{15, false, false, true, QStringLiteral("message")};
  QVERIFY(storage.setSyncSettings(scope, preview).ok());

  QList<BodyRequest> bodies;
  bool cancelPreview = false;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](const auto &request, int) { return leaseFor(request); },
    .sync = [&](const MailEndpoint &, QByteArray, const ImapPageRequest &request,
                GCancellable *cancel) {
      if (request.body) {
        bodies.append(*request.body);
        if (cancelPreview)
          g_cancellable_cancel(cancel);
        ImapSyncResult reply;
        reply.status = ImapSyncStatus::Ready;
        reply.body = {BodyState::PlainText, QStringLiteral("New\n   arrival")};
        return reply;
      }
      auto result = page(request.firstUid, request.firstUid + 6);
      result.messages.append(message(request.firstUid + 2));
      auto spam = message(request.firstUid + 4);
      spam.systemFlags |= ImapMessageJunk;
      result.messages.append(spam);
      return result;
    },
  }, {});
  MailboxTarget target;
  target.background = true;
  target.previewNewest = true;
  std::optional<EmailSyncOutcome> result;
  const auto check = [&] {
    result.reset();
    QVERIFY(worker.request(profile, [&](auto value) { result = std::move(value); }, target));
    QTRY_VERIFY(result.has_value());
    QCOMPARE(result->state, QStringLiteral("metadata-ready"));
  };
  check();
  QVERIFY(bodies.isEmpty());

  // The request was scheduled with previews on but consent has since changed.
  QVERIFY(storage.setSyncSettings(scope, {15, false, false, true, QStringLiteral("count")}).ok());
  check();
  QCOMPARE(result->newMessageIds.size(), 2);
  QVERIFY(bodies.isEmpty());
  QVERIFY(result->previewText.isEmpty());

  QVERIFY(storage.setSyncSettings(scope, preview).ok());
  check();
  QCOMPARE(bodies.size(), 1);
  QCOMPARE(bodies.first().uid, 15ULL);
  QVERIFY(bodies.first().attachmentId.isEmpty());
  QCOMPARE(result->previewText, QStringLiteral("New arrival"));
  const auto rows = storage.notificationMessages(scope, result->newMessageIds);
  QVERIFY(rows.ok() && rows.textPreview);
  QCOMPARE(rows.messages.size(), 2);
  QCOMPARE(result->previewMessageId, rows.messages.first().messageId);
  QVERIFY(rows.messages.first().excerpt.isEmpty());

  cancelPreview = true;
  result.reset();
  QVERIFY(worker.request(profile, [&](auto value) { result = std::move(value); }, target));
  QTRY_VERIFY(result.has_value());
  QCOMPARE(bodies.size(), 2);
  QCOMPARE(result->state, QStringLiteral("cancelled"));
  QCOMPARE(result->newMessageIds.size(), 2);
  QVERIFY(result->previewText.isEmpty());
}

void EmaildSyncCoordinatorTest::backgroundArrivalsSurviveLaterFolderFailure() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  QVERIFY(storage.setSyncSettings(scope, {15, false, false, true}).ok());

  auto alias = inbox();
  alias.serverIdentity = alias.displayName = QStringLiteral("Z-Orders");
  alias.specialUse = ImapSpecialUse::None;
  auto failure = ImapSyncStatus::TimedOut;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](const auto &request, int) { return leaseFor(request); },
    .sync = [&](const MailEndpoint &, QByteArray, const ImapPageRequest &request, GCancellable *) {
      if (request.folderServerIdentity == alias.serverIdentity) {
        ImapSyncResult unavailable;
        unavailable.status = failure;
        return unavailable;
      }
      auto result = page(request.firstUid, request.firstUid + 2);
      result.folders.append(alias);
      return result;
    },
  }, {});
  MailboxTarget target;
  target.background = true;
  std::optional<EmailSyncOutcome> result;
  const auto check = [&] {
    result.reset();
    QVERIFY(worker.request(profile, [&](auto value) { result = std::move(value); }, target));
    QTRY_VERIFY(result.has_value());
  };
  check();
  QCOMPARE(result->state, QStringLiteral("metadata-ready"));
  const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
  QCOMPARE(folders.folders.size(), 2);
  QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, scope.generation,
      folders.folders.last().folder.folderId, true).ok());

  check();
  QCOMPARE(result->state, QStringLiteral("degraded"));
  QCOMPARE(result->newMessageIds.size(), 1);
  QCOMPARE(storage.notificationMessages(scope, result->newMessageIds).messages.size(), 1);

  failure = ImapSyncStatus::Cancelled;
  check();
  QCOMPARE(result->state, QStringLiteral("cancelled"));
  QCOMPARE(result->newMessageIds.size(), 1);
}

void EmaildSyncCoordinatorTest::opaqueMailboxIdentity_data() {
  QTest::addColumn<QString>("adapter");
  for (const char *kind : {"gmail-api", "microsoft-graph-mail", "fastmail-jmap-mail"})
    QTest::newRow(kind) << QString::fromLatin1(kind);
}

void EmaildSyncCoordinatorTest::opaqueMailboxIdentity() {
  QFETCH(QString, adapter);
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  profile.adapterKind = adapter;
  const auto sender = *HyprShelld::EmailIdentity::make(u"shop", u"shop@example.test");
  QString account = "OpaqueMailboxId";
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [&](const auto &request, int) {
      auto result = leaseFor(request);
      result.endpoint = EmailCredentialLease::mailApiEndpoint(adapter);
      result.loginName = account;
      result.audience = EmailCredentialLease::canonicalEndpointAuthority(result.endpoint, request.role);
      return result;
    },
    .apiSync = [&](auto &&...) {
      auto selected = inbox();
      selected.uidValidity = 1;
      selected.uidNext = 0;
      selected.serverIdentity = "id-inbox";
      ImapSyncResult result;
      result.status = ImapSyncStatus::Ready;
      result.folders = {selected};
      result.selectedFolder = selected;
      result.identities = QList{sender};
      return result;
    }
  }, {});
  for (int i = 0; i < 3; ++i) {
    if (i == 2) account = account.toLower();
    profile.bindingReceipt = id();
    ++profile.bindingGeneration;
    QVERIFY(storage.reconcileProfile(profile).ok());
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
    std::optional<EmailSyncOutcome> result;
    QVERIFY(worker.request(profile, [&](auto value) { result = value; }));
    QTRY_VERIFY(result.has_value());
    QCOMPARE(result->state, "metadata-ready");
    const auto directory = storage.readIdentities(scope);
    QVERIFY(directory.available);
    QCOMPARE(directory.defaultId, i == 1 ? sender.id : QString{});
    if (!i) QVERIFY(storage.setDefaultIdentity(scope, sender.id).ok());
    storage.close();
    QVERIFY(!storedBytes(storage.rootPath()).contains(account.toUtf8()));
    QVERIFY(storage.open().ok());
  }
}

void EmaildSyncCoordinatorTest::mailboxProof_data() {
  QTest::addColumn<QString>("change");
  for (const char *change : {"resume", "signin", "case", "inventory", "bad-page", "other-login",
                             "retained-read", "retained-rewind",
                             "other-server", "other-port", "other-provider", "other-bad-page"})
    QTest::newRow(change) << QString::fromLatin1(change);
}

void EmaildSyncCoordinatorTest::mailboxProof() {
  QFETCH(QString, change);
  const bool same = !change.startsWith("other");
  QTemporaryDir temporary;
  constexpr qint64 now = 1'800'000'000'000LL;
  EmailStorage storage(temporary.filePath("emaild"), {}, [] { return now; });
  QVERIFY(storage.open().ok());
  auto profile = binding();
  const auto scope = [&] { return ProfileScope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration}; };
  const auto original = scope();
  QVERIFY(storage.reconcileProfile(profile).ok());
  bool switched = false, failPage = false, verify = true, offline = false;
  QVector<ImapPageRequest> calls;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [&](const auto &request, int) {
      auto result = leaseFor(request);
      if (request.role == u"outgoing") {
        result.endpoint.protocol = "smtp";
        result.endpoint.host = "smtp.example.test";
        result.endpoint.port = 465;
      } else {
        result.loginName = switched && (change == u"other-login" || change == u"other-bad-page")
            ? "other@example.test" : "account@example.test";
        if (switched && change == u"case") {
          result.loginName = result.loginName.toUpper();
        }
        if (switched && change == u"other-server") result.endpoint.host = "imap2.example.test";
        if (switched && change == u"other-port") result.endpoint.port = 994;
      }
      result.audience = EmailCredentialLease::canonicalEndpointAuthority(result.endpoint, request.role);
      return result;
    },
    .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      calls.append(request);
      if (offline) return ImapSyncResult{};
      const quint64 newest = !switched || !same ? 100 : change == u"retained-rewind" ? 98 : 300;
      auto result = page(newest, newest + 1);
      result.firstFetchedUid = newest - 49;
      auto alias = inbox(newest + 1);
      alias.displayName = alias.serverIdentity = "Work";
      alias.specialUse = ImapSpecialUse::None;
      result.folders.append(alias);
      if (request.folderServerIdentity == alias.serverIdentity)
        result.selectedFolder = alias;
      if (request.role == u"sent")
        result.status = ImapSyncStatus::FolderUnavailable;
      if (request.mode == ImapPageMode::StartingAtUid) {
        result.messages.clear();
        result.firstFetchedUid = request.firstUid;
        result.nextFirstUid = std::min(newest + 1, request.firstUid + request.maximumMessages);
      }
      if (failPage) result.firstFetchedUid = 0;
      return result;
    },
    .refresh = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      auto result = page(300, 301);
      result.messages.clear();
      for (const auto uid : request.refreshUids)
        result.refreshedFlags.insert(uid, change == u"retained-read" ? ImapMessageFlagged
                                                                    : message(uid).systemFlags);
      return result;
    },
    .smtpVerify = [&](auto &&...) { return verify; }
  }, {});
  const auto check = [&](MailboxTarget target = {}, bool success = true) {
    std::optional<EmailSyncOutcome> result;
    QVERIFY(worker.request(profile, [&](auto value) { result = value; }, target));
    QTRY_VERIFY(result.has_value());
    QVERIFY2((result->state == u"metadata-ready") == success, qPrintable(result->state));
    QVERIFY(result->newMessageIds.isEmpty());
  };
  const auto folders = [&] {
    return storage.queryImapFolders(profile.profileId, profile.bindingReceipt, profile.bindingGeneration).folders;
  };
  const auto inboxRow = [&] {
    for (const auto &row : folders())
      if (row.folder.specialUse == u"inbox") return row;
    return ImapFolderSnapshot{};
  };
  check();
  QCOMPARE(folders().size(), 2);
  const auto box = inboxRow().folder.folderId;
  const auto alias = folders()[0].folder.folderId == box ? folders()[1].folder.folderId : folders()[0].folder.folderId;
  const auto senders = storage.readIdentities(scope());
  QCOMPARE(senders.identities.size(), 1);
  const auto sender = senders.identities.first().id;
  QVERIFY(storage.setDefaultIdentity(scope(), sender).ok());
  const QVariantMap signature{{"text", "Mailbox only"}, {"newMessages", true}, {"replies", false},
                              {"placement", "beforeQuote"}};
  QVERIFY(storage.setSignature(scope(), sender, signature).ok());
  QVERIFY(storage.setInboxFolder(profile.profileId, profile.bindingReceipt, 7, alias, true).ok());
  const QVariantMap options{{"colorSlot", "auto"}, {"cacheLimit", 128}, {"clearCache", false},
      {"quietStart", 0}, {"quietEnd", 30}, {"folders", QVariantList{
        QVariantMap{{"folderId", box}, {"alias", "Private"}, {"muted", true}}}}};
  QVERIFY(storage.setMailboxOptions(scope(), 1, options).ok());
  const auto messages = storage.queryImapMessages(profile.profileId, profile.bindingReceipt, 7, box, 1);
  QCOMPARE(messages.messages.size(), 1);
  const auto messageId = messages.messages.first().messageId;
  QVERIFY(storage.setSnooze(scope(), box, messageId, 0, now + 60000).ok());
  const auto reopen = [&] { storage.close(); QVERIFY(storage.open().ok()); };
  if (change == u"resume") {
    QVERIFY(storage.prepareProfilePause(profile.profileId, profile.bindingReceipt, 8).ok());
    profile.activationState = "paused";
    profile.bindingReceipt = id();
    profile.bindingGeneration = 8;
    profile.backgroundEnabled = false;
    QVERIFY(storage.reconcileProfile(profile).ok());
    reopen();
  }
  switched = true;
  profile.bindingReceipt = id();
  profile.bindingGeneration = 9;
  profile.activationState = "active";
  profile.backgroundEnabled = true;
  if (change == u"other-provider") profile.providerId = "different";
  QVERIFY(storage.reconcileProfile(profile).ok());
  reopen();
  QVERIFY(!storage.readIdentities(original).ok());
  QVERIFY(!storage.readIdentities(scope()).available);
  QVERIFY(folders().isEmpty());
  QCOMPARE(storage.reconcileSnoozes(scope()).nextUtcMs, 0);
  offline = true;
  check({}, false);
  offline = false;
  reopen();
  if (change.endsWith("bad-page")) {
    failPage = true;
    check({}, false);
    failPage = false;
    QCOMPARE(storage.readIdentities(scope()).signatures.contains(sender), same);
    QVERIFY(folders().isEmpty());
  }
  check({.id = change == u"inventory" ? QStringLiteral("sent") : QStringLiteral("inbox"),
         .background = change != u"inventory" && !change.startsWith(u"retained")});
  reopen();
  const auto current = inboxRow();
  QCOMPARE(current.folder.folderId, box);
  QCOMPARE(current.localAlias, same ? QString("Private") : QString{});
  QCOMPARE(current.muted, same);
  for (const auto &row : folders())
    if (row.folder.folderId == alias) QCOMPARE(row.includedInInbox, same);
  const bool retained = same && change != u"retained-rewind";
  QCOMPARE(storage.reconcileSnoozes(scope()).nextUtcMs, retained ? now + 60000 : 0);
  const auto hidden = storage.queryImapMessages(profile.profileId, profile.bindingReceipt,
      profile.bindingGeneration, {}, 10, 0, {}, u"snoozed");
  QCOMPARE(hidden.messages.size(), retained ? 1 : 0);
  if (retained) QCOMPARE(hidden.messages.first().messageId, messageId);
  if (change == u"retained-read")
    QCOMPARE(hidden.messages.first().systemFlags, imapMessageFlagFlagged);
  if (change == u"retained-rewind") {
    QVERIFY(!storage.readMessage(scope(), box, messageId).ok());
    return;
  }
  if (change == u"inventory") {
    QCOMPARE(current.oldestUid, 0ULL);
    QVERIFY(current.syncCursor.isEmpty());
  } else if (same) {
    QCOMPARE(current.oldestUid, 251ULL);
    check({box, true});
    QCOMPARE(calls.last().firstUid, 201ULL);
  }
  verify = false;
  check({box});
  QVERIFY(!storage.readIdentities(scope()).available);
  verify = true;
  reopen();
  check({box});
  const auto restored = storage.readIdentities(scope());
  QVERIFY(restored.available);
  QCOMPARE(restored.signatures.contains(sender), same);
  QCOMPARE(restored.defaultId, same ? sender : QString{});
  QVERIFY(!storedBytes(storage.rootPath()).contains("account@example.test"));
}

void EmaildSyncCoordinatorTest::olderPagesDoNotRewindTheForwardCursor() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVector<ImapPageRequest> calls;
  ImapSyncCoordinator worker(storage, {
      .acquireLease = [](auto request, int) { return leaseFor(request); },
      .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
        calls.append(request);
        auto output = page(115, 116);
        output.firstFetchedUid = 66;
        if (calls.size() == 2 || calls.size() == 3) {
          // An entirely empty UID interval must still advance the scan.
          output.firstFetchedUid = request.firstUid;
          output.nextFirstUid = request.firstUid + request.maximumMessages;
          output.messages.clear();
          if (calls.size() == 3)
            output.messages.append(message(3));
        }
        return output;
      }}, {});
  for (const bool older : {false, true, true, false}) {
    std::optional<EmailSyncOutcome> result;
    QVERIFY(worker.request(profile, [&](auto value) { result = value; },
                           {QStringLiteral("inbox"), older}));
    QTRY_VERIFY(result.has_value());
    QCOMPARE(result->state, QStringLiteral("metadata-ready"));
  }
  QCOMPARE(calls.size(), 4);
  QCOMPARE(calls[1].firstUid, 16ULL);
  QCOMPARE(calls[2].firstUid, 1ULL);
  QCOMPARE(calls[2].maximumMessages, quint16(15));
  QCOMPARE(calls[3].firstUid, 116ULL);
  const auto inventory = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QCOMPARE(inventory.folders.size(), 1);
  const auto &folder = inventory.folders.first();
  QCOMPARE(folder.oldestUid, 1ULL);
  QVERIFY(!folder.canFetchOlder());
  QCOMPARE(storage.queryImapMessages(profile.profileId, profile.bindingReceipt,
      profile.bindingGeneration, folder.folder.folderId, 100).messages.size(), 2);
}

void EmaildSyncCoordinatorTest::nativeAliasFoldersRefreshTogetherAndSurviveRestart() {
  QTemporaryDir temporary;
  EmailStorage storage(temporary.filePath("emaild"));
  QVERIFY(storage.open().ok());
  auto profile = binding();
  profile.adapterKind = QStringLiteral("fastmail-jmap-mail");
  QVERIFY(storage.reconcileProfile(profile).ok());
  int leases = 0;
  QStringList fetched;
  bool unavailable = false;
  bool renamed = false;
  const auto sender = HyprShelld::EmailIdentity::make(u"shop", u"shop@example.test");
  QVERIFY(sender);
  int lookups = 0;
  ImapSyncCoordinator worker(storage, {
      .acquireLease = [&](auto request, int) {
        ++leases;
        auto value = leaseFor(request);
        value.endpoint = EmailCredentialLease::mailApiEndpoint(profile.adapterKind);
        value.audience = EmailCredentialLease::canonicalEndpointAuthority(value.endpoint, request.role);
        return value;
      },
      .apiSync = [&](const QString &kind, const EmailCredentialLeaseResult &lease,
                     const ImapPageRequest &request, auto *) {
        ImapSyncResult output;
        if (kind != profile.adapterKind || lease.role != u"api" ||
            lease.secret.bytes() != secretSentinel)
          return output;
        if (request.discoverIdentities) {
          ++lookups;
          if (!unavailable)
            output.identities = QList{*sender};
        }
        if (request.body) {
          if (request.folderServerIdentity != u"id-alias" ||
              request.body->nativeId != u"opaque-3" || request.body->uid != 3 ||
              request.expectedUidValidity != 1)
            return output;
          output.status = ImapSyncStatus::Ready;
          output.body = {BodyState::PlainText, QStringLiteral("Literal <img>\r\nBody")};
          return output;
        }
        auto main = inbox();
        main.uidNext = 0;
        main.uidValidity = 1;
        main.serverIdentity = QStringLiteral("id-personal");
        auto alias = main;
        alias.serverIdentity = QStringLiteral("id-alias");
        alias.specialUse = ImapSpecialUse::None;
        alias.displayName = renamed ? QStringLiteral("Sales/Orders") : QStringLiteral("Shop");
        output.folders = {main};
        if (!unavailable)
          output.folders.append(alias);
        const bool custom = request.folderServerIdentity == alias.serverIdentity;
        if (custom && unavailable) {
          output.status = ImapSyncStatus::FolderUnavailable;
          return output;
        }
        output.selectedFolder = custom ? alias : main;
        fetched.append(output.selectedFolder->serverIdentity);
        output.status = ImapSyncStatus::Ready;
        if (custom && request.pageToken.isEmpty())
          output.nextPageToken = QStringLiteral("page2");
        output.messages = {message(!custom ? 111 : request.pageToken == u"page2" ? 3 : 99)};
        output.messages.first().nativeId =
            QStringLiteral("opaque-%1").arg(output.messages.first().uid);
        output.messages.first().threadId = QStringLiteral("topic-1");
        return output;
      }}, {});
  const auto refresh = [&](const QString &id, bool older = false) {
    std::optional<EmailSyncOutcome> result;
    QVERIFY(worker.request(profile, [&](auto value) { result = value; }, {id, older}));
    QTRY_VERIFY(result.has_value());
    QCOMPARE(result->state, QStringLiteral("metadata-ready"));
  };
  const auto folders = [&] {
    return storage.queryImapFolders(profile.profileId, profile.bindingReceipt,
                                    profile.bindingGeneration).folders;
  };
  refresh("inbox");
  const auto first = folders();
  QCOMPARE(first.size(), 2);
  const auto aliasId = first.last().folder.folderId;
  QVERIFY(storage.setInboxFolder(profile.profileId, profile.bindingReceipt,
      profile.bindingGeneration, aliasId, true).ok());
  renamed = true;
  refresh("inbox");
  QCOMPARE(leases, 2);
  QCOMPARE(fetched, QStringList({"id-personal", "id-personal", "id-alias"}));
  QCOMPARE(lookups, 2);
  const ProfileScope senderScope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  const auto verified = storage.readIdentities(senderScope);
  QVERIFY(verified.ok() && verified.available);
  QVERIFY(verified.identities == QList{*sender});
  storage.close();
  QVERIFY(storage.open().ok());
  const auto restored = folders();
  QCOMPARE(restored.size(), 2);
  QCOMPARE(restored.last().folder.displayPath, QStringLiteral("Sales/Orders"));
  QVERIFY(restored.last().includedInInbox);
  QVERIFY(restored.last().canFetchOlder());
  refresh("inbox", true);
  QCOMPARE(fetched.size(), 4);
  QCOMPARE(fetched.last(), QStringLiteral("id-alias"));
  const auto saved = storage.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration, aliasId, 10);
  QCOMPARE(saved.messages.size(), 2);
  QCOMPARE(saved.messages.last().uid, 3ULL);
  QCOMPARE(saved.messages.first().threadId, QStringLiteral("topic-1"));
  QCOMPARE(saved.messages.last().threadId, QStringLiteral("topic-1"));
  QVERIFY(!folders().last().canFetchOlder());
  const auto source = storage.readMessage(
      {profile.profileId, profile.bindingReceipt, profile.bindingGeneration},
      aliasId, saved.messages.last().messageId);
  QVERIFY(source.ok());
  QCOMPARE(source.source.nativeId, QStringLiteral("opaque-3"));
  std::optional<EmailSyncOutcome> body;
  QVERIFY(worker.request(profile, [&](auto value) { body = value; },
                         {aliasId, false, source.source}));
  QTRY_VERIFY(body.has_value());
  QCOMPARE(body->state, QStringLiteral("loaded"));
  QCOMPARE(body->plainText, QStringLiteral("Literal <img>\nBody"));
  auto stale = source.source;
  stale.nativeId = QStringLiteral("opaque-wrong");
  const int before = leases;
  body.reset();
  QVERIFY(worker.request(profile, [&](auto value) { body = value; },
                         {aliasId, false, stale}));
  QTRY_VERIFY(body.has_value());
  QCOMPARE(body->state, QStringLiteral("needs-sync"));
  QCOMPARE(leases, before);
  QCOMPARE(lookups, 2); // No additional lookup for paging or body reads.
  unavailable = true;
  refresh(aliasId);
  QCOMPARE(lookups, 3);
  QVERIFY(!storage.readIdentities(senderScope).available);
  QCOMPARE(folders().size(), 1);
  QVERIFY(!storedBytes(storage.rootPath()).contains(secretSentinel));
}

void EmaildSyncCoordinatorTest::emptyInboxRequiresConfirmation_data() {
  QTest::addColumn<bool>("confirmed");
  QTest::newRow("missing-uidnext") << false;
  QTest::newRow("confirmed-empty") << true;
}

void EmaildSyncCoordinatorTest::emptyInboxRequiresConfirmation() {
  QFETCH(bool, confirmed);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      if (!request.forward) {
        auto result = page(1, 3);
        result.messages.append(message(2));
        return result;
      }
      // The adapter substitutes the cursor when SELECT omits UIDNEXT.
      auto result = page(request.firstUid, request.firstUid);
      result.messages.clear();
      result.selectedFolder->totalMessages = 0;
      result.selectedFolder->unreadMessages = 0;
      result.selectedFolder->unconfirmedRange = !confirmed;
      result.folders = {*result.selectedFolder};
      return result;
    }}, {});
  std::optional<EmailSyncOutcome> done;
  const auto check = [&] {
    done.reset();
    QVERIFY(worker.request(profile, [&](auto result) { done = result; }));
    QTRY_VERIFY(done.has_value());
    QCOMPARE(done->state, u"metadata-ready");
  };
  check();
  const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
  QCOMPARE(folders.folders.size(), 1);
  const auto folder = folders.folders.first().folder.folderId;
  const auto messageId = [&](int uid) {
    return EmailStorage::messageIdFor(scope.profileId, folder, 777, uid);
  };
  const auto until = (storage.scheduleNowMs() / 60000 + 60) * 60000;
  QVERIFY(storage.readMessage(scope, folder, messageId(1)).ok());
  QVERIFY(storage.setSnooze(scope, folder, messageId(2), 0, until).ok());
  check();
  QCOMPARE(storage.readMessage(scope, folder, messageId(1)).ok(), !confirmed);
  QCOMPARE(storage.readMessage(scope, folder, messageId(2)).ok(), !confirmed);
  QCOMPARE(storage.reconcileSnoozes(scope).nextUtcMs, confirmed ? 0 : until);
}

void EmaildSyncCoordinatorTest::checkDeadlineExcludesWaiting() {
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  const auto profile = binding();
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  int pages = 0;
  constexpr int limitMs = 1500;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      if (!request.forward)
        return page(1, 2);
      ++pages;
      QThread::msleep(500);
      auto result = page(request.firstUid, request.firstUid + 1);
      result.selectedFolder = inbox(100);
      result.folders = {*result.selectedFolder};
      result.pageComplete = false;
      return result;
    }}, {.checkTimeoutMs = limitMs});
  std::optional<EmailSyncOutcome> done;
  const auto turn = [&](const MailboxTarget &target) {
    done.reset();
    QVERIFY(worker.request(profile, [&](auto result) { done = result; }, target));
    QTRY_VERIFY(done.has_value());
  };
  turn({});
  QCOMPARE(done->state, u"metadata-ready");
  const MailboxTarget check{.check = std::make_shared<CheckControl>()};
  turn(check);
  QCOMPARE(done->nextTurn, CheckTurn::NewMail);
  // Other accounts can run for longer than the whole active-time budget.
  QTest::qWait(limitMs + 200);
  turn(check);
  QCOMPARE(pages, 2);
  for (int i = 0; i < 2 && done->nextTurn; ++i)
    turn(check);
  QVERIFY(!done->nextTurn);
  QCOMPARE(done->state, u"cancelled");
  QCOMPARE(done->errorCode, u"more-mail");
}

void EmaildSyncCoordinatorTest::catchUp_data() {
  QTest::addColumn<bool>("automatic");
  QTest::addColumn<int>("stop");
  QTest::newRow("manual") << false << 0;
  QTest::newRow("automatic") << true << 0;
  QTest::newRow("deadline") << true << 1;
  QTest::newRow("error") << false << 2;
  QTest::newRow("no-progress") << true << 3;
}

void EmaildSyncCoordinatorTest::catchUp() {
  QFETCH(bool, automatic);
  QFETCH(int, stop);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.setSyncSettings(scope, {15, false, false, true}).ok());
  int calls = 0;
  bool interrupted = false;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      if (++calls == 1)
        return page(20, 21);
      const auto first = request.firstUid;
      const auto end = std::min<quint64>(321, first + 50);
      if (calls == 4 && stop && !interrupted) {
        interrupted = true;
        if (stop == 1)
          QThread::msleep(350);
        if (stop == 2)
          return ImapSyncResult{.status = ImapSyncStatus::TimedOut};
        if (stop == 3) {
          auto stalled = page(first, first);
          stalled.folders = {inbox(321)};
          stalled.selectedFolder = stalled.folders.first();
          stalled.messages.clear();
          return stalled;
        }
      }
      auto result = page(first, end);
      for (auto uid = first + 1; uid < end; ++uid)
        result.messages.append(message(uid));
      result.folders = {inbox(321)};
      result.selectedFolder = result.folders.first();
      result.pageComplete = false;
      return result;
    }}, {.checkTimeoutMs = stop == 1 ? 300 : 60000});
  std::optional<EmailSyncOutcome> done;
  QStringList announced;
  const auto check = [&] {
    done.reset();
    QVERIFY(worker.request(profile, [&](auto result) { done = result; }, {.background = automatic}));
    QTRY_VERIFY_WITH_TIMEOUT(done.has_value(), 10000);
    if (automatic)
      announced.append(done->newMessageIds);
  };
  check();
  QCOMPARE(calls, 1);
  QVERIFY(announced.isEmpty());
  check();
  if (stop) {
    QCOMPARE(done->state, stop == 2 ? u"degraded" : u"cancelled");
    if (stop != 2)
      QCOMPARE(done->errorCode, u"more-mail");
    QCOMPARE(calls, 4);
    check();
  }
  QCOMPARE(done->state, u"metadata-ready");
  const auto snapshot = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
  QCOMPARE(snapshot.folders.size(), 1);
  QCOMPARE(snapshot.folders.first().syncCursor, u"321");
  QCOMPARE(announced.size(), automatic ? 150 : 0);
  QCOMPARE(announced.removeDuplicates(), 0);
  QCOMPARE(calls, stop > 1 ? 8 : 7);
}

void EmaildSyncCoordinatorTest::refreshOlder_data() {
  QTest::addColumn<int>("fault");
  QTest::newRow("complete") << 0;
  QTest::newRow("timeout") << 1;
  QTest::newRow("validity") << 2;
  QTest::newRow("extra-uid") << 3;
  QTest::newRow("cancelled") << 4;
  QTest::newRow("local-change") << 5;
}

void EmaildSyncCoordinatorTest::refreshOlder() {
  QFETCH(int, fault);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  const auto profile = binding();
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  int calls = 0;
  QList<quint64> requested;
  QString folder;
  bool changed = false;
  const auto local = [&](int uid) {
    return storage.readMessage(scope, folder, EmailStorage::messageIdFor(profile.profileId, folder, 777, uid));
  };
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [&](const auto &, auto, const ImapPageRequest &, auto *) {
      if (++calls > 1)
        return page(6, 7);
      auto result = page(1, 6);
      for (int i = 2; i <= 5; ++i)
        result.messages.append(message(i));
      return result;
    },
    .refresh = [&](const auto &, auto, const ImapPageRequest &request, GCancellable *cancel) {
      requested = request.refreshUids;
      ImapSyncResult result;
      result.status = fault == 1 ? ImapSyncStatus::TimedOut : ImapSyncStatus::Ready;
      result.selectedFolder = inbox(7);
      result.refreshedFlags = {{1, ImapMessageSeen | ImapMessageAnswered},
                               {2, ImapMessageFlagged}, {3, ImapMessageJunk}, {4, ImapMessageDeleted}};
      if (fault == 2)
        ++result.selectedFolder->uidValidity;
      if (fault == 3)
        result.refreshedFlags.insert(8, 0);
      if (fault == 4)
        g_cancellable_cancel(cancel);
      if (fault == 5)
        changed = storage.applyMessageFlags(scope, {local(5).source}, {.seen = true, .value = true}).ok();
      return result;
    }}, {});
  std::optional<EmailSyncOutcome> done;
  const auto check = [&] {
    done.reset();
    QVERIFY(worker.request(profile, [&](auto value) { done = value; }));
    QTRY_VERIFY(done.has_value());
  };
  check();
  QCOMPARE(done->state, u"metadata-ready");
  QVERIFY(requested.isEmpty());
  const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
  QCOMPARE(folders.folders.size(), 1);
  folder = folders.folders.first().folder.folderId;
  const auto until = (storage.scheduleNowMs() / 60000 + 60) * 60000;
  for (const int uid : {1, 3, 4})
    QVERIFY(storage.setSnooze(scope, folder, local(uid).source.messageId, 0, until).ok());
  check();
  QCOMPARE(requested, (QList<quint64>{1, 2, 3, 4, 5}));
  QCOMPARE(done->state, fault == 4 ? u"cancelled" : u"metadata-ready");
  QVERIFY(local(6).ok());
  QVERIFY(!local(8).ok());
  const auto visible = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, scope.generation,
                                                 folder, 20);
  const auto snoozed = storage.queryImapMessages(scope.profileId, scope.bindingReceipt, scope.generation,
                                                 {}, 20, 0, {}, u"snoozed");
  QVERIFY(visible.ok() && snoozed.ok());
  if (fault && fault < 5) {
    QVERIFY(local(5).ok());
    QCOMPARE(snoozed.messages.size(), 3);
    return;
  }
  QCOMPARE(changed, fault == 5);
  QCOMPARE(local(5).ok(), changed);
  QCOMPARE(snoozed.messages.size(), 1);
  QCOMPARE(snoozed.messages.first().systemFlags, imapMessageFlagSeen | imapMessageFlagAnswered);
  QVERIFY(std::any_of(visible.messages.cbegin(), visible.messages.cend(), [](const auto &row) {
    return row.uid == 2 && row.systemFlags == imapMessageFlagFlagged;
  }));
}

void EmaildSyncCoordinatorTest::failedRefreshSkipsOnlyThatFolder_data() {
  QTest::addColumn<int>("status");
  QTest::addColumn<bool>("automatic");
  QTest::addColumn<bool>("stop");
  for (const bool automatic : {false, true}) {
    const auto add = [&](const char *scenario, ImapSyncStatus state, bool global = false) {
      QTest::addRow("%s-%s", automatic ? "automatic" : "manual", scenario)
          << int(state) << automatic << global;
    };
    add("refused", ImapSyncStatus::FolderUnavailable);
    add("closed", ImapSyncStatus::ProtocolError);
    add("incomplete", ImapSyncStatus::MalformedResponse);
    add("late", ImapSyncStatus::TimedOut);
    add("extra-uid", ImapSyncStatus::Ready);
    add("offline", ImapSyncStatus::Offline, true);
    add("certificate", ImapSyncStatus::CertificateChanged, true);
    add("sign-in", ImapSyncStatus::AuthenticationRejected, true);
  }
}

void EmaildSyncCoordinatorTest::failedRefreshSkipsOnlyThatFolder() {
  QFETCH(int, status);
  QFETCH(bool, automatic);
  QFETCH(bool, stop);
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto account = binding();
  QVERIFY(storage.reconcileProfile(account).ok());
  const ProfileScope scope{account.profileId, account.bindingReceipt, account.bindingGeneration};
  QVERIFY(storage.setSyncSettings(scope, {15, false, false, true}).ok());
  QStringList requests;
  bool fail = false;
  bool seeding = true;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [](const auto &, auto, const ImapPageRequest &request, auto *) {
      auto result = page(request.forward ? 3 : 1, 3);
      if (request.forward)
        result.messages.clear();
      else
        result.messages.append(message(2));
      for (const auto *name : {"Orders", "Work"}) {
        auto folder = inbox(3);
        folder.displayName = folder.serverIdentity = QString::fromLatin1(name);
        folder.specialUse = ImapSpecialUse::None;
        result.folders.append(folder);
        if (request.folderServerIdentity == folder.serverIdentity)
          result.selectedFolder = folder;
      }
      return result;
    },
    .refresh = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      requests.append(request.folderServerIdentity);
      ImapSyncResult result;
      result.selectedFolder = inbox(3);
      result.selectedFolder->serverIdentity = request.folderServerIdentity;
      result.status = ImapSyncStatus::Ready;
      if (seeding) {
        for (const auto uid : request.refreshUids)
          result.refreshedFlags.insert(uid, message(uid).systemFlags);
        return result;
      }
      result.refreshedFlags.insert(1, ImapMessageSeen); // UID 2 was removed.
      if (fail && requests.size() == 1) {
        result.status = ImapSyncStatus(status);
        if (result.status == ImapSyncStatus::Ready)
          result.refreshedFlags.insert(3, ImapMessageSeen); // not requested
      }
      return result;
    }
  }, {});
  const auto check = [&] {
    requests.clear();
    std::optional<EmailSyncOutcome> done;
    QVERIFY(worker.request(account, [&](auto value) { done = value; }, {.background = automatic}));
    QTRY_VERIFY(done.has_value());
    QCOMPARE(done->state, u"metadata-ready");
  };
  check();
  const auto inventory = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
  QCOMPARE(inventory.folders.size(), 3);
  for (const auto &row : inventory.folders)
    if (row.folder.serverIdentity != u"INBOX")
      QVERIFY(storage.setInboxFolder(scope.profileId, scope.bindingReceipt, scope.generation,
                                     row.folder.folderId, true).ok());
  check(); // Populate both additional folders.
  seeding = false;
  fail = true;
  for (int attempt = 0; attempt < 2; ++attempt) {
    check();
    QCOMPARE(requests.size(), fail && stop ? 1 : 3);
    for (const auto &row : inventory.folders) {
      const bool skipped = fail && (stop || row.folder.serverIdentity == requests.first());
      QCOMPARE(requests.count(row.folder.serverIdentity), fail && stop &&
               row.folder.serverIdentity != requests.first() ? 0 : 1);
      const auto saved = storage.queryImapMessages(scope.profileId, scope.bindingReceipt,
                                                  scope.generation, row.folder.folderId, 10);
      QVERIFY(saved.ok());
      QCOMPARE(saved.messages.size(), skipped ? 2 : 1);
      QCOMPARE(saved.messages.last().uid, 1u);
      QCOMPARE(saved.messages.last().systemFlags, skipped ? imapMessageFlagFlagged : imapMessageFlagSeen);
    }
    fail = false;
  }
}

void EmaildSyncCoordinatorTest::newestAndRotatingFlags() {
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const auto account = binding();
  QVERIFY(storage.reconcileProfile(account).ok());
  QList<QList<quint64>> batches;
  bool changed = false;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [](const auto &, auto, const ImapPageRequest &request, auto *) {
      if (!request.forward)
        return page(1, 2);
      const auto end = std::min<quint64>(641, request.firstUid + 50);
      auto result = page(request.firstUid, end);
      result.messages.clear();
      for (auto uid = request.firstUid; uid < end; ++uid)
        result.messages.append(message(uid));
      result.folders = {inbox(641)};
      result.selectedFolder = result.folders.first();
      return result;
    },
    .refresh = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      batches.append(request.refreshUids);
      ImapSyncResult result;
      result.status = ImapSyncStatus::Ready;
      result.selectedFolder = inbox(641);
      for (const auto uid : request.refreshUids)
        result.refreshedFlags.insert(uid, changed ? ImapMessageSeen : 0);
      return result;
    }
  }, {});
  const auto check = [&](bool automatic) {
    batches.clear();
    std::optional<EmailSyncOutcome> done;
    QVERIFY(worker.request(account, [&](auto value) { done = value; }, {.background = automatic}));
    QTRY_VERIFY_WITH_TIMEOUT(done.has_value(), 10000);
    QCOMPARE(done->state, u"metadata-ready");
  };
  check(false);
  check(false);
  QSet<quint64> seen;
  for (int i = 0; i < 5; ++i) {
    check(true);
    QCOMPARE(batches.size(), 1);
    const auto &batch = batches.first();
    QCOMPARE(batch.size(), 200);
    for (quint64 uid = 591; uid <= 640; ++uid)
      QVERIFY(batch.contains(uid));
    seen.unite(QSet<quint64>(batch.cbegin(), batch.cend()));
    if (i == 3)
      QCOMPARE(seen.size(), 640);
  }
  check(false);
  QCOMPARE(batches.size(), 4);
  seen.clear();
  for (const auto &batch : std::as_const(batches)) {
    for (auto uid : batch) {
      QVERIFY(!seen.contains(uid));
      seen.insert(uid);
    }
  }
  QCOMPARE(seen.size(), 640);

  // Hold a real automatic completion (one batch) on the engine thread.
  // Joining it would leave 440 cached messages stale after manual Sync.
  const auto &profile = account;
  const ProfileScope scope{profile.profileId, profile.bindingReceipt, 7};
  QVERIFY(storage.setSyncSettings(scope, {15, false, false}).ok());
  changed = true;
  batches.clear();
  auto bus = QDBusConnection::sessionBus();
  auto app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "manual-check");
  QVERIFY(bus.registerService(emailBusName));
  QVERIFY(app.registerService("org.hyprshelld.EmailApp1"));
  EmailEngineService service(storage, nullptr, [&](const auto &owner) { return owner == app.baseService(); });
  QVERIFY(bus.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const auto cleanup = qScopeGuard([&] {
    bus.unregisterObject(emailObjectPath);
    bus.unregisterService(emailBusName);
    app.unregisterService("org.hyprshelld.EmailApp1");
  });
  EmailEngineService::SyncCompletion finish;
  EmailSyncOutcome automatic;
  bool complete = false;
  service.setSyncRuntime([&](auto binding, MailboxTarget target, auto done) {
    return worker.request(binding, [&, background = target.background, done](auto result) {
      if (background && !result.nextTurn) {
        automatic = result;
        finish = done;
      } else {
        complete = !background && result.state == u"metadata-ready";
        done(result);
      }
    }, target);
  }, {});
  service.setSyncConditions({.online = true, .meteringKnown = true});
  QTRY_VERIFY_WITH_TIMEOUT(finish, 10000);
  QCOMPARE(batches.size(), 1);
  auto request = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName, "RequestSync");
  request.setArguments({id(), profile.profileId, profile.bindingReceipt, 7ULL});
  QDBusPendingCallWatcher watcher(app.asyncCall(request));
  QTRY_VERIFY(watcher.isFinished());
  QCOMPARE(qdbus_cast<QVariantMap>(watcher.reply().arguments().value(0)).value("state").toString(), u"queued");
  finish(automatic);
  QTRY_VERIFY_WITH_TIMEOUT(complete, 10000);
  QCOMPARE(batches.size(), 5);
  const auto rows = storage.queryImapFolders(profile.profileId, profile.bindingReceipt, 7);
  QCOMPARE(rows.folders.size(), 1);
  for (quint64 start = 0; start < 640; start += 160) {
    const auto flags = storage.cachedFlags(scope, rows.folders.first().folder, start, start + 160);
    QCOMPARE(flags.byUid.size(), 160);
    for (auto value : flags.byUid)
      QCOMPARE(value, imapMessageFlagSeen);
  }
}

void EmaildSyncCoordinatorTest::syncAllResumesBetweenAccounts() {
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  QVERIFY(storage.open().ok());
  const QList accounts{binding(), binding(), binding()};
  int account = -1;
  bool live = false;
  std::atomic_int pages = 0;
  QList<int> order, batches;
  bool early = false;
  int senderChecks = 0;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [&](auto request, int) {
      for (int i = 0; i < 3; ++i)
        if (accounts[i].profileId == request.profileId)
          account = i;
      auto result = leaseFor(request);
      if (request.role == u"outgoing") {
        result.endpoint.protocol = QStringLiteral("smtp");
        result.endpoint.port = 465;
        result.audience = EmailCredentialLease::canonicalEndpointAuthority(result.endpoint, request.role);
      }
      return result;
    },
    .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      if (request.body) {
        auto result = page(1, 2);
        result.body.state = BodyState::PlainText;
        result.body.plainText = QStringLiteral("fixture");
        return result;
      }
      if (!request.forward)
        return page(1, 2);
      if (live) {
        order.append(account);
        senderChecks += request.discoverIdentities;
        if (account == 0) {
          ++pages;
          QThread::msleep(18);
        }
      }
      const quint64 goal = live && account == 0 ? 3641 : 641;
      const auto first = request.firstUid;
      const auto next = std::min<quint64>(first + 50, goal);
      auto result = page(first, next);
      result.messages.clear();
      for (auto uid = first; uid < next; ++uid)
        result.messages.append(message(uid));
      result.folders = {inbox(goal)};
      result.selectedFolder = result.folders.first();
      return result;
    },
    .refresh = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      ImapSyncResult result;
      result.status = ImapSyncStatus::Ready;
      result.selectedFolder = inbox(641);
      if (live) {
        early |= pages < 60;
        batches.append(account);
      }
      for (const auto uid : request.refreshUids)
        if (!live || uid != 2)
          result.refreshedFlags.insert(uid, live ? ImapMessageSeen | ImapMessageAnswered : 0);
      return result;
    },
    .smtpVerify = [](auto &&...) { return true; }
  }, {});
  for (const auto &profile : accounts) {
    QVERIFY(storage.reconcileProfile(profile).ok());
    for (int i = 0; i < 2; ++i) {
      std::optional<EmailSyncOutcome> ready;
      QVERIFY(worker.request(profile, [&](auto result) { ready = result; }));
      QTRY_VERIFY_WITH_TIMEOUT(ready.has_value(), 10000);
      QCOMPARE(ready->state, u"metadata-ready");
    }
  }
  live = true;
  auto bus = QDBusConnection::sessionBus();
  auto app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "sync-all");
  QVERIFY(bus.registerService(emailBusName));
  QVERIFY(app.registerService("org.hyprshelld.EmailApp1"));
  EmailEngineService service(storage, nullptr, [&](const QString &owner) { return owner == app.baseService(); });
  QVERIFY(bus.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
  const auto cleanup = qScopeGuard([&] {
    bus.unregisterObject(emailObjectPath);
    bus.unregisterService(emailBusName);
    app.unregisterService("org.hyprshelld.EmailApp1");
  });
  int complete = 0, interrupted = 0;
  qint64 sendWait = -1;
  QElapsedTimer send;
  service.setSyncRuntime([&](auto profile, MailboxTarget target, auto done) {
    if (target.submission) {
      sendWait = send.elapsed();
      EmailSyncOutcome result{QStringLiteral("metadata-ready"), {}};
      result.submissionState = QStringLiteral("accepted");
      done(result);
      return true;
    }
    return worker.request(profile, [&, done](auto result) {
      if (result.state == u"metadata-ready")
        ++complete;
      interrupted += result.errorCode == u"more-mail";
      done(result);
    }, target);
  }, {});
  const auto call = [&](QString method, QVariantList args) {
    auto message = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName, method);
    message.setArguments(args);
    QDBusPendingCallWatcher watcher(app.asyncCall(message, 5000));
    QEventLoop loop;
    connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
    if (!watcher.isFinished())
      loop.exec();
    return qdbus_cast<QVariantMap>(watcher.reply().arguments().value(0));
  };
  QElapsedTimer elapsed;
  elapsed.start();
  for (const auto &profile : accounts)
    QCOMPARE(call("RequestSync", {id(), profile.profileId, profile.bindingReceipt, 7ULL})["state"].toString(), u"queued");
  QTRY_VERIFY_WITH_TIMEOUT(pages >= 2 || interrupted, 3000);
  QCOMPARE(interrupted, 0);
  const auto &first = accounts.first();
  const ProfileScope scope{first.profileId, first.bindingReceipt, 7};
  const auto folder = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 7).folders.first().folder.folderId;
  const QVariantList args{scope.profileId, scope.bindingReceipt, 7ULL};
  QElapsedTimer read;
  read.start();
  QCOMPARE(call("ReadMessage", args + QVariantList{folder, EmailStorage::messageIdFor(scope.profileId, folder, 777, 1)})
               ["state"].toString(), u"loaded");
  const auto wait = read.elapsed();
  const auto identities = storage.readIdentities(scope);
  QVERIFY(identities.available && !identities.identities.isEmpty());
  const LocalDraft draft{.draftId = id(), .to = QStringLiteral("test@example.test"),
      .identityId = identities.identities.first().id, .identitySpecified = true};
  QVERIFY(storage.saveDraft(scope, draft).ok());
  const auto queued = storage.queueDraft(scope, {draft.draftId, 1});
  QVERIFY(queued.ok());
  const auto entry = args + QVariantList{queued.entry.outboxId};
  const auto approval = call("ReviewOutbox", entry);
  QVERIFY(approval.contains("confirmation"));
  send.start();
  QCOMPARE(call("SendOutbox", entry + QVariantList{approval["confirmation"]})["state"].toString(), u"accepted");
  QVERIFY(sendWait >= 0 && pages < 60);
  QTRY_COMPARE_WITH_TIMEOUT(complete, 3, 30000);
  qInfo("MEASURE %lld %lld %lld", elapsed.elapsed(), wait, sendWait);
  QCOMPARE(interrupted, 0);
  QCOMPARE(senderChecks, 3);
  QCOMPARE(order.mid(0, 3), QList<int>({0, 1, 2}));
  QVERIFY(!early);
  QCOMPARE(batches.size(), 12);
  for (int i = 0; i < 12; i += 3)
    QCOMPARE(QSet<int>(batches.cbegin() + i, batches.cbegin() + i + 3).size(), 3);
  for (const auto &profile : accounts) {
    const auto folders = storage.queryImapFolders(profile.profileId, profile.bindingReceipt, 7);
    QCOMPARE(folders.folders.size(), 1);
    const auto &row = folders.folders.first();
    QCOMPARE(row.syncCursor.toInt(), profile.profileId == first.profileId ? 3641 : 641);
    quint64 start = 0;
    int count = 0;
    while (start < 640) {
      const auto flags = storage.cachedFlags({profile.profileId, profile.bindingReceipt, 7},
                                            row.folder, start, start + 160);
      QVERIFY(flags.ok());
      QVERIFY(!flags.byUid.contains(2));
      for (const auto value : flags.byUid)
        QCOMPARE(value, imapMessageFlagSeen | imapMessageFlagAnswered);
      count += flags.byUid.size();
      start += 160;
    }
    QCOMPARE(count, 639);
  }
}

void EmaildSyncCoordinatorTest::readTakesPriority() {
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  const auto profile = binding();
  const auto reader = binding();
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  QVERIFY(storage.reconcileProfile(reader).ok());
  std::atomic_int calls = 0;
  std::atomic_bool release = false;
  std::atomic_int refreshCalls = 0;
  bool measureRefresh = false;
  std::atomic_int beforeRead = 0;
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      if (request.body) {
        beforeRead = measureRefresh ? refreshCalls.load() : calls.load();
        auto result = page(1, 2);
        result.body.state = BodyState::PlainText;
        result.body.plainText = QStringLiteral("fixture");
        return result;
      }
      if (request.mode != ImapPageMode::StartingAtUid)
        return page(1, 2);
      const auto first = request.firstUid;
      if (first == 3002) {
        auto empty = page(first, first);
        empty.messages.clear();
        return empty;
      }
      if (++calls == 2) {
        for (int i = 0; i < 200 && !release; ++i)
          QThread::msleep(5);
        QThread::msleep(25);
      }
      const auto next = std::min<quint64>(first + 50, 3002);
      auto result = page(first, next);
      for (auto uid = first + 1; uid < next; ++uid)
        result.messages.append(message(uid));
      result.folders = {inbox(3002)};
      result.selectedFolder = result.folders.first();
      return result;
    },
    .refresh = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
      if (measureRefresh && ++refreshCalls == 1) {
        for (int i = 0; i < 200 && !release; ++i)
          QThread::msleep(5);
        QThread::msleep(25);
      }
      ImapSyncResult result;
      result.status = ImapSyncStatus::Ready;
      result.selectedFolder = inbox(3002);
      for (const auto uid : request.refreshUids)
        result.refreshedFlags.insert(uid, ImapMessageSeen);
      return result;
    }}, {});
  std::optional<EmailSyncOutcome> done;
  for (const auto &account : {profile, reader}) {
    done.reset();
    QVERIFY(worker.request(account, [&](auto value) { done = value; }));
    QTRY_VERIFY(done.has_value());
    QCOMPARE(done->state, u"metadata-ready");
  }
  const ProfileScope scope{reader.profileId, reader.bindingReceipt, reader.bindingGeneration};
  const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
  QCOMPARE(folders.folders.size(), 1);
  const auto folder = folders.folders.first().folder.folderId;
  const auto source = storage.readMessage(scope, folder, EmailStorage::messageIdFor(reader.profileId, folder, 777, 1));
  QVERIFY(source.ok());
  // Mirror the engine's dispatch of one turn at a time. Requeueing the
  // same control must retain the cursor while the reader goes first.
  MailboxTarget job;
  std::function<void()> next = [&] {
    QVERIFY(worker.request(profile, [&](auto value) {
      if (value.nextTurn)
        next();
      else
        done = value;
    }, job));
  };
  job.check = std::make_shared<CheckControl>();
  done.reset();
  next();
  QTRY_COMPARE_WITH_TIMEOUT(calls.load(), 2, 2000);
  QElapsedTimer timer;
  timer.start();
  qint64 latency = -1;
  QVERIFY(worker.request(reader, [&](auto result) {
    latency = timer.elapsed();
    QCOMPARE(result.plainText.size(), 7);
  }, {.id = folder, .read = source.source}));
  release = true;
  QTRY_VERIFY_WITH_TIMEOUT(latency >= 0, 3000);
  qInfo("LATENCY catchup %lld", static_cast<long long>(latency));
  QCOMPARE(beforeRead.load(), 2);
  QTRY_VERIFY_WITH_TIMEOUT(done.has_value(), 30000);
  QCOMPARE(done->state, u"metadata-ready");
  QCOMPARE(calls.load(), 60);
  measureRefresh = true;
  release = false;
  done.reset();
  job.check = std::make_shared<CheckControl>();
  next();
  QTRY_COMPARE_WITH_TIMEOUT(refreshCalls.load(), 1, 2000);
  latency = -1;
  timer.restart();
  QVERIFY(worker.request(reader, [&](auto result) {
    latency = timer.elapsed();
    QCOMPARE(result.plainText.size(), 7);
  }, {.id = folder, .read = source.source}));
  release = true;
  QTRY_VERIFY_WITH_TIMEOUT(latency >= 0, 3000);
  qInfo("LATENCY flags %lld", static_cast<long long>(latency));
  QCOMPARE(beforeRead.load(), 1);
  QTRY_VERIFY_WITH_TIMEOUT(done.has_value(), 20000);
  QCOMPARE(refreshCalls.load(), 16);
  QCOMPARE(done->state, u"metadata-ready");
  done.reset();
  QVERIFY(worker.request(profile, [&](auto value) { done = value; }, {.background = true}));
  QTRY_VERIFY(done.has_value());
  QCOMPARE(refreshCalls.load(), 17);
  done.reset();
  QVERIFY(worker.request(profile, [&](auto value) { done = value; }));
  QTRY_VERIFY_WITH_TIMEOUT(done.has_value(), 20000);
  QCOMPARE(done->state, u"metadata-ready");
  QCOMPARE(refreshCalls.load(), 33); // full sweep including wraparound
}

void EmaildSyncCoordinatorTest::inventoryConflictIsRetryable() {
  QTemporaryDir temp;
  EmailStorage storage(temp.filePath("mail"));
  const auto profile = binding();
  QVERIFY(storage.open().ok());
  QVERIFY(storage.reconcileProfile(profile).ok());
  auto selected = inbox();
  ImapSyncCoordinator worker(storage, {
    .acquireLease = [](auto request, int) { return leaseFor(request); },
    .sync = [&](const auto &, auto, const ImapPageRequest &, auto *) {
      auto result = page(15, 16);
      result.folders = {selected};
      return result;
    }}, {});
  const auto check = [&](QStringView expected) {
    std::optional<EmailSyncOutcome> done;
    QVERIFY(worker.request(profile, [&](auto result) { done = result; }));
    QTRY_VERIFY(done.has_value());
    QCOMPARE(done->state, expected);
    if (expected == u"degraded")
      QCOMPARE(done->errorCode, QStringLiteral("local-storage-unavailable"));
  };
  check(u"metadata-ready");
  // A local record with the selected folder ID but a different identity.
  const auto folders = storage.queryImapFolders(profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QCOMPARE(folders.folders.size(), 1);
  auto conflict = folders.folders.first().folder;
  conflict.specialUse = QStringLiteral("none");
  conflict.serverIdentity = QStringLiteral("other");
  QVERIFY(storage.replaceImapFolderInventory(profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      {ImapFolderInventoryEntry{.folderId = id(), .serverIdentity = QStringLiteral("INBOX"),
        .selectable = true, .specialUse = QStringLiteral("inbox")}}).ok());
  QVERIFY(storage.replaceImapFolderInventory(profile.profileId, profile.bindingReceipt, profile.bindingGeneration, {conflict}).ok());
  check(u"degraded");
}

void EmaildSyncCoordinatorTest::resumesFromThePersistedNumericCursor() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());

  std::atomic_int calls = 0;
  ImapPageRequest secondRequest;
  ImapSyncCoordinator coordinator(
      storage,
      {
          .acquireLease = [](EmailCredentialLease::Request request, int) {
            return leaseFor(request);
          },
          .sync = [&](const MailEndpoint &, QByteArray password,
                      const ImapPageRequest &request, GCancellable *) {
            password.fill('\0');
            const auto call = ++calls;
            if (call == 1)
              return page(15, 16);
            secondRequest = request;
            return page(16, 17);
          },
      },
      {.maximumActiveProfiles = 2,
       .workerThreads = 1,
       .leaseTimeoutMs = 1000,
       .pageSize = 50});

  bool firstComplete = false;
  QVERIFY(coordinator.request(profile, [&](EmailSyncOutcome outcome) {
    QCOMPARE(outcome.state, QStringLiteral("metadata-ready"));
    firstComplete = true;
  }));
  QTRY_VERIFY_WITH_TIMEOUT(firstComplete, 5000);
  bool secondComplete = false;
  QVERIFY(coordinator.request(profile, [&](EmailSyncOutcome outcome) {
    QCOMPARE(outcome.state, QStringLiteral("metadata-ready"));
    secondComplete = true;
  }));
  QTRY_VERIFY_WITH_TIMEOUT(secondComplete, 5000);

  QCOMPARE(calls.load(), 2);
  QCOMPARE(secondRequest.mode, ImapPageMode::StartingAtUid);
  QCOMPARE(secondRequest.firstUid, quint64(16));
  const auto folders = storage.queryImapFolders(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration);
  QVERIFY(folders.ok());
  QCOMPARE(folders.folders.front().syncCursor, QStringLiteral("17"));
  const auto messages = storage.queryImapMessages(
      profile.profileId, profile.bindingReceipt, profile.bindingGeneration,
      folders.folders.front().folder.folderId, 10);
  QVERIFY(messages.ok());
  QCOMPARE(messages.messages.size(), 2);
}

void EmaildSyncCoordinatorTest::messageFlagChanges_data() {
  QTest::addColumn<QString>("scenario");
  QTest::addColumn<QString>("state");
  QTest::addColumn<int>("leases");
  QTest::addColumn<int>("writes");
  const auto row = [](const char *scenario, const char *state, int leases, int writes) {
    QTest::newRow(scenario) << QString::fromLatin1(scenario)
                            << QString::fromLatin1(state) << leases << writes;
  };
  row("repeat", "complete", 2, 2);
  row("partial", "needs-sync", 1, 1);
  row("partial-permission", "permission", 1, 1);
  row("unknown-confirmation", "unconfirmed", 1, 1);
  row("missing-confirmation", "unconfirmed", 1, 1);
  row("cancelled", "cancelled", 1, 1);
  row("rollback", "needs-sync", 1, 1);
  row("stale-binding", "needs-sync", 0, 0);
  row("wrong-folder", "needs-sync", 0, 0);
  row("unknown-message", "needs-sync", 0, 0);
  row("duplicate-message", "needs-sync", 0, 0);
  row("denied-lease", "access", 1, 0);
  row("expired-lease", "access", 1, 0);
  row("wrong-lease", "access", 1, 0);
}

void EmaildSyncCoordinatorTest::messageFlagChanges() {
  QFETCH(QString, scenario);
  QFETCH(QString, state);
  QFETCH(int, leases);
  QFETCH(int, writes);
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  bool injected = false;
  EmailStorage storage(temporary.filePath("emaild"), [&](QStringView point) {
    if (scenario != u"rollback" || point != u"flags-before-commit")
      return false;
    injected = true;
    return true;
  });
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());

  int acquired = 0;
  QVector<ImapPageRequest> updates;
  std::optional<EmailSyncOutcome> result;
  ImapSyncCoordinator worker(storage, {
      .acquireLease = [&](auto request, int) {
        auto lease = leaseFor(request);
        if (++acquired > 1) {
          if (scenario == u"denied-lease")
            return EmailCredentialLeaseResult{};
          if (scenario == u"expired-lease")
            lease.expiresAtUnixMs = 1;
          if (scenario == u"wrong-lease")
            lease.bindingReceipt = id();
        }
        return lease;
      },
      .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
        if (!request.flags) {
          auto initial = page(15, 16);
          initial.firstFetchedUid = 13;
          initial.messages.prepend(message(13));
          initial.folders.first().unreadMessages = 2;
          initial.selectedFolder->unreadMessages = 2;
          return initial;
        }
        updates.append(request);
        ImapSyncResult response;
        response.status = ImapSyncStatus::Ready;
        response.flags.confirmed = {13, 15};
        if (scenario == u"partial" || scenario == u"partial-permission") {
          response.flags.confirmed = {13};
          response.flags.permissionDenied = scenario == u"partial-permission";
          response.status = response.flags.permissionDenied
              ? ImapSyncStatus::ProtocolError : ImapSyncStatus::FolderUnavailable;
        } else if (scenario == u"unknown-confirmation") {
          response.flags.confirmed = {13, 99};
        } else if (scenario == u"missing-confirmation") {
          response.flags.confirmed.clear();
        } else if (scenario == u"cancelled") {
          response.status = ImapSyncStatus::Cancelled;
        }
        return response;
      }}, {});
  const auto done = [&](EmailSyncOutcome outcome) { result = std::move(outcome); };
  QVERIFY(worker.request(profile, done));
  QTRY_VERIFY(result.has_value());
  QCOMPARE(result->state, QStringLiteral("metadata-ready"));
  QCOMPARE(acquired, 1);
  const auto folders = [&] {
    return storage.queryImapFolders(profile.profileId, profile.bindingReceipt,
                                    profile.bindingGeneration).folders;
  };
  const auto initial = folders();
  QCOMPARE(initial.size(), 1);
  const auto folderId = initial.first().folder.folderId;
  const auto messages = [&] {
    return storage.queryImapMessages(profile.profileId, profile.bindingReceipt,
                                     profile.bindingGeneration, folderId, 10).messages;
  };
  const auto before = messages();
  QCOMPARE(before.size(), 2);
  QCOMPARE(before.first().uid, quint64(15));
  QCOMPARE(before.last().uid, quint64(13));
  const QStringList ids{before.first().messageId, before.last().messageId};
  MailboxTarget target{folderId};
  target.flags = FlagOperation{{true, true}, ids};
  auto caller = profile;
  if (scenario == u"stale-binding")
    ++caller.bindingGeneration;
  if (scenario == u"wrong-folder")
    target.id = id();
  if (scenario == u"unknown-message")
    target.flags->ids.last() = id();
  if (scenario == u"duplicate-message")
    target.flags->ids.last() = ids.first();

  // Only a confirmed UID can change a row or the folder count. Repeating
  // an absolute assignment after a lost reply must not decrement twice.
  auto expected = before;
  QStringList confirmed;
  if (scenario == u"repeat") {
    confirmed = ids;
    expected.first().systemFlags |= imapMessageFlagSeen;
    expected.last().systemFlags |= imapMessageFlagSeen;
  } else if (scenario == u"partial" || scenario == u"partial-permission") {
    confirmed.append(ids.last());
    expected.last().systemFlags |= imapMessageFlagSeen;
  }
  const int repetitions = scenario == u"repeat" ? 2 : 1;
  for (int i = 0; i < repetitions; ++i) {
    result.reset();
    QVERIFY(worker.request(caller, done, target));
    QTRY_VERIFY(result.has_value());
    QCOMPARE(result->state, state);
    QCOMPARE(result->confirmedMessages, confirmed);
    QVERIFY(messages() == expected);
    const auto after = folders();
    QCOMPARE(after.size(), 1);
    QCOMPARE(after.first().syncCursor, initial.first().syncCursor);
    QCOMPARE(after.first().folder.unreadMessages,
             std::optional<quint64>(2 - confirmed.size()));
  }
  QCOMPARE(injected, scenario == u"rollback");
  QCOMPARE(acquired - 1, leases);
  QCOMPARE(updates.size(), writes);
  for (const auto &request : std::as_const(updates)) {
    QCOMPARE(request.folderServerIdentity, QStringLiteral("INBOX"));
    QCOMPARE(request.expectedUidValidity, quint64(777));
    QVERIFY(!request.body && !request.sent && !request.discoverIdentities);
    QVERIFY(request.flags->seen && request.flags->value);
    QCOMPARE(request.flags->targets.size(), 2);
    QCOMPARE(request.flags->targets.first().uid, quint64(15));
    QCOMPARE(request.flags->targets.last().uid, quint64(13));
  }
}

void EmaildSyncCoordinatorTest::organizeMessages_data() {
  QTest::addColumn<QString>("scenario");
  QTest::addColumn<QString>("state");
  QTest::addColumn<int>("leases");
  QTest::addColumn<int>("writes");
  const auto row = [](const char *scenario, const char *state, int leases = 1, int writes = 1) {
    QTest::newRow(scenario) << QString::fromLatin1(scenario)
                            << QString::fromLatin1(state) << leases << writes;
  };
  row("undo", "complete");
  row("junk", "complete");
  row("partial-junk", "permission");
  row("ambiguous-junk", "needs-sync", 0, 0);
  row("stale-undo", "complete");
  row("partial", "permission");
  row("partial-uncertain", "uncertain");
  row("lost", "uncertain");
  row("unknown-source", "uncertain");
  row("duplicate-target", "uncertain");
  row("bad-membership", "uncertain");
  row("wrong-validity", "uncertain");
  row("cancelled", "uncertain");
  row("rollback", "uncertain");
  row("readonly", "permission");
  row("unsupported", "unsupported");
  row("denied", "access", 1, 0);
  row("stale-lease", "access", 1, 0);
  row("stale-binding", "needs-sync", 0, 0);
  row("wrong-folder", "needs-sync", 0, 0);
  row("wrong-message", "needs-sync", 0, 0);
  row("ambiguous", "needs-sync", 0, 0);
  row("missing", "unsupported", 0, 0);
}

void EmaildSyncCoordinatorTest::organizeMessages() {
  QFETCH(QString, scenario);
  QFETCH(QString, state);
  QFETCH(int, leases);
  QFETCH(int, writes);
  QTemporaryDir temporary;
  const bool classify = scenario.endsWith(u"junk");
  const auto destination = classify ? QStringLiteral("Spam") : QStringLiteral("Archive");
  bool injected = false;
  EmailStorage storage(temporary.filePath("emaild"), [&](QStringView point) {
    if (scenario != u"rollback" || point != u"moves-before-commit")
      return false;
    injected = true;
    return true;
  });
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());

  int acquired = 0;
  QList<ImapPageRequest> requests;
  ImapSyncCoordinator worker(storage, {
      .acquireLease = [&](auto request, int) {
        auto lease = leaseFor(request);
        if (++acquired > 1) {
          if (scenario == u"denied")
            return EmailCredentialLeaseResult{};
          if (scenario == u"stale-lease")
            ++lease.bindingGeneration;
        }
        return lease;
      },
      .sync = [&](const auto &, auto, const ImapPageRequest &request, auto *) {
        if (!request.move) {
          auto initial = page(15, 16);
          initial.firstFetchedUid = 14;
          initial.messages.prepend(message(14));
          auto archive = inbox(1);
          archive.serverIdentity = archive.displayName = destination;
          archive.specialUse = classify ? ImapSpecialUse::Junk : ImapSpecialUse::Archive;
          archive.uidValidity = 999;
          archive.unreadMessages = 0;
          if (scenario != u"missing")
            initial.folders.append(archive);
          if (scenario.startsWith(u"ambiguous")) {
            archive.serverIdentity = archive.displayName = QStringLiteral("Older");
            initial.folders.append(archive);
          }
          return initial;
        }
        requests.append(request);
        ImapSyncResult result;
        result.status = ImapSyncStatus::Ready;
        auto &move = result.move;
        if (request.move->action == u"undo" || request.move->action == u"not-junk") {
          move.destinationValidity = 777;
          move.confirmed = {{51, 16}, {52, 17}};
          return result;
        }
        move.destinationValidity = 999;
        move.confirmed = {{15, 51}, {14, 52}};
        if (scenario.startsWith(u"partial")) {
          move.confirmed.removeLast();
          move.uncertain = scenario == u"partial-uncertain";
          move.permissionDenied = !move.uncertain;
        } else if (scenario == u"lost" || scenario == u"readonly" || scenario == u"unsupported") {
          move.confirmed.clear();
          move.uncertain = scenario == u"lost";
          move.permissionDenied = scenario == u"readonly";
          move.unsupported = scenario == u"unsupported";
        } else if (scenario == u"unknown-source")
          move.confirmed.last().uid = 99;
        else if (scenario == u"duplicate-target")
          move.confirmed.last().newUid = 51;
        else if (scenario == u"bad-membership")
          move.confirmed.last().after.append(QStringLiteral("other"));
        else if (scenario == u"wrong-validity")
          ++move.destinationValidity;
        else if (scenario == u"cancelled")
          result.status = ImapSyncStatus::Cancelled;
        return result;
      }}, {});
  std::optional<EmailSyncOutcome> result;
  const auto done = [&](EmailSyncOutcome outcome) { result = std::move(outcome); };
  QVERIFY(worker.request(profile, done));
  QTRY_VERIFY(result.has_value());
  QCOMPARE(result->state, QStringLiteral("metadata-ready"));
  const auto folders = [&] {
    return storage.queryImapFolders(profile.profileId, profile.bindingReceipt,
                                    profile.bindingGeneration).folders;
  };
  QString from, to;
  for (const auto &row : folders()) {
    if (row.folder.serverIdentity == u"INBOX")
      from = row.folder.folderId;
    if (row.folder.serverIdentity == destination)
      to = row.folder.folderId;
  }
  const auto messages = [&](const QString &folder) {
    return storage.queryImapMessages(profile.profileId, profile.bindingReceipt,
                                     profile.bindingGeneration, folder, 10).messages;
  };
  const auto initial = messages(from);
  QCOMPARE(initial.size(), 2);
  const QStringList ids{initial.first().messageId, initial.last().messageId};
  MailboxTarget action{scenario == u"wrong-folder" ? id() : from};
  action.organization = OrganizationOperation{classify ? QStringLiteral("junk") : QStringLiteral("archive"), ids};
  if (scenario == u"wrong-message")
    action.organization->ids.last() = id();
  auto caller = profile;
  if (scenario == u"stale-binding")
    ++caller.bindingGeneration;
  result.reset();
  QVERIFY(worker.request(caller, done, action));
  QTRY_VERIFY(result.has_value());
  QCOMPARE(result->state, state);
  QCOMPARE(injected, scenario == u"rollback");
  QCOMPARE(acquired, leases + 1);
  QCOMPARE(requests.size(), writes);
  if (writes) {
    const auto &sent = requests.first();
    QCOMPARE(sent.folderServerIdentity, QStringLiteral("INBOX"));
    QCOMPARE(sent.expectedUidValidity, 777ULL);
    QCOMPARE(sent.move->destination, destination);
    QCOMPARE(sent.move->destinationValidity, 999ULL);
    QCOMPARE(sent.move->targets.size(), 2);
    QCOMPARE(sent.move->targets.first().uid, 15ULL);
    QCOMPARE(sent.move->targets.last().uid, 14ULL);
  }

  const int count = state == u"complete" ? 2 : scenario.startsWith(u"partial") ? 1 : 0;
  QCOMPARE(result->confirmedMessages, ids.mid(0, count));
  QCOMPARE(result->moves.size(), classify ? 0 : count);
  QVERIFY(messages(from) == initial.mid(count));
  if (to.isEmpty())
    return;
  const auto filed = messages(to);
  QCOMPARE(filed.size(), count);
  if (classify) {
    QStringList release;
    for (const auto &item : filed) {
      QVERIFY(item.systemFlags & imapMessageFlagJunk);
      release.append(item.messageId);
    }
    if (count != 2)
      return;
    MailboxTarget restore{to};
    restore.organization = OrganizationOperation{QStringLiteral("not-junk"), release};
    result.reset();
    QVERIFY(worker.request(profile, done, restore));
    QTRY_VERIFY(result.has_value());
    QCOMPARE(result->state, QStringLiteral("complete"));
    QCOMPARE(result->confirmedMessages, release);
    QVERIFY(result->moves.isEmpty());
    QCOMPARE(requests.size(), 2);
    QCOMPARE(requests.last().move->destination, QStringLiteral("INBOX"));
    QVERIFY(messages(to).isEmpty());
    const auto restored = messages(from);
    QCOMPARE(restored.size(), 2);
    for (const auto &item : restored) {
      QVERIFY(item.systemFlags & imapMessageFlagNotJunk);
      QVERIFY(!(item.systemFlags & imapMessageFlagJunk));
    }
    return;
  }
  for (int i = 0; i < count; ++i) {
    QCOMPARE(filed.at(i).uid, quint64(51 + i));
    QCOMPARE(filed.at(i).messageId, result->moves.at(i).to.messageId);
    QCOMPARE(filed.at(i).systemFlags, initial.at(i).systemFlags);
    QCOMPARE(filed.at(i).keywords, initial.at(i).keywords);
  }
  if (count != 2)
    return;
  // Replaying the forward operation with old local IDs cannot move a
  // different message. Undo resolves the server's new UIDs from the receipt.
  auto undo = *action.organization;
  undo.action = QStringLiteral("undo");
  undo.inverse = result->moves;
  result.reset();
  QVERIFY(worker.request(profile, done, action));
  QTRY_VERIFY(result.has_value());
  QCOMPARE(result->state, QStringLiteral("needs-sync"));
  QCOMPARE(acquired, 2);
  QCOMPARE(requests.size(), 1);
  if (scenario == u"stale-undo")
    ++undo.inverse.last().to.uidValidity;
  action.organization = undo;
  result.reset();
  QVERIFY(worker.request(profile, done, action));
  QTRY_VERIFY(result.has_value());
  QVERIFY(result->moves.isEmpty());
  if (scenario == u"stale-undo") {
    QCOMPARE(result->state, QStringLiteral("needs-sync"));
    QCOMPARE(requests.size(), 1);
    QVERIFY(messages(to) == filed);
    return;
  }
  QCOMPARE(result->state, QStringLiteral("complete"));
  QCOMPARE(result->confirmedMessages, ids);
  QCOMPARE(requests.size(), 2);
  const auto &reverse = requests.last();
  QCOMPARE(reverse.folderServerIdentity, QStringLiteral("Archive"));
  QCOMPARE(reverse.expectedUidValidity, 999ULL);
  QCOMPARE(reverse.move->destination, QStringLiteral("INBOX"));
  QCOMPARE(reverse.move->targets.first().uid, 51ULL);
  QCOMPARE(reverse.move->targets.last().uid, 52ULL);
  QVERIFY(messages(to).isEmpty());
  const auto restored = messages(from);
  QCOMPARE(restored.size(), 2);
  QCOMPARE(restored.first().uid, 16ULL);
  QCOMPARE(restored.last().uid, 17ULL);
}

void EmaildSyncCoordinatorTest::staleBindingCannotCommitWorkerResults() {
  QTemporaryDir temporary;
  QVERIFY(temporary.isValid());
  EmailStorage storage(temporary.filePath(QStringLiteral("emaild")));
  QVERIFY(storage.open().ok());
  const auto profile = binding();
  QVERIFY(storage.reconcileProfile(profile).ok());

  std::atomic_bool adapterStarted = false;
  std::atomic_bool releaseAdapter = false;
  ImapSyncCoordinator coordinator(
      storage,
      {
          .acquireLease = [](EmailCredentialLease::Request request, int) {
            return leaseFor(request);
          },
          .sync = [&](const MailEndpoint &, QByteArray password,
                      const ImapPageRequest &, GCancellable *cancellable) {
            password.fill('\0');
            adapterStarted = true;
            while (!releaseAdapter && !g_cancellable_is_cancelled(cancellable))
              QThread::msleep(1);
            return page(15, 16);
          },
      },
      {.maximumActiveProfiles = 2,
       .workerThreads = 1,
       .leaseTimeoutMs = 1000,
       .pageSize = 50});

  bool completed = false;
  EmailSyncOutcome outcome;
  QVERIFY(coordinator.request(profile, [&](EmailSyncOutcome value) {
    outcome = std::move(value);
    completed = true;
  }));
  QTRY_VERIFY_WITH_TIMEOUT(adapterStarted.load(), 5000);
  auto replacement = profile;
  replacement.bindingReceipt = id();
  replacement.bindingGeneration += 1;
  QVERIFY(storage.reconcileProfile(replacement).ok());
  releaseAdapter = true;
  QTRY_VERIFY_WITH_TIMEOUT(completed, 5000);
  QCOMPARE(outcome.state, QStringLiteral("cancelled"));
  QCOMPARE(outcome.errorCode, QStringLiteral("binding-changed"));
  const auto folders = storage.queryImapFolders(
      replacement.profileId, replacement.bindingReceipt,
      replacement.bindingGeneration);
  QVERIFY(folders.ok());
  QVERIFY(folders.folders.isEmpty());
}

QTEST_GUILESS_MAIN(EmaildSyncCoordinatorTest)

#include "emaild_sync_coordinator_test.moc"
