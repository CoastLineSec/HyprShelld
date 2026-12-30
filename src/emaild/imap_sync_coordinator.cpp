#include "imap_sync_coordinator.h"
#include "email_recipients.h"
#include "email_organization.h"
#include "smtp_adapter.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QDeadlineTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDBusMessage>
#include <QDBusReply>

#include <QMetaObject>
#include <QPointer>
#include <QRandomGenerator>
#include <QRunnable>
#include <QThread>
#include <QUuid>

#ifdef signals
#undef signals
#endif
#include <gio/gio.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

// Compare the authenticated incoming mailbox, never an outgoing address,
// server-provided folder ID or UID. API account identifiers are opaque.
[[nodiscard]] QString mailboxFingerprint(const EmailProfileBinding &binding,
                                         const EmailCredentialLeaseResult &lease) {
  QJsonArray fields{binding.profileId, binding.providerId, binding.adapterKind};
  if (lease.role == u"api") {
    fields.append(lease.loginName);
  } else {
    fields.append(lease.endpoint.host.toCaseFolded());
    fields.append(int(lease.endpoint.port));
    fields.append(lease.loginName.toCaseFolded());
  }
  const auto encoded = QJsonDocument(fields).toJson(QJsonDocument::Compact);
  return QString::fromLatin1(QCryptographicHash::hash(encoded, QCryptographicHash::Sha256).toHex());
}

[[nodiscard]] QByteArray randomChallenge() {
  QByteArray bytes(EmailCredentialLease::challengeSize, Qt::Uninitialized);
  auto *random = QRandomGenerator::system();
  for (qsizetype offset = 0; offset < bytes.size(); offset += 8) {
    const auto value = random->generate64();
    const auto count = std::min<qsizetype>(8, bytes.size() - offset);
    std::memcpy(bytes.data() + offset, &value, static_cast<size_t>(count));
  }
  return bytes;
}

[[nodiscard]] QString stableId(const QUuid &nameSpace,
                               const QByteArray &name) {
  return QUuid::createUuidV5(nameSpace, name)
      .toString(QUuid::WithoutBraces)
      .toLower();
}

[[nodiscard]] QString folderId(const QString &profileId,
                               const QString &serverIdentity) {
  static const QUuid nameSpace(
      QStringLiteral("0b0c6524-32c4-5d43-9f6f-50be2b3872c1"));
  auto name = profileId.toUtf8();
  name.append('\0');
  name.append(serverIdentity.toUtf8());
  return stableId(nameSpace, name);
}

[[nodiscard]] QString specialUse(const ImapSpecialUse value) {
  return imapSpecialUseCode(value);
}

[[nodiscard]] quint32 storageFlags(const quint32 flags) {
  quint32 result = 0;
  if ((flags & ImapMessageSeen) != 0)
    result |= imapMessageFlagSeen;
  if ((flags & ImapMessageAnswered) != 0)
    result |= imapMessageFlagAnswered;
  if ((flags & ImapMessageFlagged) != 0)
    result |= imapMessageFlagFlagged;
  if ((flags & ImapMessageDeleted) != 0)
    result |= imapMessageFlagDeleted;
  if ((flags & ImapMessageDraft) != 0)
    result |= imapMessageFlagDraft;
  if ((flags & ImapMessageJunk) != 0)
    result |= imapMessageFlagJunk;
  if ((flags & ImapMessageNotJunk) != 0)
    result |= imapMessageFlagNotJunk;
  return result;
}

[[nodiscard]] bool cancelled(GCancellable *cancellable) {
  return cancellable && g_cancellable_is_cancelled(cancellable);
}

[[nodiscard]] EmailSyncOutcome cancellationOutcome() {
  return {QStringLiteral("cancelled"), QStringLiteral("cancelled")};
}

[[nodiscard]] EmailSyncOutcome storageFailure(const StorageResult &result,
                                              GCancellable *cancellable) {
  if (cancelled(cancellable) ||
      result.detail == QStringLiteral("imap-sync-cancelled"))
    return cancellationOutcome();
  if (result.error == StorageError::Conflict ||
      result.error == StorageError::NotFound ||
      result.error == StorageError::ProfileUnavailable)
    return {QStringLiteral("cancelled"), QStringLiteral("binding-changed")};
  return {QStringLiteral("degraded"),
          QStringLiteral("local-storage-unavailable")};
}

// Sync needs a retryable local error for a conflicting cache row. Do not
// change the cancellation semantics of submission and scheduling races.
[[nodiscard]] EmailSyncOutcome checkFailure(const StorageResult &result,
                                             GCancellable *cancel) {
  if (result.error == StorageError::Conflict && !cancelled(cancel) &&
      result.detail != u"imap-sync-cancelled" && result.detail != u"profile-not-active" &&
      result.detail != u"binding-receipt-mismatch" && result.detail != u"binding-generation-mismatch")
    return {QStringLiteral("degraded"), QStringLiteral("local-storage-unavailable")};
  return storageFailure(result, cancel);
}

[[nodiscard]] std::optional<quint64> parseCursor(const QString &cursor) {
  if (cursor.isEmpty())
    return std::nullopt;
  bool okay = false;
  const auto value = cursor.toULongLong(&okay, 10);
  if (!okay || value == 0 || QString::number(value) != cursor)
    return std::nullopt;
  return value;
}

[[nodiscard]] ImapSyncCoordinator::Runtime defaultRuntime() {
  auto leaseClient = std::make_shared<EmailCredentialLeaseClient>();
  auto adapter = std::make_shared<CamelImapAdapter>();
  const auto sync = [adapter](const MailEndpoint &endpoint, QByteArray secret,
                        const ImapPageRequest &request,
                        GCancellable *cancellable) {
        return adapter->sync(endpoint, std::move(secret), request,
                             cancellable);
      };
  return {
      .acquireLease =
          [leaseClient](EmailCredentialLease::Request request,
                        const int timeoutMs) {
            auto lease = leaseClient->acquire(request, timeoutMs);
            if (lease.errorCode != QStringLiteral("channel-unavailable"))
              return lease;
            // A scheduled check can be the first account operation after login.
            // Start only the fixed account authority, then authenticate its
            // socket and exact service owner as for any foreground request.
            auto call = QDBusMessage::createMethodCall(
                QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                QStringLiteral("org.freedesktop.DBus"), QStringLiteral("StartServiceByName"));
            call << QStringLiteral("org.hyprshelld.Accounts1") << quint32(0);
            const QDBusReply<quint32> started =
                QDBusConnection::sessionBus().call(call, QDBus::Block, 3000);
            if (!started.isValid())
              return lease;
            return leaseClient->acquire(std::move(request), timeoutMs);
          },
      .sync = sync,
      .refresh = sync,
      .apiSync = [](const QString &adapter, const EmailCredentialLeaseResult &lease,
                    const ImapPageRequest &page, GCancellable *cancel) {
        return ApiMailAdapter().sync(adapter, lease.secret.bytes(), page, cancel,
                                     lease.loginName);
      },
      .submissionAdapter = ApiMailAdapter{},
      .smtpVerify = SmtpAdapter::verify,
      .smtpSubmit = SmtpAdapter::submit,
  };
}

} // namespace

// The engine owns the queue. Only the current worker touches this cursor.
// No connection, credentials or account slot survive a turn.
struct CheckProgress {
  struct Work { QString folder; quint64 until; };
  struct Refresh {
    ImapFolderInventoryEntry folder;
    quint64 through;
    quint64 newest = 0;
    quint64 resume = 0;
    quint64 upper = 0;
    bool wrapped = false;
  };
  QList<Refresh> refresh;
  QList<Work> pending;
  QSet<QString> visited;
  EmailSyncOutcome outcome{QStringLiteral("metadata-ready"), {}};
  qint64 remainingMs;
  bool refreshing = false;
};

ImapSyncCoordinator::ImapSyncCoordinator(EmailStorage &storage,
                                         QObject *parent)
    : ImapSyncCoordinator(storage, defaultRuntime(), {}, parent) {}

