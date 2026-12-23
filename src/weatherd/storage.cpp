#include "storage.h"
#include "protocol.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QSaveFile>

namespace HyprShelld::Weather {
QDateTime httpDate(QByteArray header)
{
    if (header.endsWith(" GMT")) header.replace(header.size()-3, 3, "+0000");
    return QDateTime::fromString(QString::fromLatin1(header), Qt::RFC2822Date);
}

QVariantMap readFile(const QString &path, int size)
{
    QFile file(path);
    const QFileInfo info(path);
    if (QFileInfo(info.absolutePath()).isSymLink() || !info.isFile() || info.isSymLink() || info.size() > size || !file.open(QFile::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.read(size + 1)).object().toVariantMap();
}

bool saveFile(const QString &path, const QVariantMap &data)
{
    const auto name = QFileInfo(path).absolutePath();
    if (QFileInfo(path).isSymLink() || QFileInfo(name).isSymLink() || !QDir().mkpath(name)
        || !QFile::setPermissions(name, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return false;
    QSaveFile file(path);
    const auto bytes = encode(data);
    return file.open(QFile::WriteOnly)
        && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}

} // namespace HyprShelld::Weather
