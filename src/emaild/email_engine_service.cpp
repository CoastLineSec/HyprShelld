#include "email_engine_service.h"
#include "application/session_bus_peer.h"
#include "email_attachment.h"
#include "email_organization.h"
#include "email_search.h"

#include <atomic>
#include "email_credential_lease_protocol.h"

#include <ctime>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusReply>
#include <QMetaType>
#include <QPointer>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <limits>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

[[nodiscard]] QString emailError(QStringView suffix) {
  return QStringLiteral("org.hyprshelld.Email1.Error.") + suffix;
}

[[nodiscard]] QString errorName(const StorageError error) {
  switch (error) {
  case StorageError::None:
    return {};
  case StorageError::InvalidValue:
    return emailError(u"InvalidRequest");
  case StorageError::Conflict:
    return emailError(u"RevisionConflict");
  case StorageError::NotFound:
    return emailError(u"NotFound");
  case StorageError::ProfileUnavailable:
    return emailError(u"ProfileUnavailable");
  case StorageError::GenerationExhausted:
    return emailError(u"GenerationExhausted");
  case StorageError::InvalidLocation:
  case StorageError::UnsafeLocation:
  case StorageError::OpenFailed:
  case StorageError::CorruptCatalog:
  case StorageError::UnsupportedCatalog:
  case StorageError::StorageFailure:
    return emailError(u"StorageUnavailable");
  }
  return emailError(u"StorageUnavailable");
}

[[nodiscard]] QString draftErrorName(const StorageResult &result) {
  // Only a draft edit conflict should prompt the user to save a new copy.
  // Account or component changes require rechecking access instead.
  if ((result.error == StorageError::Conflict &&
       result.detail != u"draft-revision-conflict") ||
      (result.error == StorageError::NotFound &&
       result.detail != u"draft-not-found"))
    return emailError(u"ProfileUnavailable");
  return errorName(result.error);
}

[[nodiscard]] QString templateErrorName(const StorageResult &result) {
  if (result.detail == u"duplicate-template-name")
    return emailError(u"DuplicateTemplateName");
  if (result.detail == u"template-limit")
    return emailError(u"TemplateLimit");
  if ((result.error == StorageError::Conflict && result.detail != u"template-conflict") ||
      result.error == StorageError::NotFound)
    return emailError(u"ProfileUnavailable");
  return errorName(result.error);
}

[[nodiscard]] QVariantMap draftSummary(const LocalDraft &draft) {
  return {{QStringLiteral("draftId"), draft.draftId},
          {QStringLiteral("revision"), draft.revision},
          {QStringLiteral("to"), draft.to},
          {QStringLiteral("subject"), draft.subject},
          {QStringLiteral("attachmentCount"), draft.attachmentCount},
          {QStringLiteral("updatedUtcMs"), draft.updatedUtcMs},
          {QStringLiteral("interrupted"), draft.interrupted}};
}

[[nodiscard]] QVariantMap outboxStatus(const OutboxEntry &entry) {
  return {{QStringLiteral("outboxId"), entry.outboxId},
          {QStringLiteral("state"), entry.state},
          {QStringLiteral("issue"), entry.issue}};
}

void addSchedule(QVariantMap &row, const OutboxEntry &entry) {
  if (entry.scheduleId.isEmpty())
    return;
  row.insert(QStringLiteral("scheduleId"), entry.scheduleId);
  row.insert(QStringLiteral("scheduledUtcMs"), entry.scheduledUtcMs);
  row.insert(QStringLiteral("timeZone"), entry.timeZone);
  row.insert(QStringLiteral("scheduleHeld"), entry.scheduleHeld);
}

[[nodiscard]] bool parseDraftAttachments(const QVariant &value,
                                         QVector<DraftAttachment> &files) {
  // Only an explicit empty list removes every file. Never coerce malformed
  // input to an empty list, or a non-byte payload to an empty attachment.
  QVariantList items;
  if (value.metaType().id() == QMetaType::QVariantList) {
    items = value.toList();
  } else if (value.metaType() == QMetaType::fromType<QDBusArgument>()) {
    const auto array = value.value<QDBusArgument>();
    if (array.currentSignature() != u"av")
      return false;
    array.beginArray();
    while (!array.atEnd() && items.size() <= EmailAttachment::maxFiles) {
      QDBusVariant item;
      array >> item;
      items.append(item.variant());
    }
    array.endArray();
  } else {
    return false;
  }
  if (items.size() > EmailAttachment::maxFiles)
    return false;

  qsizetype total = 0;
  QSet<QString> ids;
  for (const auto &item : std::as_const(items)) {
    if (item.metaType().id() != QMetaType::QVariantMap &&
        (item.metaType() != QMetaType::fromType<QDBusArgument>() ||
         item.value<QDBusArgument>().currentSignature() != u"a{sv}"))
      return false;
    const auto fields = qdbus_cast<QVariantMap>(item);
    const auto id = fields.value(QStringLiteral("id"));
    if (id.metaType().id() != QMetaType::QString ||
        !EmailStorage::validOpaqueId(id.toString()) || ids.contains(id.toString()))
      return false;
    DraftAttachment file;
    file.id = id.toString();
    ids.insert(file.id);
    // A retained file is identified solely by its ID in this exact draft.
    if (fields.size() != 1) {
      const auto name = fields.value(QStringLiteral("name"));
      const auto data = fields.value(QStringLiteral("data"));
      if (fields.size() != 3 || name.metaType().id() != QMetaType::QString ||
          !EmailAttachment::validName(name.toString()) ||
          data.metaType().id() != QMetaType::QByteArray)
        return false;
      file.name = name.toString();
      file.data = data.toByteArray();
      total += file.data->size();
      if (file.data->size() > EmailAttachment::maxFileBytes ||
          total > EmailAttachment::maxTotalBytes)
        return false;
    }
    files.append(std::move(file));
  }
  return true;
}

[[nodiscard]] bool parseDraftFields(const QVariantMap &fields,
                                    LocalDraft &draft) {
  const auto text = [&fields](const QString &key, QString &out) {
    const auto it = fields.constFind(key);
    if (it == fields.cend() || it->metaType().id() != QMetaType::QString)
      return false;
    out = it->toString();
    return true;
  };
  const auto interrupted = fields.value(QStringLiteral("interrupted"));
  const auto files = fields.constFind(QStringLiteral("attachments"));
  const auto range = fields.constFind(QStringLiteral("signatureRange"));
  const bool threaded = fields.contains(QStringLiteral("inReplyTo"));
  const bool formatted = fields.contains(QStringLiteral("formatting"));
  draft.identitySpecified = fields.contains(QStringLiteral("identityId"));
  if (fields.size() != (files == fields.cend() ? 6 : 7) + (threaded ? 2 : 0) +
                           (range == fields.cend() ? 0 : 1) + (formatted ? 1 : 0) +
                           (draft.identitySpecified ? 1 : 0) ||
      (draft.identitySpecified && (!text(QStringLiteral("identityId"), draft.identityId) ||
          (!draft.identityId.isEmpty() && !EmailStorage::validOpaqueId(draft.identityId)))) ||
      (threaded && (!text(QStringLiteral("inReplyTo"), draft.inReplyTo) ||
                    !text(QStringLiteral("references"), draft.references))) ||
      interrupted.metaType().id() != QMetaType::Bool ||
      !text(QStringLiteral("to"), draft.to) ||
      !text(QStringLiteral("cc"), draft.cc) ||
      !text(QStringLiteral("bcc"), draft.bcc) ||
      !text(QStringLiteral("subject"), draft.subject) ||
      !text(QStringLiteral("plainBody"), draft.plainBody) ||
      (formatted && (!text(QStringLiteral("formatting"), draft.formatting) ||
                     draft.formatting.isEmpty())))
    return false;
  draft.interrupted = interrupted.toBool();
  if (range != fields.cend()) {
    if (draft.identityId.isEmpty() ||
        (range->metaType().id() != QMetaType::QVariantMap &&
         (range->metaType() != QMetaType::fromType<QDBusArgument>() ||
          range->value<QDBusArgument>().currentSignature() != u"a{sv}")))
      return false;
    draft.signatureRange = qdbus_cast<QVariantMap>(*range);
    if (draft.signatureRange.isEmpty())
      return false;
  }
  return files == fields.cend() ||
         parseDraftAttachments(*files, draft.attachments.emplace());
}

[[nodiscard]] QVariantMap profileMap(const EmailProfileSummary &profile) {
  return {
      {QStringLiteral("profileId"), profile.binding.profileId},
      {QStringLiteral("conversationView"), profile.conversationView},
      {QStringLiteral("colorSlot"), profile.colorSlot},
      {QStringLiteral("accountId"), profile.binding.accountId},
      {QStringLiteral("serviceConnectionId"),
       profile.binding.serviceConnectionId},
      {QStringLiteral("providerId"), profile.binding.providerId},
      {QStringLiteral("displayName"), profile.binding.displayName},
      {QStringLiteral("adapterKind"), profile.binding.adapterKind},
      {QStringLiteral("bindingReceipt"), profile.binding.bindingReceipt},
      {QStringLiteral("generation"),
       QVariant::fromValue<qulonglong>(profile.binding.bindingGeneration)},
      {QStringLiteral("activationState"), profile.binding.activationState},
      {QStringLiteral("backgroundEnabled"),
       profile.binding.backgroundEnabled},
      {QStringLiteral("allowedResourceIds"),
       profile.binding.allowedResourceIds},
      {QStringLiteral("sendingIdentityIds"),
       profile.binding.sendingIdentityIds},
      {QStringLiteral("storageHealth"),
       profileStorageHealthName(profile.storageHealth)},
      {QStringLiteral("dirtyDraftCount"),
       QVariant::fromValue<qulonglong>(profile.dirtyDrafts)},
      {QStringLiteral("queuedOutboxCount"),
       QVariant::fromValue<qulonglong>(profile.queuedOutbox)},
      {QStringLiteral("unknownSubmissionCount"),
       QVariant::fromValue<qulonglong>(profile.unknownOutbox)},
      {QStringLiteral("pendingMutationCount"),
       QVariant::fromValue<qulonglong>(profile.pendingMutations)},
  };
}

bool supportsMailbox(const EmailProfileBinding &binding) {
  return binding.adapterKind == QStringLiteral("imap-smtp") ||
         binding.adapterKind == QStringLiteral("proton-mail-bridge") ||
         !EmailCredentialLease::mailApiEndpoint(binding.adapterKind).protocol.isEmpty();
}

qint64 elapsedMs() {
  timespec time{};
  clock_gettime(CLOCK_BOOTTIME, &time);
  return time.tv_sec * 1000LL + time.tv_nsec / 1000000;
}

// Configd may wake the engine at login. This empty hint never grants access.
bool updateWakeHint(const QString &root, bool needed) {
  QFile file(root + QStringLiteral("/background"));
  const QFileInfo info(file);
  if (info.isSymLink() || (info.exists() && (!info.isFile() || info.size() != 0)))
    return false;
  if (!needed)
    return !info.exists() || file.remove();
  return info.exists() || file.open(QIODevice::WriteOnly | QIODevice::NewOnly);
}

[[nodiscard]] bool hasMailbox(const EmailProfileSummary &profile) {
  return profile.storageHealth == ProfileStorageHealth::Ready &&
         profile.binding.activationState == QStringLiteral("active") &&
         supportsMailbox(profile.binding);
}

bool unifiedRole(QStringView role) {
  return role == u"inbox" || role == u"sent" || role == u"trash" || role == u"junk";
}

bool validPage(qint64 beforeUtcMs, QStringView beforeId, uint limit) {
  return limit > 0 && limit <= maximumEmailMailboxPageSize && beforeUtcMs >= 0 &&
         (beforeId.isEmpty() ? beforeUtcMs == 0 : EmailStorage::validOpaqueId(beforeId));
}

QString displayName(const ImapFolderSnapshot &entry) {
  if (!entry.localAlias.isEmpty())
    return entry.localAlias;
  return entry.folder.displayPath.isEmpty() ? entry.folder.serverIdentity
                                            : entry.folder.displayPath;
}

// Keep the original methods consumable by a window still open during an upgrade.
QVariantMap legacyPage(QVariantMap page) {
  page.remove(QStringLiteral("canFetchOlder"));
  page.remove(QStringLiteral("olderProfiles"));
  page.remove(QStringLiteral("inboxUnread"));
  page.remove(QStringLiteral("filingFolders"));
  page.remove(QStringLiteral("conversations"));
  for (const auto &key : {QStringLiteral("folders"), QStringLiteral("messages")}) {
    if (!page.contains(key))
      continue;
    auto rows = page.value(key).toList();
    for (auto &row : rows) {
      auto fields = row.toMap();
      fields.remove(QStringLiteral("canIncludeInInbox"));
      fields.remove(QStringLiteral("includedInInbox"));
      fields.remove(QStringLiteral("recipients"));
      row = fields;
    }
    page.insert(key, rows);
  }
  return page;
}

[[nodiscard]] QVariantMap folderMap(const QString &profileId,
                                    const ImapFolderSnapshot &snapshot) {
  const auto &folder = snapshot.folder;
  return {
      {QStringLiteral("profileId"), profileId},
      {QStringLiteral("folderId"), folder.folderId},
      {QStringLiteral("name"), displayName(snapshot)},
      {QStringLiteral("canIncludeInInbox"), folder.selectable && folder.specialUse == u"none"},
      {QStringLiteral("includedInInbox"), snapshot.includedInInbox},
      {QStringLiteral("role"), folder.specialUse == QStringLiteral("none")
                                   ? QStringLiteral("folder")
                                   : folder.specialUse},
      {QStringLiteral("selectable"), folder.selectable},
      {QStringLiteral("subscribed"), folder.subscribed},
      {QStringLiteral("totalKnown"), folder.totalMessages.has_value()},
      {QStringLiteral("total"), QVariant::fromValue<qulonglong>(
                                    folder.totalMessages.value_or(0))},
      {QStringLiteral("unreadKnown"), folder.unreadMessages.has_value()},
      {QStringLiteral("unread"), QVariant::fromValue<qulonglong>(
                                     folder.unreadMessages.value_or(0))},
  };
}

QVariantList organizationFolders(const EmailProfileBinding &binding,
                                 const QVector<ImapFolderSnapshot> &folders) {
  QVariantList result;
  for (const auto &snapshot : folders) {
    const auto &folder = snapshot.folder;
    const auto role = Organization::role(binding.adapterKind, folder.serverIdentity, folder.specialUse);
    if (folder.selectable && !role.isEmpty())
      result.append(QVariantMap{{QStringLiteral("folderId"), folder.folderId},
                                {QStringLiteral("name"), displayName(snapshot)},
                                {QStringLiteral("role"), role}});
  }
  return result;
}

void trimMergedPage(QVector<QVariantMap> &merged, uint limit) {
  // Keep at most a page per merge, even with dozens of large mailboxes.
  std::sort(merged.begin(), merged.end(), [](const QVariantMap &left,
                                             const QVariantMap &right) {
    const auto leftDate = left.value(QStringLiteral("receivedAtUtcMs")).toLongLong();
    const auto rightDate = right.value(QStringLiteral("receivedAtUtcMs")).toLongLong();
    if (leftDate != rightDate)
      return leftDate > rightDate;
    return left.value(QStringLiteral("messageId")).toString() <
           right.value(QStringLiteral("messageId")).toString();
  });
  if (merged.size() > qsizetype(limit) + 1)
    merged.resize(qsizetype(limit) + 1);
}

[[nodiscard]] QVariantMap messageMap(const QString &profileId,
                                     const QString &folderId,
                                     const ImapMessageEnvelope &message) {
  auto recipients = message.recipients.join(QStringLiteral(", ")).left(8192);
  if (!recipients.isEmpty() && recipients.back().isHighSurrogate())
    recipients.chop(1);
  return {
      {QStringLiteral("profileId"), profileId},
      {QStringLiteral("folderId"), folderId},
      {QStringLiteral("messageId"), message.messageId},
      {QStringLiteral("sender"), message.sender},
      {QStringLiteral("recipients"), recipients},
      {QStringLiteral("subject"), message.subject},
      {QStringLiteral("receivedAtUtcMs"),
       QVariant::fromValue<qlonglong>(message.internalDateUtcMs)},
      {QStringLiteral("sizeBytes"),
       QVariant::fromValue<qulonglong>(message.rfcSize)},
      {QStringLiteral("unread"),
       (message.systemFlags & imapMessageFlagSeen) == 0},
      {QStringLiteral("flagged"),
       (message.systemFlags & imapMessageFlagFlagged) != 0},
      {QStringLiteral("metadataOnly"), true},
      {QStringLiteral("attachmentState"), QStringLiteral("unknown")},
  };
}

// The normal page retains its order and cursor. Related headers are a
// bounded supplement, private to the same authorized application. Provider
// thread IDs, Message-IDs and References stay in the engine.
QVariantList conversationRows(EmailStorage &storage, const QVariantList &messages,
                              const QMap<QString, ProfileScope> &scopes) {
  using namespace Qt::StringLiterals;
  QMap<QString, QStringList> anchors;
  for (const auto &item : messages) {
    const auto row = item.toMap();
    anchors[row.value(u"profileId"_s).toString()].append(row.value(u"messageId"_s).toString());
  }
  QVariantList rows;
  qsizetype remaining = Organization::selectionLimit;
  for (auto it = anchors.cbegin(); it != anchors.cend(); ++it) {
    if (!scopes.contains(it.key()))
      continue;
    const auto result = storage.conversations(scopes.value(it.key()), it.value());
    if (!result.ok())
      continue; // The original mailbox remains usable when history is unavailable.
    for (const auto &group : result.groups) {
      QStringList members;
      QVariantList history;
      bool truncated = group.truncated;
      for (const auto &message : group.messages) {
        if (it.value().contains(message.messageId))
          members.append(message.messageId);
        else if (remaining > 0) {
          history.append(messageMap(it.key(), message.sourceFolderId, message));
          --remaining;
        } else {
          truncated = true;
        }
      }
      if (!members.isEmpty() && members.size() + history.size() >= 2)
        rows.append(QVariantMap{{u"anchors"_s, members}, {u"history"_s, history},
                                {u"truncated"_s, truncated},
                                {u"preview"_s, truncated ? QString{} : group.preview}});
    }
  }
  return rows;
}

