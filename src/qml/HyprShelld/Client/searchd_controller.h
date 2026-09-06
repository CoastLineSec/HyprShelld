#pragma once

#include "search_result_model.h"

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <QtTypes>

#include <memory>

namespace HyprShelld {

class SearchdControllerPrivate;

// Owns the client-side Searchd composition policy. The Full launcher exposes
// exactly one deliberately selected provider, while the compact Search bar
// keeps provider-local models in its fixed Applications, Files, Folders, Web
// order. QML receives bounded display text and opaque capabilities, never an
// actionable path, URL, command, or backend-native identity.
class SearchdController final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(
      HyprShelld::SearchResultModel *fullFileModel READ fullFileModel CONSTANT)
  Q_PROPERTY(HyprShelld::SearchResultModel *fullFolderModel READ fullFolderModel
                 CONSTANT)
  Q_PROPERTY(HyprShelld::SearchResultModel *fullSettingsModel READ
                 fullSettingsModel CONSTANT)
  Q_PROPERTY(
      HyprShelld::SearchResultModel *fullWebModel READ fullWebModel CONSTANT)
  Q_PROPERTY(HyprShelld::SearchResultModel *compactApplicationModel READ
                 compactApplicationModel CONSTANT)
  Q_PROPERTY(HyprShelld::SearchResultModel *compactFileModel READ
                 compactFileModel CONSTANT)
  Q_PROPERTY(HyprShelld::SearchResultModel *compactFolderModel READ
                 compactFolderModel CONSTANT)
  Q_PROPERTY(HyprShelld::SearchResultModel *compactWebModel READ compactWebModel
                 CONSTANT)

  Q_PROPERTY(QString selectedFullSourceId READ selectedFullSourceId NOTIFY
                 fullStateChanged)
  Q_PROPERTY(QString fullQueryText READ fullQueryText NOTIFY fullStateChanged)
  Q_PROPERTY(QString selectedFullResultId READ selectedFullResultId NOTIFY
                 fullStateChanged)
  Q_PROPERTY(bool fullFileQueryPending READ fullFileQueryPending NOTIFY
                 fullStateChanged)
  Q_PROPERTY(bool fullFolderQueryPending READ fullFolderQueryPending NOTIFY
                 fullStateChanged)
  Q_PROPERTY(bool fullSettingsQueryPending READ fullSettingsQueryPending NOTIFY
                 fullStateChanged)
  Q_PROPERTY(
      bool fullWebQueryPending READ fullWebQueryPending NOTIFY fullStateChanged)
  Q_PROPERTY(
      QString fullFileErrorText READ fullFileErrorText NOTIFY fullStateChanged)
  Q_PROPERTY(QString fullFolderErrorText READ fullFolderErrorText NOTIFY
                 fullStateChanged)
  Q_PROPERTY(QString fullSettingsErrorText READ fullSettingsErrorText NOTIFY
                 fullStateChanged)
  Q_PROPERTY(
      QString fullWebErrorText READ fullWebErrorText NOTIFY fullStateChanged)

  Q_PROPERTY(
      QString compactQueryText READ compactQueryText NOTIFY compactStateChanged)
  Q_PROPERTY(QString selectedCompactResultId READ selectedCompactResultId NOTIFY
                 compactStateChanged)
  Q_PROPERTY(QString selectedCompactResultKind READ selectedCompactResultKind
                 NOTIFY compactStateChanged)
  Q_PROPERTY(bool compactApplicationQueryPending READ
                 compactApplicationQueryPending NOTIFY compactStateChanged)
  Q_PROPERTY(bool compactFileQueryPending READ compactFileQueryPending NOTIFY
                 compactStateChanged)
  Q_PROPERTY(bool compactFolderQueryPending READ compactFolderQueryPending
                 NOTIFY compactStateChanged)
  Q_PROPERTY(bool compactWebQueryPending READ compactWebQueryPending NOTIFY
                 compactStateChanged)
  Q_PROPERTY(QString compactApplicationErrorText READ
                 compactApplicationErrorText NOTIFY compactStateChanged)
  Q_PROPERTY(QString compactFileErrorText READ compactFileErrorText NOTIFY
                 compactStateChanged)
  Q_PROPERTY(QString compactFolderErrorText READ compactFolderErrorText NOTIFY
                 compactStateChanged)
  Q_PROPERTY(QString compactWebErrorText READ compactWebErrorText NOTIFY
                 compactStateChanged)

