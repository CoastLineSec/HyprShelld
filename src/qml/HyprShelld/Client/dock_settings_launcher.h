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
  Q_PROPERTY(bool available READ available NOTIFY stateChanged)
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)

public:
  explicit DockSettingsLauncher(QObject *parent = nullptr);
  DockSettingsLauncher(QDBusConnection connection, QObject *parent);
  ~DockSettingsLauncher() override;

  [[nodiscard]] bool available() const { return search_ != nullptr; }
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] QString errorText() const { return errorText_; }
  Q_INVOKABLE void openSettings();

signals:
  void stateChanged();

private:
  void setOwner(const QString &owner);
  void activate(qulonglong generation);
  void finish(const QString &errorText = {});

  QDBusConnection connection_;
  std::unique_ptr<OrgHyprshelldSearch1Interface> search_;
  bool busy_ = false;
  QString errorText_;
};

} // namespace HyprShelld
