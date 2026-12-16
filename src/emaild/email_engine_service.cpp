#include "email_engine_service.h"
#include "application/session_bus_peer.h"
#include "email_attachment.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusReply>
#include <QMetaType>
#include <QSet>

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

[[nodiscard]] QVariantMap draftSummary(const LocalDraft &draft) {
  return {{QStringLiteral("draftId"), draft.draftId},
          {QStringLiteral("revision"), draft.revision},
          {QStringLiteral("to"), draft.to},
          {QStringLiteral("subject"), draft.subject},
          {QStringLiteral("attachmentCount"), draft.attachmentCount},
          {QStringLiteral("updatedUtcMs"), draft.updatedUtcMs},
          {QStringLiteral("interrupted"), draft.interrupted}};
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
  if (fields.size() != (files == fields.cend() ? 6 : 7) ||
      interrupted.metaType().id() != QMetaType::Bool ||
      !text(QStringLiteral("to"), draft.to) ||
      !text(QStringLiteral("cc"), draft.cc) ||
      !text(QStringLiteral("bcc"), draft.bcc) ||
      !text(QStringLiteral("subject"), draft.subject) ||
      !text(QStringLiteral("plainBody"), draft.plainBody))
    return false;
  draft.interrupted = interrupted.toBool();
  return files == fields.cend() ||
         parseDraftAttachments(*files, draft.attachments.emplace());
}

[[nodiscard]] QVariantMap profileMap(const EmailProfileSummary &profile) {
  return {
      {QStringLiteral("profileId"), profile.binding.profileId},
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

EmailEngineService::EmailEngineService(EmailStorage &storage, QObject *parent,
                                       DraftPeerCheck verifyDraftPeer)
    : QObject(parent), storage_(storage),
      verifyDraftPeer_(std::move(verifyDraftPeer)) {}

void EmailEngineService::setAuthorityAvailable(const bool available) {
  if (authorityAvailable_ == available)
    return;
  authorityAvailable_ = available;
  emit AuthorityChanged(available);
  if (available) {
    const auto revision = storage_.snapshot().revision;
    if (revision != 0)
      emit SnapshotChanged(revision);
  }
}

bool EmailEngineService::authorityAvailable() const {
  return authorityAvailable_;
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
  if (!preferencesFromVariantMap(preferences, parsed, validationError)) {
    fail(emailError(u"InvalidRequest"),
         QStringLiteral("The preference snapshot is invalid."));
    return 0;
  }
  const auto result = storage_.setPreferences(expectedRevision, parsed);
  if (!result.ok()) {
    fail(errorName(result.error),
         result.error == StorageError::Conflict
             ? QStringLiteral("The preference revision is stale. Refresh and retry.")
             : QStringLiteral("Email preferences could not be saved."));
    return 0;
  }
  emit SnapshotChanged(result.revision);
  return result.revision;
}

QVariantMap EmailEngineService::ListDrafts(const QString &profileId,
                                           const QString &bindingReceipt,
                                           const qulonglong generation,
                                           const uint offset) {
  if (!admitDraftAccess())
    return {};
  return draftPage(
      storage_.listDrafts({profileId, bindingReceipt, generation}, offset, 50),
      false);
}

QVariantMap EmailEngineService::QueryDrafts(
    const QString &profileId, const QString &bindingReceipt,
    const qulonglong generation, const uint offset, const QVariantMap &query) {
  if (!admitDraftAccess())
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
  if (!admitDraftAccess())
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
  return fields;
}

qulonglong EmailEngineService::SaveDraft(const QString &profileId,
                                         const QString &bindingReceipt,
                                         const qulonglong generation,
                                         const QString &draftId,
                                         const qulonglong expectedRevision,
                                         const QVariantMap &fields) {
  if (!admitDraftAccess())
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

bool EmailEngineService::DiscardDraft(const QString &profileId,
                                      const QString &bindingReceipt,
                                      const qulonglong generation,
                                      const QString &draftId,
                                      const qulonglong expectedRevision) {
  if (!admitDraftAccess())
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
  if (!admitDraftAccess())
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
  const auto result = storage_.reconcileProfile(binding);
  if (!result.ok()) {
    fail(errorName(result.error),
         QStringLiteral("The account binding could not be reconciled."));
    return {};
  }
  emit SnapshotChanged(result.revision);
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
  const auto result = storage_.prepareDisable(requestId, componentGeneration);
  if (!result.ok()) {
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
  const auto result = storage_.prepareProfilePause(
      profileId, bindingReceipt, pauseGeneration);
  if (!result.ok()) {
    const auto name = result.detail == QStringLiteral("binding-receipt-mismatch")
                          ? emailError(u"ReceiptMismatch")
                          : errorName(result.error);
    fail(name, QStringLiteral("The profile could not be safely paused."));
    return {};
  }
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
  const auto result = storage_.retireProfile(
      profileId, bindingReceipt, pauseGeneration, disposition);
  if (!result.ok()) {
    const auto name = result.detail.contains(QStringLiteral("mismatch"))
                          ? emailError(u"ReceiptMismatch")
                          : errorName(result.error);
    fail(name, QStringLiteral("The profile could not be safely retired."));
    return {};
  }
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

bool EmailEngineService::admitDraftAccess() {
  // The bus name alone can be acquired while the application is closed.
  if (calledFromDBus() && authorizedCaller(u"org.hyprshelld.EmailApp1")) {
    const auto owner = message().service();
    const bool trusted =
        verifyDraftPeer_
            ? verifyDraftPeer_(owner)
            : isSessionBusPeer(connection(), owner, "hyprshelld-email.service",
                               HYPRSHELLD_EMAIL_INSTALL_PATH);
    if (trusted)
      return admitMutation();
  }
  fail(emailError(u"NotAuthorized"),
       QStringLiteral("Only the Emaild application may access local drafts."));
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

QVariantMap EmailEngineService::projectSnapshot(
    const EmailStorageSnapshot &snapshot) const {
  QVariantList profiles;
  profiles.reserve(snapshot.profiles.size());
  for (const auto &profile : snapshot.profiles) {
    if (profile.binding.activationState != QStringLiteral("off-retained"))
      profiles.push_back(profileMap(profile));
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
      {QStringLiteral("mailState"), QStringLiteral("not-synchronized")},
      {QStringLiteral("preferences"),
       preferencesToVariantMap(snapshot.preferences)},
      {QStringLiteral("profiles"), profiles},
  };
}

} // namespace HyprShelld::Emaild