ImapSyncCoordinator::ImapSyncCoordinator(EmailStorage &storage,
                                         Runtime runtime, Options options,
                                         QObject *parent)
    : QObject(parent), storage_(storage), runtime_(std::move(runtime)),
      options_(options) {
  options_.maximumActiveProfiles =
      std::clamp(options_.maximumActiveProfiles, 1, 16);
  options_.workerThreads = std::clamp(options_.workerThreads, 1, 4);
  options_.leaseTimeoutMs = std::clamp(options_.leaseTimeoutMs, 100, 10000);
  options_.pageSize = std::clamp<quint16>(options_.pageSize, 1, 200);
  workers_.setMaxThreadCount(options_.workerThreads);
  workers_.setExpiryTimeout(-1);
  // A pending SMTP acknowledgement must not delay a scheduled send
  // or a mailbox operation for another account. active_ caps both pools.
  submissions_.setMaxThreadCount(options_.maximumActiveProfiles);
}

ImapSyncCoordinator::~ImapSyncCoordinator() {
  Q_ASSERT(thread() == QThread::currentThread());
  stopping_ = true;
  cancel();
  workers_.waitForDone();
  submissions_.waitForDone();
}

bool ImapSyncCoordinator::request(EmailProfileBinding binding,
                                  Completion completion, MailboxTarget target) {
  Q_ASSERT(thread() == QThread::currentThread());
  const bool native = !EmailCredentialLease::mailApiEndpoint(binding.adapterKind).protocol.isEmpty();
  if (stopping_ || !runtime_.acquireLease || !completion ||
      (target.previewNewest && !target.background) ||
      (target.background && (!binding.backgroundEnabled || target.id != u"inbox" ||
                             target.older || target.read || target.submission || target.flags ||
                             target.organization || !target.attachmentId.isEmpty())) ||
      (native ? !runtime_.apiSync : !runtime_.sync) ||
      binding.activationState != QStringLiteral("active") ||
      (!native && binding.adapterKind != QStringLiteral("imap-smtp") &&
       binding.adapterKind != QStringLiteral("proton-mail-bridge")) ||
      (target.id != u"inbox" && target.id != u"sent" && target.id != u"trash" && target.id != u"junk" &&
       !EmailStorage::validOpaqueId(target.id)) ||
      (target.read && (target.older || target.id != target.read->folderId ||
                       !EmailStorage::validOpaqueId(target.read->messageId))) ||
      (!target.attachmentId.isEmpty() &&
       (!target.read || !EmailStorage::validOpaqueId(target.attachmentId))) ||
      (target.organization && (target.submission || target.read || target.flags || target.older ||
                               !EmailStorage::validOpaqueId(target.id) ||
                               !Organization::validAction(target.organization->action) ||
                               target.organization->ids.isEmpty() ||
                               target.organization->ids.size() > Organization::groupLimit)) ||
      (target.flags && (target.submission || target.read || target.older ||
                        !EmailStorage::validOpaqueId(target.id) ||
                        target.flags->ids.isEmpty() ||
                        target.flags->ids.size() > maximumFlagTargets)) ||
      (target.submission &&
       (!supportsSubmission(binding.adapterKind) ||
        (native ? !runtime_.submissionAdapter : !runtime_.smtpSubmit) ||
        target.id != u"sent" || target.read || target.older ||
        (!target.submission->scheduleId.isEmpty() &&
         (!binding.backgroundEnabled || target.submission->action != OutboxOperation::Action::Send)) ||
        !EmailStorage::validOpaqueId(target.submission->outboxId))) ||
      active_.contains(binding.profileId) ||
      active_.size() >= options_.maximumActiveProfiles)
    return false;

  auto cancellation = QSharedPointer<GCancellable>(
      g_cancellable_new(), [](GCancellable *value) {
        if (value)
          g_object_unref(value);
      });
  active_.insert(binding.profileId, cancellation);
  const auto profileId = binding.profileId;
  QPointer<ImapSyncCoordinator> guarded(this);
  auto &pool = target.submission ? submissions_ : workers_;
  pool.start(QRunnable::create(
      [this, guarded, binding = std::move(binding), profileId, cancellation,
       target = std::move(target), completion = std::move(completion)]() mutable {
        auto outcome = runSync(binding, target, cancellation.data());
        if (!guarded)
          return;
        QMetaObject::invokeMethod(
            guarded,
            [guarded, profileId, cancellation, background = target.background,
             completion = std::move(completion),
             outcome = std::move(outcome)]() mutable {
              if (!guarded)
                return;
              const auto current = guarded->active_.value(profileId);
              if (current != cancellation)
                return;
              guarded->active_.remove(profileId);
              // A background check may be cancelled while fetching a preview
              // or while its completion is waiting on the event loop.
              if (background && cancelled(cancellation.data())) {
                auto stopped = cancellationOutcome();
                stopped.newMessageIds = std::move(outcome.newMessageIds);
                outcome = std::move(stopped);
              }
              completion(std::move(outcome));
            },
            Qt::QueuedConnection);
      }));
  return true;
}

void ImapSyncCoordinator::cancel(std::optional<QString> profileId) {
  Q_ASSERT(thread() == QThread::currentThread());
  if (profileId) {
    const auto found = active_.constFind(*profileId);
    if (found != active_.cend())
      g_cancellable_cancel(found.value().data());
    return;
  }
  for (const auto &value : std::as_const(active_))
    g_cancellable_cancel(value.data());
}

EmailCredentialLeaseResult ImapSyncCoordinator::acquire(
    const EmailProfileBinding &binding, const QString &role, MailEndpoint &endpoint) const {
  const bool native = role == u"api";
  EmailCredentialLease::Request leaseRequest{
      .requestId = QUuid::createUuid().toString(QUuid::WithoutBraces).toLower(),
      .profileId = binding.profileId,
      .role = role,
      .bindingReceipt = binding.bindingReceipt,
      .bindingGeneration = binding.bindingGeneration,
      .challenge = randomChallenge(),
  };
  const auto requestId = leaseRequest.requestId;
  auto lease = runtime_.acquireLease(std::move(leaseRequest),
                                     native ? 45000 : options_.leaseTimeoutMs);
  if (!lease.granted)
    return lease;

  const auto &descriptor = lease.endpoint;
  endpoint = {
      .protocol = descriptor.protocol,
      .host = descriptor.host,
      .port = descriptor.port,
      .security = descriptor.transportSecurity == QStringLiteral("tls")
                      ? ImapTransportSecurity::ImplicitTls
                      : ImapTransportSecurity::StartTlsRequired,
      .loginName = lease.loginName,
      .certificateSha256 = descriptor.certificateSha256,
  };
  if (lease.requestId != requestId || lease.profileId != binding.profileId ||
      lease.role != role || lease.bindingReceipt != binding.bindingReceipt ||
      lease.bindingGeneration != binding.bindingGeneration || lease.secret.isEmpty() ||
      !EmailCredentialLease::validEndpointDescriptor(descriptor, role) ||
      lease.audience != EmailCredentialLease::canonicalEndpointAuthority(descriptor, role) ||
      (native && (descriptor != EmailCredentialLease::mailApiEndpoint(binding.adapterKind) ||
                  lease.loginName.isEmpty() ||
                  !EmailCredentialLease::validApiAccessToken(lease.secret.bytes()))) ||
      (!native && (!validMailEndpointForRole(endpoint, role) ||
        (binding.adapterKind == u"proton-mail-bridge") != !descriptor.certificateSha256.isEmpty()))) {
    lease.granted = false;
    lease.secret.clear();
    lease.errorCode = QStringLiteral("credential-authority-invalid");
  }
  return lease;
}