[[nodiscard]] bool exactBindingMap(const QVariantMap &values,
                                   EmailProfileBinding &binding) {
  static const QSet<QString> keys{
      QStringLiteral("version"), QStringLiteral("profileId"),
      QStringLiteral("accountId"), QStringLiteral("serviceConnectionId"),
      QStringLiteral("providerId"), QStringLiteral("displayName"),
      QStringLiteral("adapterKind"), QStringLiteral("bindingReceipt"),
      QStringLiteral("generation"), QStringLiteral("activationState"),
      QStringLiteral("backgroundEnabled"),
      QStringLiteral("allowedResourceIds"),
      QStringLiteral("sendingIdentityIds")};
  if (values.size() != keys.size())
    return false;
  for (auto iterator = values.cbegin(); iterator != values.cend(); ++iterator) {
    if (!keys.contains(iterator.key()))
      return false;
  }
  const auto exactType = [&values](const QString &key, const QMetaType type) {
    return values.value(key).metaType() == type;
  };
  if (!exactType(QStringLiteral("version"), QMetaType::fromType<quint32>()) ||
      values.value(QStringLiteral("version")).toUInt() !=
          emailInterfaceVersion ||
      !exactType(QStringLiteral("profileId"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("accountId"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("serviceConnectionId"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("providerId"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("displayName"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("adapterKind"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("bindingReceipt"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("generation"),
                 QMetaType::fromType<qulonglong>()) ||
      !exactType(QStringLiteral("activationState"),
                 QMetaType::fromType<QString>()) ||
      !exactType(QStringLiteral("backgroundEnabled"),
                 QMetaType::fromType<bool>()) ||
      !exactType(QStringLiteral("allowedResourceIds"),
                 QMetaType::fromType<QStringList>()) ||
      !exactType(QStringLiteral("sendingIdentityIds"),
                 QMetaType::fromType<QStringList>()))
    return false;
  binding = {
      .profileId = values.value(QStringLiteral("profileId")).toString(),
      .accountId = values.value(QStringLiteral("accountId")).toString(),
      .serviceConnectionId =
          values.value(QStringLiteral("serviceConnectionId")).toString(),
      .providerId = values.value(QStringLiteral("providerId")).toString(),
      .displayName = values.value(QStringLiteral("displayName")).toString(),
      .adapterKind = values.value(QStringLiteral("adapterKind")).toString(),
      .bindingReceipt =
          values.value(QStringLiteral("bindingReceipt")).toString(),
      .bindingGeneration =
          values.value(QStringLiteral("generation")).toULongLong(),
      .activationState =
          values.value(QStringLiteral("activationState")).toString(),
      .backgroundEnabled =
          values.value(QStringLiteral("backgroundEnabled")).toBool(),
      .allowedResourceIds =
          values.value(QStringLiteral("allowedResourceIds")).toStringList(),
      .sendingIdentityIds =
          values.value(QStringLiteral("sendingIdentityIds")).toStringList(),
  };
  return true;
}

} // namespace

struct EmailEngineService::SearchRequest final {
  QDBusConnection bus;
  QDBusMessage call;
  std::atomic_bool cancelled{false};

  SearchRequest(const QDBusConnection &connection, const QDBusMessage &message)
      : bus(connection), call(message) {}
};

EmailEngineService::~EmailEngineService() {
  if (!visibleOwner_.isEmpty())
    storage_.clearVisibleMessage();
  cancelSearch();
  searchPool_.waitForDone();
}

void EmailEngineService::cancelSearch() {
  if (!search_)
    return;
  search_->cancelled = true;
  searchPool_.clear();
  search_->bus.send(search_->call.createErrorReply(
      emailError(u"Cancelled"), QStringLiteral("Mail search was cancelled.")));
  search_.reset();
}

bool EmailEngineService::CancelSearch() {
  if (!admitApplicationAccess() || !search_ || search_->call.service() != message().service())
    return false;
  cancelSearch();
  return true;
}

struct EmailEngineService::ReadRequest final {
  QDBusConnection bus;
  QDBusMessage call;
  ProfileScope scope;
  MessageSource source;
  QString requestId;
  QString attachmentId;
  bool cancelled = false;
  int progress = -1;
  std::optional<QString> previousText;
  QString previousHtml;
  QString previousLinksJson;
  QVariantMap replyHeaders;

  QVariantMap response(const QString &state) const {
    QVariantMap body{
        {QStringLiteral("version"), emailInterfaceVersion},
        {QStringLiteral("profileId"), scope.profileId},
        {QStringLiteral("folderId"), source.folderId},
        {QStringLiteral("messageId"), source.messageId},
        {QStringLiteral("state"), state},
    };
    if (!attachmentId.isEmpty()) {
      body.insert(QStringLiteral("requestId"), requestId);
      body.insert(QStringLiteral("attachmentId"), attachmentId);
    }
    return body;
  }

  void deliver(const QByteArray &file) const {
    auto body = response(QStringLiteral("ready"));
    body.insert(QStringLiteral("data"), file);
    bus.send(call.createReply(QVariant(body)));
  }

  void reply(const QString &state, const QString &text = {}, const QString &html = {},
             const QList<ReceivedPart> &parts = {}, bool more = false, bool legacy = false,
             const QString &linksJson = {}) const {
    auto body = response(state);
    if (attachmentId.isEmpty()) {
      body.insert(QStringLiteral("plainText"), text);
      if (!replyHeaders.isEmpty() && (state == u"loaded" || state == u"cached" ||
          state == u"no-plain-text" || state == u"too-large"))
        body.insert(QStringLiteral("replyHeaders"), replyHeaders);
      if (!html.isEmpty())
        body.insert(QStringLiteral("htmlText"), html);
      if (!linksJson.isEmpty())
        body.insert(QStringLiteral("linksJson"), linksJson);
      if (!parts.isEmpty())
        body.insert(QStringLiteral("attachments"), partList(parts));
      if (more)
        body.insert(QStringLiteral("moreAttachments"), true);
      if (legacy)
        body.insert(QStringLiteral("checkAttachments"), true);
    }
    bus.send(call.createReply(QVariant(body)));
  }
};

EmailEngineService::EmailEngineService(EmailStorage &storage, QObject *parent,
                                       ApplicationPeerCheck verifyApplicationPeer)
    : QObject(parent), storage_(storage),
      verifyApplicationPeer_(std::move(verifyApplicationPeer)) {
  searchPool_.setMaxThreadCount(1);
  snoozeTimer_.setSingleShot(true);
  snoozeTimer_.setTimerType(Qt::PreciseTimer);
  connect(&snoozeTimer_, &QTimer::timeout, this, [this] {
    if (snoozeDeadline_ && storage_.scheduleNowMs() >= snoozeDeadline_)
      reconcileSnoozes(storage_.snapshot());
    else
      armSnoozes();
  });
  deliveryTimer_.setSingleShot(true);
  deliveryTimer_.setTimerType(Qt::PreciseTimer);
  deliveryCutoff_ = storage_.scheduleNowMs();
  connect(&deliveryTimer_, &QTimer::timeout, this, &EmailEngineService::runScheduledSends);
  turnTimer_.setSingleShot(true);
  connect(&turnTimer_, &QTimer::timeout, this, &EmailEngineService::dispatchCheck);
  syncTimer_.setSingleShot(true);
  syncTimer_.setTimerType(Qt::PreciseTimer);
  connect(&syncTimer_, &QTimer::timeout, this, &EmailEngineService::runScheduledSync);
  connect(this, &EmailEngineService::SnapshotChanged, this, &EmailEngineService::reconcileSchedules);
  connect(&applicationWatcher_, &QDBusServiceWatcher::serviceOwnerChanged,
          this, [this](const QString &, const QString &oldOwner, const QString &) {
    if (oldOwner.isEmpty())
      return;
    if (visibleOwner_ == oldOwner) {
      visibleOwner_.clear();
      storage_.clearVisibleMessage();
    }
    if (openRequest_ && openRequest_->owner == oldOwner)
      openRequest_.reset();
    if (sendReview_ && sendReview_->owner == oldOwner)
      sendReview_.reset();
    undoGroups_.removeIf([&](const auto &group) { return group.owner == oldOwner; });
    if (search_ && search_->call.service() == oldOwner)
      cancelSearch();
    cancelReads({}, oldOwner);
    discardChecks({}, oldOwner);
    if (syncCanceller_) {
      for (const auto &profile : foregroundOwners_.keys(oldOwner))
        syncCanceller_(profile);
    }
  });
}

void EmailEngineService::setAuthorityAvailable(const bool available) {
  if (authorityAvailable_ == available)
    return;
  if (!available) {
    visibleOwner_.clear();
    storage_.clearVisibleMessage();
    sendReview_.reset();
    undoGroups_.clear();
    cancelSearch();
    cancelReads();
    discardChecks();
  }
  if (!available && syncCanceller_)
    syncCanceller_(std::nullopt);
  authorityAvailable_ = available;
  if (!available) {
    syncTimer_.stop();
    deliveryTimer_.stop();
    snoozeTimer_.stop();
    snoozeDeadline_ = 0;
    deliveries_.clear();
    schedules_.clear();
    openRequest_.reset();
    if (notifications_)
      notifications_->reconcile({}, false);
    schedulesEnabled_ = false;
  }
  emit AuthorityChanged(available);
  if (available) {
    reportInterruptions();
    deliveryCutoff_ = storage_.scheduleNowMs();
    const auto revision = storage_.snapshot().revision;
    if (revision != 0)
      emit SnapshotChanged(revision);
  }
}

bool EmailEngineService::authorityAvailable() const {
  return authorityAvailable_;
}

void EmailEngineService::setSyncRuntime(SyncRequester requester,
                                        SyncCanceller canceller) {
  syncRequester_ = std::move(requester);
  syncCanceller_ = std::move(canceller);
  reconcileSchedules();
}

void EmailEngineService::setNotificationRuntime(
    const QDBusConnection &bus, const QString &server, MailNotifications::PeerCheck trusted,
    std::function<bool()> launch) {
  notifications_ = std::make_unique<MailNotifications>(storage_, bus, server, std::move(trusted));
  launchWindow_ = std::move(launch);
  connect(notifications_.get(), &MailNotifications::availabilityChanged,
          this, &EmailEngineService::SyncStatusChanged);
  connect(notifications_.get(), &MailNotifications::activated,
          this, &EmailEngineService::notificationAction);
  notifications_->reconcile(schedules_, schedulesEnabled_);
}

void EmailEngineService::notificationAction(ProfileScope scope, MailNotifications::Action action,
                                            const QVector<NotificationMessage> &messages) {
  if (!authorityAvailable_ || !schedulesEnabled_ || messages.isEmpty())
    return;
  const auto &id = scope.profileId;
  if (action == MailNotifications::Action::Open) {
    const auto &latest = messages.first();
    // No message identifiers travel in launcher arguments, notification
    // action keys or broadcast signals. Only the verified window can read them.
    openRequest_ = OpenRequest{scope, QUuid::createUuid().toString(QUuid::WithoutBraces),
                               latest.folderId, latest.messageId, QDeadlineTimer(15000)};
    if (!launchWindow_ || !launchWindow_()) {
      openRequest_.reset();
      notifications_->reportFailure(scope);
    } else {
      emit SyncStatusChanged();
    }
    return;
  }
  if (!syncRequester_ || pausing_.contains(id) || !foregroundAvailable(id) ||
      messages.size() > Organization::selectionLimit) {
    notifications_->reportFailure(scope);
    return;
  }

  QMap<QString, QStringList> folders;
  for (const auto &message : messages) {
    if ((action == MailNotifications::Action::Archive && !message.canArchive) ||
        (action == MailNotifications::Action::Trash && !message.canTrash)) {
      notifications_->reportFailure(scope);
      return;
    }
    folders[message.folderId].append(message.messageId);
  }
  auto change = std::make_shared<NotificationChange>();
  change->scope = scope;
  for (auto it = folders.cbegin(); it != folders.cend(); ++it) {
    const auto limit = std::min(maximumFlagTargets, Organization::groupLimit);
    for (qsizetype offset = 0; offset < it->size(); offset += limit) {
      const auto ids = it->mid(offset, limit);
      MailboxTarget target{it.key()};
      if (action == MailNotifications::Action::Read)
        target.flags = FlagOperation{{true, true}, ids};
      else
        target.organization = OrganizationOperation{action == MailNotifications::Action::Trash
            ? QStringLiteral("trash") : QStringLiteral("archive"), ids, {}};
      change->targets.append(std::move(target));
    }
  }
  afterPage(id, [this, change] { dispatchNotificationChange(change); });
}

void EmailEngineService::dispatchNotificationChange(const std::shared_ptr<NotificationChange> &change) {
  const auto &scope = change->scope;
  const auto &id = scope.profileId;
  const auto schedule = schedules_.constFind(id);
  if (!authorityAvailable_ || !schedulesEnabled_ || schedule == schedules_.cend() ||
      !schedule->settings.notificationsEnabled ||
      schedule->binding.bindingReceipt != scope.bindingReceipt ||
      schedule->binding.bindingGeneration != scope.generation)
    return;

  const auto target = change->targets.takeFirst();
  pendingSyncProfiles_.insert(id, {scope.bindingReceipt, scope.generation});
  pendingTargets_.insert(id, target);
  QPointer<EmailEngineService> guard(this);
  const auto finish = [guard, change, target, binding = schedule->binding](EmailSyncOutcome result) {
    if (!guard || !guard->syncing(binding) || guard->pendingTargets_.value(binding.profileId) != target)
      return;
    const auto &id = binding.profileId;
    guard->pendingSyncProfiles_.remove(id);
    guard->pendingTargets_.remove(id);
    const auto &ids = target.flags ? target.flags->ids : target.organization->ids;
    const bool confirmed = result.state == u"complete" &&
        result.confirmedMessages.size() == ids.size() &&
        std::ranges::all_of(ids, [&](const auto &key) { return result.confirmedMessages.contains(key); });
    // Do not repeat a refused, partially completed or uncertain provider write.
    if (confirmed && !change->targets.isEmpty() && guard->syncRequester_) {
      guard->dispatchNotificationChange(change);
      if (guard->pendingSyncProfiles_.contains(id))
        return;
    } else if (!confirmed && guard->notifications_) {
      guard->notifications_->reportFailure(change->scope);
    }
    guard->dispatchRead(id);
    guard->scheduleNext();
    if (guard->authorityAvailable_)
      emit guard->SnapshotChanged(guard->storage_.snapshot().revision);
  };
  if (!syncRequester_(schedule->binding, target, [guard, finish](EmailSyncOutcome result) {
        if (guard)
          QMetaObject::invokeMethod(guard, [finish, result = std::move(result)]() mutable {
            finish(std::move(result));
          }, Qt::QueuedConnection);
      }))
    finish({QStringLiteral("unavailable"), {}});
}

void EmailEngineService::setSyncConditions(SyncConditions conditions) {
  if (conditions_ == conditions)
    return;
  const bool resumed = conditions_.sleeping && !conditions.sleeping;
  if (resumed)
    deliveryCutoff_ = storage_.scheduleNowMs();
  conditions_ = conditions;
  if (resumed && authorityAvailable_)
    reconcileSnoozes(storage_.snapshot());
  else
    armSnoozes();
  armDeliveries();
  scheduleNext();
  if (!schedules_.isEmpty())
    emit SyncStatusChanged();
}

void EmailEngineService::reconcileSchedules() {
  if (!authorityAvailable_)
    return;
  const auto snapshot = storage_.snapshot();
  schedulesEnabled_ = snapshot.revision && !snapshot.quiesced &&
                      snapshot.preferences.backgroundEnabled;
  QMap<QString, SyncSchedule> next;
  deliveries_.clear();
  bool scheduled = false;
  for (const auto &profile : snapshot.profiles) {
    const auto &binding = profile.binding;
    if (!hasMailbox(profile) || !binding.backgroundEnabled)
      continue;
    scheduled |= profile.syncSettings.intervalMinutes != 0;
    if (schedulesEnabled_ && profile.queuedOutbox && supportsSubmission(binding.adapterKind)) {
      const auto item = storage_.nextScheduledSend(
          {binding.profileId, binding.bindingReceipt, binding.bindingGeneration});
      if (item.ok() && item.next)
        deliveries_.insert(binding.profileId, *item.next);
      // A failed read must not erase the login hint for a pending send.
      scheduled |= !item.ok() || item.next.has_value();
    }
    auto previous = schedules_.value(binding.profileId);
    if (previous.binding.bindingReceipt != binding.bindingReceipt ||
        previous.binding.bindingGeneration != binding.bindingGeneration ||
        previous.settings != profile.syncSettings)
      previous = {binding, profile.syncSettings, elapsedMs()};
    next.insert(binding.profileId, previous);
  }
  schedules_ = std::move(next);
  attemptedDeliveries_.removeIf([this](const auto &entry) {
    return deliveries_.value(entry.key()).scheduleId != entry.value();
  });
  if (notifications_)
    notifications_->reconcile(schedules_, schedulesEnabled_);
  reconcileSnoozes(snapshot);
  if (openRequest_) {
    const auto &scope = openRequest_->scope;
    const auto item = schedules_.constFind(scope.profileId);
    if (!schedulesEnabled_ || item == schedules_.cend() || !item->settings.notificationsEnabled ||
        item->binding.bindingReceipt != scope.bindingReceipt ||
        item->binding.bindingGeneration != scope.generation || openRequest_->expiry.hasExpired())
      openRequest_.reset();
  }
  if (snapshot.revision && !snapshot.quiesced &&
      !updateWakeHint(storage_.rootPath(), schedulesEnabled_ && scheduled))
    qWarning("Emaild could not update the background startup hint.");
  armDeliveries();
  scheduleNext();
  emit SyncStatusChanged();
}

void EmailEngineService::armSnoozes() {
  snoozeTimer_.stop();
  if (snoozeDeadline_ && authorityAvailable_ && !conditions_.sleeping) {
    // A relative timer alone would miss a forward adjustment of the clock.
    const auto delay = snoozeDeadline_ - storage_.scheduleNowMs();
    snoozeTimer_.start(int(std::clamp<qint64>(delay, 0, 60000)));
  }
}

void EmailEngineService::reconcileSnoozes(const EmailStorageSnapshot &snapshot) {
  snoozeTimer_.stop();
  if (!authorityAvailable_ || conditions_.sleeping)
    return;
  snoozeDeadline_ = 0;
  if (snapshot.quiesced)
    return;

  // Returning to the local Inbox never needs a network connection, a
  // provider worker or permission to check for mail in the background.
  const auto retry = storage_.scheduleNowMs() + 60000;
  if (!snapshot.revision)
    snoozeDeadline_ = retry;
  bool changed = false;
  QMap<QString, int> reminders;
  for (const auto &profile : snapshot.profiles) {
    if (!hasMailbox(profile))
      continue;
    const auto &binding = profile.binding;
    const auto result = storage_.reconcileSnoozes(
        {binding.profileId, binding.bindingReceipt, binding.bindingGeneration});
    const auto next = result.ok() ? result.nextUtcMs : retry;
    if (next && (!snoozeDeadline_ || next < snoozeDeadline_))
      snoozeDeadline_ = next;
    changed |= result.ok() && result.returned;
    if (result.ok() && result.reminders)
      reminders.insert(binding.profileId, result.reminders);
  }
  armSnoozes();
  if (notifications_ && !reminders.isEmpty())
    notifications_->remindReturned(reminders);
  if (changed)
    emit SnoozedChanged();
}

bool EmailEngineService::deliveryBusy(const QString &profileId) const {
  // Reads and mailbox operations occupy the same four coordinator slots.
  return pausing_.contains(profileId) || pendingSyncProfiles_.contains(profileId) ||
         activeReads_.contains(profileId) ||
         pendingSyncProfiles_.size() + activeReads_.size() >= 4 ||
         std::ranges::any_of(pendingTargets_, [&](const auto &target) {
           return target.check && target.check->deferredProfile == profileId;
         });
}

void EmailEngineService::armDeliveries() {
  deliveryTimer_.stop();
  if (!authorityAvailable_ || !schedulesEnabled_ || !syncRequester_ || conditions_.sleeping)
    return;
  const auto now = storage_.scheduleNowMs();
  std::optional<qint64> wake;
  for (auto it = deliveries_.cbegin(); it != deliveries_.cend(); ++it) {
    const auto job = pendingTargets_.value(it.key()).submission;
    if (job && job->scheduleId == it->scheduleId)
      continue;
    auto delay = std::max<qint64>(0, it->scheduledUtcMs - now);
    const bool attempted = attemptedDeliveries_.value(it.key()) == it->scheduleId;
    // A network transition re-arms this timer. While offline the only
    // deadline is the end of the original approval, even on a busy account.
    if (!delay && !conditions_.online && !attempted && it->scheduledUtcMs > deliveryCutoff_)
      delay = std::max<qint64>(0, it->scheduledUtcMs + 60000 - now);
    else if (!delay && (attempted || deliveryBusy(it.key())))
      delay = 1000;
    if (!wake || delay < *wake)
      wake = delay;
  }
  // Qt timers are relative. Re-read the wall clock after clock adjustments
  // and use the sleep notification to invalidate times missed on suspend.
  if (wake)
    deliveryTimer_.start(int(std::min<qint64>(*wake, 30000)));
}

void EmailEngineService::runScheduledSends() {
  if (!authorityAvailable_ || !schedulesEnabled_ || !syncRequester_ || conditions_.sleeping)
    return;
  const auto now = storage_.scheduleNowMs();
  bool changed = false;
  const auto due = deliveries_;
  for (auto it = due.cbegin(); it != due.cend(); ++it) {
    if (it->scheduledUtcMs > now || !schedules_.contains(it.key()))
      continue;
    const auto job = pendingTargets_.value(it.key()).submission;
    if (job && job->scheduleId == it->scheduleId)
      continue;

    const auto binding = schedules_.value(it.key()).binding;
    const auto &id = it.key();
    const bool missed = it->scheduledUtcMs <= deliveryCutoff_ || now - it->scheduledUtcMs >= 60000;
    if (!missed && attemptedDeliveries_.value(id) != it->scheduleId) {
      if (!conditions_.online)
        continue;
      if (auto check = pendingTargets_.value(id).check)
        check->yieldRequested = true;
      if (deliveryBusy(id))
        continue;
      // This is an explicitly approved send, independent of Inbox refresh.
      // The worker consumes this exact schedule in the submission transaction.
      MailboxTarget target{QStringLiteral("sent")};
      target.submission = OutboxOperation{it->outboxId, OutboxOperation::Action::Send, it->scheduleId};
      attemptedDeliveries_[id] = it->scheduleId;
      if (startSync(binding, target, {})) {
        emit OutboxChanged();
        continue;
      }
    }
    attemptedDeliveries_[id] = it->scheduleId;
    const auto held = storage_.holdScheduledSend(
        {id, binding.bindingReceipt, binding.bindingGeneration}, it->outboxId, it->scheduleId);
    if (held.ok() || held.error == StorageError::Conflict || held.error == StorageError::NotFound)
      changed = true;
  }
  if (changed) {
    reconcileSchedules();
    emit OutboxChanged();
  } else {
    armDeliveries();
  }
}

bool EmailEngineService::readBlocksChecks() const {
  // A submission uses a separate worker. Its queued read cannot use the
  // mailbox worker until that account is free, so let other accounts check.
  return !activeReads_.isEmpty() || std::ranges::any_of(queuedReads_, [&](const auto &read) {
    const auto job = pendingTargets_.constFind(read->scope.profileId);
    return job == pendingTargets_.cend() || !job->submission;
  });
}

bool EmailEngineService::canStartCheck(const QString &id) const {
  if (pausing_.contains(id) || hasCheck(id) || pendingSyncProfiles_.contains(id) ||
      readBlocksChecks() || pendingSyncProfiles_.size() >= 4)
    return false;
  // An automatic check can join the rotation after the active first
  // page. Long submissions have an independent worker pool.
  return std::all_of(pendingTargets_.cbegin(), pendingTargets_.cend(), [](const auto &target) {
    return target.submission || (target.check && target.check->ready);
  });
}

void EmailEngineService::scheduleNext() {
  syncTimer_.stop();
  for (const auto &id : queuedReads_.keys())
    dispatchRead(id);
  QList<EmailProfileBinding> stopped;
  waitingChecks_.removeIf([&](const WaitingCheck &job) {
    if (!job.target.background)
      return false;
    auto schedule = schedules_.find(job.binding.profileId);
    if (schedule != schedules_.end() && schedule->checking &&
        schedule->eligible(conditions_, schedulesEnabled_))
      return false;
    remember(job.binding.profileId, job.target, {QStringLiteral("cancelled"), {}});
    stopped.append(job.binding);
    if (schedule == schedules_.end())
      return true;
    schedule->checking = false;
    if (notifications_ && schedule->settings.notificationsEnabled && schedulesEnabled_ &&
        !job.target.check->arrivals.isEmpty())
      notifications_->post({job.binding.profileId, job.binding.bindingReceipt, job.binding.bindingGeneration},
                           job.target.check->arrivals, {}, {});
    return true;
  });
  for (const auto &binding : stopped)
    publishStatus(binding);
  if (!waitingChecks_.isEmpty())
    turnTimer_.start(0);
  // Condition changes must never cancel a foreground read, send or refresh.
  for (auto it = pendingTargets_.cbegin(); it != pendingTargets_.cend(); ++it) {
    if (!it->background)
      continue;
    auto item = schedules_.find(it.key());
    if (item == schedules_.end() || !item->checking ||
        !item->eligible(conditions_, schedulesEnabled_)) {
      if (item != schedules_.end())
        item->checking = false;
      if (syncCanceller_)
        syncCanceller_(it.key());
    }
  }
  if (!syncRequester_ || !authorityAvailable_)
    return;
  std::optional<qint64> due;
  for (const auto &item : std::as_const(schedules_)) {
    if (canStartCheck(item.binding.profileId) && item.eligible(conditions_, schedulesEnabled_) &&
        (!due || item.dueAt(conditions_) < *due))
      due = item.dueAt(conditions_);
  }
  if (due)
    syncTimer_.start(int(std::max<qint64>(0, *due - elapsedMs())));
}

void EmailEngineService::runScheduledSync() {
  if (!authorityAvailable_ || !schedulesEnabled_ || !syncRequester_)
    return;
  const auto now = elapsedMs();
  auto pick = schedules_.end();
  for (auto it = schedules_.begin(); it != schedules_.end(); ++it) {
    if (canStartCheck(it.key()) && it->eligible(conditions_, schedulesEnabled_) && it->dueAt(conditions_) <= now &&
        (pick == schedules_.end() || it->dueAt(conditions_) < pick->dueAt(conditions_)))
      pick = it;
  }
  if (pick == schedules_.end()) {
    scheduleNext();
    return;
  }
  pick->checking = true;
  MailboxTarget target;
  target.background = true;
  target.previewNewest = notifications_ && notifications_->available() &&
                         pick->settings.notificationsEnabled && pick->settings.preview == u"message";
  if (!startSync(pick->binding, target, {})) {
    pick->complete(now, 0, 0, u"sync-worker-unavailable");
    scheduleNext();
  }
  emit SyncStatusChanged();
}

QVariantMap EmailEngineService::GetSyncStatus() {
  if (!admitApplicationAccess())
    return {};
  QVariantMap profiles;
  for (const auto &item : std::as_const(schedules_)) {
    profiles.insert(item.binding.profileId, QVariantMap{
        {QStringLiteral("bindingReceipt"), item.binding.bindingReceipt},
        {QStringLiteral("generation"), item.binding.bindingGeneration},
        {QStringLiteral("syncInterval"), uint(item.settings.intervalMinutes)},
        {QStringLiteral("allowMetered"), item.settings.allowMetered},
        {QStringLiteral("pauseOnBattery"), item.settings.pauseOnBattery},
        {QStringLiteral("backgroundState"), item.state(conditions_, schedulesEnabled_)},
        {QStringLiteral("lastSyncUtcMs"), item.lastSyncUtcMs},
        {QStringLiteral("newMessages"), uint(item.newMessages)},
    });
  }
  return profiles;
}

QVariantMap EmailEngineService::GetInboxPreferences() {
  watchApplication();
  auto profiles = GetSyncStatus();
  for (auto it = profiles.begin(); it != profiles.end(); ++it) {
    const auto settings = schedules_.value(it.key()).settings;
    auto row = it.value().toMap();
    row.insert(QStringLiteral("notificationsEnabled"), settings.notificationsEnabled);
    row.insert(QStringLiteral("notificationPreview"), settings.preview);
    row.insert(QStringLiteral("notificationsAvailable"), notifications_ && notifications_->available());
    if (openRequest_ && openRequest_->scope.profileId == it.key() && !openRequest_->expiry.hasExpired() &&
        (openRequest_->owner.isEmpty() || openRequest_->owner == message().service())) {
      // Parallel status reads may supersede each other in the same window.
      // A reopened application must never inherit a previous window's click.
      openRequest_->owner = message().service();
      row.insert(QStringLiteral("openRequest"),
                 QStringList{openRequest_->id, openRequest_->folder, openRequest_->message});
    }
    it.value() = row;
  }
  return profiles;
}

qulonglong EmailEngineService::SetSyncSettings(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    uint intervalMinutes, bool allowMetered, bool pauseOnBattery) {
  // Keep the original schedule-only API from changing notification consent.
  const auto previous = schedules_.value(profileId).settings;
  return SetInboxPreferences(profileId, bindingReceipt, generation, intervalMinutes,
                             allowMetered, pauseOnBattery,
                             intervalMinutes && previous.notificationsEnabled,
                             intervalMinutes ? previous.preview : QStringLiteral("count"));
}

qulonglong EmailEngineService::SetInboxPreferences(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    uint intervalMinutes, bool allowMetered, bool pauseOnBattery, bool notificationsEnabled,
    const QString &preview) {
  if (!admitApplicationAccess())
    return 0;
  const auto binding = profileBinding(profileId, true);
  if (!binding || !binding->backgroundEnabled || binding->bindingReceipt != bindingReceipt ||
      binding->bindingGeneration != generation || intervalMinutes > 60) {
    fail(emailError(u"ProfileUnavailable"), QStringLiteral("Background access is unavailable."));
    return 0;
  }
  if (intervalMinutes && !updateWakeHint(storage_.rootPath(), true)) {
    fail(emailError(u"StorageFailure"), QStringLiteral("Cannot enable background startup."));
    return 0;
  }
  const auto result = storage_.setSyncSettings({profileId, bindingReceipt, generation},
                                              {int(intervalMinutes), allowMetered, pauseOnBattery,
                                               notificationsEnabled, preview});
  if (!result.ok()) {
    reconcileSchedules();
    fail(errorName(result.error), QStringLiteral("Automatic refresh settings could not be saved."));
    return 0;
  }
  emit SnapshotChanged(result.revision);
  return result.revision;
}

QVariantMap EmailEngineService::GetSnapshot() {
  const auto snapshot = storage_.snapshot();
  if (snapshot.revision == 0) {
    fail(emailError(u"StorageUnavailable"),
         QStringLiteral("Email storage is unavailable."));
    return {};
  }
  return projectSnapshot(snapshot);
}

QVariantMap EmailEngineService::GetMailbox(const QString &profileId,
                                           const QString &folderId,
                                           const uint limit) {
  return legacyPage(GetMailboxPage(profileId, folderId, 0, {}, limit));
}

QVariantMap EmailEngineService::GetMailboxPage(
    const QString &profileId, const QString &folderId, qlonglong beforeUtcMs,
    const QString &beforeMessageId, uint limit) {
  if (!admitApplicationAccess())
    return {};
  if (!EmailStorage::validOpaqueId(profileId) ||
      (!folderId.isEmpty() && !EmailStorage::validOpaqueId(folderId)) ||
      !validPage(beforeUtcMs, beforeMessageId, limit)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The mailbox request is outside its bounds."));
    return {};
  }
  const auto binding = profileBinding(profileId, true);
  if (!binding) {
    fail(emailError(u"NotFound"),
         QStringLiteral("The requested mail profile is unavailable."));
    return {};
  }
  return projectMailbox(*binding, folderId, limit, beforeUtcMs, beforeMessageId);
}

QVariantMap EmailEngineService::GetUnifiedInbox(const uint limit) {
  return legacyPage(GetUnifiedPage(QStringLiteral("inbox"), 0, {}, limit));
}

QVariantMap EmailEngineService::GetUnifiedPage(
    const QString &role, qlonglong beforeUtcMs, const QString &beforeMessageId,
    uint limit) {
  if (!admitApplicationAccess())
    return {};
  // Snoozed is local only. Never admit it as a provider sync target.
  const bool snoozed = role == u"snoozed";
  if ((!snoozed && !unifiedRole(role)) || !validPage(beforeUtcMs, beforeMessageId, limit)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The combined mailbox request is outside its bounds."));
    return {};
  }

  QVector<QVariantMap> merged;
  bool degraded = false;
  QVariantMap olderProfiles;
  QVariantMap inboxUnread;
  QMap<QString, ProfileScope> scopes;
  QVariantMap filingFolders;
  QString firstError;
  const auto snapshot = storage_.snapshot();
  if (snapshot.quiesced || !snapshot.revision) {
    fail(emailError(u"ProfileUnavailable"), QStringLiteral("Mail is unavailable."));
    return {};
  }
  for (const auto &profile : snapshot.profiles) {
    if (!hasMailbox(profile))
      continue;
    const auto folders = storage_.queryImapFolders(
        profile.binding.profileId, profile.binding.bindingReceipt,
        profile.binding.bindingGeneration, true);
    if (!folders.ok()) {
      degraded = true;
      if (firstError.isEmpty())
        firstError = QStringLiteral("local-mailbox-unavailable");
      continue;
    }
    filingFolders.insert(profile.binding.profileId, organizationFolders(profile.binding, folders.folders));
    if (profile.conversationView && (role == u"inbox" || role == u"sent"))
      scopes.insert(profile.binding.profileId, {profile.binding.profileId,
                    profile.binding.bindingReceipt, profile.binding.bindingGeneration});
    QHash<QString, QString> names;
    // The next batch from a busy folder can sort ahead of mail already
    // displayed from a quieter folder. Report the earliest affected page.
    qint64 resumeDate = -1;
    for (const auto &folder : folders.folders) {
      // A combined page is filtered and paginated. Take each account badge
      // from its real Inbox, regardless of which rows fit on this page.
      if (folder.folder.specialUse == u"inbox" && folder.folder.unreadMessages)
        inboxUnread.insert(profile.binding.profileId,
                           QVariant::fromValue<qulonglong>(*folder.folder.unreadMessages));
      if (folder.matchesRole(snoozed ? QStringView(u"inbox") : QStringView(role))) {
        names.insert(folder.folder.folderId, displayName(folder));
        if (!snoozed && folder.canFetchOlder())
          resumeDate = std::max(resumeDate, folder.oldestHeaderUtcMs.value_or(
              std::numeric_limits<qint64>::max()));
      }
    }
    if (names.isEmpty())
      continue;
    const bool nativeIds = !EmailCredentialLease::mailApiEndpoint(
        profile.binding.adapterKind).protocol.isEmpty();
    const auto messages = storage_.queryImapMessages(
        profile.binding.profileId, profile.binding.bindingReceipt,
        profile.binding.bindingGeneration, {}, static_cast<qsizetype>(limit) + 1,
        beforeUtcMs, beforeMessageId, role, nativeIds);
    if (!messages.ok()) {
      degraded = true;
      if (firstError.isEmpty())
        firstError = QStringLiteral("local-mailbox-unavailable");
      continue;
    }
    if (resumeDate >= 0)
      olderProfiles.insert(profile.binding.profileId, QVariant::fromValue(resumeDate));
    for (const auto &message : messages.messages) {
      if (!names.contains(message.sourceFolderId))
        continue;
      auto projected = messageMap(profile.binding.profileId, message.sourceFolderId, message);
      projected.insert(QStringLiteral("accountName"), profile.binding.displayName);
      projected.insert(QStringLiteral("folderName"), names.value(message.sourceFolderId));
      if (snoozed)
        projected.insert(QStringLiteral("snoozedUntilUtcMs"), message.snoozedUntilUtcMs);
      merged.push_back(std::move(projected));
    }
    trimMergedPage(merged, limit);
  }
  const auto hasMore = merged.size() > static_cast<qsizetype>(limit);
  if (hasMore)
    merged.resize(static_cast<qsizetype>(limit));
  QVariantList messages;
  messages.reserve(merged.size());
  for (auto &message : merged)
    messages.push_back(std::move(message));
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("state"), degraded ? QStringLiteral("degraded")
                                           : QStringLiteral("ready")},
      {QStringLiteral("errorCode"), firstError},
      {QStringLiteral("messages"), messages},
      {QStringLiteral("conversations"), conversationRows(storage_, messages, scopes)},
      {QStringLiteral("hasMore"), hasMore},
      {QStringLiteral("canFetchOlder"), !olderProfiles.isEmpty()},
      {QStringLiteral("olderProfiles"), olderProfiles},
      {QStringLiteral("inboxUnread"), inboxUnread},
      {QStringLiteral("filingFolders"), filingFolders},
  };
}

QVariantMap EmailEngineService::ListSearchFolders(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation) {
  using namespace Qt::StringLiterals;
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.searchFolders({profileId, bindingReceipt, generation});
  if (!result.ok()) {
    fail(errorName(result.error), tr("Search folders are unavailable."));
    return {};
  }
  QVariantList folders;
  for (const auto &entry : result.folders) {
    if (entry.folder.selectable)
      folders.append(QVariantMap{{u"folderId"_s, entry.folder.folderId}, {u"name"_s, displayName(entry)}});
  }
  return {{u"version"_s, emailInterfaceVersion}, {u"profileId"_s, profileId}, {u"folders"_s, folders}};
}

bool EmailEngineService::SetVisibleMessage(const QString &profileId, const QString &bindingReceipt,
                                            qulonglong generation, const QString &folderId,
                                            const QString &messageId) {
  watchApplication();
  if (!admitApplicationAccess())
    return false;
  if (profileId.isEmpty() && bindingReceipt.isEmpty() && !generation &&
      folderId.isEmpty() && messageId.isEmpty()) {
    storage_.clearVisibleMessage();
    visibleOwner_.clear();
    return true;
  }
  const ProfileScope scope{profileId, bindingReceipt, generation};
  if (!storage_.setVisibleMessage(scope, folderId, messageId)) {
    visibleOwner_.clear();
    return false;
  }
  visibleOwner_ = message().service();
  if (notifications_)
    notifications_->refresh(scope);
  return true;
}

QVariantMap EmailEngineService::GetMailboxOptions(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation) {
  if (!admitApplicationAccess())
    return {};
  const auto options = storage_.mailboxOptions({profileId, bindingReceipt, generation});
  if (!options) {
    fail(emailError(u"ProfileUnavailable"), tr("Mailbox options are unavailable."));
    return {};
  }
  return *options;
}

QVariantMap EmailEngineService::SetMailboxOptions(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    qulonglong revision, const QVariantMap &options) {
  using namespace Qt::StringLiterals;
  if (!admitApplicationAccess())
    return {};
  const auto invalid = [this] {
    fail(emailError(u"InvalidRequest"), tr("Check the folder changes."));
    return QVariantMap{};
  };
  const auto folders = options.value(u"folders"_s);
  if (folders.metaType().id() != QMetaType::QVariantList &&
      (folders.metaType() != QMetaType::fromType<QDBusArgument>() ||
       folders.value<QDBusArgument>().currentSignature() != u"av"))
    return invalid();
  auto rows = qdbus_cast<QVariantList>(folders);
  if (rows.size() > maximumImapFolders)
    return invalid();
  for (auto &row : rows) {
    if (row.metaType().id() != QMetaType::QVariantMap &&
        (row.metaType() != QMetaType::fromType<QDBusArgument>() ||
         row.value<QDBusArgument>().currentSignature() != u"a{sv}"))
      return invalid();
    row = qdbus_cast<QVariantMap>(row);
  }
  auto changes = options;
  changes.insert(u"folders"_s, rows);
  const ProfileScope scope{profileId, bindingReceipt, generation};
  const auto result = storage_.setMailboxOptions(scope, revision, changes);
  if (!result.ok()) {
    fail(errorName(result.error), tr("Could not save mailbox options."));
    return {};
  }
  if (notifications_)
    notifications_->refresh(scope);
  return GetMailboxOptions(profileId, bindingReceipt, generation);
}

QVariantMap EmailEngineService::ListSmartMailboxes() {
  if (!admitApplicationAccess())
    return {};
  const auto rows = storage_.smartMailboxes();
  if (!rows) {
    fail(emailError(u"StorageUnavailable"), tr("Could not load Smart Mailboxes."));
    return {};
  }
  return {{QStringLiteral("mailboxes"), *rows}};
}

QVariantMap EmailEngineService::SaveSmartMailbox(const QString &id, qulonglong revision,
                                                  const QString &name, const QVariantMap &query) {
  using namespace Qt::StringLiterals;
  if (!admitApplicationAccess())
    return {};
  const auto parsed = MailSearch::parse(query);
  if (!parsed || (revision == 0) != id.isEmpty()) {
    fail(emailError(u"InvalidRequest"), tr("Check the Smart Mailbox filters."));
    return {};
  }
  const auto folder = parsed->fields.value(u"folderId"_s).toString();
  if (!folder.isEmpty()) {
    const auto profile = parsed->fields.value(u"profileId"_s).toString();
    const auto accounts = storage_.activeSearchProfiles();
    bool available = false;
    if (accounts) {
      for (const auto &entry : *accounts) {
        if (entry.profileId != profile || !supportsMailbox(entry))
          continue;
        const auto result = storage_.searchFolders({profile, entry.bindingReceipt, entry.bindingGeneration});
        available = result.ok() && std::ranges::any_of(result.folders, [&](const auto &item) {
          return item.folder.folderId == folder && item.folder.selectable;
        });
      }
    }
    if (!available) {
      fail(emailError(u"ProfileUnavailable"), tr("Choose an available folder."));
      return {};
    }
  }
  const auto savedId = id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id;
  const auto result = storage_.saveSmartMailbox(savedId, revision, name, parsed->fields);
  if (!result.ok()) {
    const auto error = result.detail == u"duplicate-mailbox-name" ? emailError(u"DuplicateMailboxName")
        : result.detail == u"mailbox-limit" ? emailError(u"MailboxLimit")
        : result.error == StorageError::Conflict ? emailError(u"Conflict") : errorName(result.error);
    fail(error, tr("Could not save this Smart Mailbox."));
    return {};
  }
  auto list = ListSmartMailboxes();
  if (!list.isEmpty())
    list.insert(u"savedId"_s, savedId);
  return list;
}

QVariantMap EmailEngineService::DeleteSmartMailbox(const QString &id, qulonglong revision) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.deleteSmartMailbox(id, revision);
  if (!result.ok()) {
    fail(result.error == StorageError::Conflict ? emailError(u"Conflict") : errorName(result.error),
         tr("Could not delete this Smart Mailbox."));
    return {};
  }
  return ListSmartMailboxes();
}

QVariantMap EmailEngineService::SearchMessages(
    const QVariantMap &query, qlonglong beforeUtcMs, const QString &beforeMessageId, uint limit) {
  using namespace Qt::StringLiterals;
  watchApplication();
  if (!admitApplicationAccess())
    return {};
  const auto parsed = MailSearch::parse(query);
  if (!parsed || !validPage(beforeUtcMs, beforeMessageId, limit)) {
    fail(emailError(u"InvalidRequest"), tr("Check the search terms, dates and page."));
    return {};
  }
  const auto &fields = parsed->fields;
  const auto profileId = fields.value(u"profileId"_s).toString();
  const MessageSearch search{
      .text = fields.value(u"text"_s).toString(),
      .exclude = fields.value(u"exclude"_s).toString(),
      .sender = fields.value(u"sender"_s).toString(),
      .recipient = fields.value(u"recipient"_s).toString(),
      .subject = fields.value(u"subject"_s).toString(),
      .folderId = fields.value(u"folderId"_s).toString(),
      .fromUtcMs = parsed->fromUtcMs,
      .untilUtcMs = parsed->untilUtcMs,
      .unread = fields.value(u"unread"_s).toBool(),
      .starred = fields.value(u"starred"_s).toBool(),
      .attachments = fields.value(u"attachments"_s).toBool(),
      .includeBody = fields.value(u"includeBody"_s).toBool(),
  };
  auto profiles = storage_.activeSearchProfiles();
  if (profiles) {
    profiles->removeIf([&](const auto &binding) {
      return !supportsMailbox(binding) || (!profileId.isEmpty() && binding.profileId != profileId);
    });
  }
  if (!profiles || profiles->isEmpty()) {
    fail(emailError(u"ProfileUnavailable"), tr("No active mail account is available."));
    return {};
  }

  // The single verified application has one result list. A replacement
  // interrupts the previous scan and drops any queued work immediately.
  cancelSearch();
  setDelayedReply(true);
  search_ = std::make_shared<SearchRequest>(connection(), message());
  searchPool_.start([this, request = search_, profiles = std::move(*profiles),
                     search, beforeUtcMs, beforeMessageId, limit] {
    const auto cancelled = [&] { return request->cancelled.load(); };
    QVector<QVariantMap> merged;
    QVariantMap filing;
    bool degraded = false;
    int completed = 0;
    for (const auto &binding : profiles) {
      if (cancelled())
        return;
      const auto &id = binding.profileId;
      const auto result = storage_.searchMessages(
          {id, binding.bindingReceipt, binding.bindingGeneration}, search,
          qsizetype(limit) + 1, beforeUtcMs, beforeMessageId, cancelled);
      if (!result.ok()) {
        degraded = true;
        continue;
      }
      ++completed;
      if (result.hits.isEmpty())
        continue;
      QHash<QString, QString> names;
      for (const auto &entry : result.folders)
        names.insert(entry.folder.folderId, displayName(entry));
      filing.insert(id, organizationFolders(binding, result.folders));
      for (const auto &hit : result.hits) {
        const auto &folder = hit.message.sourceFolderId;
        auto row = messageMap(id, folder, hit.message);
        row.insert(u"accountName"_s, binding.displayName);
        row.insert(u"folderName"_s, names.value(folder));
        row.insert(u"searchSnippet"_s, hit.snippet);
        row.insert(u"hasAttachments"_s, hit.hasAttachments);
        merged.push_back(std::move(row));
      }
      trimMergedPage(merged, limit);
    }
    if (cancelled())
      return;
    const bool more = merged.size() > qsizetype(limit);
    if (more)
      merged.removeLast();
    QVariantList messages;
    QVariantMap destinations;
    for (auto &row : merged) {
      const auto id = row.value(u"profileId"_s).toString();
      destinations.insert(id, filing.value(id));
      messages.push_back(std::move(row));
    }
    QVariantMap page{{u"version"_s, emailInterfaceVersion},
                     {u"state"_s, degraded ? u"degraded"_s : u"ready"_s},
                     {u"errorCode"_s, degraded ? u"local-mailbox-unavailable"_s : QString{}},
                     {u"messages"_s, messages}, {u"hasMore"_s, more},
                     {u"filingFolders"_s, destinations}};
    QMetaObject::invokeMethod(this, [this, request, page = std::move(page), completed,
                                     profiles = std::move(profiles)] {
      if (request != search_)
        return;
      search_.reset();
      const auto current = storage_.activeSearchProfiles();
      const bool valid = current && std::ranges::all_of(profiles, [&](const auto &previous) {
        return std::ranges::any_of(*current, [&](const auto &binding) {
          return previous.profileId == binding.profileId &&
                 previous.bindingReceipt == binding.bindingReceipt &&
                 previous.bindingGeneration == binding.bindingGeneration;
        });
      });
      if (!completed || !valid || !authorityAvailable_ ||
          !verifiedApplication(request->bus, request->call.service())) {
        request->bus.send(request->call.createErrorReply(
            emailError(u"ProfileUnavailable"), tr("Mail search is unavailable. Check account access.")));
        return;
      }
      request->bus.send(request->call.createReply(QVariant(page)));
    }, Qt::QueuedConnection);
  });
  return {};
}

QVariantMap EmailEngineService::RequestSync(const QString &requestId,
                                            const QString &profileId,
                                            const QString &bindingReceipt,
                                            const qulonglong bindingGeneration) {
  return RequestFolderSync(requestId, profileId, bindingReceipt, bindingGeneration,
                           QStringLiteral("inbox"), false);
}

QVariantMap EmailEngineService::GetRecipientHistory(
    const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.readRecipientHistory({profileId, bindingReceipt, bindingGeneration});
  if (!result.ok()) {
    fail(errorName(result.error), QStringLiteral("Recent recipients are unavailable."));
    return {};
  }
  return {{QStringLiteral("version"), 1u}, {QStringLiteral("profileId"), profileId},
          {QStringLiteral("enabled"), result.enabled}, {QStringLiteral("recipients"), result.recipients}};
}

QVariantMap EmailEngineService::UpdateRecipientHistory(
    const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration,
    const QString &action, const QString &address) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.updateRecipientHistory(
      {profileId, bindingReceipt, bindingGeneration}, action, address);
  if (!result.ok()) {
    fail(errorName(result.error), QStringLiteral("Cannot update recent recipients."));
    return {};
  }
  return GetRecipientHistory(profileId, bindingReceipt, bindingGeneration);
}

QVariantMap EmailEngineService::ListTemplates(
    const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.listTemplates({profileId, bindingReceipt, bindingGeneration});
  if (!result.ok()) {
    fail(templateErrorName(result), QStringLiteral("Local templates are unavailable."));
    return {};
  }
  QVariantList items;
  items.reserve(result.templates.size());
  for (const auto &item : result.templates) {
    items.append(QVariantMap{{QStringLiteral("templateId"), item.id},
                             {QStringLiteral("revision"), item.revision},
                             {QStringLiteral("name"), item.name},
                             {QStringLiteral("subject"), item.subject},
                             {QStringLiteral("plainBody"), item.plainBody}});
  }
  return {{QStringLiteral("version"), 1u}, {QStringLiteral("profileId"), profileId},
          {QStringLiteral("templates"), items}};
}

QVariantMap EmailEngineService::SaveTemplate(
    const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration,
    const QVariantMap &entry) {
  if (!admitApplicationAccess())
    return {};
  const auto id = entry.value(QStringLiteral("templateId"));
  const auto revision = entry.value(QStringLiteral("revision"));
  const auto name = entry.value(QStringLiteral("name"));
  const auto subject = entry.value(QStringLiteral("subject"));
  const auto body = entry.value(QStringLiteral("plainBody"));
  if (entry.size() != 5 || id.metaType().id() != QMetaType::QString ||
      revision.metaType().id() != QMetaType::ULongLong ||
      name.metaType().id() != QMetaType::QString ||
      subject.metaType().id() != QMetaType::QString ||
      body.metaType().id() != QMetaType::QString) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("Invalid template fields."));
    return {};
  }
  const auto result = storage_.saveTemplate(
      {profileId, bindingReceipt, bindingGeneration},
      {id.toString(), revision.toULongLong(), name.toString(), subject.toString(), body.toString()});
  if (!result.ok()) {
    fail(templateErrorName(result), QStringLiteral("Cannot save this template."));
    return {};
  }
  return ListTemplates(profileId, bindingReceipt, bindingGeneration);
}

