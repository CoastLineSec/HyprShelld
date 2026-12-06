#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <memory>

class OrgHyprshelldSearch1Interface;

namespace HyprShelld {

class DockSettingsLauncher final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON
  Q_PROPERTY(QString settingsDesktopId READ settingsDesktopId CONSTANT)
  Q_PROPERTY(bool available READ available NOTIFY stateChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(QString errorDesktopId READ errorDesktopId NOTIFY stateChanged)
  Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)

public:
  explicit DockSettingsLauncher(QObject *parent = nullptr);
  DockSettingsLauncher(QDBusConnection connection, QObject *parent);
  ~DockSettingsLauncher() override;

  [[nodiscard]] QString settingsDesktopId() const;
  [[nodiscard]] bool available() const { return search_ != nullptr; }
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] QString errorText() const { return errorText_; }
  [[nodiscard]] QString errorDesktopId() const { return errorDesktopId_; }
  Q_INVOKABLE void openSettings();
  Q_INVOKABLE void openPinnedApplication(const QString &desktopId);

signals:
  void stateChanged();

private:
  void setOwner(const QString &owner);
  void openApplication(const QString &desktopId);
  void activate(qulonglong generation, const QString &desktopId);
  void finish(const QString &errorText = {}, const QString &desktopId = {});

  QDBusConnection connection_;
  std::unique_ptr<OrgHyprshelldSearch1Interface> search_;
  bool busy_ = false;
  QString errorText_;
  QString errorDesktopId_;
};

} // namespace HyprShelld