EmailSyncOutcome ImapSyncCoordinator::runSync(
    const EmailProfileBinding &binding, const MailboxTarget &target,
    GCancellable *cancellable) const {
  if (cancelled(cancellable))
    return cancellationOutcome();

  if (target.organization)
    return runOrganization(binding, target.id, *target.organization, cancellable);
  if (target.flags)
    return runFlags(binding, target.id, *target.flags, cancellable);

  QElapsedTimer turn;
  turn.start();
  const bool group = !EmailStorage::validOpaqueId(target.id);
  const auto readFolders = [&] {
    return storage_.queryImapFolders(binding.profileId, binding.bindingReceipt,
                                     binding.bindingGeneration);
  };
  auto inventory = readFolders();
  if (!inventory.ok())
    return target.read || target.submission ? storageFailure(inventory, cancellable)
                                            : checkFailure(inventory, cancellable);
  const auto selected = [&](const ImapFolderSnapshot &folder) {
    return (group ? folder.matchesRole(target.id)
                  : folder.folder.selectable && folder.folder.folderId == target.id) &&
           (!target.older || folder.canFetchOlder());
  };
  if (std::none_of(inventory.folders.cbegin(), inventory.folders.cend(), selected)) {
    // A combined older-page request may have no work for this account.
    if (target.older)
      return {QStringLiteral("metadata-ready"), {}};
    if (!group)
      return {QStringLiteral("degraded"), QStringLiteral("folder-unavailable")};
  }

  const auto apiEndpoint = EmailCredentialLease::mailApiEndpoint(binding.adapterKind);
  const bool native = !apiEndpoint.protocol.isEmpty();
  if (target.read) {
    const auto &source = *target.read;
    const auto local = storage_.readMessage(
        {binding.profileId, binding.bindingReceipt, binding.bindingGeneration},
        source.folderId, source.messageId);
    if (!local.ok() || local.source != source || (native && source.nativeId.isEmpty()))
      return {QStringLiteral("needs-sync"), {}};
    if (!target.attachmentId.isEmpty() &&
        !std::ranges::any_of(local.attachments, [&](const auto &part) {
          return part.id == target.attachmentId && part.downloadable;
        }))
      return {QStringLiteral("unavailable"), {}};
  }
  SubmissionResult recovery;
  if (target.submission && target.submission->action == OutboxOperation::Action::Check) {
    recovery = storage_.recoverSubmission(
        {binding.profileId, binding.bindingReceipt, binding.bindingGeneration},
        target.submission->outboxId);
    if (!recovery.ok())
      return storageFailure(recovery, cancellable);
    if (!recovery.checkpointed) {
      // An interrupted preparation never reached the submission checkpoint.
      // Recover locally even while the provider is unavailable.
      EmailSyncOutcome result{QStringLiteral("metadata-ready"), {}};
      result.submissionState = QStringLiteral("retryable");
      return result;
    }
  }
  if (!native && target.submission)
    return runSmtpSubmission(binding, *target.submission, std::move(recovery), cancellable);

  MailEndpoint endpoint;
  auto lease = acquire(binding, native ? QStringLiteral("api") : QStringLiteral("incoming"),
                       endpoint);
  if (cancelled(cancellable))
    return cancellationOutcome();
  // Flag refresh is best effort even if renewing the lease between
  // batches fails. The completed header pages are still authoritative.
  if (!lease.granted && target.check && target.check->progress &&
      target.check->progress->refreshing && lease.errorCode != u"binding-changed")
    return target.check->progress->outcome;
  if (!lease.granted)
    return {QStringLiteral("degraded"), lease.errorCode.isEmpty()
            ? QStringLiteral("credential-unavailable") : lease.errorCode};

  if (target.submission)
    return runSubmission(binding, *target.submission, lease, std::move(recovery),
                         cancellable);

  if (target.read) {
    if (lease.expiresAtUnixMs <= QDateTime::currentMSecsSinceEpoch())
      return {QStringLiteral("unavailable"), QStringLiteral("credential-expired")};
    const auto &source = *target.read;
    ImapPageRequest page;
    page.folderServerIdentity = source.serverIdentity;
    page.expectedUidValidity = source.uidValidity;
    page.body = BodyRequest{source.uid, source.rfcSize, source.nativeId,
                            target.attachmentId, target.progress};
    auto result = native
        ? runtime_.apiSync(binding.adapterKind, lease, page, cancellable)
        : runtime_.sync(endpoint, lease.secret.bytes(), page, cancellable);
    if (cancelled(cancellable) || result.status == ImapSyncStatus::Cancelled)
      return cancellationOutcome();
    if (result.status == ImapSyncStatus::FolderUnavailable)
      return {QStringLiteral("needs-sync"), {}};
    if (!target.attachmentId.isEmpty()) {
      if (result.status == ImapSyncStatus::BoundsExceeded ||
          (result.body.file && result.body.file->size() > EmailAttachment::maxFileBytes))
        return {QStringLiteral("limit"), {}};
      if (result.status != ImapSyncStatus::Ready || !result.body.file ||
          result.body.attachments.size() != 1 || result.body.attachments.first().id != target.attachmentId)
        return {QStringLiteral("unavailable"), {}};
      EmailSyncOutcome outcome{QStringLiteral("ready"), {}};
      outcome.attachments = std::move(result.body.attachments);
      outcome.file = std::move(result.body.file);
      return outcome;
    }
    if (result.status != ImapSyncStatus::Ready)
      return {QStringLiteral("unavailable"), {}};
    const auto body = [&](QString state, QString plainText = {}, QString html = {}) {
      return EmailSyncOutcome{std::move(state), {}, std::move(plainText), std::move(html),
                              result.body.attachments, result.body.moreAttachments};
    };
    switch (result.body.state) {
    case BodyState::Html:
    case BodyState::PlainText: {
      auto &text = result.body.plainText;
      const bool suppliedPlain = !text.trimmed().isEmpty();
      CleanEmailHtml html;
      if (result.body.state == BodyState::Html) {
        html = cleanEmailHtml(result.body.htmlText);
        if (!suppliedPlain)
          text = std::move(html.plainText);
        if (text.isEmpty())
          return body(QStringLiteral("no-plain-text"));
      }
      if (text.size() > maximumPlainBodyBytes || text.toUtf8().size() > maximumPlainBodyBytes)
        return body(QStringLiteral("too-large"));
      if (!text.isValidUtf16() || text.contains(QChar::Null))
        return {QStringLiteral("unavailable"), {}};
      text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
      for (auto &character : text) {
        if (character.category() == QChar::Other_Control &&
            character != u'\n' && character != u'\t')
          character = u' ';
      }
      auto loaded = body(QStringLiteral("loaded"), std::move(text), std::move(html.fragment));
      // Text derived from markup may include image descriptions or misleading labels.
      loaded.linksJson = html.linksJson.isEmpty() && suppliedPlain
          ? plainLinksJson(loaded.plainText) : std::move(html.linksJson);
      return loaded;
    }
    case BodyState::NoPlainText:
      return body(QStringLiteral("no-plain-text"));
    case BodyState::TooLarge:
      return body(QStringLiteral("too-large"));
    case BodyState::Unavailable:
      return {QStringLiteral("unavailable"), {}};
    }
  }

  auto progress = target.check ? target.check->progress : nullptr;
  if (!progress) {
    progress = std::make_shared<CheckProgress>();
    progress->remainingMs = std::clamp(options_.checkTimeoutMs, 1, 60000);
    if (target.check)
      target.check->progress = progress;
  }
  const QDeadlineTimer deadline(std::max<qint64>(0, progress->remainingMs - turn.elapsed()));
  auto &outcome = progress->outcome;
  auto &visited = progress->visited;
  auto &pending = progress->pending;
  auto &refresh = progress->refresh;
  const auto partial = [&](EmailSyncOutcome failure) {
    if (cancelled(cancellable))
      failure = cancellationOutcome();
    if (target.background && failure.errorCode != u"binding-changed")
      failure.newMessageIds = outcome.newMessageIds;
    failure.progressed = outcome.progressed;
    return failure;
  };
  const auto unfinished = [&] {
    return partial({QStringLiteral("cancelled"), QStringLiteral("more-mail")});
  };
  const auto pause = [&](CheckTurn next) {
    progress->remainingMs = deadline.remainingTime();
    EmailSyncOutcome result{QStringLiteral("cancelled"), QStringLiteral("catching-up")};
    progress->refreshing = next == CheckTurn::Refresh;
    result.nextTurn = next;
    result.newMessageIds = outcome.newMessageIds;
    return result;
  };
  // Each folder gets a turn before any gets a second page. Freeze each
  // upper bound at its first SELECT so a busy inbox cannot extend the job.
  bool worked = false;
  while (!progress->refreshing) {
    if (cancelled(cancellable))
      return partial(cancellationOutcome());
    auto it = std::find_if(inventory.folders.cbegin(), inventory.folders.cend(),
        [&](const auto &entry) {
          return selected(entry) && !visited.contains(entry.folder.folderId);
        });
    if (worked && (it != inventory.folders.cend() || !pending.isEmpty())) {
      if (deadline.hasExpired())
        return unfinished();
      if (target.check)
        return pause(target.older ? CheckTurn::Older :
                     it != inventory.folders.cend() ? CheckTurn::First : CheckTurn::NewMail);
    }
    quint64 until = 0;
    if (it == inventory.folders.cend() && !visited.isEmpty()) {
      if (pending.isEmpty())
        break;
      const auto next = pending.takeFirst();
      until = next.until;
      it = std::find_if(inventory.folders.cbegin(), inventory.folders.cend(),
                        [&](const auto &entry) { return entry.folder.folderId == next.folder && selected(entry); });
      if (it == inventory.folders.cend())
        continue;
    }
    if (!visited.isEmpty() && deadline.hasExpired())
      return unfinished();
    if (!until && visited.size() >= maximumImapFolders)
      return partial({QStringLiteral("degraded"), QStringLiteral("timed-out")});
    if (lease.expiresAtUnixMs <= QDateTime::currentMSecsSinceEpoch())
      return partial({QStringLiteral("degraded"), QStringLiteral("credential-expired")});

    ImapPageRequest page;
    page.maximumMessages = options_.pageSize;
    page.discoverIdentities = !target.background && visited.isEmpty() && !target.older &&
                              EmailIdentity::supported(binding.adapterKind);
    QString forward;
    if (it == inventory.folders.cend()) {
      page.role = target.id;
    } else {
      visited.insert(it->folder.folderId);
      page.folderServerIdentity = it->folder.serverIdentity;
      page.expectedUidValidity = it->folder.uidValidity;
      if (native) {
        if (target.older)
          page.pageToken = it->syncCursor.mid(4);
      } else if (target.older) {
        const auto width = std::min<quint64>(options_.pageSize, it->oldestUid - 1);
        page.mode = ImapPageMode::StartingAtUid;
        page.firstUid = it->oldestUid - width;
        page.maximumMessages = static_cast<quint16>(width);
        forward = it->syncCursor;
      } else if (const auto cursor = parseCursor(it->syncCursor)) {
        page.mode = ImapPageMode::StartingAtUid;
        if (until && *cursor >= until)
          continue; // Another check has covered this range.
        page.firstUid = *cursor;
        page.forward = true;
        page.forwardLimit = until;
        if (until)
          page.maximumMessages = quint16(std::min<quint64>(page.maximumMessages, until - *cursor));
        page.budgetMs = int(std::max<qint64>(1, deadline.remainingTime()));
      }
    }
    worked = true;
    auto result = native
        ? runtime_.apiSync(binding.adapterKind, lease, page, cancellable)
        : runtime_.sync(endpoint, lease.secret.bytes(), page, cancellable);
    if (cancelled(cancellable) || result.status == ImapSyncStatus::Cancelled)
      return partial(cancellationOutcome());
    if (page.forward && result.status == ImapSyncStatus::TimedOut && deadline.hasExpired())
      return unfinished();
    if (page.forward && result.status == ImapSyncStatus::Ready && result.selectedFolder &&
        result.selectedFolder->uidValidity == page.expectedUidValidity &&
        result.nextFirstUid <= page.firstUid && page.firstUid < result.selectedFolder->uidNext)
      return unfinished();
    // Even a missing target can return a new inventory. Continue a group
    // after a removed folder, but stop if discovery found no matching role.
    const auto saved = savePage(binding, lease, page, result, forward, native, cancellable,
                                target.background, target.older);
    if (page.discoverIdentities && (result.status == ImapSyncStatus::Ready ||
                                    result.status == ImapSyncStatus::FolderUnavailable)) {
      if (cancelled(cancellable))
        return partial(cancellationOutcome());
      if (!native) {
        // Incoming credentials and the account label confer no authority
        // to send. Only advertise an authenticated outgoing mailbox.
        result.identities.reset();
        if (runtime_.smtpVerify) {
          MailEndpoint outgoing;
          auto grant = acquire(binding, QStringLiteral("outgoing"), outgoing);
          const auto identity = EmailIdentity::make(u"smtp", outgoing.loginName, {}, true);
          if (grant.granted && identity && !cancelled(cancellable) &&
              grant.expiresAtUnixMs > QDateTime::currentMSecsSinceEpoch() &&
              runtime_.smtpVerify(outgoing, grant.secret.bytes(), cancellable))
            result.identities = QList<SendingIdentity>{*identity};
        }
        if (cancelled(cancellable))
          return partial(cancellationOutcome());
      }
      const bool valid = result.identities && EmailIdentity::valid(*result.identities);
      const auto replaced = storage_.replaceIdentities(
          {binding.profileId, binding.bindingReceipt, binding.bindingGeneration},
          valid ? *result.identities : QList<SendingIdentity>{}, valid, mailboxFingerprint(binding, lease));
      if (!replaced.ok())
        return partial(checkFailure(replaced, cancellable));
    }
    if (saved.state != u"metadata-ready" ||
        (result.status == ImapSyncStatus::FolderUnavailable && visited.isEmpty()))
      return partial(saved);
    if (!target.older && target.check && visited.size() <= 1 && !until &&
        target.check->interactive)
      target.check->interactive();
    outcome.newMessageIds.append(saved.newMessageIds);
    if (result.selectedFolder) {
      const auto id = folderId(binding.profileId, result.selectedFolder->serverIdentity);
      visited.insert(id);
      // A verified re-sign-in may retain snoozed rows even though there
      // was no forward cursor or inventory before this first page.
      if (!native && !target.older && !until && runtime_.refresh &&
          result.status == ImapSyncStatus::Ready && result.firstFetchedUid > 1) {
        const auto &selected = *result.selectedFolder;
        refresh.append({{.folderId = id, .serverIdentity = selected.serverIdentity,
                         .uidValidity = selected.uidValidity}, result.firstFetchedUid - 1});
      }
      if (page.forward && result.selectedFolder->uidValidity == page.expectedUidValidity) {
        const auto goal = until ? std::min(until, result.selectedFolder->uidNext)
                                : result.selectedFolder->uidNext;
        outcome.progressed |= result.nextFirstUid > page.firstUid;
        if (result.nextFirstUid < goal)
          pending.append({id, goal});
      }
    }
    if (!group && pending.isEmpty())
      break;
    inventory = readFolders();
    if (!inventory.ok())
      return partial(checkFailure(inventory, cancellable));
  }
  // Refresh only after every new-mail page. Each successful response
  // authorizes changes for exactly its requested UIDs. Old mail must never
  // turn a successful header check into a connection error.
  const ProfileScope checkScope{binding.profileId, binding.bindingReceipt, binding.bindingGeneration};
  const auto refreshStopped = [&] {
    return cancelled(cancellable) || deadline.hasExpired() ||
           lease.expiresAtUnixMs <= QDateTime::currentMSecsSinceEpoch();
  };
  while (!refresh.isEmpty() && !refreshStopped()) {
    if (worked && target.check)
      return pause(CheckTurn::Refresh);
    auto &work = refresh.first();
    const auto &folder = work.folder;
    const auto key = binding.bindingReceipt + u'/' + QString::number(binding.bindingGeneration)
        + u'/' + folder.folderId + u'/' + QString::number(folder.uidValidity);

    // Reserve the newest 50 on the first turn only. Then descend through
    // the older UIDs from the saved cursor, wrapping once over any gap.
    QMap<quint64, quint32> before;
    bool finished = false;
    if (!work.newest) {
      auto recent = storage_.cachedFlags(checkScope, folder, 0, work.through);
      if (!recent.ok() || recent.byUid.isEmpty()) {
        worked |= !recent.ok();
        refresh.removeFirst();
        continue;
      }
      while (recent.byUid.size() > 50)
        recent.byUid.erase(recent.byUid.begin());
      before = std::move(recent.byUid);
      work.newest = before.firstKey();
      QMutexLocker lock(&refreshMutex_);
      work.resume = std::min(refreshAfter_.value(key), work.newest - 1);
      work.upper = work.resume ? work.resume : work.newest - 1;
    }
    bool failed = false;
    while (before.size() < 200) {
      const auto lower = work.wrapped ? work.resume : 0;
      const auto rows = storage_.cachedFlags(checkScope, folder, lower, work.upper);
      if (!rows.ok()) {
        failed = true;
        break;
      }
      auto it = rows.byUid.cend();
      while (it != rows.byUid.cbegin() && before.size() < 200) {
        --it;
        before.insert(it.key(), it.value());
        work.upper = it.key() - 1;
      }
      if (work.upper > lower && (it != rows.byUid.cbegin() || rows.byUid.size() == 200))
        break;
      if (work.wrapped || !work.resume || work.resume == work.newest - 1) {
        finished = true;
        break;
      }
      work.wrapped = true;
      work.upper = work.newest - 1;
    }
    if (failed) {
      worked = true;
      refresh.removeFirst();
      continue;
    }
    if (!before.isEmpty()) {
      worked = true;
      ImapPageRequest request;
      request.folderServerIdentity = folder.serverIdentity;
      request.expectedUidValidity = folder.uidValidity;
      request.refreshUids = before.keys();
      request.budgetMs = int(std::max<qint64>(1, deadline.remainingTime()));
      const auto reply = runtime_.refresh(endpoint, lease.secret.bytes(), request, cancellable);
      if (refreshStopped() || reply.status == ImapSyncStatus::Cancelled ||
          reply.status == ImapSyncStatus::Offline || reply.status == ImapSyncStatus::TlsFailed ||
          reply.status == ImapSyncStatus::CertificateChanged || reply.status == ImapSyncStatus::StartTlsUnavailable ||
          reply.status == ImapSyncStatus::AuthenticationRejected ||
          reply.status == ImapSyncStatus::AuthenticationUnavailable)
        break;
      // A folder-specific refusal or incomplete reply must neither move
      // its cursor nor prevent later folders from getting a turn.
      if (reply.status != ImapSyncStatus::Ready || !reply.selectedFolder ||
          reply.selectedFolder->uidValidity != folder.uidValidity ||
          reply.selectedFolder->serverIdentity != folder.serverIdentity) {
        refresh.removeFirst();
        continue;
      }
      QMap<quint64, quint32> flags;
      for (auto it = reply.refreshedFlags.cbegin(); it != reply.refreshedFlags.cend(); ++it)
        flags.insert(it.key(), storageFlags(it.value()));
      if (!storage_.refreshFlags(checkScope, folder, before, flags, refreshStopped).ok()) {
        refresh.removeFirst();
        continue;
      }
    }
    {
      QMutexLocker lock(&refreshMutex_);
      if (finished)
        refreshAfter_.remove(key);
      else
        refreshAfter_.insert(key, work.upper);
    }
    if (finished || target.background)
      refresh.removeFirst();
  }
  if (cancelled(cancellable))
    return partial(cancellationOutcome());
  // Only the explicit text-preview option can extend a header check. Use
  // the same incoming lease and bounded, non-marking reader for one message.
  // A failed preview still leaves a useful subject and a successful sync.
  if (target.background && target.previewNewest && !outcome.newMessageIds.isEmpty() &&
      !cancelled(cancellable) && !deadline.hasExpired() &&
      lease.expiresAtUnixMs > QDateTime::currentMSecsSinceEpoch()) {
    const ProfileScope scope{binding.profileId, binding.bindingReceipt, binding.bindingGeneration};
    const auto arrivals = storage_.notificationMessages(scope, outcome.newMessageIds);
    if (arrivals.ok() && arrivals.textPreview && !arrivals.messages.isEmpty()) {
      const auto &newest = arrivals.messages.first();
      const auto local = storage_.readMessage(scope, newest.folderId, newest.messageId);
      if (local.ok() && !local.cachedText && !cancelled(cancellable)) {
        const auto &source = local.source;
        ImapPageRequest preview;
        preview.folderServerIdentity = source.serverIdentity;
        preview.expectedUidValidity = source.uidValidity;
        preview.body = BodyRequest{source.uid, source.rfcSize, source.nativeId, {}, {}};
        auto reply = native
            ? runtime_.apiSync(binding.adapterKind, lease, preview, cancellable)
            : runtime_.sync(endpoint, lease.secret.bytes(), preview, cancellable);
        if (cancelled(cancellable) || reply.status == ImapSyncStatus::Cancelled)
          return partial(cancellationOutcome());
        if (reply.status == ImapSyncStatus::Ready &&
            (reply.body.state == BodyState::PlainText || reply.body.state == BodyState::Html)) {
          auto text = std::move(reply.body.plainText);
          if (text.trimmed().isEmpty() && reply.body.state == BodyState::Html)
            text = cleanEmailHtml(reply.body.htmlText).plainText;
          if (text.isValidUtf16() && !text.contains(QChar::Null)) {
            outcome.previewMessageId = newest.messageId;
            outcome.previewText = text.left(640).simplified();
          }
        }
      }
    }
  }
  return outcome;
}

