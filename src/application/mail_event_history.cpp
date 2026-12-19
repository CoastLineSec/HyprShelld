#include "mail_event_history.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

namespace HyprShelld {
namespace {
using namespace Qt::StringLiterals;

// Receipt and source indexes are independent. Neither stores addresses,
// subjects or message content. No account or message identifiers go to EDS.
constexpr auto maxBytes = 2 * 1024 * 1024;
constexpr auto maxEntries = 4096;
QString path(bool source)
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    if (root.isEmpty())
        return {};
    return root + (source ? u"/hyprshelld/mail-sources.json"_s : u"/hyprshelld/mail-events.json"_s);
}

QVariantMap readIndex(bool source)
{
    QFile file(path(source));
    const QFileInfo info(file);
    if (!info.isFile() || info.isSymLink() || info.size() > maxBytes || !file.open(QFile::ReadOnly))
        return {};
    const auto rows = QJsonDocument::fromJson(file.read(maxBytes + 1)).toVariant().toMap();
    return rows.size() <= maxEntries ? rows : QVariantMap{};
}

bool record(const QString &key, QVariantMap item, bool source)
{
    const auto fileName = path(source);
    if (!validMailKey(key) || fileName.isEmpty() || !QDir().mkpath(QFileInfo(fileName).absolutePath()))
        return false;
    QLockFile lock(fileName + u".lock");
    if (!lock.tryLock(100))
        return false;
    auto rows = readIndex(source);
    if (!rows.contains(key) && rows.size() >= maxEntries) {
        auto oldest = rows.begin();
        for (auto it = rows.begin(); it != rows.end(); ++it)
            if (it.value().toMap().value(u"at"_s).toLongLong() < oldest.value().toMap().value(u"at"_s).toLongLong())
                oldest = it;
        rows.erase(oldest);
    }
    const auto previous = rows.value(key).toMap();
    if (source && !previous.isEmpty() && savedMailEvent(key))
        return true;
    if (!source) {
        for (const auto &name : {u"mailRevision"_s, u"sequence"_s}) {
            if (previous.value(name).toLongLong() > item.value(name).toLongLong())
                item[name] = previous.value(name);
        }
    }
    item[u"at"_s] = QDateTime::currentMSecsSinceEpoch();
    rows.insert(key, item);
    const auto data = QJsonDocument::fromVariant(rows).toJson(QJsonDocument::Compact);
    QSaveFile file(fileName);
    return data.size() <= maxBytes && file.open(QFile::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(data) == data.size() && file.commit();
}

bool canonicalId(const QString &id)
{
    const QUuid value(id);
    return !value.isNull() && value.toString(QUuid::WithoutBraces) == id;
}
}

bool validMailKey(const QString &key)
{
    static const QRegularExpression digest(u"\\A[0-9a-f]{64}\\z"_s);
    return digest.match(key).hasMatch();
}

bool knownMailEvent(const QString &key)
{
    return validMailKey(key) && readIndex(false).contains(key);
}

bool savedMailEvent(const QString &key)
{
    return validMailKey(key) && readIndex(false).value(key).toMap().value(u"saved"_s).toBool();
}

bool staleMailChange(const QVariantMap &event)
{
    const auto key = event.value(u"mailKey"_s).toString();
    if (!validMailKey(key))
        return true;
    const auto previous = readIndex(false).value(key).toMap();
    if (previous.isEmpty())
        return false;
    const auto sequence = event.value(u"sequence"_s).toInt();
    const auto old = previous.value(u"sequence"_s).toInt();
    if (sequence || old)
        return sequence <= old;
    const auto prior = previous.value(u"mailRevision"_s).toLongLong();
    return prior > 0 && event.value(u"mailRevision"_s).toLongLong() <= prior;
}

bool recordMailEvent(const QVariantMap &event, bool removed)
{
    return record(event.value(u"mailKey"_s).toString(), {
        {u"saved"_s, !removed}, {u"sequence"_s, event.value(u"sequence"_s).toInt()},
        {u"mailRevision"_s, event.value(u"mailRevision"_s).toLongLong()}}, false);
}

void rememberMailSource(const QString &key, const QString &scope, const QString &folder,
                        const QString &message, qint64 date)
{
    if (validMailKey(scope) && canonicalId(folder) && canonicalId(message) && date > 0)
        record(key, {{u"scope"_s, scope}, {u"folder"_s, folder}, {u"message"_s, message},
                     {u"date"_s, QString::number(date)}}, true);
}

QVariantMap originalMailSource(const QString &key)
{
    if (!validMailKey(key) || !savedMailEvent(key))
        return {};
    const auto item = readIndex(true).value(key).toMap();
    if (item.size() != 5 || !validMailKey(item.value(u"scope"_s).toString())
        || !canonicalId(item.value(u"folder"_s).toString()) || !canonicalId(item.value(u"message"_s).toString())
        || item.value(u"date"_s).toLongLong() <= 0)
        return {};
    return item;
}
} // namespace HyprShelld