  Q_PROPERTY(QString applicationStatus READ applicationStatus NOTIFY
                 providerStateChanged)
  Q_PROPERTY(QString filesystemStatus READ filesystemStatus NOTIFY
                 providerStateChanged)
  Q_PROPERTY(QString filesystemErrorCode READ filesystemErrorCode NOTIFY
                 providerStateChanged)
  Q_PROPERTY(qulonglong filesystemConfigRevision READ filesystemConfigRevision
                 NOTIFY providerStateChanged)
  Q_PROPERTY(QString filesystemConfigRevisionToken READ filesystemConfigRevisionToken
                 NOTIFY providerStateChanged)
  Q_PROPERTY(qulonglong filesystemGeneration READ filesystemGeneration NOTIFY
                 providerStateChanged)
  Q_PROPERTY(qulonglong filesystemIndexedFiles READ filesystemIndexedFiles
                 NOTIFY providerStateChanged)
  Q_PROPERTY(qulonglong filesystemIndexedFolders READ filesystemIndexedFolders
                 NOTIFY providerStateChanged)
  Q_PROPERTY(qulonglong filesystemIndexedContentFiles READ
                 filesystemIndexedContentFiles NOTIFY providerStateChanged)
  Q_PROPERTY(qulonglong filesystemIndexedMetadataFiles READ
                 filesystemIndexedMetadataFiles NOTIFY providerStateChanged)
  Q_PROPERTY(qulonglong filesystemIndexSizeBytes READ filesystemIndexSizeBytes
                 NOTIFY providerStateChanged)
  Q_PROPERTY(qlonglong filesystemLastSuccessMilliseconds READ
                 filesystemLastSuccessMilliseconds NOTIFY providerStateChanged)
  Q_PROPERTY(QVariantList filesystemSkippedCounts READ filesystemSkippedCounts
                 NOTIFY providerStateChanged)
  Q_PROPERTY(QVariantList filesystemRootHealth READ filesystemRootHealth NOTIFY
                 providerStateChanged)
  Q_PROPERTY(bool filesystemResultsEnabled READ filesystemResultsEnabled NOTIFY
                 providerStateChanged)
  Q_PROPERTY(
      QString settingsStatus READ settingsStatus NOTIFY providerStateChanged)
  Q_PROPERTY(QString webStatus READ webStatus NOTIFY providerStateChanged)
  Q_PROPERTY(
      bool webResultsEnabled READ webResultsEnabled NOTIFY providerStateChanged)
  Q_PROPERTY(QString webEngine READ webEngine NOTIFY providerStateChanged)
  Q_PROPERTY(
      bool applicationResultsEnabled READ applicationResultsEnabled WRITE
          setApplicationResultsEnabled NOTIFY applicationResultsEnabledChanged)
  Q_PROPERTY(QString activationPendingResultId READ activationPendingResultId
                 NOTIFY activationStateChanged)
  Q_PROPERTY(QString fullActivationStatus READ fullActivationStatus NOTIFY
                 activationStateChanged)
  Q_PROPERTY(QString fullActivationErrorText READ fullActivationErrorText NOTIFY
                 activationStateChanged)
  Q_PROPERTY(QString compactActivationStatus READ compactActivationStatus NOTIFY
                 activationStateChanged)
  Q_PROPERTY(QString compactActivationErrorText READ compactActivationErrorText
                 NOTIFY activationStateChanged)
  Q_PROPERTY(bool filesystemMaintenancePending READ filesystemMaintenancePending
                 NOTIFY filesystemMaintenanceChanged)
  Q_PROPERTY(
      QString filesystemMaintenanceAction READ filesystemMaintenanceAction
          NOTIFY filesystemMaintenanceChanged)
  Q_PROPERTY(
      QString filesystemMaintenanceStatus READ filesystemMaintenanceStatus
          NOTIFY filesystemMaintenanceChanged)
  Q_PROPERTY(
      QString filesystemMaintenanceErrorText READ filesystemMaintenanceErrorText
          NOTIFY filesystemMaintenanceChanged)

public:
  explicit SearchdController(QObject *parent = nullptr);
  SearchdController(QDBusConnection connection, QObject *parent);
  ~SearchdController() override;

  SearchdController(const SearchdController &) = delete;
  SearchdController &operator=(const SearchdController &) = delete;

  [[nodiscard]] SearchResultModel *fullFileModel();
  [[nodiscard]] SearchResultModel *fullFolderModel();
  [[nodiscard]] SearchResultModel *fullSettingsModel();
  [[nodiscard]] SearchResultModel *fullWebModel();
  [[nodiscard]] SearchResultModel *compactApplicationModel();
  [[nodiscard]] SearchResultModel *compactFileModel();
  [[nodiscard]] SearchResultModel *compactFolderModel();
  [[nodiscard]] SearchResultModel *compactWebModel();

  [[nodiscard]] QString selectedFullSourceId() const;
  [[nodiscard]] QString fullQueryText() const;
  [[nodiscard]] QString selectedFullResultId() const;
  [[nodiscard]] bool fullFileQueryPending() const;
  [[nodiscard]] bool fullFolderQueryPending() const;
  [[nodiscard]] bool fullSettingsQueryPending() const;
  [[nodiscard]] bool fullWebQueryPending() const;
  [[nodiscard]] QString fullFileErrorText() const;
  [[nodiscard]] QString fullFolderErrorText() const;
  [[nodiscard]] QString fullSettingsErrorText() const;
  [[nodiscard]] QString fullWebErrorText() const;

