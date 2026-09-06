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

constexpr qsizetype maximumRegistrationOutputBytes = 256 * 1024;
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
    finishFailure(tr("Hyprland returned too much shortcut information."));
    return;
  }
  if (timedOut_) {
    if (processStage_ == ProcessStage::RegistrationCheck) {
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
    if (processStage_ == ProcessStage::RegistrationCheck) {
      finishFailure(tr("Searchd surface availability could not be checked."));
    } else {
      finishFailure(tr("Hyprland rejected the request."));
    }
    return;
  }

  if (processStage_ == ProcessStage::RegistrationCheck) {
    if (!registrationIncludesActiveShortcut())
      return;
    // Hyprland 0.56.2's Lua configuration manager wraps the dispatch argument
    // in hl.dispatch(...). Keep the two supported expressions literal: legacy
    // `global name` syntax is invalid Lua, and no caller text belongs here.
    const auto expression = activeSurfaceMode_ == fullLauncherMode
        ? QStringLiteral("hl.dsp.global(\"hyprshelld:full-launcher\")")
        : QStringLiteral("hl.dsp.global(\"hyprshelld:search-bar\")");
    startProcess(ProcessStage::Dispatch,
                 {QStringLiteral("dispatch"), expression});
    return;
  }
  if (processStage_ == ProcessStage::Dispatch) {
    finishSuccess();
    return;
  }
  finishFailure(tr("The Searchd open request entered an invalid state."));
}

void SearchdSurfaceController::readStandardOutput() {
  const auto chunk = process_->readAllStandardOutput();
  if (processStage_ != ProcessStage::RegistrationCheck ||
      outputLimitExceeded_) {
    return;
  }

  if (chunk.size() > maximumRegistrationOutputBytes - standardOutput_.size()) {
    outputLimitExceeded_ = true;
    standardOutput_.clear();
    if (process_->state() != QProcess::NotRunning)
      process_->kill();
    return;
  }
  standardOutput_.append(chunk);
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
    // Hyprland 0.56.2 serializes each global-shortcut registration with
    // exactly these two string fields. Reject schema drift instead of
    // dispatching after a response we did not positively understand.
    if (object.size() != 2 || !object.contains(QStringLiteral("name")) ||
        !object.contains(QStringLiteral("description"))) {
      finishFailure(
          tr("Hyprland returned invalid global-shortcut information."));
      return false;
    }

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
