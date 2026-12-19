#include "mail_calendar_preferences.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace HyprShelld {
namespace {
using namespace Qt::StringLiterals;

QString path()
{
    const auto config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return config.isEmpty() ? QString{} : config + u"/hyprshelld/email-calendar.json";
}

bool valid(const QVariantMap &options)
{
    if (options.size() != 5 || options.value(u"destination"_s).typeId() != QMetaType::QString)
        return false;
    for (const auto &key : {u"detect"_s, u"suggest"_s, u"changes"_s, u"automatic"_s}) {
        if (options.value(key).typeId() != QMetaType::Bool)
            return false;
    }
    const auto id = options.value(u"destination"_s).toString();
    if (options.value(u"automatic"_s).toBool())
        return options.value(u"detect"_s).toBool() && id == u"local";
    const QUuid uuid(id);
    return id == u"local" || (!uuid.isNull() && uuid.toString(QUuid::WithoutBraces) == id);
}
}

QVariantMap mailCalendarPreferences()
{
    QFile file(path());
    const QFileInfo info(file);
    if (info.isFile() && !info.isSymLink() && info.size() <= 1024 && file.open(QIODevice::ReadOnly)) {
        const auto options = QJsonDocument::fromJson(file.read(1025)).toVariant().toMap();
        if (valid(options))
            return options;
    }
    // A malformed or unreadable settings file must never re-enable detection.
    const bool firstRun = !file.fileName().isEmpty() && !info.exists() && !info.isSymLink();
    return {{u"detect"_s, firstRun}, {u"suggest"_s, true}, {u"changes"_s, true},
            {u"automatic"_s, false}, {u"destination"_s, u"local"_s}};
}

bool saveMailCalendarPreferences(const QVariantMap &options)
{
    const auto name = path();
    if (name.isEmpty() || !valid(options) || QFileInfo(name).isSymLink()
        || !QDir().mkpath(QFileInfo(name).absolutePath()))
        return false;
    QSaveFile file(name);
    const auto bytes = QJsonDocument::fromVariant(options).toJson(QJsonDocument::Compact);
    return file.open(QFile::WriteOnly) && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

bool automaticMailCalendarAllowed()
{
    return mailCalendarPreferences().value(u"automatic"_s).toBool();
}

} // namespace HyprShelld
