#include "imap_sync_coordinator.h"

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

[[nodiscard]] QString messageId(const QString &profileId,
                                const QString &folder,
                                const quint64 uidValidity,
                                const quint64 uid) {
  static const QUuid nameSpace(
      QStringLiteral("30f9a8be-2817-5f78-a72d-86b436cb0f6c"));
  const auto name = QStringLiteral("%1\n%2\n%3\n%4")
                        .arg(profileId, folder)
                        .arg(uidValidity)
                        .arg(uid)
                        .toUtf8();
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
  return {
      .acquireLease =
          [leaseClient](EmailCredentialLease::Request request,
                        const int timeoutMs) {
            return leaseClient->acquire(std::move(request), timeoutMs);
          },
      .sync = [adapter](const MailEndpoint &endpoint, QByteArray secret,
                        const ImapPageRequest &request,
                        GCancellable *cancellable) {
        return adapter->sync(endpoint, std::move(secret), request,
                             cancellable);
      },
  };
}

} // namespace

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
}

ImapSyncCoordinator::~ImapSyncCoordinator() {
  Q_ASSERT(thread() == QThread::currentThread());
  stopping_ = true;
  cancel();
  workers_.waitForDone();
}

bool ImapSyncCoordinator::request(EmailProfileBinding binding,
                                  Completion completion) {
  Q_ASSERT(thread() == QThread::currentThread());
  if (stopping_ || !runtime_.acquireLease || !runtime_.sync || !completion ||
      binding.activationState != QStringLiteral("active") ||
      (binding.adapterKind != QStringLiteral("imap-smtp") &&
       binding.adapterKind != QStringLiteral("proton-mail-bridge")) ||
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
  workers_.start(QRunnable::create(
      [this, guarded, binding = std::move(binding), profileId, cancellation,
       completion = std::move(completion)]() mutable {
        auto outcome = runSync(binding, cancellation.data());
        if (!guarded)
          return;
        QMetaObject::invokeMethod(
            guarded,
            [guarded, profileId, cancellation,
             completion = std::move(completion),
             outcome = std::move(outcome)]() mutable {
              if (!guarded)
                return;
              const auto current = guarded->active_.value(profileId);
              if (current != cancellation)
                return;
              guarded->active_.remove(profileId);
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

EmailSyncOutcome ImapSyncCoordinator::runSync(
    const EmailProfileBinding &binding, GCancellable *cancellable) const {
  if (cancelled(cancellable))
    return cancellationOutcome();

  EmailCredentialLease::Request leaseRequest{
      .requestId =
          QUuid::createUuid().toString(QUuid::WithoutBraces).toLower(),
      .profileId = binding.profileId,
      .role = QStringLiteral("incoming"),
      .bindingReceipt = binding.bindingReceipt,
      .bindingGeneration = binding.bindingGeneration,
      .challenge = randomChallenge(),
  };
  auto lease =
      runtime_.acquireLease(std::move(leaseRequest), options_.leaseTimeoutMs);
  if (cancelled(cancellable))
    return cancellationOutcome();
  if (!lease.granted) {
    const auto code = lease.errorCode.isEmpty()
                          ? QStringLiteral("credential-unavailable")
                          : lease.errorCode;
    return {QStringLiteral("degraded"), code};
  }

  const auto descriptor = lease.endpoint;
  MailEndpoint endpoint{
      .protocol = descriptor.protocol,
      .host = descriptor.host,
      .port = descriptor.port,
      .security = descriptor.transportSecurity == QStringLiteral("tls")
                      ? ImapTransportSecurity::ImplicitTls
                      : ImapTransportSecurity::StartTlsRequired,
      .loginName = lease.loginName,
      .certificateSha256 = descriptor.certificateSha256,
  };
  if (!validMailEndpoint(endpoint) ||
      lease.profileId != binding.profileId || lease.role != QStringLiteral("incoming") ||
      lease.bindingReceipt != binding.bindingReceipt ||
      lease.bindingGeneration != binding.bindingGeneration ||
      lease.expiresAtUnixMs <= QDateTime::currentMSecsSinceEpoch() ||
      (binding.adapterKind == QStringLiteral("proton-mail-bridge")) !=
          !descriptor.certificateSha256.isEmpty() ||
      lease.audience != EmailCredentialLease::canonicalEndpointAuthority(descriptor, lease.role))
    return {QStringLiteral("degraded"),
            QStringLiteral("credential-authority-invalid")};

  ImapPageRequest page;
  page.maximumMessages = options_.pageSize;
  const auto previous = storage_.queryImapFolders(
      binding.profileId, binding.bindingReceipt, binding.bindingGeneration);
  if (previous.ok()) {
    const auto inbox = std::find_if(
        previous.folders.cbegin(), previous.folders.cend(),
        [](const ImapFolderSnapshot &folder) {
          return folder.folder.selectable &&
                 folder.folder.specialUse == QStringLiteral("inbox");
        });
    if (inbox != previous.folders.cend()) {
      page.folderServerIdentity = inbox->folder.serverIdentity;
      if (const auto cursor = parseCursor(inbox->syncCursor)) {
        page.mode = ImapPageMode::StartingAtUid;
        page.firstUid = *cursor;
        page.expectedUidValidity = inbox->folder.uidValidity;
      } else {
        page.mode = ImapPageMode::Newest;
      }
    }
  } else {
    return storageFailure(previous, cancellable);
  }

  if (cancelled(cancellable))
    return cancellationOutcome();
  auto result = runtime_.sync(endpoint, lease.secret.bytes(), page, cancellable);
  lease.secret.clear();
  endpoint.certificateSha256.fill('\0');
  if (cancelled(cancellable) || result.status == ImapSyncStatus::Cancelled)
    return cancellationOutcome();
  if (result.status != ImapSyncStatus::Ready)
    return {QStringLiteral("degraded"),
            result.diagnosticCode.isEmpty()
                ? imapSyncStatusCode(result.status)
                : result.diagnosticCode};
  if (!result.selectedFolder || result.selectedFolder->uidValidity == 0)
    return {QStringLiteral("degraded"),
            QStringLiteral("imap-selected-folder-missing")};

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
    });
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
      .uidNext = result.selectedFolder->uidNext,
      .highestModSequence = result.selectedFolder->highestModSequence,
      .cursor = QString::number(result.nextFirstUid),
      .messages = {},
      .firstUid = result.firstFetchedUid,
      .endUid = result.nextFirstUid,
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
        .messageId = messageId(binding.profileId, selectedId,
                               batch.uidValidity, source.uid),
        .uid = source.uid,
        .modSequence = 0,
        .internalDateUtcMs = source.internalDateUtcMs,
        .rfcSize = source.rfcSize,
        .rfcMessageId = source.rfcMessageId,
        .threadId = {},
        .sender = source.sender,
        .recipients = source.recipients,
        .subject = source.subject,
        .systemFlags = storageFlags(source.systemFlags),
        .keywords = std::move(keywords),
    });
  }
  const auto applied = storage_.applyImapSync(
      binding.profileId, binding.bindingReceipt, binding.bindingGeneration,
      folders, batch, [cancellable] { return cancelled(cancellable); });
  if (!applied.ok())
    return storageFailure(applied, cancellable);
  return {QStringLiteral("metadata-ready"), {}};
}

} // namespace HyprShelld::Emaild