EmailSyncOutcome ImapSyncCoordinator::runOrganization(
    const EmailProfileBinding &binding, const QString &folderId,
    const OrganizationOperation &operation, GCancellable *cancel) const {
  const ProfileScope scope{binding.profileId, binding.bindingReceipt, binding.bindingGeneration};
  const EmailSyncOutcome stale{QStringLiteral("needs-sync"), {}};
  const EmailSyncOutcome unknown{QStringLiteral("uncertain"), {}};
  const bool undo = operation.action == u"undo";
  if (undo != !operation.inverse.isEmpty() ||
      (undo && operation.ids.size() != operation.inverse.size()) ||
      (operation.action == u"move" ? !EmailStorage::validOpaqueId(operation.destination)
                                  : !operation.destination.isEmpty()))
    return stale;
  const auto inventory = storage_.queryImapFolders(scope.profileId, scope.bindingReceipt, scope.generation);
  if (!inventory.ok())
    return stale;
  const auto &folders = inventory.folders;
  const auto &sourceId = undo ? operation.inverse.first().to.folderId : folderId;
  const auto source = std::ranges::find_if(folders, [&](const auto &item) {
    return item.folder.selectable && item.folder.folderId == sourceId;
  });
  if (source == folders.end())
    return stale;
  const auto role = [&](const auto &box) {
    return Organization::role(binding.adapterKind, box.serverIdentity, box.specialUse);
  };
  const auto fromRole = role(source->folder);
  const auto &destination = undo ? folderId : operation.destination;
  const ImapFolderInventoryEntry *to = nullptr;
  for (const auto &item : folders) {
    const auto &box = item.folder;
    if (!box.selectable || box.folderId == sourceId ||
        (!destination.isEmpty() && box.folderId != destination) ||
        !Organization::allows(operation.action, fromRole, role(box)))
      continue;
    if (to)
      return stale; // An ambiguous special-use folder must never be guessed.
    to = &box;
  }
  if (!to)
    return {QStringLiteral("unsupported"), {}};

  QStringList ids = operation.ids;
  if (undo) {
    ids.clear();
    for (const auto &move : operation.inverse) {
      if (move.from.folderId != folderId || move.from.serverIdentity != to->serverIdentity ||
          move.from.uidValidity != to->uidValidity || !operation.ids.contains(move.from.messageId))
        return stale;
      ids.append(move.to.messageId);
    }
  }
  const auto local = storage_.messageSources(scope, sourceId, ids);
  if (!local.ok())
    return stale;
  const bool native = !EmailIdentity::usesSmtp(binding.adapterKind);
  ImapPageRequest request;
  request.folderServerIdentity = source->folder.serverIdentity;
  request.expectedUidValidity = source->folder.uidValidity;
  request.move = MoveRequest{to->serverIdentity, native ? 1 : to->uidValidity, operation.action, {}};
  for (qsizetype i = 0; i < local.messages.size(); ++i) {
    const auto &row = local.messages.at(i);
    if (row.serverIdentity != request.folderServerIdentity || row.uidValidity != request.expectedUidValidity)
      return stale;
    MoveTarget target{row.uid, row.nativeId};
    if (undo) {
      const auto &old = operation.inverse.at(i);
      if (old.to != row)
        return stale;
      target.expectedMembership = old.after;
      target.restoreMembership = old.before;
    }
    request.move->targets.append(std::move(target));
  }
  MailEndpoint endpoint;
  auto lease = acquire(binding, native ? QStringLiteral("api") : QStringLiteral("incoming"), endpoint);
  if (cancelled(cancel))
    return cancellationOutcome();
  if (!lease.granted || lease.expiresAtUnixMs <= QDateTime::currentMSecsSinceEpoch())
    return {QStringLiteral("access"), {}};

  const auto response = native
      ? runtime_.apiSync(binding.adapterKind, lease, request, cancel)
      : runtime_.sync(endpoint, lease.secret.bytes(), request, cancel);
  if (cancelled(cancel) || response.status == ImapSyncStatus::Cancelled)
    return unknown;
  const auto &result = response.move;
  const quint64 validity = native ? 1 : result.destinationValidity;
  QSet<quint64> oldUids, newUids;
  EmailSyncOutcome outcome;
  for (const auto &receipt : result.confirmed) {
    const auto row = std::ranges::find(local.messages, receipt.uid, &MessageSource::uid);
    if (row == local.messages.end() || oldUids.contains(receipt.uid) ||
        !receipt.newUid || newUids.contains(receipt.newUid) || !validity ||
        (to->uidValidity && to->uidValidity != validity) ||
        receipt.before.size() > maximumImapFolders || receipt.after.size() > maximumImapFolders ||
        (native && (receipt.nativeId != row->nativeId || receipt.newUid != row->uid)) ||
        (!native && (!receipt.nativeId.isEmpty() || receipt.newUid > UINT32_MAX ||
                     validity > UINT32_MAX || !receipt.before.isEmpty() || !receipt.after.isEmpty())))
      return unknown;
    oldUids.insert(receipt.uid);
    newUids.insert(receipt.newUid);
    const auto index = row - local.messages.begin();
    outcome.confirmedMessages.append(undo ? operation.inverse.at(index).from.messageId : row->messageId);
    outcome.moves.append(MovedMessage{*row, {{}, to->folderId, to->serverIdentity, validity,
                                            receipt.newUid, row->rfcSize, receipt.nativeId},
                                      receipt.before, receipt.after});
  }
  if (!outcome.moves.isEmpty() && !storage_.applyMoves(scope, outcome.moves).ok())
    return unknown;
  // A report can affect the provider's classifier. Reversing it requires
  // a separate, explicit Not junk request, never a generic move receipt.
  if (undo || Organization::classification(operation.action))
    outcome.moves.clear();
  if (outcome.confirmedMessages.size() == ids.size())
    outcome.state = QStringLiteral("complete");
  else if (result.uncertain)
    outcome.state = QStringLiteral("uncertain");
  else if (result.permissionDenied || response.status == ImapSyncStatus::AuthenticationRejected ||
           response.status == ImapSyncStatus::AuthenticationUnavailable)
    outcome.state = QStringLiteral("permission");
  else if (result.unsupported || response.status == ImapSyncStatus::DependencyUnavailable)
    outcome.state = QStringLiteral("unsupported");
  else if (response.status == ImapSyncStatus::FolderUnavailable)
    outcome.state = QStringLiteral("needs-sync");
  else
    outcome.state = QStringLiteral("unconfirmed");
  return outcome;
}