  [[nodiscard]] QString compactQueryText() const;
  [[nodiscard]] QString selectedCompactResultId() const;
  [[nodiscard]] QString selectedCompactResultKind() const;
  [[nodiscard]] bool compactApplicationQueryPending() const;
  [[nodiscard]] bool compactFileQueryPending() const;
  [[nodiscard]] bool compactFolderQueryPending() const;
  [[nodiscard]] bool compactWebQueryPending() const;
  [[nodiscard]] QString compactApplicationErrorText() const;
  [[nodiscard]] QString compactFileErrorText() const;
  [[nodiscard]] QString compactFolderErrorText() const;
  [[nodiscard]] QString compactWebErrorText() const;

  [[nodiscard]] QString applicationStatus() const;
  [[nodiscard]] QString filesystemStatus() const;
  [[nodiscard]] QString filesystemErrorCode() const;
  [[nodiscard]] qulonglong filesystemConfigRevision() const;
  [[nodiscard]] QString filesystemConfigRevisionToken() const;
  [[nodiscard]] qulonglong filesystemGeneration() const;
  [[nodiscard]] qulonglong filesystemIndexedFiles() const;
  [[nodiscard]] qulonglong filesystemIndexedFolders() const;
  [[nodiscard]] qulonglong filesystemIndexedContentFiles() const;
  [[nodiscard]] qulonglong filesystemIndexedMetadataFiles() const;
  [[nodiscard]] qulonglong filesystemIndexSizeBytes() const;
  [[nodiscard]] qlonglong filesystemLastSuccessMilliseconds() const;
  [[nodiscard]] QVariantList filesystemSkippedCounts() const;
  [[nodiscard]] QVariantList filesystemRootHealth() const;
  [[nodiscard]] bool filesystemResultsEnabled() const;
  [[nodiscard]] QString settingsStatus() const;
  [[nodiscard]] QString webStatus() const;
  [[nodiscard]] bool webResultsEnabled() const;
  [[nodiscard]] QString webEngine() const;
  [[nodiscard]] bool applicationResultsEnabled() const;
  [[nodiscard]] QString activationPendingResultId() const;
  [[nodiscard]] QString fullActivationStatus() const;
  [[nodiscard]] QString fullActivationErrorText() const;
  [[nodiscard]] QString compactActivationStatus() const;
  [[nodiscard]] QString compactActivationErrorText() const;
  [[nodiscard]] bool filesystemMaintenancePending() const;
  [[nodiscard]] QString filesystemMaintenanceAction() const;
  [[nodiscard]] QString filesystemMaintenanceStatus() const;
  [[nodiscard]] QString filesystemMaintenanceErrorText() const;
  void setApplicationResultsEnabled(bool enabled);

  Q_INVOKABLE void beginSession();
  Q_INVOKABLE void endSession();
  Q_INVOKABLE void refreshProviderStates();
  Q_INVOKABLE void selectFullSource(const QString &sourceId);
  Q_INVOKABLE void requestFullQuery(const QString &text);
  Q_INVOKABLE void selectFullResult(const QString &resultId,
                                    const QString &resultKind);
  Q_INVOKABLE void requestCompactQuery(const QString &text);
  Q_INVOKABLE void selectCompactResult(const QString &resultId,
                                       const QString &resultKind);
  Q_INVOKABLE void activateResult(const QString &resultId,
                                  const QString &resultKind,
                                  const QString &actionId,
                                  const QString &activationToken = {});
  Q_INVOKABLE void rescanFilesystemIndex();
  Q_INVOKABLE void rebuildFilesystemIndex();
  Q_INVOKABLE void deleteFilesystemIndex();
  Q_INVOKABLE void retryProvider(const QString &providerId);

signals:
  void fullStateChanged();
  void compactStateChanged();
  void providerStateChanged();
  void applicationResultsEnabledChanged();
  void activationStateChanged();
  void filesystemMaintenanceChanged();
  void activationAccepted(const QString &resultId, const QString &resultKind,
                          const QString &actionId);
  void activationFailed(const QString &resultId, const QString &resultKind,
                        const QString &actionId, const QString &status);

private:
  SearchResultModel fullFileModel_;
  SearchResultModel fullFolderModel_;
  SearchResultModel fullSettingsModel_;
  SearchResultModel fullWebModel_;
  SearchResultModel compactApplicationModel_;
  SearchResultModel compactFileModel_;
  SearchResultModel compactFolderModel_;
  SearchResultModel compactWebModel_;
  std::unique_ptr<SearchdControllerPrivate> impl_;

  friend class SearchdControllerPrivate;
};

} // namespace HyprShelld
