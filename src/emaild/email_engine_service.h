#pragma once

#include "email_storage.h"

#include <QDBusContext>
#include <QObject>
#include <QVariantMap>

#include <functional>

namespace HyprShelld::Emaild {

inline constexpr auto emailBusName = "org.hyprshelld.Email1";
inline constexpr auto emailObjectPath = "/org/hyprshelld/Email1";
inline constexpr quint32 emailInterfaceVersion = 1;

class EmailEngineService final : public QObject, protected QDBusContext {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Email1")

public:
  using DraftPeerCheck = std::function<bool(const QString &)>;
  explicit EmailEngineService(EmailStorage &storage, QObject *parent = nullptr,
                              DraftPeerCheck verifyDraftPeer = {});
  void setAuthorityAvailable(bool available);
  [[nodiscard]] bool authorityAvailable() const;

public slots:
  [[nodiscard]] QVariantMap GetSnapshot();
  [[nodiscard]] qulonglong SetPreferences(
      const QString &requestId, qulonglong expectedRevision,
      const QVariantMap &preferences);
  [[nodiscard]] QVariantMap ListDrafts(const QString &profileId,
                                       const QString &bindingReceipt,
                                       qulonglong generation, uint offset);
  [[nodiscard]] QVariantMap QueryDrafts(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, uint offset, const QVariantMap &query);
  [[nodiscard]] QVariantMap GetDraft(const QString &profileId,
                                     const QString &bindingReceipt,
                                     qulonglong generation,
                                     const QString &draftId);
  [[nodiscard]] qulonglong SaveDraft(
      const QString &profileId, const QString &bindingReceipt,
      qulonglong generation, const QString &draftId,
      qulonglong expectedRevision, const QVariantMap &fields);
  [[nodiscard]] bool DiscardDraft(const QString &profileId,
                                  const QString &bindingReceipt,
                                  qulonglong generation, const QString &draftId,
                                  qulonglong expectedRevision);
  [[nodiscard]] bool DiscardDrafts(const QString &profileId,
                                   const QString &bindingReceipt,
                                   qulonglong generation,
                                   const QVariantMap &revisions);
  [[nodiscard]] QVariantMap ReconcileProfile(const QString &requestId,
                                             const QVariantMap &binding);
  [[nodiscard]] QVariantMap PrepareDisable(const QString &requestId,
                                           qulonglong componentGeneration);
  [[nodiscard]] QVariantMap CancelDisable(const QString &requestId,
                                          qulonglong componentGeneration);
  [[nodiscard]] QVariantMap PrepareProfilePause(
      const QString &requestId, const QString &profileId,
      const QString &bindingReceipt, qulonglong pauseGeneration);
  [[nodiscard]] QVariantMap RetireProfile(
      const QString &requestId, const QString &profileId,
      const QString &bindingReceipt, qulonglong pauseGeneration,
      const QString &disposition);

signals:
  void SnapshotChanged(qulonglong revision);
  void AuthorityChanged(bool available);

private:
  [[nodiscard]] bool validRequestId(QStringView requestId) const;
  [[nodiscard]] bool admitMutation();
  [[nodiscard]] bool admitDraftAccess();
  [[nodiscard]] bool admitConfigMutation();
  [[nodiscard]] bool authorizedCaller(QStringView wellKnownService) const;
  void fail(const QString &name, const QString &message);
  [[nodiscard]] QVariantMap draftPage(const DraftListResult &result,
                                      bool includeCreated);
  [[nodiscard]] QVariantMap projectSnapshot(
      const EmailStorageSnapshot &snapshot) const;

  EmailStorage &storage_;
  DraftPeerCheck verifyDraftPeer_;
  bool authorityAvailable_ = true;
};

} // namespace HyprShelld::Emaild
