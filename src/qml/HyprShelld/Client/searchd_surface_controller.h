#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

class QProcess;
class QTimer;

namespace HyprShelld {

// Opens Searchd's two surfaced-owned interfaces through the exact Hyprland
// global shortcuts registered by hyprshelld-surfaced. No caller-provided
// dispatcher, command, or argument crosses this boundary.
class SearchdSurfaceController final : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

  Q_PROPERTY(bool available READ available CONSTANT)
  Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
  Q_PROPERTY(
      QString pendingSurfaceMode READ pendingSurfaceMode NOTIFY stateChanged)
  Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)

public:
  struct Options final {
    QString hyprctlExecutable;
    int timeoutMilliseconds = 3000;
  };

  explicit SearchdSurfaceController(QObject *parent = nullptr);
  explicit SearchdSurfaceController(Options options, QObject *parent = nullptr);
  ~SearchdSurfaceController() override;

  SearchdSurfaceController(const SearchdSurfaceController &) = delete;
  SearchdSurfaceController &
  operator=(const SearchdSurfaceController &) = delete;

  [[nodiscard]] bool available() const;
  [[nodiscard]] bool busy() const;
  [[nodiscard]] QString pendingSurfaceMode() const;
  [[nodiscard]] QString errorText() const;

  Q_INVOKABLE bool openFullLauncher();
  Q_INVOKABLE bool openSearchBar();

signals:
  void stateChanged();
  void openAccepted(const QString &surfaceMode);
  void openFailed(const QString &surfaceMode, const QString &errorText);

private:
  enum class SurfaceMode {
    FullLauncher,
    SearchBar,
  };

  enum class ProcessStage {
    None,
    RegistrationCheck,
    ProviderCheck,
    Dispatch,
  };

  [[nodiscard]] bool requestOpen(SurfaceMode mode);
  void startProcess(ProcessStage stage, const QStringList &arguments);
  void handleProcessFinished(int exitCode, bool normalExit);
  void readStandardOutput();
  [[nodiscard]] bool registrationIncludesActiveShortcut();
  void dispatchActiveShortcut();
  void finishSuccess();
  void finishFailure(const QString &message);
  void setState(bool busy, const QString &pendingSurfaceMode,
                const QString &errorText);

  Options options_;
  QProcess *process_ = nullptr;
  QTimer *timeoutTimer_ = nullptr;
  QString activeSurfaceMode_;
  QString activeShortcut_;
  QByteArray standardOutput_;
  ProcessStage processStage_ = ProcessStage::None;
  bool available_ = false;
  bool busy_ = false;
  bool completionHandled_ = false;
  bool timedOut_ = false;
  bool outputLimitExceeded_ = false;
  QString errorText_;
};

} // namespace HyprShelld