EmailSyncOutcome ImapSyncCoordinator::runFlags(
    const EmailProfileBinding &binding, const QString &folderId,
    const FlagOperation &operation, GCancellable *cancel) const {
  const ProfileScope scope{binding.profileId, binding.bindingReceipt, binding.bindingGeneration};
  const auto local = storage_.messageSources(scope, folderId, operation.ids);
  if (!local.ok())
    return {QStringLiteral("needs-sync"), {}};
  const bool native = !EmailIdentity::usesSmtp(binding.adapterKind);
  MailEndpoint endpoint;
  auto lease = acquire(binding, native ? QStringLiteral("api") : QStringLiteral("incoming"),
                       endpoint);
  if (cancelled(cancel))
    return cancellationOutcome();
  if (!lease.granted || lease.expiresAtUnixMs <= QDateTime::currentMSecsSinceEpoch())
    return {QStringLiteral("access"), {}};

  ImapPageRequest request;
  request.folderServerIdentity = local.messages.first().serverIdentity;
  request.expectedUidValidity = local.messages.first().uidValidity;
  request.flags = FlagRequest{operation.change.seen, operation.change.value, {}};
  for (const auto &source : local.messages)
    request.flags->targets.append({source.uid, source.nativeId});

  const auto response = native
      ? runtime_.apiSync(binding.adapterKind, lease, request, cancel)
      : runtime_.sync(endpoint, lease.secret.bytes(), request, cancel);
  if (cancelled(cancel) || response.status == ImapSyncStatus::Cancelled)
    return cancellationOutcome();

  // Providers may accept only part of a group. Never infer success from
  // an HTTP status or a completed IMAP command alone.
  QVector<MessageSource> confirmed;
  for (const auto &source : local.messages) {
    if (response.flags.confirmed.contains(source.uid))
      confirmed.append(source);
  }
  if (confirmed.size() != response.flags.confirmed.size())
    return {QStringLiteral("unconfirmed"), {}};
  EmailSyncOutcome result;
  if (!confirmed.isEmpty()) {
    if (!storage_.applyMessageFlags(scope, confirmed, operation.change).ok())
      return {QStringLiteral("needs-sync"), {}};
    for (const auto &source : confirmed)
      result.confirmedMessages.append(source.messageId);
  }
  if (confirmed.size() == local.messages.size())
    result.state = QStringLiteral("complete");
  else if (response.flags.permissionDenied ||
           response.status == ImapSyncStatus::AuthenticationRejected ||
           response.status == ImapSyncStatus::AuthenticationUnavailable)
    result.state = QStringLiteral("permission");
  else if (response.status == ImapSyncStatus::FolderUnavailable)
    result.state = QStringLiteral("needs-sync");
  else
    result.state = QStringLiteral("unconfirmed");
  return result;
}

