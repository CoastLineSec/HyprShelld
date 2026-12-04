#include "searchd_surface_controller.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QProcess>
#include <QTimer>

#include <utility>

#ifndef HYPRCTL_EXECUTABLE
#error "HYPRCTL_EXECUTABLE must name the Hyprland IPC client"
#endif

namespace HyprShelld {
namespace {

const QString fullLauncherMode = QStringLiteral("full-launcher");
const QString searchBarMode = QStringLiteral("search-bar");
const QString fullLauncherShortcut = QStringLiteral("hyprshelld:full-launcher");
const QString searchBarShortcut = QStringLiteral("hyprshelld:search-bar");

constexpr qsizetype maximumControlOutputBytes = 256 * 1024;
constexpr qsizetype maximumRegistrationEntries = 4096;
constexpr qsizetype maximumShortcutNameCodeUnits = 512;
constexpr qsizetype maximumShortcutDescriptionCodeUnits = 4096;

[[nodiscard]] bool executableIsUsable(const QString &path) {
  const QFileInfo executable(path);
  return executable.isAbsolute() && executable.isFile() &&
         executable.isExecutable();
}

[[nodiscard]] bool validSingleLineText(const QString &text,
                                       const qsizetype maximumCodeUnits,
                                       const bool allowEmpty) {
  if ((!allowEmpty && text.isEmpty()) || text.size() > maximumCodeUnits)
    return false;

  for (qsizetype index = 0; index < text.size(); ++index) {
    const auto character = text.at(index);
    if (character.isHighSurrogate()) {
      if (index + 1 >= text.size() || !text.at(index + 1).isLowSurrogate())
        return false;
      ++index;
      continue;
    }
    if (character.isLowSurrogate() ||
        character.category() == QChar::Other_Control ||
        character.category() == QChar::Separator_Line ||
        character.category() == QChar::Separator_Paragraph) {
      return false;
    }
  }
  return true;
}

} // namespace

SearchdSurfaceController::SearchdSurfaceController(QObject *parent)
    : SearchdSurfaceController(
          {.hyprctlExecutable = QStringLiteral(HYPRCTL_EXECUTABLE),
           .timeoutMilliseconds = 3000},
          parent) {}

SearchdSurfaceController::SearchdSurfaceController(Options options,
                                                   QObject *parent)
    : QObject(parent), options_(std::move(options)),
      process_(new QProcess(this)), timeoutTimer_(new QTimer(this)),
      available_(executableIsUsable(options_.hyprctlExecutable) &&
                 options_.timeoutMilliseconds > 0) {
  process_->setProcessChannelMode(QProcess::SeparateChannels);
  timeoutTimer_->setSingleShot(true);

  connect(process_, &QProcess::readyReadStandardOutput, this,
          &SearchdSurfaceController::readStandardOutput);
  connect(process_, &QProcess::readyReadStandardError, this,
          [this] { process_->readAllStandardError(); });
  connect(process_, &QProcess::finished, this,
          [this](const int exitCode, const QProcess::ExitStatus exitStatus) {
            handleProcessFinished(exitCode, exitStatus == QProcess::NormalExit);
          });
  connect(process_, &QProcess::errorOccurred, this,
          [this](const QProcess::ProcessError error) {
            if (completionHandled_ || error != QProcess::FailedToStart)
              return;
            finishFailure(
                tr("The Hyprland control tool could not be started."));
          });
  connect(timeoutTimer_, &QTimer::timeout, this, [this] {
    if (completionHandled_ || process_->state() == QProcess::NotRunning)
      return;
    timedOut_ = true;
    process_->kill();
  });
}

SearchdSurfaceController::~SearchdSurfaceController() {
  completionHandled_ = true;
  timeoutTimer_->stop();
  if (process_->state() != QProcess::NotRunning) {
    process_->kill();
    process_->waitForFinished(250);
  }
}

bool SearchdSurfaceController::available() const { return available_; }

bool SearchdSurfaceController::busy() const { return busy_; }

QString SearchdSurfaceController::pendingSurfaceMode() const {
  return activeSurfaceMode_;
}

QString SearchdSurfaceController::errorText() const { return errorText_; }

bool SearchdSurfaceController::openFullLauncher() {
  return requestOpen(SurfaceMode::FullLauncher);
}

bool SearchdSurfaceController::openSearchBar() {
  return requestOpen(SurfaceMode::SearchBar);
}

bool SearchdSurfaceController::requestOpen(const SurfaceMode mode) {
  if (!available_ || busy_ || process_->state() != QProcess::NotRunning)
    return false;

  const auto surfaceMode =
      mode == SurfaceMode::FullLauncher ? fullLauncherMode : searchBarMode;
  const auto shortcut = mode == SurfaceMode::FullLauncher ? fullLauncherShortcut
                                                          : searchBarShortcut;

  completionHandled_ = false;
  activeShortcut_ = shortcut;
  setState(true, surfaceMode, {});
  startProcess(ProcessStage::RegistrationCheck,
               {QStringLiteral("-j"), QStringLiteral("globalshortcuts")});
  return true;
}

void SearchdSurfaceController::startProcess(const ProcessStage stage,
                                            const QStringList &arguments) {
  timeoutTimer_->stop();
  processStage_ = stage;
  timedOut_ = false;
  outputLimitExceeded_ = false;
  standardOutput_.clear();
  process_->setProgram(options_.hyprctlExecutable);
  process_->setArguments(arguments);
  process_->start();
  timeoutTimer_->start(options_.timeoutMilliseconds);
}

void SearchdSurfaceController::handleProcessFinished(const int exitCode,
                                                     const bool normalExit) {
  if (completionHandled_)
    return;

  timeoutTimer_->stop();
  readStandardOutput();
  process_->readAllStandardError();

  if (outputLimitExceeded_) {
    finishFailure(processStage_ == ProcessStage::RegistrationCheck
                      ? tr("Hyprland returned too much shortcut information.")
                      : tr("Hyprland returned too much information."));
    return;
  }
  if (timedOut_) {
    if (processStage_ != ProcessStage::Dispatch) {
      finishFailure(tr("The Searchd surface availability check timed out."));
    } else {
      finishFailure(
          tr("Hyprland did not answer before the open request timed out."));
    }
    return;
  }
  if (!normalExit) {
    finishFailure(tr("The Hyprland control process stopped unexpectedly."));
    return;
  }
  if (exitCode != 0) {
    if (processStage_ != ProcessStage::Dispatch) {
      finishFailure(tr("Searchd surface availability could not be checked."));
    } else {
      finishFailure(tr("Hyprland rejected the request."));
    }
    return;
  }

  if (processStage_ == ProcessStage::RegistrationCheck) {
    if (!registrationIncludesActiveShortcut())
      return;
    startProcess(ProcessStage::ProviderCheck,
                 {QStringLiteral("-j"), QStringLiteral("status")});
    return;
  }
  if (processStage_ == ProcessStage::ProviderCheck) {
    dispatchActiveShortcut();
    return;
  }
  if (processStage_ == ProcessStage::Dispatch) {
    // hyprctl also exits zero on replies such as "Invalid dispatcher".
    if (standardOutput_.trimmed() == QByteArrayLiteral("ok"))
      finishSuccess();
    else
      finishFailure(tr("Hyprland rejected the request."));
    return;
  }
  finishFailure(tr("The Searchd open request entered an invalid state."));
}

void SearchdSurfaceController::readStandardOutput() {
  const auto chunk = process_->readAllStandardOutput();
  if (outputLimitExceeded_) {
    return;
  }

  if (chunk.size() > maximumControlOutputBytes - standardOutput_.size()) {
    outputLimitExceeded_ = true;
    standardOutput_.clear();
    if (process_->state() != QProcess::NotRunning)
      process_->kill();
    return;
  }
  standardOutput_.append(chunk);
}

void SearchdSurfaceController::dispatchActiveShortcut() {
  const auto status = QJsonDocument::fromJson(standardOutput_);
  const auto provider = status.object().value(QStringLiteral("configProvider")).toString();
  const bool fullLauncher = activeSurfaceMode_ == fullLauncherMode;

  QString argument;
  if (provider == QStringLiteral("lua")) {
    argument = fullLauncher
        ? QStringLiteral("hl.dsp.global(\"hyprshelld:full-launcher\")")
        : QStringLiteral("hl.dsp.global(\"hyprshelld:search-bar\")");
  } else if (provider == QStringLiteral("hyprlang")) {
    argument = fullLauncher
        ? QStringLiteral("global hyprshelld:full-launcher")
        : QStringLiteral("global hyprshelld:search-bar");
  } else {
    finishFailure(tr("Hyprland returned invalid configuration provider information."));
    return;
  }

  startProcess(ProcessStage::Dispatch, {QStringLiteral("dispatch"), argument});
}

bool SearchdSurfaceController::registrationIncludesActiveShortcut() {
  QJsonParseError parseError;
  const auto document = QJsonDocument::fromJson(standardOutput_, &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
    finishFailure(tr("Hyprland returned invalid global-shortcut information."));
    return false;
  }

  const auto registrations = document.array();
  if (registrations.size() > maximumRegistrationEntries) {
    finishFailure(tr("Hyprland returned too many global shortcuts."));
    return false;
  }

  qsizetype matchingRegistrations = 0;
  for (const auto &registration : registrations) {
    if (!registration.isObject()) {
      finishFailure(
          tr("Hyprland returned invalid global-shortcut information."));
      return false;
    }

    const auto object = registration.toObject();
    const auto nameValue = object.value(QStringLiteral("name"));
    const auto descriptionValue = object.value(QStringLiteral("description"));
    if (!nameValue.isString() || !descriptionValue.isString()) {
      finishFailure(
          tr("Hyprland returned invalid global-shortcut information."));
      return false;
    }

    const auto name = nameValue.toString();
    const auto description = descriptionValue.toString();
    if (!validSingleLineText(name, maximumShortcutNameCodeUnits, false) ||
        !validSingleLineText(description, maximumShortcutDescriptionCodeUnits,
                             true)) {
      finishFailure(
          tr("Hyprland returned invalid global-shortcut information."));
      return false;
    }

    if (object.size() != 2) {
      // Hyprland 0.57 lists portal hotkeys alongside the protocol shortcuts.
      // A portal hotkey cannot establish that the launcher owns the requested ID.
      const auto appId = object.value(QStringLiteral("app_id"));
      const auto trigger = object.value(QStringLiteral("trigger"));
      if (object.size() != 4 || !appId.isString() || !trigger.isString() ||
          name != appId.toString() + u':' + trigger.toString()) {
        finishFailure(
            tr("Hyprland returned invalid global-shortcut information."));
        return false;
      }
      if (name == activeShortcut_) {
        finishFailure(tr("Hyprland returned an ambiguous Searchd shortcut."));
        return false;
      }
      continue;
    }

    if (name == activeShortcut_)
      ++matchingRegistrations;
  }

  if (matchingRegistrations == 0) {
    finishFailure(tr("HyprShelld shell surfaces are not available right now."));
    return false;
  }
  if (matchingRegistrations != 1) {
    finishFailure(tr("Hyprland returned a duplicate Searchd shortcut."));
    return false;
  }
  return true;
}

void SearchdSurfaceController::finishSuccess() {
  if (completionHandled_)
    return;
  completionHandled_ = true;
  timeoutTimer_->stop();
  const auto surfaceMode = activeSurfaceMode_;
  processStage_ = ProcessStage::None;
  activeShortcut_.clear();
  standardOutput_.clear();
  outputLimitExceeded_ = false;
  setState(false, {}, {});
  emit openAccepted(surfaceMode);
}

void SearchdSurfaceController::finishFailure(const QString &message) {
  if (completionHandled_)
    return;
  completionHandled_ = true;
  timeoutTimer_->stop();
  const auto surfaceMode = activeSurfaceMode_;
  processStage_ = ProcessStage::None;
  activeShortcut_.clear();
  standardOutput_.clear();
  outputLimitExceeded_ = false;
  setState(false, {}, message);
  emit openFailed(surfaceMode, message);
}

void SearchdSurfaceController::setState(const bool busy,
                                        const QString &pendingSurfaceMode,
                                        const QString &errorText) {
  if (busy_ == busy && activeSurfaceMode_ == pendingSurfaceMode &&
      errorText_ == errorText) {
    return;
  }
  busy_ = busy;
  activeSurfaceMode_ = pendingSurfaceMode;
  errorText_ = errorText;
  emit stateChanged();
}

} // namespace HyprShelld
