#pragma once

#include <QDateTime>
#include <QString>
#include <QVariantMap>
#include <QVector>
#include <QtTypes>

#include <functional>
#include <memory>

namespace HyprShelld::Emaild {

inline constexpr quint32 emailStorageSchemaVersion = 4;
inline constexpr qsizetype maximumEmailProfiles = 64;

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

struct EmailPreferences final {
  bool backgroundEnabled = true;
  bool remoteImagesDefault = false;
  NotificationPreview notificationPreview = NotificationPreview::Sender;
  QString messageListDensity = QStringLiteral("comfortable");
  QString readingPane = QStringLiteral("right");
  bool conversationView = true;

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

struct EmailProfileSummary final {
  EmailProfileBinding binding;
  ProfileStorageHealth storageHealth = ProfileStorageHealth::Missing;
  quint64 dirtyDrafts = 0;
  quint64 queuedOutbox = 0;
  quint64 unknownOutbox = 0;
  quint64 pendingMutations = 0;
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

struct RevisionResult final : StorageResult {
  quint64 revision = 0;
};

struct DraftResult final : StorageResult {
  quint64 revision = 0;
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

class EmailStorage final {
public:
  // The optional hook is an internal deterministic crash/failure seam used by
  // storage tests. Production constructs EmailStorage without it.
  using FailureInjection = std::function<bool(QStringView)>;
  explicit EmailStorage(QString rootPath,
                        FailureInjection failureInjection = {});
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
  [[nodiscard]] RevisionResult setPreferences(
      quint64 expectedRevision, const EmailPreferences &preferences);

  // Accountsd is the binding authority. This internal operation consumes one
  // already-validated, non-secret binding projection and never accepts a
  // credential, token, password, or provider session.
  [[nodiscard]] RevisionResult
  reconcileProfile(const EmailProfileBinding &binding);

  [[nodiscard]] DraftResult saveDraft(QStringView profileId,
                                      QStringView draftId,
                                      quint64 expectedRevision,
                                      QStringView subject,
                                      QStringView plainBody);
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
