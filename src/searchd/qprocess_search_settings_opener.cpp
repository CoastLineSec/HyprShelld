#include "qprocess_search_settings_opener.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>

#include <utility>

namespace HyprShelld::Searchd {

QProcessSearchSettingsOpener::QProcessSearchSettingsOpener(
    QString executablePath)
    : executablePath_(QDir::cleanPath(std::move(executablePath))) {}

SearchSettingsOpenStatus
QProcessSearchSettingsOpener::open(const QString &routeId,
                                   const QString &anchorId) {
  const QFileInfo executable(executablePath_);
  if (!executable.isAbsolute() || !executable.exists() ||
      !executable.isFile() || !executable.isExecutable()) {
    return SearchSettingsOpenStatus::HandlerUnavailable;
  }

  QStringList arguments{QStringLiteral("--route"), routeId};
  if (!anchorId.isEmpty())
    arguments.append({QStringLiteral("--anchor"), anchorId});

  qint64 processId = 0;
  return QProcess::startDetached(executable.absoluteFilePath(), arguments, {},
                                 &processId) &&
                 processId > 0
             ? SearchSettingsOpenStatus::Accepted
             : SearchSettingsOpenStatus::Rejected;
}

} // namespace HyprShelld::Searchd