QVariantMap EmailEngineService::DeleteTemplate(
    const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration,
    const QString &templateId, qulonglong revision) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.deleteTemplate(
      {profileId, bindingReceipt, bindingGeneration}, templateId, revision);
  if (!result.ok()) {
    fail(templateErrorName(result), QStringLiteral("Cannot delete this template."));
    return {};
  }
  return ListTemplates(profileId, bindingReceipt, bindingGeneration);
}

// The public account snapshot never carries the provider's address book.
// Only the verified editor can read identities for the exact active grant.
QVariantMap EmailEngineService::GetIdentities(const QString &profileId,
                                               const QString &bindingReceipt,
                                               qulonglong bindingGeneration) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.readIdentities({profileId, bindingReceipt, bindingGeneration});
  if (!result.ok()) {
    fail(errorName(result.error), QStringLiteral("Sending identities are unavailable."));
    return {};
  }
  QVariantList identities;
  for (const auto &entry : result.identities) {
    QVariantMap row{{QStringLiteral("id"), entry.id},
                    {QStringLiteral("address"), entry.address},
                    {QStringLiteral("name"), entry.name},
                    {QStringLiteral("preferred"), entry.preferred}};
    const auto signature = result.signatures.constFind(entry.id);
    if (signature != result.signatures.cend())
      row.insert(QStringLiteral("signature"), *signature);
    identities.append(std::move(row));
  }
  return {{QStringLiteral("version"), 1u}, {QStringLiteral("profileId"), profileId},
          {QStringLiteral("available"), result.available},
          {QStringLiteral("defaultId"), result.defaultId},
          {QStringLiteral("identities"), identities}};
}

