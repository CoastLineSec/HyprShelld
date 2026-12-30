#include "email/email_client.h"
#include "emaild/imap_sync_coordinator.h"
#include "emaild/smtp_adapter.h"
#include "smtp_test_adaptor.h"

#include <QDBusConnection>
#include <QDBusPendingReply>
#include <QElapsedTimer>
#include <QDateTime>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <atomic>

using namespace Qt::StringLiterals;
using namespace HyprShelld::Emaild;
namespace Lease = HyprShelld::EmailCredentialLease;

namespace {

QString uuid() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

struct Server {
  QProcess process;
  quint16 port = 0;
  QByteArray pin;

  bool start(QString script, QString mode, const QString &record) {
    QStringList args{u"-B"_s, script, mode, QStringLiteral(HYPRSHELLD_TEST_OPENSSL)};
    if (!record.isEmpty())
      args << record;
    process.start(QStringLiteral(HYPRSHELLD_TEST_PYTHON), args);
    if (!process.waitForReadyRead(10000))
      return false;
    const auto fields = process.readLine().trimmed().split(' ');
    port = fields.value(1).toUShort();
    pin = QByteArray::fromHex(fields.value(2));
    return fields.value(0) == "READY" && port && pin.size() == 32;
  }

  QByteArray audit() {
    process.waitForReadyRead(20);
    return process.readAllStandardError();
  }

  ~Server() {
    process.terminate();
    if (!process.waitForFinished(1500)) {
      process.kill();
      process.waitForFinished(1500);
    }
  }
};

const auto login = u"person@example.test"_s;

EmailCredentialLeaseResult grantFor(const Lease::Request &request) {
  EmailCredentialLeaseResult grant;
  grant.granted = true;
  grant.requestId = request.requestId;
  grant.profileId = request.profileId;
  grant.role = request.role;
  grant.bindingGeneration = request.bindingGeneration;
  grant.bindingReceipt = request.bindingReceipt;
  grant.loginName = login;
  grant.secret = SecureLeaseBytes("synthetic-emaild-password"_ba);
  grant.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 120000;
  return grant;
}

EmailProfileBinding mailbox(bool bridge) {
  return {.profileId = uuid(), .accountId = uuid(), .serviceConnectionId = uuid(),
          .providerId = u"test"_s, .displayName = u"other@example.test"_s,
          .adapterKind = bridge ? u"proton-mail-bridge"_s : u"imap-smtp"_s,
          .bindingReceipt = uuid(), .bindingGeneration = 1, .activationState = u"active"_s};
}

} // namespace

class SmtpSendTest final : public QObject {
  Q_OBJECT
private slots:
  void pauseDuringSubmission_data() {
    QTest::addColumn<QString>("phase");
    for (const auto *phase : {"before-upload", "upload", "marker", "awaiting", "filing",
                              "late", "new-receipt"})
      QTest::newRow(phase) << QString::fromLatin1(phase);
  }