EmailSyncOutcome ImapSyncCoordinator::runSmtpSubmission(
    const EmailProfileBinding &binding, const OutboxOperation &operation,
    SubmissionResult attempt, GCancellable *cancel) const {
  const ProfileScope scope{binding.profileId, binding.bindingReceipt,
                           binding.bindingGeneration};
  const auto &id = operation.outboxId;
  const auto usable = [&](const EmailCredentialLeaseResult &lease) {
    return lease.granted && !cancelled(cancel) &&
           lease.expiresAtUnixMs > QDateTime::currentMSecsSinceEpoch();
  };
  EmailSyncOutcome result{QStringLiteral("metadata-ready"), {}};
  if (operation.action == OutboxOperation::Action::Send) {
    *operation.uploading = true;
    if (cancelled(cancel))
      return cancellationOutcome();
    attempt = storage_.beginSubmission(scope, id, true, operation.scheduleId);
    if (!attempt.ok())
      return storageFailure(attempt, cancel);

    MailEndpoint outgoing;
    auto lease = acquire(binding, QStringLiteral("outgoing"), outgoing);
    auto outcome = SubmissionOutcome::TemporaryFailure;
    if (usable(lease)) {
      const auto identity = EmailIdentity::make(u"smtp", outgoing.loginName, {}, true);
      if (!identity || identity->id != attempt.identityId ||
          identity->address != attempt.message.sender) {
        outcome = SubmissionOutcome::Rejected;
      } else {
        outcome = runtime_.smtpSubmit(outgoing, lease.secret.bytes(), attempt.message, [&] {
          return usable(lease) && storage_.checkpointSubmission(
              scope, id, attempt.attemptId, attempt.message.messageId).ok();
        }, cancel);
      }
    }
    // Keep the server decision even when cancellation races the final reply.
    const auto saved = storage_.recordSubmission(
        scope, id, attempt.attemptId, outcome, false, {}, binding.adapterKind);
    *operation.uploading = false;
    if (!saved.ok())
      return storageFailure(saved, cancel);
    if (outcome != SubmissionOutcome::Accepted) {
      result.submissionState = outcome == SubmissionOutcome::TemporaryFailure
          ? QStringLiteral("retryable") : outcome == SubmissionOutcome::Rejected
          ? QStringLiteral("user-action") : QStringLiteral("unknown");
      return result;
    }
    attempt.accepted = true;
  }

  // A status check cannot reach SMTP. Only a positive final SMTP reply
  // authorizes filing a copy. An uncertain submission is lookup-only.
  result.submissionState = attempt.accepted ? QStringLiteral("accepted")
                                            : QStringLiteral("unknown");
  if (cancelled(cancel))
    return result;
  MailEndpoint incoming;
  auto lease = acquire(binding, QStringLiteral("incoming"), incoming);
  if (!usable(lease))
    return result;

  ImapPageRequest page;
  page.role = QStringLiteral("sent");
  page.folderServerIdentity.clear();
  page.maximumMessages = 1;
  const auto &message = attempt.message;
  page.sent = SentRequest{message.messageId, message.sender, {}, {}};
  page.sent->expiresAtUnixMs = lease.expiresAtUnixMs;
  std::function<void()> releaseIncomplete;
  if (attempt.accepted && !attempt.appendClaimed && binding.adapterKind == u"imap-smtp") {
    page.sent->mime = message.mime;
    page.sent->claimAppend = [&] {
      return usable(lease) && storage_.claimSentAppend(
          scope, id, attempt.attemptId, &releaseIncomplete).ok();
    };
    page.sent->releaseIncomplete = [&] {
      if (auto release = std::exchange(releaseIncomplete, {}))
        release();
    };
  }
  const auto sent = runtime_.sync(incoming, lease.secret.bytes(), page, cancel);
  if (sent.status != ImapSyncStatus::Ready || !usable(lease) || sent.messages.size() != 1)
    return result;
  const auto &copy = sent.messages.first();
  if (copy.rfcMessageId != message.messageId ||
      (copy.systemFlags & (ImapMessageDraft | ImapMessageDeleted)) ||
      EmailRecipients::mailbox(copy.sender).address.compare(message.sender, Qt::CaseInsensitive) != 0)
    return result;
  if (savePage(binding, lease, page, sent, {}, false, cancel).state != u"metadata-ready" ||
      cancelled(cancel))
    return result;
  if (!attempt.accepted) {
    const auto saved = storage_.finishSubmission(
        scope, id, attempt.attemptId, SubmissionOutcome::Accepted);
    if (!saved.ok())
      return storageFailure(saved, cancel);
    result.submissionState = QStringLiteral("accepted");
  }
  if (storage_.completeSubmission(scope, id, attempt.attemptId).ok())
    result.submissionState = QStringLiteral("complete");
  return result;
}