QVariantMap EmailEngineService::SetDefaultIdentity(const QString &profileId,
                                                    const QString &bindingReceipt,
                                                    qulonglong bindingGeneration,
                                                    const QString &identityId) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.setDefaultIdentity(
      {profileId, bindingReceipt, bindingGeneration}, identityId);
  if (!result.ok()) {
    fail(errorName(result.error), QStringLiteral("The selected sending identity is unavailable."));
    return {};
  }
  return GetIdentities(profileId, bindingReceipt, bindingGeneration);
}

QVariantMap EmailEngineService::SetSignature(
    const QString &profileId, const QString &bindingReceipt,
    qulonglong bindingGeneration, const QString &identityId,
    const QVariantMap &signature) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.setSignature(
      {profileId, bindingReceipt, bindingGeneration}, identityId, signature);
  if (!result.ok()) {
    fail(errorName(result.error), QStringLiteral("Cannot save the signature for this address."));
    return {};
  }
  return GetIdentities(profileId, bindingReceipt, bindingGeneration);
}

bool EmailEngineService::SetSnooze(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    const QString &folderId, const QString &messageId, qlonglong expectedUntilUtcMs,
    qlonglong untilUtcMs) {
  if (!admitApplicationAccess())
    return false;
  const ProfileScope scope{profileId, bindingReceipt, generation};
  const auto result = storage_.setSnooze(scope, folderId, messageId, expectedUntilUtcMs, untilUtcMs);
  if (!result.ok()) {
    fail(errorName(result.error), QStringLiteral("Check the message and its current snooze time."));
    return false;
  }
  if (auto check = pendingTargets_.value(profileId).check)
    check->yieldRequested = true;
  if (untilUtcMs && notifications_)
    notifications_->refresh(scope, {messageId});
  reconcileSnoozes(storage_.snapshot());
  emit SnoozedChanged();
  return true;
}

bool EmailEngineService::SetInboxFolder(
    const QString &profileId, const QString &bindingReceipt,
    qulonglong bindingGeneration, const QString &folderId, bool included) {
  if (!admitApplicationAccess())
    return false;
  const auto binding = profileBinding(profileId, true);
  if (!binding || binding->bindingReceipt != bindingReceipt ||
      binding->bindingGeneration != bindingGeneration ||
      !EmailStorage::validOpaqueId(folderId)) {
    fail(emailError(u"ProfileUnavailable"), QStringLiteral("The mailbox is unavailable."));
    return false;
  }
  const auto result = storage_.setInboxFolder(profileId, bindingReceipt,
                                              bindingGeneration, folderId, included);
  if (!result.ok()) {
    fail(errorName(result.error), QStringLiteral("This folder cannot be included."));
    return false;
  }
  emit SnapshotChanged(storage_.snapshot().revision);
  return true;
}

void EmailEngineService::watchApplication() {
  // Subscribe before checking ownership so an exit during admission cannot
  // leave a foreground-only job running without the application.
  if (calledFromDBus() && applicationWatcher_.watchedServices().isEmpty()) {
    applicationWatcher_.setConnection(connection());
    applicationWatcher_.addWatchedService(QStringLiteral("org.hyprshelld.EmailApp1"));
  }
}

QVariantMap EmailEngineService::SetMessageFlags(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    const QString &folderId, const QStringList &messageIds, const QString &action) {
  if (!admitApplicationAccess())
    return {};
  const auto change = MessageFlagChange::parse(action);
  if (!change || !EmailStorage::validOpaqueId(folderId) || messageIds.isEmpty() ||
      messageIds.size() > maximumFlagTargets ||
      !std::ranges::all_of(messageIds, [](const auto &id) { return EmailStorage::validOpaqueId(id); }) ||
      QSet<QString>(messageIds.begin(), messageIds.end()).size() != messageIds.size()) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("Invalid message selection or action."));
    return {};
  }
  MailboxTarget target{folderId};
  target.flags = FlagOperation{*change, messageIds};
  return requestChange({profileId, bindingReceipt, generation}, std::move(target));
}