  void pauseDuringSubmission() {
    QFETCH(QString, phase);
    QTemporaryDir temp;
    qint64 now = 1'800'000'000'000LL;
    EmailStorage storage(temp.filePath(u"mail"_s), {}, [&] { return now; });
    QVERIFY(storage.open().ok());
    auto profile = mailbox(false);
    profile.backgroundEnabled = true;
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto identity = HyprShelld::EmailIdentity::make(u"smtp", login).value();
    QVERIFY(storage.replaceIdentities(scope, {identity}, true).ok());
    const LocalDraft draft{.draftId = uuid(), .to = u"recipient@example.test"_s,
        .plainBody = u"x"_s, .identityId = identity.id, .identitySpecified = true};
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(storage.scheduleOutbox(scope, key, {}, now + 60000, "UTC").ok());
    auto engine = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    auto app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    const auto cleanup = qScopeGuard([&] {
      app.unregisterService(u"org.hyprshelld.Accounts1"_s);
      app.unregisterService(u"org.hyprshelld.EmailApp1"_s);
      engine.unregisterService(QString::fromLatin1(emailBusName));
      QDBusConnection::disconnectFromBus(engine.name());
      QDBusConnection::disconnectFromBus(app.name());
    });
    QVERIFY(app.registerService(u"org.hyprshelld.Accounts1"_s));
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
    QVERIFY(engine.registerService(QString::fromLatin1(emailBusName)));

    QSemaphore release;
    std::atomic_bool reached = false;
    const auto hold = [&] {
      reached = true;
      release.tryAcquire(1, 8000);
    };
    const bool uncertain = phase == u"marker" || phase == u"awaiting";
    ImapSyncCoordinator worker(storage, {
        .acquireLease = [&](const Lease::Request &request, int) {
          auto grant = grantFor(request);
          const bool smtp = request.role == u"outgoing";
          if (smtp && phase == u"before-upload")
            hold();
          grant.endpoint = {smtp ? u"smtp"_s : u"imap"_s, u"example.test"_s, 465, u"tls"_s, {}};
          grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, request.role);
          return grant;
        },
        .sync = [&](const auto &, auto, const ImapPageRequest &page, auto *) {
          if (page.sent)
            hold();
          return ImapSyncResult{};
        },
        .smtpSubmit = [&](const auto &, const auto &, const auto &, const auto &checkpoint, auto *) {
          if (!checkpoint())
            return SubmissionOutcome::Rejected;
          if (phase == u"filing")
            return SubmissionOutcome::Accepted;
          hold();
          return uncertain ? SubmissionOutcome::Unknown : SubmissionOutcome::TemporaryFailure;
        }}, {});
    const auto unblock = qScopeGuard([&] { release.release(); });
    EmailEngineService service(storage, nullptr, [&](const auto &owner) {
      return owner == app.baseService();
    });
    int starts = 0;
    QString result;
    bool cancelled = false;
    bool checked = false;
    service.setSyncRuntime([&](auto binding, auto target, auto done) {
      ++starts;
      return worker.request(binding, [&, done, check = target.check](auto response) {
        checked = bool(check);
        result = response.submissionState;
        done(response);
      }, target);
    }, [&](auto id) {
      worker.cancel(id);
      cancelled = true;
    });
    service.setSyncConditions({.online = true});
    QVERIFY(engine.registerObject(emailObjectPath, &service, QDBusConnection::ExportAllSlots));
    QSignalSpy updates(&service, &EmailEngineService::OutboxChanged);
    now += 60000;
    emit service.SnapshotChanged(storage.snapshot().revision);
    QTRY_VERIFY(reached.load());
    QCOMPARE(updates.size(), 1);
    auto list = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName,
                                               u"ListOutbox"_s);
    list.setArguments({scope.profileId, scope.bindingReceipt, 1ULL, 0u});
    QDBusPendingReply<QVariantMap> page = app.asyncCall(list, 2000);
    QTRY_VERIFY(page.isFinished());
    QVERIFY(!page.isError());
    const auto rows = qdbus_cast<QVariantList>(page.value()["items"]);
    QCOMPARE(rows.size(), 1);
    const auto row = qdbus_cast<QVariantMap>(rows.first());
    QCOMPARE(row["activity"].toString(), "sending");
    QCOMPARE(row["state"].toString(), phase == u"filing" ? "accepted" : "unknown");
    QVERIFY(!row["canCheck"].toBool());
    auto call = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName,
                                               u"PrepareProfilePause"_s);
    call.setArguments({uuid(), scope.profileId, scope.bindingReceipt, 7ULL});
    QElapsedTimer elapsed;
    elapsed.start();
    QDBusPendingReply<QVariantMap> pause = app.asyncCall(call, 5000);
    QTRY_VERIFY(cancelled);
    const bool late = phase == u"late";
    const bool replaced = phase == u"new-receipt";
    if (phase != u"filing") {
      QVERIFY(!pause.isFinished());
      emit service.SnapshotChanged(storage.snapshot().revision);
      QTest::qWait(50);
      QCOMPARE(starts, 1);
      if (replaced) {
        profile.bindingReceipt = uuid();
        ++profile.bindingGeneration;
        QVERIFY(storage.reconcileProfile(profile).ok());
      }
      if (!late)
        release.release();
    }
    QTRY_VERIFY(pause.isFinished());
    QVERIFY(elapsed.elapsed() < (phase == u"filing" ? 1000 : 4000));
    QCOMPARE(pause.isError(), replaced);
    if (!replaced)
      QCOMPARE(pause.value()["safeToPause"].toBool(), !uncertain && !late);
    if (late) {
      profile.activationState = u"pause-unconfirmed"_s;
      profile.backgroundEnabled = false;
      QVERIFY(storage.reconcileProfile(profile).ok());
    }
    release.release();
    QTRY_VERIFY(!result.isEmpty());
    QTRY_COMPARE(updates.size(), 2);
    QCOMPARE(result, uncertain ? u"unknown"_s : phase == u"filing" ? u"accepted"_s : u"retryable"_s);
    if (uncertain || phase == u"filing")
      return;
    if (late)
      QVERIFY(storage.prepareProfilePause(scope.profileId, scope.bindingReceipt, 7).safeToStop);
    if (!replaced) {
      profile.activationState = u"active"_s;
      profile.bindingReceipt = uuid();
      ++profile.bindingGeneration;
      QVERIFY(storage.reconcileProfile(profile).ok());
    }
    const ProfileScope resumed{profile.profileId, profile.bindingReceipt, profile.bindingGeneration};
    QVERIFY(storage.cancelOutbox(resumed, key).ok());

    // The delayed pause reply must also release admission for this profile.
    auto sync = QDBusMessage::createMethodCall(emailBusName, emailObjectPath, emailBusName,
                                               u"RequestSync"_s);
    sync << uuid() << resumed.profileId << resumed.bindingReceipt << resumed.generation;
    QDBusPendingReply<QVariantMap> reply = app.asyncCall(sync, 2000);
    QTRY_VERIFY(reply.isFinished());
    QVERIFY(!reply.isError());
    QCOMPARE(reply.value()["state"].toString(), u"queued"_s);
    QTRY_COMPARE(starts, 2);
    QTRY_VERIFY(checked);
  }

  void blockedUploadLeavesOtherAccountsAvailable() {
    QTemporaryDir temp;
    qint64 now = 1'800'000'000'000LL;
    EmailStorage storage(temp.filePath(u"mail"_s), {}, [&] { return now; });
    QVERIFY(storage.open().ok());
    const auto slow = mailbox(false);
    auto due = mailbox(false);
    due.backgroundEnabled = true;
    const auto reader = mailbox(false);
    QVERIFY(storage.reconcileProfile(reader).ok());
    const auto identity = HyprShelld::EmailIdentity::make(u"smtp", login).value();
    const auto prepare = [&](const EmailProfileBinding &profile, MailboxTarget &target) {
      const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
      QVERIFY(storage.reconcileProfile(profile).ok());
      QVERIFY(storage.replaceIdentities(scope, {identity}, true).ok());
      LocalDraft draft{.draftId = uuid(), .to = u"recipient@example.test"_s, .plainBody = u"x"_s,
                       .identityId = identity.id, .identitySpecified = true};
      QVERIFY(storage.saveDraft(scope, draft).ok());
      const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
      QVERIFY(!key.isEmpty());
      target.id = u"sent"_s;
      target.submission = OutboxOperation{key, OutboxOperation::Action::Send, {}};
      if (profile.backgroundEnabled) {
        QVERIFY(storage.scheduleOutbox(scope, key, {}, now + 60000, "UTC").ok());
        target.submission->scheduleId = storage.reviewOutbox(scope, key).entry.scheduleId;
        QVERIFY(!target.submission->scheduleId.isEmpty());
      }
    };
    MailboxTarget manual, scheduled;
    prepare(slow, manual);
    prepare(due, scheduled);
    now += 60000;

    QSemaphore release;
    std::atomic_int uploads = 0;
    ImapSyncCoordinator worker(storage, {
        .acquireLease = [](const Lease::Request &request, int) {
          auto grant = grantFor(request);
          const bool smtp = request.role == u"outgoing";
          grant.endpoint = {smtp ? u"smtp"_s : u"imap"_s, u"example.test"_s, 465, u"tls"_s, {}};
          grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, request.role);
          return grant;
        },
        .sync = [](const auto &, auto, const ImapPageRequest &page, auto *) {
          ImapSyncResult result;
          result.status = ImapSyncStatus::Ready;
          if (page.body) {
            result.body = {BodyState::PlainText, u"x"_s};
          } else {
            ImapFolderMetadata inbox{.serverIdentity = u"INBOX"_s, .displayName = u"Inbox"_s,
                .specialUse = ImapSpecialUse::Inbox, .uidValidity = 1, .uidNext = 2};
            result.folders = {inbox};
            result.selectedFolder = inbox;
            result.firstFetchedUid = 1;
            result.nextFirstUid = 2;
            result.messages.append(ImapEnvelopeMetadata{
                .uid = 1, .internalDateUtcMs = 1'700'000'000'000, .rfcSize = 10});
          }
          return result;
        },
        .smtpSubmit = [&](const auto &, const auto &, const auto &, const auto &checkpoint, auto *) {
          if (checkpoint() && ++uploads == 1)
            release.acquire();
          return SubmissionOutcome::TemporaryFailure;
        }}, {});
    const auto unblock = qScopeGuard([&] { release.release(); });
    QVERIFY(worker.request(slow, [](auto) {}, manual));
    QTRY_COMPARE(uploads.load(), 1);
    QVERIFY(!worker.request(slow, [](auto) {}));
    std::optional<EmailSyncOutcome> check, sent, opened;
    QVERIFY(worker.request(reader, [&](auto result) { check = result; }));
    QVERIFY(worker.request(due, [&](auto result) { sent = result; }, scheduled));
    QTRY_VERIFY_WITH_TIMEOUT(check && sent, 3000);
    QCOMPARE(uploads.load(), 2);
    QCOMPARE(sent->submissionState, u"retryable"_s);
    QCOMPARE(check->state, u"metadata-ready"_s);
    const ProfileScope scope{reader.profileId, reader.bindingReceipt, 1};
    const auto items = storage.queryImapMessages(
        scope.profileId, scope.bindingReceipt, 1, {}, 50, 0, {}, u"inbox", true);
    QCOMPARE(items.messages.size(), 1);
    const auto &item = items.messages.front();
    const auto message = storage.readMessage(scope, item.sourceFolderId, item.messageId);
    QVERIFY(message.ok());
    QVERIFY(worker.request(reader, [&](auto result) { opened = result; },
                           {.id = item.sourceFolderId, .read = message.source}));
    QTRY_VERIFY(opened);
    QCOMPARE(opened->state, u"loaded"_s);
  }

  void outgoingIdentity_data() {
    QTest::addColumn<QString>("fault");
    for (const auto *name : {"valid", "denied", "username", "expired", "wrong-role", "stale",
                             "wrong-audience", "wrong-request", "cleartext", "pin", "auth"})
      QTest::newRow(name) << QString::fromLatin1(name);
  }

  void outgoingIdentity() {
    QFETCH(QString, fault);
    QTemporaryDir temp;
    EmailStorage storage(temp.filePath(u"mail"_s));
    const auto profile = mailbox(false);
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    QVERIFY(storage.open().ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    const auto stale = HyprShelld::EmailIdentity::make(u"smtp", u"old@example.test");
    QVERIFY(storage.replaceIdentities(scope, {*stale}, true).ok());

    int authentications = 0;
    ImapSyncCoordinator worker(storage, {
        .acquireLease = [&](Lease::Request request, int) {
          auto grant = grantFor(request);
          const bool smtp = request.role == u"outgoing";
          grant.endpoint = {smtp ? u"smtp"_s : u"imap"_s, u"example.test"_s, 465, u"tls"_s, {}};
          if (!smtp)
            grant.loginName = u"reader@example.test"_s;
          grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, request.role);
          if (smtp) {
            if (fault == u"denied") grant.granted = false;
            if (fault == u"username") grant.loginName = u"user"_s;
            if (fault == u"expired") grant.expiresAtUnixMs = 0;
            if (fault == u"wrong-role") grant.role = u"incoming"_s;
            if (fault == u"stale") ++grant.bindingGeneration;
            if (fault == u"wrong-audience") grant.audience.clear();
            if (fault == u"wrong-request") grant.requestId = uuid();
            if (fault == u"cleartext") grant.endpoint.transportSecurity = u"plain"_s;
            if (fault == u"pin") {
              grant.endpoint.host = u"127.0.0.1"_s;
              grant.endpoint.certificateSha256 = QByteArray(32, 'X');
              grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, request.role);
            }
          }
          return grant;
        },
        .sync = [](auto &&...) {
          ImapFolderMetadata inbox{.serverIdentity = u"INBOX"_s, .displayName = u"Inbox"_s,
              .specialUse = ImapSpecialUse::Inbox, .uidValidity = 1, .uidNext = 1};
          return ImapSyncResult{.status = ImapSyncStatus::Ready, .folders = {inbox},
              .selectedFolder = inbox, .nextFirstUid = 1, .firstFetchedUid = 1};
        },
        .smtpVerify = [&](const auto &endpoint, const auto &, auto *) {
          ++authentications;
          return endpoint.loginName == login && fault != u"auth";
        }}, {});
    std::optional<EmailSyncOutcome> outcome;
    QVERIFY(worker.request(profile, [&](auto result) { outcome = result; }));
    QTRY_VERIFY(outcome);
    QCOMPARE(outcome->state, u"metadata-ready"_s);
    QCOMPARE(authentications, (fault == u"valid" || fault == u"auth") ? 1 : 0);
    const auto identities = storage.readIdentities(scope);
    QVERIFY(identities.ok());
    QCOMPARE(identities.available, fault == u"valid");
    if (identities.available) {
      QCOMPARE(identities.identities.size(), 1);
      QCOMPARE(identities.identities.first().address, login);
    }
  }

  void confirmedSend_data() {
    QTest::addColumn<QString>("fault");
    QTest::addColumn<QString>("state");
    QTest::newRow("append") << u"append"_s << u"complete"_s;
    QTest::newRow("scheduled") << u"scheduled"_s << u"complete"_s;
    QTest::newRow("bcc-only") << u"blind"_s << u"complete"_s;
    QTest::newRow("auto-filed") << u"auto"_s << u"complete"_s;
    QTest::newRow("bridge") << u"bridge"_s << u"complete"_s;
    QTest::newRow("bridge-delay") << u"delay"_s << u"accepted"_s;
    QTest::newRow("lost-final") << u"drop-final"_s << u"unknown"_s;
    QTest::newRow("lost-append") << u"sent-lost"_s << u"accepted"_s;
    QTest::newRow("sent-slow") << u"sent-slow"_s << u"complete"_s;
    for (const auto *mode : {"sent-drop-body", "sent-no", "sent-bad", "sent-drop-before",
                             "sent-drop-end", "sent-no-answer", "sent-bye"})
      QTest::newRow(mode) << QString::fromLatin1(mode) << u"accepted"_s;
    QTest::newRow("incoming-offline") << u"offline"_s << u"accepted"_s;
    QTest::newRow("partial-refusal") << u"partial"_s << u"user-action"_s;
    QTest::newRow("temporary") << u"final-temp"_s << u"retryable"_s;
    QTest::newRow("changed-sender") << u"changed"_s << u"user-action"_s;
    QTest::newRow("revoked") << u"revoked"_s << u"retryable"_s;
  }

  void confirmedSend() {
    QFETCH(QString, fault);
    QFETCH(QString, state);
    QTemporaryDir temp;
    const bool bridge = fault == u"bridge" || fault == u"delay";
    const bool automatic = bridge || fault == u"auto" || fault == u"drop-final";
    const auto record = temp.filePath(u"accepted.eml"_s);
    const auto filed = temp.filePath(u"filed.eml"_s);
    const bool scripted = fault == u"partial" || fault == u"final-temp" ||
                          fault == u"drop-final" || fault == u"blind";
    const auto mode = scripted ? fault : bridge ? u"starttls"_s : u"mixed"_s;
    Server smtp, imap;
    QVERIFY(smtp.start(QStringLiteral(HYPRSHELLD_EMAILD_SMTP_FIXTURE), mode, record));
    const bool deferred = fault == u"delay" || fault == u"drop-final" ||
                          fault == u"sent-drop-end" || fault == u"sent-no-answer" ||
                          fault == u"sent-bye";
    const bool retryAppend = fault == u"sent-drop-body" || fault == u"sent-no" ||
                             fault == u"sent-bad" || fault == u"sent-drop-before";
    const bool large = fault == u"sent-slow" || fault == u"sent-drop-body";
    QVERIFY(imap.start(QStringLiteral(HYPRSHELLD_EMAILD_IMAP_FIXTURE),
        fault.startsWith(u"sent-") ? fault : u"sent-append"_s,
        deferred ? filed : automatic ? record : QString{}));
    const bool scheduled = fault == u"scheduled";
    auto profile = mailbox(bridge);
    profile.backgroundEnabled = scheduled;
    const ProfileScope scope{profile.profileId, profile.bindingReceipt, 1};
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    EmailStorage storage(temp.filePath(u"mail"_s), {}, [&] { return now; });
    QVERIFY(storage.open().ok());
    // Keep immediate sends independent of the Undo countdown.
    auto settings = storage.snapshot();
    settings.preferences.undoSendSeconds = 0;
    QVERIFY(storage.setPreferences(settings.revision, settings.preferences).ok());
    QVERIFY(storage.reconcileProfile(profile).ok());
    QStringList roles;
    bool initial = true;
    const auto lease = [&](Lease::Request request, int) {
      roles << request.role;
      const bool outgoing = request.role == u"outgoing";
      auto grant = grantFor(request);
      if (large)
        grant.expiresAtUnixMs = QDateTime::currentMSecsSinceEpoch() + 300000;
      if (!initial && outgoing && fault == u"changed")
        grant.loginName = u"new@example.test"_s;
      if (!initial && outgoing && fault == u"revoked")
        grant.granted = false;
      if (!initial && !outgoing && fault == u"offline" && roles.count(u"incoming"_s) == 2)
        grant.granted = false;
      const auto &server = outgoing ? smtp : imap;
      grant.endpoint = {outgoing ? u"smtp"_s : u"imap"_s, u"127.0.0.1"_s, server.port,
          outgoing && bridge ? u"starttls"_s : u"tls"_s, bridge ? server.pin : QByteArray{}};
      grant.audience = Lease::canonicalEndpointAuthority(grant.endpoint, grant.role);
      return grant;
    };
    // The ordinary IMAP account has no Bridge pins. Trust each synthetic
    // server only at the test transport boundary, after lease validation.
    ImapSyncCoordinator::Runtime runtime{
        .acquireLease = lease,
        .sync = [&](MailEndpoint ep, QByteArray secret, const auto &page, auto *cancel) {
          if (!bridge) ep.certificateSha256 = imap.pin;
          CamelImapAdapter::Options options;
          if (page.sent && (fault == u"sent-slow" || fault == u"sent-no-answer"))
            options.timeoutMs = 1500;
          return CamelImapAdapter(options).sync(ep, std::move(secret), page, cancel);
        },
        .smtpVerify = [&](MailEndpoint ep, const auto &secret, auto *cancel) {
          if (!bridge) ep.certificateSha256 = smtp.pin;
          return SmtpAdapter::verify(ep, secret, cancel);
        },
        .smtpSubmit = [&](MailEndpoint ep, const auto &secret, const auto &message,
                          const auto &checkpoint, auto *cancel) {
          if (!bridge) ep.certificateSha256 = smtp.pin;
          return SmtpAdapter::submit(ep, secret, message, checkpoint, cancel);
        }};
    {
      ImapSyncCoordinator worker(storage, runtime, {});
      std::optional<EmailSyncOutcome> outcome;
      QVERIFY(worker.request(profile, [&](auto result) { outcome = result; }));
      QTRY_VERIFY_WITH_TIMEOUT(outcome, 15000);
      QCOMPARE(outcome->state, u"metadata-ready"_s);
      QCOMPARE(roles, QStringList({u"incoming"_s, u"outgoing"_s}));
    }
    initial = false;
    const auto identities = storage.readIdentities(scope);
    QVERIFY(identities.ok() && identities.available);
    QCOMPARE(identities.identities.size(), 1);
    const auto sender = identities.identities.first();
    QCOMPARE(sender.address, login);
    LocalDraft draft{.draftId = uuid(), .to = u"visible@example.test"_s,
        .bcc = u"blind@example.test"_s, .subject = u"Reviewed"_s, .plainBody = u"Private"_s};
    if (fault == u"blind")
      draft.to.clear();
    draft.inReplyTo = u"<parent@example.test>"_s;
    draft.references = draft.inReplyTo;
    draft.attachments = QVector<DraftAttachment>{{
        uuid(), u"proof.txt"_s, large ? QByteArray(6 * 1024 * 1024, 'x') : "test"_ba}};
    draft.identitySpecified = true;
    draft.identityId = sender.id;
    draft.identityAddress = sender.address;
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto key = storage.queueDraft(scope, {draft.draftId, 1}).entry.outboxId;
    QVERIFY(!key.isEmpty());
    auto engine = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    auto app = QDBusConnection::connectToBus(QDBusConnection::SessionBus, uuid());
    const auto disconnectBuses = qScopeGuard([&] {
      app.unregisterService(u"org.hyprshelld.EmailApp1"_s);
      engine.unregisterService(QString::fromLatin1(emailBusName));
      QDBusConnection::disconnectFromBus(engine.name());
      QDBusConnection::disconnectFromBus(app.name());
    });
    QVERIFY(app.registerService(u"org.hyprshelld.EmailApp1"_s));
    QVERIFY(engine.registerService(QString::fromLatin1(emailBusName)));
    const auto run = [&](bool recovery) {
      ImapSyncCoordinator worker(storage, runtime, {});
      EmailEngineService service(storage, nullptr, [&](const QString &owner) {
        return owner == app.baseService();
      });
      service.setSyncRuntime([&](auto binding, auto target, auto done) {
        return worker.request(binding, std::move(done), target);
      }, [&](auto id) { worker.cancel(id); });
      Email1Adaptor adaptor(&service);
      const auto path = QString::fromLatin1(emailObjectPath);
      QVERIFY(engine.registerObject(path, &service, QDBusConnection::ExportAdaptors));
      const auto unregister = qScopeGuard([&] { engine.unregisterObject(path); });
      HyprShelld::EmailClient client(app, nullptr, [&](const auto &, const QString &owner) {
        return owner == engine.baseService();
      });
      client.start();
      QTRY_VERIFY(client.available());
      client.selectProfile(profile.profileId);
      QTRY_VERIFY(!client.busy());
      const auto account = client.profiles().first().toMap();
      QCOMPARE(account["sendingProvider"].toString(), bridge ? "Proton Mail Bridge" : "SMTP");
      const auto handle = account["draftScope"].toString();
      QSignalSpy replies(&client, &HyprShelld::EmailClient::draftFinished);
      QVariantMap result;
      const auto call = [&](const QString &op, const QVariantMap &values, bool success = true) {
        QTRY_VERIFY(!client.busy());
        client.requestDraft(op, handle, values);
        QTRY_COMPARE_WITH_TIMEOUT(replies.size(), 1, 15000);
        const auto reply = replies.takeFirst();
        const auto error = reply.at(3).toString();
        QVERIFY2(error.isEmpty() == success, qPrintable(op + u" " + error));
        result = reply.at(2).toMap();
      };
      const QVariantMap action{{"outboxId", key}};
      call("outbox", {{"offset", 0}});
      const auto rows = result["items"].toList();
      QCOMPARE(rows.size(), 1);
      const auto entry = rows.first().toMap();
      QVERIFY(!entry.contains("bcc"));
      QCOMPARE(entry["canCheck"].toBool(), recovery);
      QCOMPARE(entry["canSend"].toBool(), !recovery);
      if (recovery) {
        call("reviewOutbox", action, false);
        call("retryOutbox", action, false);
        if (deferred) {
          call("checkSubmission", action);
          QCOMPARE(result["state"].toString(), state);
          QVERIFY(!storage.retryOutbox(scope, key).ok());
          QVERIFY(QFile::copy(record, filed));
        }
        call("checkSubmission", action);
        QCOMPARE(result["state"].toString(), "complete");
      } else {
        call("reviewOutbox", action);
        QCOMPARE(result["identityAddress"].toString(), sender.address);
        QCOMPARE(result["bcc"].toString(), draft.bcc);
        QCOMPARE(result["attachmentCount"].toUInt(), 1U);
        const QVariantMap send{{"outboxId", key}, {"confirmation", result["confirmation"]}};
        QCOMPARE(roles.count(u"outgoing"_s), 1);
        if (scheduled) {
          service.setSyncConditions({.online = true});
          const auto due = (now / 60000 + 60) * 60000;
          const QVariantMap schedule{{"outboxId", key}, {"confirmation", send["confirmation"]},
                                     {"scheduleId", QString{}}, {"scheduledUtcMs", due}, {"timeZone", "UTC"}};
          call("scheduleOutbox", schedule);
          QCOMPARE(result["outboxId"].toString(), key);
          call("scheduleOutbox", schedule, false);
          call("sendOutbox", send, false);
          QCOMPARE(roles.count(u"outgoing"_s), 1);
          QSignalSpy delivery(&service, &EmailEngineService::OutboxChanged);
          now = due;
          emit service.SnapshotChanged(storage.snapshot().revision);
          emit service.SnapshotChanged(storage.snapshot().revision);
          QTRY_COMPARE_WITH_TIMEOUT(delivery.size(), 2, 15000);
        } else {
          call("sendOutbox", send);
          QCOMPARE(result["state"].toString(), state);
          call("sendOutbox", send, false);
        }
      }
    };
    run(false);
    if (QTest::currentTestFailed())
      return;
    if (state == u"accepted" || state == u"unknown") {
      storage.close();
      QVERIFY(storage.open().ok());
      run(true);
      if (QTest::currentTestFailed())
        return;
    }

    QCOMPARE(roles.count(u"outgoing"_s), 2);
    const auto delivery = smtp.audit();
    const auto filing = imap.audit();
    QVERIFY(!delivery.contains("BCC") && !filing.contains("VIOLATION"));
    QVERIFY(!delivery.contains("blind@example.test") && !filing.contains("blind@example.test"));
    const bool submitted = state != u"user-action" && state != u"retryable";
    QCOMPARE(delivery.count("AUDIT smtp ACCEPT"), submitted ? 1 : 0);
    QCOMPARE(delivery.count("AUDIT smtp DATA"), submitted || fault == u"final-temp" ? 1 : 0);
    const int expectedAppends = retryAppend ? 2 : submitted && !automatic ? 1 : 0;
    QCOMPARE(filing.count("AUDIT imap APPEND"), expectedAppends);
    if (!submitted) {
      const auto pending = storage.listOutbox(scope, 0);
      QCOMPARE(pending.entries.size(), 1);
      QCOMPARE(pending.entries.first().state, state);
      QVERIFY(!pending.entries.first().canSend);
      QVERIFY(!filing.contains("AUDIT imap SEARCH"));
      return;
    }

    QFile received(record);
    QVERIFY(received.open(QIODevice::ReadOnly));
    const auto mime = received.readAll();
    QVERIFY(!mime.contains("blind@example.test"));
    QVERIFY(mime.contains("proof.txt"));
    QVERIFY(mime.contains("In-Reply-To: <parent@example.test>\r\n"));
    if (fault == u"blind")
      QVERIFY(mime.contains("To: undisclosed-recipients:;\r\n"));
    QVERIFY(storage.listOutbox(scope, 0).entries.isEmpty());
    const auto sent = storage.queryImapMessages(scope.profileId, scope.bindingReceipt,
                                                1, {}, 50, 0, {}, u"sent", true);
    QCOMPARE(sent.messages.size(), 1);
    const auto &item = sent.messages.first();
    QVERIFY(!item.recipients.contains(draft.bcc));
    QVERIFY(mime.contains("Message-ID: " + item.rfcMessageId.toLatin1() + "\r\n"));
    const auto folders = storage.queryImapFolders(scope.profileId, scope.bindingReceipt, 1);
    QVERIFY(folders.ok());
    for (const auto &entry : folders.folders) {
      if (entry.folder.folderId == item.sourceFolderId) {
        QVERIFY(entry.syncCursor.isEmpty());
        QCOMPARE(entry.oldestUid, 0U);
        return;
      }
    }
    QFAIL("Missing Sent folder");
  }
};

QTEST_GUILESS_MAIN(SmtpSendTest)
#include "emaild_smtp_send_test.moc"
