#pragma once

#include "launcher_models.h"

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>
#include <QtTypes>

#include <memory>

namespace HyprShelld {

class LauncherControllerPrivate;

class LauncherController final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(HyprShelld::LauncherCategoryModel *categoryModel READ categoryModel
                 CONSTANT)
  Q_PROPERTY(HyprShelld::LauncherResultModel *applicationModel READ
                 applicationModel CONSTANT)
  Q_PROPERTY(
      HyprShelld::LauncherActionModel *actionModel READ actionModel CONSTANT)

  Q_PROPERTY(
      QString catalogStatus READ catalogStatus NOTIFY catalogStateChanged)
  Q_PROPERTY(qulonglong catalogGeneration READ catalogGeneration NOTIFY
                 catalogStateChanged)
  Q_PROPERTY(
      QString catalogErrorCode READ catalogErrorCode NOTIFY catalogStateChanged)
  Q_PROPERTY(bool catalogUsable READ catalogUsable NOTIFY catalogStateChanged)
  Q_PROPERTY(
      bool refreshPending READ refreshPending NOTIFY refreshPendingChanged)

  Q_PROPERTY(QString filterText READ filterText NOTIFY filterTextChanged)
  Q_PROPERTY(
      QString queryErrorText READ queryErrorText NOTIFY queryErrorTextChanged)
  Q_PROPERTY(QString selectedCategoryId READ selectedCategoryId NOTIFY
                 selectedCategoryIdChanged)
  Q_PROPERTY(
      QString selectedDesktopId READ selectedDesktopId NOTIFY selectionChanged)
  Q_PROPERTY(int selectedApplicationIndex READ selectedApplicationIndex NOTIFY
                 selectionChanged)
  Q_PROPERTY(bool queryPending READ queryPending NOTIFY queryPendingChanged)

  Q_PROPERTY(
      bool actionsPending READ actionsPending NOTIFY actionsPendingChanged)
  Q_PROPERTY(
      QString actionDesktopId READ actionDesktopId NOTIFY actionStateChanged)
  Q_PROPERTY(
      QString actionErrorText READ actionErrorText NOTIFY actionStateChanged)

  Q_PROPERTY(QString activationPendingDesktopId READ activationPendingDesktopId
                 NOTIFY activationStateChanged)
  Q_PROPERTY(QString activationStatus READ activationStatus NOTIFY
                 activationStateChanged)

public:
  explicit LauncherController(QObject *parent = nullptr);
  LauncherController(QDBusConnection connection, QObject *parent);
  ~LauncherController() override;

  LauncherController(const LauncherController &) = delete;
  LauncherController &operator=(const LauncherController &) = delete;

  [[nodiscard]] LauncherCategoryModel *categoryModel();
  [[nodiscard]] LauncherResultModel *applicationModel();
  [[nodiscard]] LauncherActionModel *actionModel();

  [[nodiscard]] QString catalogStatus() const;
  [[nodiscard]] qulonglong catalogGeneration() const;
  [[nodiscard]] QString catalogErrorCode() const;
  [[nodiscard]] bool catalogUsable() const;
  [[nodiscard]] bool refreshPending() const;

  [[nodiscard]] QString filterText() const;
  [[nodiscard]] QString queryErrorText() const;
  [[nodiscard]] QString selectedCategoryId() const;
  [[nodiscard]] QString selectedDesktopId() const;
  [[nodiscard]] int selectedApplicationIndex() const;
  [[nodiscard]] bool queryPending() const;

  [[nodiscard]] bool actionsPending() const;
  [[nodiscard]] QString actionDesktopId() const;
  [[nodiscard]] QString actionErrorText() const;

  [[nodiscard]] QString activationPendingDesktopId() const;
  [[nodiscard]] QString activationStatus() const;

  Q_INVOKABLE void beginSession();
  Q_INVOKABLE void endSession();
  Q_INVOKABLE void requestFilter(const QString &text);
  Q_INVOKABLE void selectCategory(const QString &categoryId);
  Q_INVOKABLE void selectApplication(const QString &desktopId);
  Q_INVOKABLE void cancelPendingQuery();
  Q_INVOKABLE void requestActions(const QString &desktopId);
  Q_INVOKABLE void clearActions();
  Q_INVOKABLE void refreshCatalog();
  Q_INVOKABLE void activate(const QString &desktopId, const QString &actionId,
                            const QString &activationToken);

signals:
  void catalogStateChanged();
  void refreshPendingChanged();
  void filterTextChanged();
  void queryErrorTextChanged();
  void selectedCategoryIdChanged();
  void selectionChanged();
  void queryPendingChanged();
  void actionsPendingChanged();
  void actionStateChanged();
  void activationStateChanged();

  void activationAccepted(const QString &desktopId, const QString &actionId);
  void activationFailed(const QString &desktopId, const QString &actionId,
                        const QString &status);

private:
  LauncherCategoryModel categoryModel_;
  LauncherResultModel applicationModel_;
  LauncherActionModel actionModel_;
  std::unique_ptr<LauncherControllerPrivate> impl_;

  friend class LauncherControllerPrivate;
};

} // namespace HyprShelld