QVariantMap EmailEngineService::OrganizeMessages(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    const QString &folderId, const QStringList &messageIds, const QString &action,
    const QString &destinationId, const QString &undoToken) {
  if (!admitApplicationAccess())
    return {};
  const bool undo = action == u"undo";
  if (!Organization::validAction(action) || !EmailStorage::validOpaqueId(folderId) ||
      messageIds.isEmpty() || messageIds.size() > Organization::groupLimit ||
      !std::ranges::all_of(messageIds, [](const auto &id) { return EmailStorage::validOpaqueId(id); }) ||
      QSet<QString>(messageIds.begin(), messageIds.end()).size() != messageIds.size() ||
      (action == u"move" ? !EmailStorage::validOpaqueId(destinationId) : !destinationId.isEmpty()) ||
      destinationId == folderId || (undo ? !EmailStorage::validOpaqueId(undoToken) : !undoToken.isEmpty())) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("Invalid message organization request."));
    return {};
  }
  MailboxTarget target{folderId};
  OrganizationOperation operation{action, messageIds, destinationId};
  if (undo) {
    // Undo is a one-use receipt from this application and account. The
    // caller cannot supply a new destination, UID or set of prior labels.
    const auto match = std::ranges::find_if(undoGroups_, [&](const auto &group) {
      return group.token == undoToken && group.owner == message().service() &&
             group.scope.profileId == profileId && group.scope.bindingReceipt == bindingReceipt &&
             group.scope.generation == generation;
    });
    if (match == undoGroups_.end() || match->moves.size() != messageIds.size() ||
        !std::ranges::all_of(match->moves, [&](const auto &move) {
          return move.from.folderId == folderId && messageIds.contains(move.from.messageId);
        })) {
      fail(emailError(u"InvalidRequest"), QStringLiteral("The undo information has changed."));
      return {};
    }
    operation.inverse = match->moves;
    undoGroups_.erase(match);
  }
  target.organization = std::move(operation);
  return requestChange({profileId, bindingReceipt, generation}, std::move(target));
}

QString EmailEngineService::rememberMoves(const QString &owner, const ProfileScope &scope,
                                         const QVector<MovedMessage> &moves) {
  if (moves.isEmpty())
    return {};
  qsizetype count = moves.size();
  for (const auto &group : std::as_const(undoGroups_))
    count += group.moves.size();
  while (count > Organization::selectionLimit && !undoGroups_.isEmpty())
    count -= undoGroups_.takeFirst().moves.size();
  const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
  undoGroups_.append({owner, scope, token, moves});
  return token;
}

std::shared_ptr<CheckControl> EmailEngineService::yieldingCheck(const QString &id) const {
  if (pendingSyncProfiles_.contains(id))
    return pendingTargets_.value(id).check;
  // Three long uploads can leave a catch-up holding the fourth slot.
  // Give that slot to the waiting action at the next page boundary.
  if (pendingSyncProfiles_.size() + activeReads_.size() >= 4)
    for (const auto &target : pendingTargets_)
      if (target.check)
        return target.check;
  return {};
}

bool EmailEngineService::foregroundAvailable(const QString &id) const {
  if (hasCheck(id, true) || activeReads_.contains(id))
    return false;
  if (!deliveryBusy(id))
    return true;
  const auto check = yieldingCheck(id);
  return check && check->ready && !check->dropped && !check->deferred;
}

void EmailEngineService::afterPage(const QString &id, std::function<void()> start) {
  if (const auto check = yieldingCheck(id)) {
    check->deferredProfile = id;
    check->deferred = std::move(start);
    check->yieldRequested = true;
  } else {
    start();
  }
}

QVariantMap EmailEngineService::requestChange(const ProfileScope &scope, MailboxTarget target) {
  const auto &[profileId, bindingReceipt, generation] = scope;
  const auto binding = profileBinding(profileId, true);
  if (!binding || binding->bindingReceipt != bindingReceipt ||
      binding->bindingGeneration != generation || !syncRequester_ ||
      !foregroundAvailable(profileId)) {
    fail(emailError(u"ProfileUnavailable"), QStringLiteral("This mail account is unavailable or busy."));
    return {};
  }

  watchApplication();
  const auto bus = connection();
  const auto call = message();
  setDelayedReply(true);
  QPointer<EmailEngineService> guard(this);
  auto finish = [guard, bus, call, binding = *binding, target](EmailSyncOutcome result) {
    if (!guard || !guard->syncing(binding) ||
        guard->pendingTargets_.value(binding.profileId) != target)
      return;
    const auto &id = binding.profileId;
    guard->pendingSyncProfiles_.remove(id);
    guard->pendingTargets_.remove(id);
    guard->foregroundOwners_.remove(id);
    guard->dispatchRead(id);
    guard->scheduleNext();
    const auto current = guard->profileBinding(id, true);
    const bool active = guard->authorityAvailable_ && current &&
        current->bindingReceipt == binding.bindingReceipt &&
        current->bindingGeneration == binding.bindingGeneration;
    // A report may reach the server even if the requesting window closes.
    // Withdraw its preview independently of permission to return private IDs.
    if (active && target.organization && target.organization->action == u"junk") {
      const bool uncertain = result.state == u"uncertain" || result.state == u"cancelled";
      const auto &hidden = uncertain ? target.organization->ids : result.confirmedMessages;
      if (guard->openRequest_ && guard->openRequest_->scope.profileId == id &&
          hidden.contains(guard->openRequest_->message))
        guard->openRequest_.reset();
      if (guard->notifications_)
        guard->notifications_->refresh({id, binding.bindingReceipt, binding.bindingGeneration}, hidden);
    }
    if (!active || !guard->verifiedApplication(bus, call.service())) {
      bus.send(call.createErrorReply(emailError(u"ProfileUnavailable"),
                                     QStringLiteral("Mail access changed. Sync the folder again.")));
      return;
    }
    // Only the requesting peer receives message IDs. The application
    // refreshes the local page once after all selected groups finish.
    QVariantMap reply{{QStringLiteral("confirmed"), result.confirmedMessages},
                      {QStringLiteral("state"), result.state}};
    if (target.organization) {
      // Consume the original token once. A new receipt may cover only the
      // unmodified part of a refused or temporarily unavailable reversal.
      if (target.organization->action == u"undo" &&
          (result.state == u"permission" || result.state == u"access" || result.state == u"unconfirmed")) {
        for (const auto &move : target.organization->inverse)
          if (!result.confirmedMessages.contains(move.from.messageId))
            result.moves.append(move);
      }
      const ProfileScope scope{id, binding.bindingReceipt, binding.bindingGeneration};
      reply.insert(QStringLiteral("undoToken"),
                   Organization::classification(target.organization->action)
                       ? QString{} : guard->rememberMoves(call.service(), scope, result.moves));
    }
    bus.send(call.createReply(QVariant(reply)));
  };
  afterPage(profileId, [this, profileId, scope, target, bus, call, binding, guard, finish] {
    const auto current = profileBinding(profileId, true);
    if (!authorityAvailable_ || !syncRequester_ || !current ||
        current->bindingReceipt != scope.bindingReceipt ||
        current->bindingGeneration != scope.generation || !verifiedApplication(bus, call.service())) {
      bus.send(call.createErrorReply(emailError(u"ProfileUnavailable"),
                                     QStringLiteral("This mail account is unavailable.")));
      return;
    }
    pendingSyncProfiles_.insert(profileId, {scope.bindingReceipt, scope.generation});
    pendingTargets_.insert(profileId, target);
    foregroundOwners_.insert(profileId, call.service());
    if (!syncRequester_(*binding, target, [guard, finish](EmailSyncOutcome result) {
          if (guard)
            QMetaObject::invokeMethod(guard, [finish, result = std::move(result)]() mutable {
              finish(std::move(result));
            }, Qt::QueuedConnection);
        }))
      finish({QStringLiteral("unconfirmed"), {}});
  });
  return {};
}

QVariantMap EmailEngineService::ReadMessage(
    const QString &profileId, const QString &bindingReceipt,
    qulonglong bindingGeneration, const QString &folderId, const QString &messageId) {
  return requestRead(profileId, bindingReceipt, bindingGeneration, folderId, messageId, {}, {});
}

QVariantMap EmailEngineService::CheckAttachments(
    const QString &profileId, const QString &bindingReceipt,
    qulonglong bindingGeneration, const QString &folderId, const QString &messageId) {
  return requestRead(profileId, bindingReceipt, bindingGeneration, folderId, messageId, {}, {}, true);
}

QVariantMap EmailEngineService::DownloadAttachment(
    const QString &requestId, const QString &profileId, const QString &bindingReceipt,
    qulonglong bindingGeneration, const QString &folderId, const QString &messageId,
    const QString &attachmentId) {
  if (!validRequestId(requestId) || !EmailStorage::validOpaqueId(attachmentId)) {
    if (admitApplicationAccess())
      fail(emailError(u"InvalidRequest"), QStringLiteral("Invalid attachment reference."));
    return {};
  }
  return requestRead(profileId, bindingReceipt, bindingGeneration, folderId, messageId,
                     requestId, attachmentId);
}

bool EmailEngineService::CancelAttachment(const QString &requestId) {
  if (!admitApplicationAccess() || !validRequestId(requestId))
    return false;
  const auto caller = message().service();
  const auto matches = [&](const auto &read) {
    return read->requestId == requestId && read->call.service() == caller;
  };
  for (const auto &read : std::as_const(queuedReads_)) {
    if (matches(read)) {
      const auto pending = queuedReads_.take(read->scope.profileId);
      pending->reply(QStringLiteral("cancelled"));
      return true;
    }
  }
  for (const auto &read : std::as_const(activeReads_)) {
    if (matches(read) && !read->cancelled) {
      read->cancelled = true;
      if (syncCanceller_)
        syncCanceller_(read->scope.profileId);
      return true;
    }
  }
  return false;
}

QVariantMap EmailEngineService::requestRead(
    const QString &profileId, const QString &bindingReceipt, qulonglong bindingGeneration,
    const QString &folderId, const QString &messageId, const QString &requestId,
    const QString &attachmentId, bool refresh) {
  watchApplication();
  if (!admitApplicationAccess())
    return {};
  if (!EmailStorage::validOpaqueId(profileId) || !EmailStorage::validOpaqueId(folderId) ||
      !EmailStorage::validOpaqueId(messageId) ||
      !EmailStorage::validBindingReceipt(bindingReceipt) || !bindingGeneration) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("Invalid message reference."));
    return {};
  }
  const auto binding = profileBinding(profileId, true);
  if (!binding || binding->bindingReceipt != bindingReceipt ||
      binding->bindingGeneration != bindingGeneration) {
    fail(emailError(u"ProfileUnavailable"), QStringLiteral("The account is unavailable."));
    return {};
  }
  const ProfileScope scope{profileId, bindingReceipt, bindingGeneration};
  const auto local = storage_.readMessage(scope, folderId, messageId);
  if (!local.ok()) {
    fail(errorName(local.error), QStringLiteral("This message is no longer available."));
    return {};
  }
  if (!attachmentId.isEmpty() && !std::ranges::any_of(local.attachments, [&](const auto &part) {
        return part.id == attachmentId && part.downloadable;
      })) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("This attachment is unavailable."));
    return {};
  }
  // Only the requesting window receives the response. Never put body text
  // on a mailbox signal or in the account snapshot. Conversation summaries
  // use a separate bounded excerpt from the local cache.
  auto read = std::make_shared<ReadRequest>(
      ReadRequest{connection(), message(), scope, local.source, requestId, attachmentId});
  read->replyHeaders = local.replyHeaders;
  setDelayedReply(true);
  if (auto check = pendingTargets_.value(profileId).check)
    check->yieldRequested = true;
  if (const auto older = queuedReads_.take(profileId))
    older->reply(QStringLiteral("cancelled"));
  if (const auto active = activeReads_.value(profileId); active && !active->cancelled) {
    active->cancelled = true;
    if (syncCanceller_)
      syncCanceller_(profileId);
  }
  if (local.cachedText && attachmentId.isEmpty() && !(refresh && local.cachedState.isEmpty())) {
    const auto state = local.cachedState.isEmpty() || local.cachedState == u"loaded"
        ? QStringLiteral("cached") : local.cachedState;
    read->reply(state, *local.cachedText, local.cachedHtml, local.attachments,
                local.moreAttachments, local.cachedState.isEmpty(), local.cachedLinksJson);
  } else if (local.source.nativeId.isEmpty() &&
             !EmailCredentialLease::mailApiEndpoint(binding->adapterKind).protocol.isEmpty()) {
    // Older databases have a local hash but lack the provider's retrieval ID.
    read->reply(QStringLiteral("needs-sync"));
  } else {
    if (refresh) {
      read->previousText = local.cachedText;
      read->previousHtml = local.cachedHtml;
      read->previousLinksJson = local.cachedLinksJson;
    }
    queuedReads_.insert(profileId, read);
    dispatchRead(profileId);
  }
  return {};
}

void EmailEngineService::dispatchRead(const QString &profileId) {
  if (deliveryBusy(profileId))
    return;
  const auto read = queuedReads_.take(profileId);
  if (!read)
    return;
  const auto binding = profileBinding(profileId, true);
  if (!authorityAvailable_ || !binding ||
      binding->bindingReceipt != read->scope.bindingReceipt ||
      binding->bindingGeneration != read->scope.generation ||
      !verifiedApplication(read->bus, read->call.service())) {
    read->reply(QStringLiteral("cancelled"));
    return;
  }
  QPointer<EmailEngineService> guard(this);
  activeReads_.insert(profileId, read);
  MailboxTarget target{read->source.folderId, false, read->source, read->attachmentId};
  if (!read->attachmentId.isEmpty()) {
    target.progress = [guard, read](int percent) {
      if (!guard || percent < 0 || percent > 100)
        return;
      QMetaObject::invokeMethod(guard, [guard, read, percent] {
        if (!guard || read->cancelled || percent <= read->progress ||
            guard->activeReads_.value(read->scope.profileId) != read)
          return;
        read->progress = percent;
        auto signal = QDBusMessage::createTargetedSignal(read->call.service(),
            QString::fromLatin1(emailObjectPath), QString::fromLatin1(emailBusName),
            QStringLiteral("AttachmentProgress"));
        signal << read->requestId << percent;
        read->bus.send(signal);
      }, Qt::QueuedConnection);
    };
  }
  if (!syncRequester_ ||
      !syncRequester_(*binding, std::move(target),
                      [guard, read](EmailSyncOutcome outcome) mutable {
        if (guard)
          QMetaObject::invokeMethod(guard, [guard, read, outcome = std::move(outcome)]() mutable {
            if (guard)
              guard->completeRead(read, std::move(outcome));
          }, Qt::QueuedConnection);
      })) {
    activeReads_.remove(profileId);
    read->reply(QStringLiteral("busy"));
  }
}

void EmailEngineService::completeRead(const std::shared_ptr<ReadRequest> &read,
                                      EmailSyncOutcome outcome) {
  const auto &profileId = read->scope.profileId;
  if (activeReads_.value(profileId) != read)
    return;
  activeReads_.remove(profileId);
  // Checking an old copy only adds an inventory. Keep its readable version
  // even if the provider now returns an empty or oversized body.
  if (read->previousText && (outcome.state == u"loaded" ||
      outcome.state == u"no-plain-text" || outcome.state == u"too-large")) {
    outcome.state = QStringLiteral("loaded");
    outcome.plainText = *read->previousText;
    outcome.htmlText = read->previousHtml;
    outcome.linksJson = read->previousLinksJson;
  }
  if (read->cancelled || !authorityAvailable_ ||
      !verifiedApplication(read->bus, read->call.service())) {
    read->reply(QStringLiteral("cancelled"));
  } else if (!read->attachmentId.isEmpty()) {
    // A download can outlive its original folder, UID or account binding.
    const auto local = storage_.readMessage(read->scope, read->source.folderId, read->source.messageId);
    if (outcome.state == u"ready" && outcome.file && local.ok() && local.source == read->source &&
        outcome.attachments.size() == 1 && local.attachments.contains(outcome.attachments.first()) &&
        outcome.attachments.first().id == read->attachmentId &&
        outcome.attachments.first().downloadable &&
        outcome.file->size() <= EmailAttachment::maxFileBytes &&
        (outcome.attachments.first().encodedSize || outcome.file->size() == outcome.attachments.first().size))
      read->deliver(*outcome.file);
    else
      read->reply(outcome.state == u"limit" ? QStringLiteral("limit") : QStringLiteral("failed"));
  } else if (outcome.state == u"loaded" || (!outcome.attachments.isEmpty() &&
             (outcome.state == u"no-plain-text" || outcome.state == u"too-large"))) {
    const auto saved = storage_.cacheMessageText(read->scope, read->source, outcome.plainText,
        outcome.htmlText, outcome.attachments, outcome.moreAttachments, outcome.state, outcome.linksJson);
    if (saved.ok())
      read->reply(outcome.state, outcome.plainText, outcome.htmlText, outcome.attachments,
                  outcome.moreAttachments, false, outcome.linksJson);
    else
      read->reply(saved.error == StorageError::Conflict
                      ? QStringLiteral("needs-sync") : QStringLiteral("unavailable"));
  } else if (outcome.state == u"no-plain-text" || outcome.state == u"too-large" ||
             outcome.state == u"needs-sync" || outcome.state == u"cancelled") {
    read->reply(outcome.state);
  } else {
    read->reply(QStringLiteral("unavailable"));
  }
  dispatchRead(profileId);
  scheduleNext();
}

void EmailEngineService::cancelReads(const QString &profileId, const QString &owner) {
  const auto matches = [&](const auto &read) {
    return (profileId.isEmpty() || read->scope.profileId == profileId) &&
           (owner.isEmpty() || read->call.service() == owner);
  };
  for (const auto &read : std::as_const(activeReads_)) {
    if (matches(read)) {
      read->cancelled = true;
      if (!owner.isEmpty() && syncCanceller_)
        syncCanceller_(read->scope.profileId);
    }
  }
  queuedReads_.removeIf([&](const auto &it) {
    if (!matches(it.value()))
      return false;
    it.value()->reply(QStringLiteral("cancelled"));
    return true;
  });
}

QVariantMap EmailEngineService::RequestFolderSync(
    const QString &requestId, const QString &profileId, const QString &bindingReceipt,
    qulonglong bindingGeneration, const QString &target, bool older) {
  watchApplication();
  if (!admitApplicationAccess())
    return {};
  if (!validRequestId(requestId) ||
      (!unifiedRole(target) && !EmailStorage::validOpaqueId(target)) ||
      !EmailStorage::validOpaqueId(profileId)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The synchronization request is invalid."));
    return {};
  }
  if (storage_.snapshot().quiesced) {
    fail(emailError(u"ProfileUnavailable"),
         QStringLiteral("Emaild is quiesced and cannot start synchronization."));
    return {};
  }
  const auto binding = profileBinding(profileId, true);
  if (!binding || binding->bindingReceipt != bindingReceipt ||
      binding->bindingGeneration != bindingGeneration) {
    fail(emailError(u"ProfileUnavailable"),
         QStringLiteral("The requested mail profile is not active."));
    return {};
  }
  if (!syncRequester_) {
    fail(emailError(u"AdapterUnavailable"),
         QStringLiteral("The mail synchronization worker is unavailable."));
    return {};
  }
  const MailboxTarget selection{target, older};
  const auto pending = pendingTargets_.value(profileId);
  auto joined = syncing(*binding) && pending == selection ? pending.check : nullptr;
  for (const auto &waiting : std::as_const(waitingChecks_)) {
    if (waiting.binding.profileId == profileId && waiting.target == selection)
      joined = waiting.target.check;
  }
  if (joined && !joined->dropped) {
    if (joined->ready)
      publishStatus(*binding, true);
    return {
        {QStringLiteral("version"), emailInterfaceVersion},
        {QStringLiteral("requestId"), requestId},
        {QStringLiteral("profileId"), profileId},
        {QStringLiteral("state"), QStringLiteral("already-running")},
    };
  }
  if ((pendingSyncProfiles_.contains(profileId) &&
       (!pending.check || pending.check->dropped || !syncing(*binding))) ||
      activeReads_.contains(profileId)) {
    fail(emailError(u"ProfileUnavailable"),
         QStringLiteral("The previous account connection is stopping."));
    return {};
  }
  if (!startSync(*binding, selection, message().service())) {
    fail(emailError(u"AdapterUnavailable"),
         QStringLiteral("The mail synchronization worker is stopping."));
    return {};
  }
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("requestId"), requestId},
      {QStringLiteral("profileId"), profileId},
      {QStringLiteral("state"), QStringLiteral("queued")},
  };
}