EmailSyncOutcome ImapSyncCoordinator::runSubmission(
    const EmailProfileBinding &binding, const OutboxOperation &operation,
    const EmailCredentialLeaseResult &lease, SubmissionResult attempt,
    GCancellable *cancel) const {
  const ProfileScope scope{binding.profileId, binding.bindingReceipt,
                           binding.bindingGeneration};
  const auto &id = operation.outboxId;
  const auto usable = [&] {
    return !cancelled(cancel) && lease.expiresAtUnixMs > QDateTime::currentMSecsSinceEpoch();
  };
  if (!usable())
    return cancellationOutcome();

  // A Check never enters the send path, even if the provider cannot find
  // the submission. The last response may have been lost after acceptance.
  const bool sending = operation.action == OutboxOperation::Action::Send;
  if (sending) {
    *operation.uploading = true;
    if (cancelled(cancel))
      return cancellationOutcome();
    attempt = storage_.beginSubmission(scope, id, true, operation.scheduleId);
    if (!attempt.ok())
      return storageFailure(attempt, cancel);
  }
  EmailSyncOutcome result{QStringLiteral("metadata-ready"), {}};
  const auto &adapter = *runtime_.submissionAdapter;
  const bool gmail = binding.adapterKind == u"gmail-api";
  const bool graph = binding.adapterKind == u"microsoft-graph-mail";
  const auto checkpoint = [&](const QString &emailId) {
    if (!usable() ||
        !storage_.checkpointSubmission(scope, id, attempt.attemptId, emailId).ok())
      return false;
    attempt.emailId = emailId;
    return true;
  };

  SubmissionOutcome outcome = SubmissionOutcome::Unknown;
  bool syncSent = false;
  bool failed = attempt.deliveryFailed;
  if (graph) {
    // Graph saves the same immutable item in Sent. A check only reads
    // that item, including when the previous /send reply was lost.
    if (sending)
      outcome = adapter.submitGraph(lease.secret.bytes(), attempt.message,
                                    attempt.identityId, checkpoint, cancel);
    syncSent = !sending || outcome == SubmissionOutcome::Accepted;
  } else if (gmail) {
    // Google assigns the provider ID on acceptance. The local checkpoint
    // must already be durable before the first byte of messages.send.
    const auto response = sending
        ? adapter.submitGmail(lease.secret.bytes(), attempt.message, attempt.identityId,
                              [&] { return checkpoint({}); }, cancel)
        : adapter.checkGmail(lease.secret.bytes(), attempt.emailId,
                             attempt.message.messageId, attempt.message.sender, cancel);
    outcome = response.outcome;
    if (outcome == SubmissionOutcome::Accepted) {
      if (response.emailId.isEmpty() ||
          (!attempt.emailId.isEmpty() && response.emailId != attempt.emailId))
        outcome = SubmissionOutcome::Unknown;
      else {
        attempt.emailId = response.emailId;
        syncSent = true;
      }
    }
  } else {
    const auto response = sending
        ? adapter.submitFastmail(lease.secret.bytes(), lease.loginName, attempt.message,
                                 attempt.identityId, checkpoint, cancel)
        : adapter.checkFastmail(lease.secret.bytes(), lease.loginName,
                                attempt.emailId, attempt.message.messageId, cancel);
    // Manually moving a draft into Sent is not proof it was submitted.
    if (!response.filingOnly || attempt.accepted) {
      outcome = response.outcome;
      syncSent = response.filed;
      failed |= response.deliveryFailed;
    }
  }

  // Persist the provider decision even if the window closed mid-request.
  // An unavailable account, failed write or interrupted check never unlocks
  // an already submitted message.
  const bool accepted = outcome == SubmissionOutcome::Accepted;
  if (sending || (accepted && (!attempt.accepted || failed != attempt.deliveryFailed))) {
    const auto saved = storage_.recordSubmission(
        scope, id, attempt.attemptId, outcome, failed,
        gmail && accepted ? QStringView(attempt.emailId) : QStringView{},
        sending ? QStringView(binding.adapterKind) : QStringView{});
    *operation.uploading = false;
    if (!saved.ok())
      return storageFailure(saved, cancel);
  }
  if (failed)
    result.submissionState = QStringLiteral("delivery-failed");
  else if (attempt.accepted || accepted)
    result.submissionState = QStringLiteral("accepted");
  else if (sending && outcome == SubmissionOutcome::TemporaryFailure)
    result.submissionState = QStringLiteral("retryable");
  else if (sending && outcome == SubmissionOutcome::Rejected)
    result.submissionState = QStringLiteral("user-action");
  else
    result.submissionState = QStringLiteral("unknown");

  if ((!accepted && !(graph && !sending)) || !syncSent || !usable())
    return result;

  // Confirm the precise submitted copy in the account's real Sent mailbox
  // before removing local recovery data. A refresh failure is not a send failure.
  ImapPageRequest page;
  page.role = QStringLiteral("sent");
  page.folderServerIdentity.clear();
  page.maximumMessages = std::max<quint16>(2, options_.pageSize);
  page.sentEmailId = attempt.emailId;
  const auto sent = runtime_.apiSync(binding.adapterKind, lease, page, cancel);
  const auto &messageId = attempt.message.messageId;
  if (sent.status != ImapSyncStatus::Ready || !usable() ||
      !std::ranges::any_of(sent.messages, [&](const ImapEnvelopeMetadata &item) {
        if ((gmail || graph) && EmailRecipients::mailbox(item.sender).address.compare(
                         attempt.message.sender, Qt::CaseInsensitive) != 0)
          return false;
        return item.nativeId == attempt.emailId && !(item.systemFlags & ImapMessageDraft) &&
               (graph || item.rfcMessageId == messageId ||
                item.rfcMessageId == QStringView(messageId).sliced(1, messageId.size() - 2));
      }))
    return result;
  if (graph && !sending && !attempt.accepted) {
    const auto saved = storage_.finishSubmission(
        scope, id, attempt.attemptId, SubmissionOutcome::Accepted);
    if (!saved.ok())
      return storageFailure(saved, cancel);
    result.submissionState = QStringLiteral("accepted");
  }
  const auto synced = savePage(binding, lease, page, sent, {}, true, cancel);
  if (!failed && synced.state == u"metadata-ready" && !cancelled(cancel) &&
      storage_.completeSubmission(scope, id, attempt.attemptId).ok())
    result.submissionState = QStringLiteral("complete");
  return result;
}

