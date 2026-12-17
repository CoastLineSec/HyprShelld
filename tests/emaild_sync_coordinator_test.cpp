#include "emaild/imap_sync_coordinator.h"

#ifdef signals
#undef signals
#endif
#include <gio/gio.h>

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
  void resumesFromThePersistedNumericCursor();
  void olderPagesDoNotRewindTheForwardCursor();
  void nativeAliasFoldersRefreshTogetherAndSurviveRestart();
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
            return page(15, 16);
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
  QVERIFY(!storedBytes(root).contains(secretSentinel));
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