bool EmailEngineService::hasCheck(const QString &id, bool blockingOnly) const {
  return std::ranges::any_of(waitingChecks_, [&](const auto &job) {
    return job.binding.profileId == id && (!blockingOnly || !job.target.check->ready);
  });
}

// Only a check's first page, Load older and submissions can lock the
// mailbox. Other operations also occupy worker slots but never unlock it.
EmailEngineService::MailStatus EmailEngineService::mailStatus(
    const EmailProfileBinding &binding) const {
  const auto &id = binding.profileId;
  const auto active = syncing(binding) ? pendingTargets_.value(id) : MailboxTarget{};
  if (active.submission || (active.check && !active.check->ready) || hasCheck(id, true))
    return {QStringLiteral("synchronizing"), {}};

  const auto history = syncHistory_.constFind(id);
  bool more = false;
  bool available = false;
  if (history != syncHistory_.cend()) {
    if (!history->sendFailure.isEmpty())
      return {QStringLiteral("degraded"), history->sendFailure};
    for (const auto &result : history->results) {
      if (result.state == u"degraded")
        return result;
      more |= result.reason == u"more-mail";
      available |= result.state == u"metadata-ready";
    }
  }
  if (active.check || hasCheck(id))
    return {QStringLiteral("cancelled"), QStringLiteral("catching-up")};
  if (more)
    return {QStringLiteral("cancelled"), QStringLiteral("more-mail")};
  if (!available && history != syncHistory_.cend() && !history->results.isEmpty())
    return {QStringLiteral("cancelled"), {}};
  return {QStringLiteral("metadata-ready"), {}};
}

void EmailEngineService::publishStatus(const EmailProfileBinding &binding, bool answer) {
  const auto status = mailStatus(binding);
  auto &last = syncHistory_[binding.profileId].reported;
  if (status == last && !(answer && status.state != u"synchronizing"))
    return;
  last = status;
  emit MailboxChanged(binding.profileId, status.state, status.reason);
}

void EmailEngineService::remember(const QString &id, const MailboxTarget &target,
                                  MailStatus result) {
  auto &history = syncHistory_[id];
  if (result.state == u"degraded" && result.reason.isEmpty())
    result.reason = QStringLiteral("adapter-invalid-result");
  if (target.submission) {
    if (result.state == u"degraded")
      history.sendFailure = result.reason;
    else if (result.state == u"metadata-ready")
      history.sendFailure.clear();
    return;
  }
  // Automatic and explicit Inbox checks cover the same target. A check
  // of a specific folder and a request for its older page are independent.
  auto &previous = history.results[{target.id, target.older}];
  if (result.state == u"cancelled" && result.reason != u"more-mail") {
    if (previous.state == u"degraded" || previous.reason == u"more-mail")
      return;
    result.reason.clear();
  }
  previous = std::move(result);
}

// Dropping a page is immediate, but the requesting window can only
// start work again after both the lifecycle decision and worker exit.
void EmailEngineService::reportInterruptions() {
  if (!authorityAvailable_)
    return;
  for (const auto &id : syncHistory_.keys()) {
    if (!syncHistory_[id].interrupted)
      continue;
    if (const auto check = pendingTargets_.value(id).check; check && check->dropped)
      continue;
    if (const auto binding = profileBinding(id, true)) {
      syncHistory_[id].interrupted = false;
      publishStatus(*binding);
    }
  }
}

void EmailEngineService::discardChecks(const QString &id, const QString &owner) {
  waitingChecks_.removeIf([&](const auto &job) {
    if ((!id.isEmpty() && id != job.binding.profileId) || (!owner.isEmpty() && owner != job.owner))
      return false;
    if (owner.isEmpty()) {
      remember(job.binding.profileId, job.target, {QStringLiteral("cancelled"), {}});
      syncHistory_[job.binding.profileId].interrupted = true;
    }
    return true;
  });
  for (auto it = pendingTargets_.cbegin(); it != pendingTargets_.cend(); ++it) {
    if (it->check && (id.isEmpty() || it.key() == id) &&
        (owner.isEmpty() || foregroundOwners_.value(it.key()) == owner)) {
      it->check->dropped = true;
      if (owner.isEmpty()) {
        remember(it.key(), *it, {QStringLiteral("cancelled"), {}});
        syncHistory_[it.key()].interrupted = true;
      }
    }
  }
}

void EmailEngineService::dispatchCheck() {
  turnTimer_.stop();
  if (!authorityAvailable_ || !syncRequester_ || waitingChecks_.isEmpty())
    return;

  // A due send gets its slot before another page, even on the same account.
  runScheduledSends();
  if (readBlocksChecks() || pendingSyncProfiles_.size() >= 4 ||
      std::ranges::any_of(pendingTargets_, [](const auto &job) { return !job.submission; }))
    return;
  const auto now = elapsedMs();
  auto pick = waitingChecks_.end();
  for (auto it = waitingChecks_.begin(); it != waitingChecks_.end(); ++it) {
    if (deliveryBusy(it->binding.profileId))
      continue;
    if (it->due > now) {
      const auto delay = int(it->due - now);
      if (!turnTimer_.isActive() || delay < turnTimer_.remainingTime())
        turnTimer_.start(delay);
      continue;
    }
    if (pick == waitingChecks_.end() || it->turn < pick->turn ||
        (it->turn == pick->turn && pick->binding.profileId == lastTurn_.value(it->turn) &&
         it->binding.profileId != pick->binding.profileId))
      pick = it;
  }
  if (pick == waitingChecks_.end())
    return;
  const auto job = waitingChecks_.takeAt(pick - waitingChecks_.begin());
  const auto &id = job.binding.profileId;
  lastTurn_.insert(job.turn, id);
  const auto current = profileBinding(id, true);
  if (current && current->bindingReceipt == job.binding.bindingReceipt &&
      current->bindingGeneration == job.binding.bindingGeneration &&
      (!job.target.background || current->backgroundEnabled)) {
    if (beginTurn(*current, job.target, job.owner))
      return;
    if (job.target.background && schedules_.contains(id))
      schedules_[id].complete(now, 0, 0, u"sync-worker-unavailable");
  }
  scheduleNext();
}

bool EmailEngineService::startSync(const EmailProfileBinding &binding,
                                   const MailboxTarget &selection, const QString &owner) {
  const auto &profileId = binding.profileId;
  if (pausing_.contains(profileId))
    return false;
  if (selection.submission)
    return beginTurn(binding, selection, owner);

  if (!hasCheck(profileId) && !pendingTargets_.value(profileId).check)
    syncHistory_.remove(profileId);

  MailboxTarget job = selection;
  job.check = std::make_shared<CheckControl>();
  if (!selection.older) {
    QPointer<EmailEngineService> guarded(this);
    job.check->interactive = [guarded, profileId, weak = std::weak_ptr(job.check)] {
      if (!guarded)
        return;
      QMetaObject::invokeMethod(guarded, [this_ = guarded.data(), profileId, weak] {
        const auto check = weak.lock();
        if (!check || check->dropped || check != this_->pendingTargets_.value(profileId).check || check->ready)
          return;
        check->ready = true;
        if (const auto binding = this_->profileBinding(profileId, true);
            binding && this_->syncing(*binding))
          this_->publishStatus(*binding);
        this_->scheduleNext();
      }, Qt::QueuedConnection);
    };
  }
  waitingChecks_.append({binding, job, binding.backgroundEnabled ? QString{} : owner,
                         selection.older ? CheckTurn::Older : CheckTurn::First});
  publishStatus(binding);
  dispatchCheck();
  return pendingTargets_.value(profileId).check == job.check ||
         std::ranges::any_of(waitingChecks_, [&](const auto &item) {
           return item.target.check == job.check;
         });
}

bool EmailEngineService::beginTurn(const EmailProfileBinding &binding, const MailboxTarget &job,
                                   const QString &owner) {
  const auto &profileId = binding.profileId;
  pendingSyncProfiles_.insert(profileId, {binding.bindingReceipt, binding.bindingGeneration});
  QPointer<EmailEngineService> guarded(this);
  pendingTargets_.insert(profileId, job);
  if (job.submission)
    publishStatus(binding);
  if (!job.background && !binding.backgroundEnabled)
    foregroundOwners_.insert(profileId, owner);
  const auto accepted = syncRequester_(
      binding, job, [guarded, binding](EmailSyncOutcome outcome) mutable {
        if (!guarded)
          return;
        QMetaObject::invokeMethod(
            guarded,
            [guarded, binding = std::move(binding),
             outcome = std::move(outcome)]() mutable {
              if (guarded)
                guarded->completeSync(binding, std::move(outcome));
            },
            Qt::QueuedConnection);
      });
  if (!accepted) {
    pendingSyncProfiles_.remove(profileId);
    pendingTargets_.remove(profileId);
    foregroundOwners_.remove(profileId);
    remember(profileId, job, {QStringLiteral("degraded"), QStringLiteral("sync-worker-unavailable")});
    publishStatus(binding);
    return false;
  }
  return true;
}

qulonglong EmailEngineService::SetPreferences(
    const QString &requestId, const qulonglong expectedRevision,
    const QVariantMap &preferences) {
  if (!admitMutation())
    return 0;
  if (!validRequestId(requestId)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The request identifier is invalid."));
    return 0;
  }
  EmailPreferences parsed;
  QString validationError;
  auto layout = preferences;
  const auto format = layout.contains(QStringLiteral("attachmentReminders"))
                          ? PreferenceLayout::Current
                          : layout.contains(QStringLiteral("undoSendSeconds"))
                                ? PreferenceLayout::UndoSend
                                : PreferenceLayout::Original;
  if ((format != PreferenceLayout::Original || layout.contains(QStringLiteral("conversationChanges"))) &&
      !admitApplicationAccess())
    return 0;
  if (format == PreferenceLayout::Original)
    layout.insert(QStringLiteral("undoSendSeconds"), parsed.undoSendSeconds);
  if (format != PreferenceLayout::Current)
    layout.insert(QStringLiteral("attachmentReminders"), parsed.attachmentReminders);
  QMap<QString, bool> changes;
  if (layout.contains(QStringLiteral("conversationChanges"))) {
    const auto edits = layout.take(QStringLiteral("conversationChanges"));
    const auto rows = qdbus_cast<QVariantMap>(edits);
    if (rows.isEmpty() || rows.size() > maximumEmailProfiles) {
      fail(emailError(u"InvalidRequest"), tr("Check the selected accounts."));
      return 0;
    }
    for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
      if (!EmailStorage::validOpaqueId(it.key()) || it.value().typeId() != QMetaType::Bool) {
        fail(emailError(u"InvalidRequest"), tr("Check the conversation preferences."));
        return 0;
      }
      changes.insert(it.key(), it.value().toBool());
    }
  }
  if (!preferencesFromVariantMap(layout, parsed, validationError)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The preference snapshot is invalid."));
    return 0;
  }
  const auto result = storage_.setPreferences(expectedRevision, parsed, changes, format);
  if (!result.ok()) {
    fail(errorName(result.error),
         result.error == StorageError::Conflict
             ? QStringLiteral("The preference revision is stale. Refresh and retry.")
             : QStringLiteral("Email preferences could not be saved."));
    return 0;
  }
  const bool pausedDelivery = schedulesEnabled_ && !parsed.backgroundEnabled;
  emit SnapshotChanged(result.revision);
  if (pausedDelivery)
    emit OutboxChanged();
  return result.revision;
}

QVariantMap EmailEngineService::ListDrafts(const QString &profileId,
                                           const QString &bindingReceipt,
                                           const qulonglong generation,
                                           const uint offset) {
  if (!admitApplicationAccess())
    return {};
  return draftPage(
      storage_.listDrafts({profileId, bindingReceipt, generation}, offset, 50),
      false);
}

QVariantMap EmailEngineService::QueryDrafts(
    const QString &profileId, const QString &bindingReceipt,
    const qulonglong generation, const uint offset, const QVariantMap &query) {
  if (!admitApplicationAccess())
    return {};
  const auto search = query.value(QStringLiteral("search"));
  const auto recovered = query.value(QStringLiteral("recovered"));
  const auto attachments = query.value(QStringLiteral("attachments"));
  const auto created = query.value(QStringLiteral("created"));
  if (query.size() != 4 || search.metaType().id() != QMetaType::QString ||
      recovered.metaType().id() != QMetaType::Bool ||
      attachments.metaType().id() != QMetaType::Bool ||
      created.metaType().id() != QMetaType::Bool) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("Invalid draft query."));
    return {};
  }
  const DraftQuery filters{.search = search.toString(),
                           .recovered = recovered.toBool(),
                           .attachments = attachments.toBool(),
                           .created = created.toBool()};
  return draftPage(storage_.listDrafts({profileId, bindingReceipt, generation},
                                       offset, 50, filters),
                   true);
}

QVariantMap EmailEngineService::draftPage(const DraftListResult &result,
                                          const bool includeCreated) {
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Cannot list local drafts."));
    return {};
  }
  QVariantList items;
  items.reserve(result.drafts.size());
  for (const auto &draft : result.drafts) {
    auto item = draftSummary(draft);
    if (includeCreated)
      item.insert(QStringLiteral("createdUtcMs"), draft.createdUtcMs);
    items.append(std::move(item));
  }
  return {{QStringLiteral("items"), items},
          {QStringLiteral("hasMore"), result.hasMore}};
}

QVariantMap EmailEngineService::GetDraft(const QString &profileId,
                                         const QString &bindingReceipt,
                                         const qulonglong generation,
                                         const QString &draftId) {
  if (!admitApplicationAccess())
    return {};
  const auto result =
      storage_.readDraft({profileId, bindingReceipt, generation}, draftId);
  if (!result.ok()) {
    fail(draftErrorName(result),
         QStringLiteral("Cannot open the local draft."));
    return {};
  }
  auto fields = draftSummary(result.draft);
  const auto &files = result.draft.attachments;
  if (!files || files->size() != result.draft.attachmentCount) {
    fail(emailError(u"StorageUnavailable"),
         QStringLiteral("Cannot open the draft attachments."));
    return {};
  }
  QVariantList attachments;
  for (const auto &file : *files) {
    if (!file.data) {
      fail(emailError(u"StorageUnavailable"),
           QStringLiteral("Cannot open the draft attachments."));
      return {};
    }
    attachments.append(QVariantMap{{QStringLiteral("id"), file.id},
                                   {QStringLiteral("name"), file.name},
                                   {QStringLiteral("data"), *file.data}});
  }
  fields.insert(QStringLiteral("attachments"), attachments);
  fields.insert(QStringLiteral("cc"), result.draft.cc);
  fields.insert(QStringLiteral("bcc"), result.draft.bcc);
  fields.insert(QStringLiteral("plainBody"), result.draft.plainBody);
  if (!result.draft.formatting.isEmpty())
    fields.insert(QStringLiteral("formatting"), result.draft.formatting);
  if (!result.draft.identityId.isEmpty()) {
    fields.insert(QStringLiteral("identityId"), result.draft.identityId);
    fields.insert(QStringLiteral("identityAddress"), result.draft.identityAddress);
    if (!result.draft.signatureRange.isEmpty())
      fields.insert(QStringLiteral("signatureRange"), result.draft.signatureRange);
  }
  if (!result.draft.inReplyTo.isEmpty()) {
    fields.insert(QStringLiteral("inReplyTo"), result.draft.inReplyTo);
    fields.insert(QStringLiteral("references"), result.draft.references);
  }
  return fields;
}

qulonglong EmailEngineService::SaveDraft(const QString &profileId,
                                         const QString &bindingReceipt,
                                         const qulonglong generation,
                                         const QString &draftId,
                                         const qulonglong expectedRevision,
                                         const QVariantMap &fields) {
  if (!admitApplicationAccess())
    return 0;
  LocalDraft draft;
  draft.draftId = draftId;
  draft.revision = expectedRevision;
  if (!parseDraftFields(fields, draft)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("Invalid draft fields."));
    return 0;
  }
  const auto result =
      storage_.saveDraft({profileId, bindingReceipt, generation}, draft);
  if (!result.ok()) {
    fail(draftErrorName(result),
         QStringLiteral("Cannot save the local draft."));
    return 0;
  }
  // Draft revisions are private to the editor and independent of the catalog.
  return result.revision;
}

QVariantMap EmailEngineService::ReviewDraft(
    const QString &profileId, const QString &bindingReceipt,
    const qulonglong generation, const QString &draftId,
    const qulonglong expectedRevision) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.reviewDraft(
      {profileId, bindingReceipt, generation}, {draftId, expectedRevision});
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Cannot review the draft."));
    return {};
  }
  if (!result.entry.issue.isEmpty())
    return {{QStringLiteral("issue"), result.entry.issue}};

  const auto &draft = result.entry.draft;
  // The editor already has the files. Only send their verified names and
  // byte counts for the reviewed revision, never another copy of the data.
  QVariantList files;
  if (draft.attachments) {
    for (const auto &file : *draft.attachments) {
      if (!file.data) {
        fail(emailError(u"StorageUnavailable"),
             QStringLiteral("Cannot verify draft attachments."));
        return {};
      }
      files.append(QVariantMap{{QStringLiteral("name"), file.name},
                               {QStringLiteral("size"), uint(file.data->size())}});
    }
  }
  if (files.size() != draft.attachmentCount) {
    fail(emailError(u"StorageUnavailable"),
         QStringLiteral("Cannot verify draft attachments."));
    return {};
  }
  QVariantMap fields{{QStringLiteral("draftId"), draft.draftId},
                     {QStringLiteral("revision"), draft.revision},
                     {QStringLiteral("identityAddress"), draft.identityAddress},
                     {QStringLiteral("to"), draft.to},
                     {QStringLiteral("cc"), draft.cc},
                     {QStringLiteral("bcc"), draft.bcc},
                     {QStringLiteral("subject"), draft.subject},
                     {QStringLiteral("plainBody"), draft.plainBody},
                     {QStringLiteral("attachments"), files}};
  if (!draft.formatting.isEmpty())
    fields.insert(QStringLiteral("formatting"), draft.formatting);
  return fields;
}