EmailSyncOutcome ImapSyncCoordinator::savePage(
    const EmailProfileBinding &binding, const EmailCredentialLeaseResult &lease,
    const ImapPageRequest &request,
    const ImapSyncResult &result, const QString &forwardCursor,
    bool native, GCancellable *cancellable, bool background, bool older) const {
  const bool missing = result.status == ImapSyncStatus::FolderUnavailable;
  if (!missing && result.status != ImapSyncStatus::Ready)
    return {QStringLiteral("degraded"), imapSyncStatusCode(result.status)};
  if (result.folders.isEmpty() || (!missing &&
      (!result.selectedFolder || result.selectedFolder->uidValidity == 0 ||
       result.messages.size() > request.maximumMessages ||
       (request.role.isEmpty()
            ? request.folderServerIdentity != result.selectedFolder->serverIdentity
            : request.role != specialUse(result.selectedFolder->specialUse)))))
    return {QStringLiteral("degraded"), QStringLiteral("imap-selected-folder-missing")};

  QVector<ImapFolderInventoryEntry> folders;
  folders.reserve(result.folders.size());
  for (const auto &source : result.folders) {
    folders.push_back({
        .folderId = folderId(binding.profileId, source.serverIdentity),
        .serverIdentity = source.serverIdentity,
        .delimiter = source.delimiter,
        .attributes = source.attributes,
        .selectable = source.selectable,
        .subscribed = source.subscribed,
        .specialUse = specialUse(source.specialUse),
        .uidValidity = source.uidValidity,
        .uidNext = source.uidNext,
        .highestModSequence = source.highestModSequence,
        .totalMessages = source.totalMessages,
        .unreadMessages = source.unreadMessages,
        .displayPath = native ? source.displayName : source.serverIdentity,
    });
  }
  if (missing) {
    const auto saved = storage_.replaceImapFolderInventory(
        binding.profileId, binding.bindingReceipt, binding.bindingGeneration,
        folders, [cancellable] { return cancelled(cancellable); }, mailboxFingerprint(binding, lease));
    return saved.ok() ? EmailSyncOutcome{QStringLiteral("metadata-ready"), {}}
                      : checkFailure(saved, cancellable);
  }
  const auto selectedId =
      folderId(binding.profileId, result.selectedFolder->serverIdentity);
  const auto selectedPresent = std::any_of(
      folders.cbegin(), folders.cend(), [&selectedId](const auto &folder) {
        return folder.folderId == selectedId && folder.selectable;
      });
  if (!selectedPresent)
    return {QStringLiteral("degraded"),
            QStringLiteral("imap-selected-folder-missing")};
  ImapEnvelopeBatch batch{
      .folderId = selectedId,
      .uidValidity = result.selectedFolder->uidValidity,
      .uidNext = result.selectedFolder->unconfirmedRange ? 0 : result.selectedFolder->uidNext,
      .highestModSequence = result.selectedFolder->highestModSequence,
      .cursor = native ? QStringLiteral("api:") + result.nextPageToken
                : !forwardCursor.isEmpty() &&
                  request.expectedUidValidity == result.selectedFolder->uidValidity
                    ? forwardCursor : QString::number(result.nextFirstUid),
      .messages = {},
      .firstUid = result.firstFetchedUid,
      .endUid = result.nextFirstUid,
      .apiPage = !native ? ImapEnvelopeBatch::ApiPage::None
                 : request.pageToken.isEmpty() ? ImapEnvelopeBatch::ApiPage::First
                                               : ImapEnvelopeBatch::ApiPage::Older,
      .exactLookup = request.sent.has_value(),
      .background = background,
      .older = older,
  };
  batch.messages.reserve(result.messages.size());
  for (const auto &source : result.messages) {
    auto keywords = source.keywords;
    const auto containsKeyword = [&keywords](const QStringView expected) {
      return std::any_of(keywords.cbegin(), keywords.cend(),
                         [expected](const QString &value) {
                           return value.compare(expected, Qt::CaseInsensitive) ==
                                  0;
                         });
    };
    if ((source.systemFlags & ImapMessageJunk) != 0 &&
        !containsKeyword(u"$Junk"))
      keywords.push_back(QStringLiteral("$Junk"));
    if ((source.systemFlags & ImapMessageNotJunk) != 0 &&
        !containsKeyword(u"$NotJunk"))
      keywords.push_back(QStringLiteral("$NotJunk"));
    batch.messages.push_back({
        .messageId = EmailStorage::messageIdFor(binding.profileId, selectedId,
                               batch.uidValidity, source.uid),
        .uid = source.uid,
        .modSequence = 0,
        .internalDateUtcMs = source.internalDateUtcMs,
        .rfcSize = source.rfcSize,
        .rfcMessageId = source.rfcMessageId,
        .threadId = native ? source.threadId : QString{},
        .sender = source.sender,
        .recipients = source.recipients,
        .subject = source.subject,
        .systemFlags = storageFlags(source.systemFlags),
        .keywords = std::move(keywords),
        .nativeId = source.nativeId,
        .replyHeaders = ReplyHeaders{source.to, source.cc, source.replyTo, source.references},
    });
  }
  const auto applied = storage_.applyImapSync(
      binding.profileId, binding.bindingReceipt, binding.bindingGeneration,
      folders, batch, [cancellable] { return cancelled(cancellable); }, mailboxFingerprint(binding, lease));
  if (!applied.ok())
    return request.sent ? storageFailure(applied, cancellable)
                        : checkFailure(applied, cancellable);
  EmailSyncOutcome outcome{QStringLiteral("metadata-ready"), {}};
  outcome.newMessageIds = applied.newMessageIds;
  return outcome;
}

} // namespace HyprShelld::Emaild
