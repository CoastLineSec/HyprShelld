#include "audio_preferences.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QRegularExpression>
#include <QStandardPaths>

namespace HyprShelld {

AudioPreferences::AudioPreferences()
{
    file_ = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/hyprshelld/audio-devices.json");
    QFile file(file_);
    if (!file.exists())
        return;
    if (file.open(QIODevice::ReadOnly) && file.size() <= 512 * 1024) {
        const auto document = QJsonDocument::fromJson(file.readAll());
        if (document.isObject() && document.object().value(QStringLiteral("version")).toInt() == 1) {
            data_ = document.object();
            return;
        }
    }
    readable_ = false;
}

bool AudioPreferences::validAlias(const QString &name)
{
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{Cc}\p{Cf}\p{Zl}\p{Zp}<>])"));
    return name.size() <= 96 && !name.contains(unsafe);
}

QString AudioPreferences::key(const char *category, const QByteArray &name)
{
    return QString::fromLatin1(QCryptographicHash::hash(QByteArray(category) + '\0' + name,
                                                        QCryptographicHash::Sha256).toHex());
}

QJsonObject AudioPreferences::device(const QString &key) const
{
    auto values = data_.value(QStringLiteral("devices")).toObject().value(key).toObject();
    if (!validAlias(values.value(QStringLiteral("alias")).toString()))
        values.remove(QStringLiteral("alias"));
    const int limit = values.value(QStringLiteral("maximum")).toInt(100);
    if (limit < 100 || limit > 200 || limit % 5 != 0)
        values.remove(QStringLiteral("maximum"));
    return values;
}

bool AudioPreferences::setDeviceValue(const QString &key, const QString &field, const QJsonValue &value)
{
    auto next = data_;
    auto devices = next.value(QStringLiteral("devices")).toObject();
    auto values = devices.value(key).toObject();
    values.insert(field, value);
    if (values.isEmpty())
        devices.remove(key);
    else
        devices.insert(key, values);
    if (devices.size() > 1024)
        return false;
    next.insert(QStringLiteral("devices"), devices);
    return save(next);
}

bool AudioPreferences::mono() const
{
    return data_.value(QStringLiteral("mono")).toBool();
}

bool AudioPreferences::setMono(bool enabled)
{
    auto next = data_;
    next.insert(QStringLiteral("mono"), enabled);
    return save(next);
}

bool AudioPreferences::showVirtual() const
{
    // Existing installations already list routable software devices.
    return data_.value(QStringLiteral("showVirtual")).toBool(true);
}

bool AudioPreferences::setShowVirtual(bool show)
{
    auto next = data_;
    next.insert(QStringLiteral("showVirtual"), show);
    return save(next);
}

bool AudioPreferences::save(const QJsonObject &data)
{
    if (!readable_)
        return false;
    auto next = data;
    next.insert(QStringLiteral("version"), 1);
    if (next == data_)
        return true;
    if (!QDir().mkpath(QFileInfo(file_).absolutePath()))
        return false;
    QSaveFile file(file_);
    const auto bytes = QJsonDocument(next).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            || bytes.size() > 512 * 1024 || file.write(bytes) != bytes.size() || !file.commit())
        return false;
    data_ = next;
    emit changed();
    return true;
}

} // namespace HyprShelld