QVariantMap EmailEngineService::QueueDraft(
    const QString &profileId, const QString &bindingReceipt,
    const qulonglong generation, const QString &draftId,
    const qulonglong expectedRevision) {
  if (!admitApplicationAccess())
    return {};
  const auto result = storage_.queueDraft(
      {profileId, bindingReceipt, generation}, {draftId, expectedRevision});
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Cannot queue the draft."));
    return {};
  }
  if (result.entry.outboxId.isEmpty())
    return {{QStringLiteral("issue"), result.entry.issue}};
  return outboxStatus(result.entry);
}

QVariantMap EmailEngineService::ListOutbox(
    const QString &profileId, const QString &bindingReceipt,
    const qulonglong generation, const uint offset) {
  if (!admitApplicationAccess())
    return {};
  const auto result =
      storage_.listOutbox({profileId, bindingReceipt, generation}, offset);
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Cannot read the Outbox."));
    return {};
  }
  const auto job = pendingTargets_.value(profileId).submission;
  QVariantList items;
  for (const auto &entry : result.entries) {
    auto row = draftSummary(entry.draft);
    row.insert(outboxStatus(entry));
    addSchedule(row, entry);
    const bool active = job && job->outboxId == entry.outboxId;
    if (active)
      row.insert(QStringLiteral("activity"), job->action == OutboxOperation::Action::Send
                                               ? QStringLiteral("sending")
                                               : QStringLiteral("checking"));
    row.insert(QStringLiteral("canSend"), !active && entry.canSend);
    row.insert(QStringLiteral("canCheck"), !active && entry.canCheck);
    items.append(std::move(row));
  }
  return {{QStringLiteral("items"), items},
          {QStringLiteral("hasMore"), result.hasMore}};
}

QVariantMap EmailEngineService::ReviewOutbox(
    const QString &profileId, const QString &bindingReceipt,
    qulonglong generation, const QString &outboxId) {
  watchApplication();
  if (!admitApplicationAccess())
    return {};
  sendReview_.reset();
  const ProfileScope scope{profileId, bindingReceipt, generation};
  const auto result = storage_.reviewOutbox(scope, outboxId);
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Review the queued message again."));
    return {};
  }
  // A review authorizes one decision from the current application instance.
  // The worker verifies the immutable message and private envelope again.
  const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
  sendReview_ = SendReview{scope, message().service(), outboxId, token,
                           QDeadlineTimer(120000), result.entry.scheduleId};
  const auto &draft = result.entry.draft;
  QVariantMap review{{QStringLiteral("outboxId"), outboxId},
          {QStringLiteral("confirmation"), token},
          {QStringLiteral("identityAddress"), draft.identityAddress},
          {QStringLiteral("to"), draft.to},
          {QStringLiteral("cc"), draft.cc},
          {QStringLiteral("bcc"), draft.bcc},
          {QStringLiteral("subject"), draft.subject},
          {QStringLiteral("attachmentCount"), draft.attachmentCount}};
  addSchedule(review, result.entry);
  return review;
}

bool EmailEngineService::takeSendReview(const ProfileScope &scope, const QString &outboxId,
                                         const QString &confirmation,
                                         const QString &expectedScheduleId) {
  if (!admitApplicationAccess())
    return false;
  const auto review = std::exchange(sendReview_, std::nullopt);
  if (!review || review->owner != message().service() ||
      review->scope.profileId != scope.profileId || review->scope.bindingReceipt != scope.bindingReceipt ||
      review->scope.generation != scope.generation || review->outboxId != outboxId ||
      review->confirmation != confirmation || review->expiry.hasExpired() ||
      review->scheduleId != expectedScheduleId) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("Review this message before sending."));
    return false;
  }
  return true;
}

QVariantMap EmailEngineService::SendOutbox(
    const QString &profileId, const QString &bindingReceipt,
    qulonglong generation, const QString &outboxId, const QString &confirmation) {
  const ProfileScope scope{profileId, bindingReceipt, generation};
  if (!takeSendReview(scope, outboxId, confirmation, {}))
    return {};
  return requestSubmission(scope, {outboxId, OutboxOperation::Action::Send});
}

bool EmailEngineService::ScheduleOutbox(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    const QString &outboxId, const QString &confirmation, const QString &expectedScheduleId,
    qlonglong scheduledUtcMs, const QString &timeZone) {
  const ProfileScope scope{profileId, bindingReceipt, generation};
  if (!takeSendReview(scope, outboxId, confirmation, expectedScheduleId))
    return false;
  const auto binding = profileBinding(profileId, true);
  if (!binding || !binding->backgroundEnabled || !schedulesEnabled_ || !syncRequester_) {
    fail(emailError(u"BackgroundUnavailable"), QStringLiteral("Background delivery is unavailable."));
    return false;
  }
  // Reserve login startup before committing an approval. The empty file
  // conveys no message data and cannot authorize a delivery.
  if (!updateWakeHint(storage_.rootPath(), true)) {
    fail(emailError(u"StorageUnavailable"), QStringLiteral("Cannot enable startup for this delivery."));
    return false;
  }
  const auto result = storage_.scheduleOutbox(scope, outboxId, expectedScheduleId, scheduledUtcMs, timeZone);
  reconcileSchedules();
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Cannot schedule this message. Review it again."));
    return false;
  }
  emit OutboxChanged();
  return true;
}

QVariantMap EmailEngineService::CheckSubmission(
    const QString &profileId, const QString &bindingReceipt,
    qulonglong generation, const QString &outboxId) {
  watchApplication();
  if (!admitApplicationAccess())
    return {};
  return requestSubmission({profileId, bindingReceipt, generation},
                           {outboxId, OutboxOperation::Action::Check});
}

QVariantMap EmailEngineService::requestSubmission(
    const ProfileScope &scope, OutboxOperation operation) {
  const auto &profileId = scope.profileId;
  const auto binding = profileBinding(profileId, true);
  if (!binding || !supportsSubmission(binding->adapterKind) ||
      binding->bindingReceipt != scope.bindingReceipt ||
      binding->bindingGeneration != scope.generation ||
      !EmailStorage::validOpaqueId(operation.outboxId) || !syncRequester_ ||
      !foregroundAvailable(profileId)) {
    fail(emailError(u"ProfileUnavailable"), QStringLiteral("This mail account is unavailable or busy."));
    return {};
  }

  MailboxTarget target{QStringLiteral("sent")};
  target.submission = operation;
  const auto bus = connection();
  const auto call = message();
  setDelayedReply(true);
  QPointer<EmailEngineService> guard(this);
  auto finish = [guard, bus, call, binding = *binding, operation](EmailSyncOutcome result) {
    if (!guard || !guard->syncing(binding) ||
        guard->pendingTargets_.value(binding.profileId).submission != operation)
      return;
    const auto current = guard->profileBinding(binding.profileId, true);
    if (current && current->bindingReceipt == binding.bindingReceipt &&
        current->bindingGeneration == binding.bindingGeneration &&
        guard->authorityAvailable_ && guard->verifiedApplication(bus, call.service()) &&
        !result.submissionState.isEmpty()) {
      const QVariantMap reply{{QStringLiteral("outboxId"), operation.outboxId},
                              {QStringLiteral("state"), result.submissionState}};
      bus.send(call.createReply(QVariant::fromValue(reply)));
    } else {
      bus.send(call.createErrorReply(emailError(u"ProfileUnavailable"),
                                     QStringLiteral("Check the Outbox for the current status.")));
    }
    guard->completeSync(binding, std::move(result));
  };
  afterPage(profileId, [this, profileId, scope, target, bus, call, binding, guard, finish] {
    const auto current = profileBinding(profileId, true);
    if (!authorityAvailable_ || !syncRequester_ || !current ||
        current->bindingReceipt != scope.bindingReceipt ||
        current->bindingGeneration != scope.generation || !verifiedApplication(bus, call.service())) {
      bus.send(call.createErrorReply(emailError(u"ProfileUnavailable"),
                                     QStringLiteral("This mail account is unavailable.")));
      return;
    }
    pendingSyncProfiles_.insert(profileId, {scope.bindingReceipt, scope.generation});
    pendingTargets_.insert(profileId, target);
    foregroundOwners_.insert(profileId, call.service());
    if (!syncRequester_(*binding, target, [guard, finish](EmailSyncOutcome result) {
          if (guard)
            QMetaObject::invokeMethod(guard, [finish, result = std::move(result)]() mutable {
              finish(std::move(result));
            }, Qt::QueuedConnection);
        }))
      finish({QStringLiteral("degraded"), QStringLiteral("sync-worker-unavailable")});
    else
      emit OutboxChanged();
  });
  return {};
}

QVariantMap EmailEngineService::RetryOutbox(
    const QString &profileId, const QString &bindingReceipt,
    const qulonglong generation, const QString &outboxId) {
  if (!admitApplicationAccess())
    return {};
  const auto result =
      storage_.retryOutbox({profileId, bindingReceipt, generation}, outboxId);
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Cannot retry this Outbox item."));
    return {};
  }
  return outboxStatus(result.entry);
}

qulonglong EmailEngineService::CancelOutbox(
    const QString &profileId, const QString &bindingReceipt,
    const qulonglong generation, const QString &outboxId) {
  if (!admitApplicationAccess())
    return 0;
  return returnToDraft({profileId, bindingReceipt, generation}, outboxId, {});
}

qulonglong EmailEngineService::CancelScheduledOutbox(
    const QString &profileId, const QString &bindingReceipt, qulonglong generation,
    const QString &outboxId, const QString &scheduleId) {
  if (!admitApplicationAccess())
    return 0;
  if (scheduleId.isEmpty()) {
    fail(emailError(u"InvalidRequest"), QStringLiteral("Choose a scheduled message."));
    return 0;
  }
  return returnToDraft({profileId, bindingReceipt, generation}, outboxId, scheduleId);
}

qulonglong EmailEngineService::returnToDraft(const ProfileScope &scope, const QString &outboxId,
                                              const QString &scheduleId) {
  // Undo withdraws this approval even when storage cannot restore the draft.
  // A queued message must then go through a fresh review before submission.
  if (sendReview_ && sendReview_->owner == message().service() &&
      sendReview_->scope.profileId == scope.profileId && sendReview_->scope.bindingReceipt == scope.bindingReceipt &&
      sendReview_->scope.generation == scope.generation && sendReview_->outboxId == outboxId)
    sendReview_.reset();
  const auto result = storage_.cancelOutbox(scope, outboxId, scheduleId);
  if (!result.ok()) {
    fail(draftErrorName(result), QStringLiteral("Cannot return this item to drafts."));
    return 0;
  }
  if (!scheduleId.isEmpty()) {
    reconcileSchedules();
    emit OutboxChanged();
  }
  return result.revision;
}

bool EmailEngineService::DiscardDraft(const QString &profileId,
                                      const QString &bindingReceipt,
                                      const qulonglong generation,
                                      const QString &draftId,
                                      const qulonglong expectedRevision) {
  if (!admitApplicationAccess())
    return false;
  const auto result = storage_.discardDraft(
      {profileId, bindingReceipt, generation}, draftId, expectedRevision);
  if (!result.ok()) {
    fail(draftErrorName(result),
         QStringLiteral("Cannot discard the local draft."));
    return false;
  }
  return true;
}

bool EmailEngineService::DiscardDrafts(const QString &profileId,
                                       const QString &bindingReceipt,
                                       const qulonglong generation,
                                       const QVariantMap &revisions) {
  if (!admitApplicationAccess())
    return false;
  const auto reject = [this] {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("Invalid draft selection."));
    return false;
  };
  if (revisions.isEmpty() || revisions.size() > 50)
    return reject();
  QVector<DraftSelection> selection;
  selection.reserve(revisions.size());
  for (auto it = revisions.cbegin(); it != revisions.cend(); ++it) {
    if (it->metaType().id() != QMetaType::ULongLong)
      return reject();
    selection.append({it.key(), it->toULongLong()});
  }
  const auto result =
      storage_.discardDrafts({profileId, bindingReceipt, generation}, selection);
  if (!result.ok()) {
    fail(draftErrorName(result),
         QStringLiteral("Cannot discard the selected drafts."));
    return false;
  }
  return true;
}

QVariantMap EmailEngineService::ReconcileProfile(
    const QString &requestId, const QVariantMap &bindingValues) {
  if (!authorizedCaller(u"org.hyprshelld.Accounts1")) {
    fail(emailError(u"NotAuthorized"),
         QStringLiteral("Only the current Accounts1 owner may reconcile profiles."));
    return {};
  }
  if (!admitMutation())
    return {};
  EmailProfileBinding binding;
  if (!validRequestId(requestId) ||
      !exactBindingMap(bindingValues, binding)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The account binding projection is invalid."));
    return {};
  }
  const auto previous = profileBinding(binding.profileId, false);
  const bool changed = !previous ||
      previous->bindingReceipt != binding.bindingReceipt ||
      previous->bindingGeneration != binding.bindingGeneration ||
      binding.activationState != QStringLiteral("active");
  if (changed)
    cancelSearch();
  if (changed && sendReview_ && sendReview_->scope.profileId == binding.profileId)
    sendReview_.reset();
  if (previous && changed) {
    undoGroups_.removeIf([&](const auto &group) { return group.scope.profileId == binding.profileId; });
    cancelReads(binding.profileId);
    discardChecks(binding.profileId);
  }
  if (previous && changed && syncCanceller_)
    syncCanceller_(binding.profileId);
  const auto result = storage_.reconcileProfile(binding);
  if (!result.ok()) {
    reportInterruptions();
    fail(errorName(result.error),
         QStringLiteral("The account binding could not be reconciled."));
    return {};
  }
  if (changed)
    syncHistory_.remove(binding.profileId);
  emit SnapshotChanged(result.revision);
  if (previous && previous->backgroundEnabled && !binding.backgroundEnabled)
    emit OutboxChanged();
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("requestId"), requestId},
      {QStringLiteral("profileId"), binding.profileId},
      {QStringLiteral("bindingReceipt"), binding.bindingReceipt},
      {QStringLiteral("generation"),
       QVariant::fromValue<qulonglong>(binding.bindingGeneration)},
      {QStringLiteral("state"), QStringLiteral("reconciled")},
  };
}

QVariantMap EmailEngineService::PrepareDisable(
    const QString &requestId, const qulonglong componentGeneration) {
  if (!authorizedCaller(u"org.hyprshelld.Config1")) {
    fail(emailError(u"NotAuthorized"),
         QStringLiteral("Only the current Config1 owner may prepare disablement."));
    return {};
  }
  if (!admitConfigMutation())
    return {};
  if (!validRequestId(requestId) || componentGeneration == 0) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The disable request is invalid."));
    return {};
  }
  sendReview_.reset();
  cancelSearch();
  cancelReads();
  discardChecks();
  if (syncCanceller_)
    syncCanceller_(std::nullopt);
  const auto result = storage_.prepareDisable(requestId, componentGeneration);
  if (!result.ok()) {
    reportInterruptions();
    fail(errorName(result.error),
         QStringLiteral("Emaild could not safely prepare for disablement."));
    return {};
  }
  emit SnapshotChanged(result.storageRevision);
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("requestId"), requestId},
      {QStringLiteral("componentGeneration"),
       QVariant::fromValue<qulonglong>(componentGeneration)},
      {QStringLiteral("state"), QStringLiteral("prepared")},
      {QStringLiteral("safeToDisable"), result.safeToStop},
      {QStringLiteral("draftsRetained"), true},
      {QStringLiteral("outboxRetained"), true},
      {QStringLiteral("unknownSubmissionCount"),
       QVariant::fromValue<qulonglong>(result.unknownOutbox)},
  };
}

QVariantMap EmailEngineService::CancelDisable(
    const QString &requestId, const qulonglong componentGeneration) {
  if (!authorizedCaller(u"org.hyprshelld.Config1")) {
    fail(emailError(u"NotAuthorized"),
         QStringLiteral("Only the current Config1 owner may cancel disablement."));
    return {};
  }
  if (!admitConfigMutation())
    return {};
  if (!validRequestId(requestId) || componentGeneration == 0) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The disable cancellation is invalid."));
    return {};
  }
  const auto result = storage_.cancelDisable(requestId, componentGeneration);
  if (!result.ok()) {
    fail(errorName(result.error),
         QStringLiteral("The prepared disable generation no longer matches."));
    return {};
  }
  reportInterruptions();
  emit SnapshotChanged(result.revision);
  return {{QStringLiteral("version"), emailInterfaceVersion},
          {QStringLiteral("requestId"), requestId},
          {QStringLiteral("componentGeneration"),
           QVariant::fromValue<qulonglong>(componentGeneration)},
          {QStringLiteral("state"), QStringLiteral("cancelled")}};
}

QVariantMap EmailEngineService::PrepareProfilePause(
    const QString &requestId, const QString &profileId,
    const QString &bindingReceipt, const qulonglong pauseGeneration) {
  if (!authorizedCaller(u"org.hyprshelld.Accounts1")) {
    fail(emailError(u"NotAuthorized"),
         QStringLiteral("Only the current Accounts1 owner may pause profiles."));
    return {};
  }
  if (!admitMutation())
    return {};
  if (!validRequestId(requestId) || pauseGeneration == 0 ||
      !EmailStorage::validOpaqueId(profileId) ||
      !EmailStorage::validBindingReceipt(bindingReceipt)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The profile pause request is invalid."));
    return {};
  }
  if (pausing_.contains(profileId)) {
    fail(emailError(u"ProfileUnavailable"), QStringLiteral("This account is being paused."));
    return {};
  }
  if (sendReview_ && sendReview_->scope.profileId == profileId)
    sendReview_.reset();
  undoGroups_.removeIf([&](const auto &group) { return group.scope.profileId == profileId; });
  cancelSearch();
  cancelReads(profileId);
  discardChecks(profileId);
  if (syncCanceller_)
    syncCanceller_(profileId);
  const auto job = pendingTargets_.value(profileId).submission;
  const auto failure = QStringLiteral("The profile could not be safely paused.");
  if (calledFromDBus() && job && job->uploading->load()) {
    // Give cancellation time to persist an authoritative result. A stuck
    // worker cannot hold Accounts1 past its deadline or block the engine.
    pausing_.insert(profileId);
    setDelayedReply(true);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this,
            [=, this, deadline = QDeadlineTimer(3400), bus = connection(), call = message()] {
      if (!deadline.hasExpired() && job->uploading->load() &&
          pendingTargets_.value(profileId).submission == job)
        return;
      timer->stop();
      timer->deleteLater();
      const auto owner = bus.interface() ? bus.interface()->serviceOwner(
          QStringLiteral("org.hyprshelld.Accounts1")).value() : QString{};
      pausing_.remove(profileId);
      QString error;
      QVariantMap reply;
      if (!authorityAvailable_ || owner != call.service())
        error = emailError(u"AuthorityUnavailable");
      else
        reply = finishPause(requestId, profileId, bindingReceipt, pauseGeneration, error);
      bus.send(error.isEmpty() ? call.createReply(QVariant::fromValue(reply))
                               : call.createErrorReply(error, failure));
      if (!error.isEmpty()) {
        reportInterruptions();
        scheduleNext();
        armDeliveries();
      }
    });
    timer->start(25);
    return {};
  }
  QString error;
  const auto reply = finishPause(requestId, profileId, bindingReceipt, pauseGeneration, error);
  if (!error.isEmpty())
    fail(error, failure);
  return reply;
}

