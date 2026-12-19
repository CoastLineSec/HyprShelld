#include "drive_schedule.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

namespace HyprShelld::Drives {
namespace {
QString marker()
{
    const auto state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return QDir::isAbsolutePath(state) ? state + "/hyprshelld/files/schedule" : QString();
}
}

bool scheduled()
{
    const auto file = marker();
    QFile setting(file);
    return !file.isEmpty() && !QFileInfo(file).isSymLink() && setting.open(QIODevice::ReadOnly)
        && setting.read(4) == "on\n";
}

bool setSchedule(bool value)
{
    const auto path = marker();
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    if (!value && QFile::exists(path) && !QFile::remove(path))
        return false;
    QProcess service;
    service.start("/usr/bin/systemctl", {"--user", "--no-ask-password", "--now",
                                         value ? "enable" : "disable", "hyprshelld-filesd.timer"});
    if (!service.waitForFinished(10000) || service.exitStatus() != QProcess::NormalExit || service.exitCode() != 0)
        return false;
    if (!value)
        return true;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("on\n") == 3 && file.commit();
}

bool eligible(const SyncConditions &s)
{
    return s.online && s.meteringKnown && !s.metered && s.powerKnown && !s.lowBattery
        && !s.powerSaver && !s.sleeping;
}
} // namespace HyprShelld::Drives