QVariantMap EmailEngineService::finishPause(
    const QString &requestId, const QString &profileId,
    const QString &bindingReceipt, const qulonglong pauseGeneration, QString &error) {
  const auto result = storage_.prepareProfilePause(
      profileId, bindingReceipt, pauseGeneration);
  if (!result.ok()) {
    reportInterruptions();
    error = result.detail == QStringLiteral("binding-receipt-mismatch")
                ? emailError(u"ReceiptMismatch")
                : errorName(result.error);
    return {};
  }
  syncHistory_.remove(profileId);
  emit SnapshotChanged(result.storageRevision);
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("requestId"), requestId},
      {QStringLiteral("profileId"), profileId},
      {QStringLiteral("bindingReceipt"), bindingReceipt},
      {QStringLiteral("pauseGeneration"),
       QVariant::fromValue<qulonglong>(pauseGeneration)},
      {QStringLiteral("state"), QStringLiteral("prepared")},
      {QStringLiteral("safeToPause"), result.safeToStop},
      {QStringLiteral("draftsRetained"), true},
      {QStringLiteral("outboxRetained"), true},
      {QStringLiteral("dirtyDraftCount"),
       QVariant::fromValue<qulonglong>(result.dirtyDrafts)},
      {QStringLiteral("queuedOutboxCount"),
       QVariant::fromValue<qulonglong>(result.queuedOutbox)},
      {QStringLiteral("unknownSubmissionCount"),
       QVariant::fromValue<qulonglong>(result.unknownOutbox)},
      {QStringLiteral("pendingMutationCount"),
       QVariant::fromValue<qulonglong>(result.pendingMutations)},
  };
}

QVariantMap EmailEngineService::RetireProfile(
    const QString &requestId, const QString &profileId,
    const QString &bindingReceipt, const qulonglong pauseGeneration,
    const QString &disposition) {
  if (!authorizedCaller(u"org.hyprshelld.Accounts1")) {
    fail(emailError(u"NotAuthorized"),
         QStringLiteral("Only the current Accounts1 owner may retire profiles."));
    return {};
  }
  if (!admitMutation())
    return {};
  if (!validRequestId(requestId) || pauseGeneration == 0 ||
      !EmailStorage::validOpaqueId(profileId) ||
      !EmailStorage::validBindingReceipt(bindingReceipt) ||
      !QStringList{QStringLiteral("remove-empty"), QStringLiteral("retain")}
           .contains(disposition)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The profile retirement request is invalid."));
    return {};
  }
  if (sendReview_ && sendReview_->scope.profileId == profileId)
    sendReview_.reset();
  undoGroups_.removeIf([&](const auto &group) { return group.scope.profileId == profileId; });
  cancelSearch();
  cancelReads(profileId);
  discardChecks(profileId);
  if (syncCanceller_)
    syncCanceller_(profileId);
  const auto result = storage_.retireProfile(
      profileId, bindingReceipt, pauseGeneration, disposition);
  if (!result.ok()) {
    reportInterruptions();
    const auto name = result.detail.contains(QStringLiteral("mismatch"))
                          ? emailError(u"ReceiptMismatch")
                          : errorName(result.error);
    fail(name, QStringLiteral("The profile could not be safely retired."));
    return {};
  }
  syncHistory_.remove(profileId);
  emit SnapshotChanged(result.storageRevision);
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("requestId"), requestId},
      {QStringLiteral("profileId"), profileId},
      {QStringLiteral("bindingReceipt"), bindingReceipt},
      {QStringLiteral("pauseGeneration"),
       QVariant::fromValue<qulonglong>(pauseGeneration)},
      {QStringLiteral("disposition"), disposition},
      {QStringLiteral("state"),
       result.removed ? QStringLiteral("removed")
                      : QStringLiteral("retained")},
      {QStringLiteral("removed"), result.removed},
      {QStringLiteral("dirtyDraftCount"),
       QVariant::fromValue<qulonglong>(result.dirtyDrafts)},
      {QStringLiteral("queuedOutboxCount"),
       QVariant::fromValue<qulonglong>(result.queuedOutbox)},
      {QStringLiteral("unknownSubmissionCount"),
       QVariant::fromValue<qulonglong>(result.unknownOutbox)},
      {QStringLiteral("pendingMutationCount"),
       QVariant::fromValue<qulonglong>(result.pendingMutations)},
      {QStringLiteral("storedItemCount"),
       QVariant::fromValue<qulonglong>(result.storedItems)},
      {QStringLiteral("cacheObjectCount"),
       QVariant::fromValue<qulonglong>(result.cacheObjects)},
  };
}

bool EmailEngineService::validRequestId(QStringView requestId) const {
  return EmailStorage::validOpaqueId(requestId);
}

bool EmailEngineService::admitMutation() {
  if (authorityAvailable_)
    return true;
  fail(emailError(u"AuthorityUnavailable"),
       QStringLiteral("Component authority is unavailable; Emaild is read-only."));
  return false;
}

bool EmailEngineService::verifiedApplication(const QDBusConnection &bus,
                                              const QString &sender) const {
  if (sender.isEmpty() || !bus.isConnected() || !bus.interface())
    return false;
  const auto owner = bus.interface()->serviceOwner(QStringLiteral("org.hyprshelld.EmailApp1"));
  return owner.isValid() && owner.value() == sender &&
      (verifyApplicationPeer_ ? verifyApplicationPeer_(sender) :
       isSessionBusPeer(bus, sender, "hyprshelld-email.service", HYPRSHELLD_EMAIL_INSTALL_PATH));
}

bool EmailEngineService::admitApplicationAccess() {
  // The bus name alone can be acquired while the application is closed.
  if (calledFromDBus() && verifiedApplication(connection(), message().service()))
    return admitMutation();
  fail(emailError(u"NotAuthorized"),
       QStringLiteral("Only the Emaild application may access mailbox data."));
  return false;
}

bool EmailEngineService::admitConfigMutation() {
  // The exact current Config1 owner must be able to complete or roll back the
  // disable handshake while Email1 is in its fail-closed activation bootstrap.
  return true;
}

bool EmailEngineService::authorizedCaller(QStringView wellKnownService) const {
  if (!calledFromDBus())
    return true;
  const auto bus = connection();
  if (!bus.isConnected() || !bus.interface())
    return false;
  const QDBusReply<QString> owner =
      bus.interface()->serviceOwner(wellKnownService.toString());
  return owner.isValid() && !owner.value().isEmpty() &&
         owner.value() == message().service();
}

void EmailEngineService::fail(const QString &name, const QString &message) {
  if (calledFromDBus())
    sendErrorReply(name, message);
}

std::optional<EmailProfileBinding>
EmailEngineService::profileBinding(const QStringView profileId,
                                   const bool requireActive) const {
  if (requireActive && pausing_.contains(profileId.toString()))
    return std::nullopt;
  const auto snapshot = storage_.snapshot();
  const auto profile = std::find_if(
      snapshot.profiles.cbegin(), snapshot.profiles.cend(),
      [profileId](const EmailProfileSummary &candidate) {
        return candidate.binding.profileId == profileId;
      });
  if (profile == snapshot.profiles.cend() ||
      profile->binding.activationState == QStringLiteral("off-retained") ||
      (requireActive && (snapshot.quiesced || !hasMailbox(*profile))))
    return std::nullopt;
  return profile->binding;
}

QVariantMap EmailEngineService::projectMailbox(
    const EmailProfileBinding &binding, const QStringView requestedFolderId,
    const uint limit, qint64 beforeUtcMs, QStringView beforeMessageId) {
  const auto folders = storage_.queryImapFolders(
      binding.profileId, binding.bindingReceipt, binding.bindingGeneration, true);
  if (!folders.ok()) {
    fail(errorName(folders.error),
         QStringLiteral("The local folder inventory is unavailable."));
    return {};
  }

  QVariantList projectedFolders;
  projectedFolders.reserve(folders.folders.size());
  QString selectedFolderId = requestedFolderId.toString();
  bool canFetchOlder = false;
  bool requestedFolderFound = selectedFolderId.isEmpty();
  for (const auto &folder : folders.folders) {
    projectedFolders.push_back(folderMap(binding.profileId, folder));
    if (folder.folder.selectable && folder.folder.folderId == selectedFolderId)
      requestedFolderFound = true;
  }
  if (selectedFolderId.isEmpty()) {
    const auto inbox = std::find_if(
        folders.folders.cbegin(), folders.folders.cend(),
        [](const ImapFolderSnapshot &folder) {
          return folder.folder.selectable &&
                 folder.folder.specialUse == QStringLiteral("inbox");
        });
    const auto fallback = std::find_if(
        folders.folders.cbegin(), folders.folders.cend(),
        [](const ImapFolderSnapshot &folder) {
          return folder.folder.selectable;
        });
    const auto selected = inbox != folders.folders.cend() ? inbox : fallback;
    if (selected != folders.folders.cend())
      selectedFolderId = selected->folder.folderId;
  } else if (!requestedFolderFound) {
    fail(emailError(u"NotFound"),
         QStringLiteral("The requested mail folder is unavailable."));
    return {};
  }

  QVariantList projectedMessages;
  bool hasMore = false;
  if (!selectedFolderId.isEmpty()) {
    for (const auto &folder : folders.folders)
      if (folder.folder.folderId == selectedFolderId)
        canFetchOlder = folder.canFetchOlder();
    const auto messages = storage_.queryImapMessages(
        binding.profileId, binding.bindingReceipt, binding.bindingGeneration,
        selectedFolderId, static_cast<qsizetype>(limit) + 1, beforeUtcMs, beforeMessageId);
    if (!messages.ok()) {
      fail(errorName(messages.error),
           QStringLiteral("The local message headers are unavailable."));
      return {};
    }
    hasMore = messages.messages.size() > static_cast<qsizetype>(limit);
    const auto count = std::min(messages.messages.size(),
                                static_cast<qsizetype>(limit));
    projectedMessages.reserve(count);
    for (qsizetype index = 0; index < count; ++index)
      projectedMessages.push_back(messageMap(binding.profileId,
                                             selectedFolderId,
                                             messages.messages.at(index)));
  }

  const auto status = mailStatus(binding);
  const bool busy = status.state == u"synchronizing";
  const bool failed = status.state == u"degraded";
  if (busy)
    syncHistory_[binding.profileId].reported = status;
  const auto state = busy || failed ? status.state
                     : folders.folders.isEmpty() ? QStringLiteral("not-synchronized")
                                                 : QStringLiteral("metadata-ready");
  const auto syncError = failed ? status.reason : QString{};
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("profileId"), binding.profileId},
      {QStringLiteral("selectedFolderId"), selectedFolderId},
      {QStringLiteral("state"), state},
      {QStringLiteral("errorCode"), syncError},
      {QStringLiteral("folders"), projectedFolders},
      {QStringLiteral("filingFolders"), QVariantMap{
          {binding.profileId, organizationFolders(binding, folders.folders)}}},
      {QStringLiteral("messages"), projectedMessages},
      {QStringLiteral("conversations"), conversationRows(storage_, projectedMessages,
          {{binding.profileId, {binding.profileId, binding.bindingReceipt, binding.bindingGeneration}}})},
      {QStringLiteral("hasMore"), hasMore},
      {QStringLiteral("canFetchOlder"), canFetchOlder},
  };
}

bool EmailEngineService::syncing(const EmailProfileBinding &binding) const {
  const auto job = pendingSyncProfiles_.constFind(binding.profileId);
  return job != pendingSyncProfiles_.cend() &&
         job->first == binding.bindingReceipt &&
         job->second == binding.bindingGeneration;
}

void EmailEngineService::completeSync(const EmailProfileBinding &binding,
                                      EmailSyncOutcome outcome) {
  if (!syncing(binding))
    return;
  pendingSyncProfiles_.remove(binding.profileId);
  const auto target = pendingTargets_.take(binding.profileId);
  const auto owner = foregroundOwners_.take(binding.profileId);
  const bool interrupted = target.check && (target.check->deferred || target.check->yieldRequested ||
      !waitingChecks_.isEmpty() || !activeReads_.isEmpty());
  if (target.check && target.check->deferred)
    target.check->deferred();
  dispatchRead(binding.profileId);
  const auto current = profileBinding(binding.profileId, true);
  if (!authorityAvailable_) {
    // A send can finish during a brief configuration outage, even after
    // cancellation. Release any reported busy state when authority returns.
    if (target.submission && current && current->bindingReceipt == binding.bindingReceipt &&
        current->bindingGeneration == binding.bindingGeneration) {
      remember(binding.profileId, target, {outcome.state, outcome.errorCode});
      syncHistory_[binding.profileId].interrupted = true;
    }
    return;
  }
  if (target.submission)
    emit OutboxChanged();
  if (!current || current->bindingReceipt != binding.bindingReceipt ||
      current->bindingGeneration != binding.bindingGeneration) {
    emit SnapshotChanged(storage_.snapshot().revision);
    return;
  }
  if (target.check && target.check->dropped) {
    reportInterruptions();
    emit SnapshotChanged(storage_.snapshot().revision);
    return;
  }
  if (target.check && outcome.nextTurn) {
    target.check->arrivals = std::move(outcome.newMessageIds);
    target.check->yieldRequested = false;
    target.check->deferred = {};
    target.check->deferredProfile.clear();
    const auto delay = target.background && interrupted ? 5000 : 0;
    waitingChecks_.append({binding, target, owner, *outcome.nextTurn, elapsedMs() + delay});
    scheduleNext();
    return;
  }
  if (outcome.state != QStringLiteral("metadata-ready") &&
      outcome.state != QStringLiteral("degraded") &&
      outcome.state != QStringLiteral("cancelled")) {
    outcome.state = QStringLiteral("degraded");
    outcome.errorCode = QStringLiteral("adapter-invalid-result");
  }
  if (target.submission && !target.submission->scheduleId.isEmpty()) {
    // A worker can fail before claiming the attempt (for example when an
    // account lease is unavailable). Never silently retry that approval.
    if (outcome.submissionState.isEmpty())
      (void)storage_.holdScheduledSend(
          {binding.profileId, binding.bindingReceipt, binding.bindingGeneration},
          target.submission->outboxId, target.submission->scheduleId);
  } else if (target.id == u"inbox" && !target.background && !target.older) {
    // Manual Inbox sync can invalidate the sender on a scheduled message.
    emit OutboxChanged();
  }
  auto schedule = schedules_.find(binding.profileId);
  if (schedule != schedules_.end() && target.id == u"inbox" && !target.older) {
    // A completed manual Inbox check covers a waiting automatic check.
    // Retire it before projecting the terminal state, preserving alerts
    // already committed by that background job.
    if (!target.background)
      outcome.newMessageIds.clear();
    if (!target.background && outcome.state == u"metadata-ready") {
      waitingChecks_.removeIf([&](const WaitingCheck &job) {
        if (!job.target.background || job.binding.profileId != binding.profileId)
          return false;
        outcome.newMessageIds = job.target.check->arrivals;
        return true;
      });
    } else if (target.background && outcome.newMessageIds.isEmpty()) {
      // A continuation can lose its lease before reaching the next page.
      outcome.newMessageIds = target.check->arrivals;
    }
    // Arrival marks commit with each page. A network or battery pause may
    // cancel later pages but must not silence the already committed ones.
    if (schedulesEnabled_ && current->backgroundEnabled &&
        notifications_ && schedule->settings.notificationsEnabled && schedule->settings.intervalMinutes &&
        !outcome.newMessageIds.isEmpty())
      notifications_->post({binding.profileId, binding.bindingReceipt, binding.bindingGeneration},
                           outcome.newMessageIds, outcome.previewMessageId, outcome.previewText);
    if (target.background && !schedule->checking) {
      // A revoked or paused operation must not record a late success.
      outcome = {QStringLiteral("cancelled"), {}};
    } else if (target.background && outcome.errorCode == u"more-mail" && outcome.progressed) {
      schedule->continueSoon(elapsedMs());
    } else if (outcome.state == u"metadata-ready" || target.background) {
      const auto error = outcome.state == u"metadata-ready" ? QString{} :
          outcome.errorCode.isEmpty() ? QStringLiteral("interrupted") : outcome.errorCode;
      schedule->complete(elapsedMs(), QDateTime::currentMSecsSinceEpoch(),
                         int(outcome.newMessageIds.size()), error);
    }
  }
  if (notifications_ && outcome.state != u"cancelled")
    notifications_->refresh({binding.profileId, binding.bindingReceipt, binding.bindingGeneration});
  remember(binding.profileId, target, {outcome.state, outcome.errorCode});
  publishStatus(binding);
  emit SnapshotChanged(storage_.snapshot().revision);
}

QVariantMap EmailEngineService::projectSnapshot(
    const EmailStorageSnapshot &snapshot) const {
  QVariantList profiles;
  profiles.reserve(snapshot.profiles.size());
  for (const auto &profile : snapshot.profiles) {
    if (profile.binding.activationState != QStringLiteral("off-retained"))
      profiles.push_back(profileMap(profile));
  }
  QString mailState = QStringLiteral("not-synchronized");
  if (!snapshot.quiesced &&
      std::any_of(snapshot.profiles.cbegin(), snapshot.profiles.cend(),
                  [this](const auto &profile) {
                    return hasMailbox(profile) && syncing(profile.binding);
                  })) {
    mailState = QStringLiteral("synchronizing");
  } else {
    for (const auto &profile : snapshot.profiles) {
      if (snapshot.quiesced || !hasMailbox(profile))
        continue;
      const auto folders = storage_.queryImapFolders(
          profile.binding.profileId, profile.binding.bindingReceipt,
          profile.binding.bindingGeneration);
      if (folders.ok() && !folders.folders.isEmpty()) {
        mailState = QStringLiteral("metadata-available");
        break;
      }
    }
  }
  return {
      {QStringLiteral("version"), emailInterfaceVersion},
      {QStringLiteral("revision"),
       QVariant::fromValue<qulonglong>(snapshot.revision)},
      {QStringLiteral("state"), snapshot.quiesced
                                    ? QStringLiteral("quiesced")
                                    : QStringLiteral("ready")},
      {QStringLiteral("quiesceGeneration"),
       QVariant::fromValue<qulonglong>(snapshot.quiesceGeneration)},
      {QStringLiteral("mailState"), mailState},
      {QStringLiteral("preferences"),
       preferencesToVariantMap(snapshot.preferences)},
      {QStringLiteral("profiles"), profiles},
  };
}

} // namespace HyprShelld::Emaild
