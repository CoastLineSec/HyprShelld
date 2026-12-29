#include "storage.h"
#include "protocol.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QSaveFile>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Weather
{
QDateTime httpDate(QByteArray header)
{
    if (header.endsWith(" GMT"))
        header.replace(header.size() - 3, 3, "+0000");
    return QDateTime::fromString(QString::fromLatin1(header), Qt::RFC2822Date);
}

QVariantMap readFile(const QString &path, int size, bool *damaged)
{
    if (damaged)
        *damaged = true;
    QFile file(path);
    const QFileInfo info(path);
    if (QFileInfo(info.absolutePath()).isSymLink() || info.isSymLink())
        return {};
    if (!info.isFile() || info.size() > size || !file.open(QFile::ReadOnly)) {
        struct stat st {};
        if (damaged && ::lstat(QFile::encodeName(path).constData(), &st) < 0 && errno == ENOENT)
            *damaged = false;
        return {};
    }
    const auto bytes = file.read(size + 1);
    const auto document = QJsonDocument::fromJson(bytes);
    if (file.error() != QFile::NoError || bytes.size() > size || !document.isObject())
        return {};
    if (damaged)
        *damaged = false;
    return document.object().toVariantMap();
}

bool saveFile(const QString &path, const QVariantMap &data)
{
    const auto name = QFileInfo(path).absolutePath();
    if (QFileInfo(path).isSymLink() || QFileInfo(name).isSymLink() || !QDir().mkpath(name) ||
        !QFile::setPermissions(name, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return false;
    QSaveFile file(path);
    const auto bytes = encode(data);
    return file.open(QFile::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
           file.write(bytes) == bytes.size() && file.commit();
}

bool writeSettings(const QString &directory, const QVariantMap &data, bool preserve, bool removeCopy)
{
    const auto path = directory + "/settings.json";
    const auto previous = directory + "/settings.previous.json";
    const QFileInfo copy(previous);
    if (QFileInfo(directory).isSymLink() || QFileInfo(path).isSymLink() ||
        ((preserve || removeCopy) && (copy.isSymLink() || (copy.exists() && !copy.isFile()))))
        return false;
    if (!preserve || !QFileInfo::exists(path)) {
        if (!saveFile(path, data))
            return false;
    } else {
        // Stage the complete replacement before touching the original. Rename
        // even an oversized or unreadable file without loading it into memory.
        QTemporaryFile staged(directory + "/.settings-XXXXXX");
        const auto bytes = encode(data);
        const auto source = QFile::encodeName(path);
        const auto backup = QFile::encodeName(previous);
        struct stat st {};
        if (::lstat(source.constData(), &st) != 0 || !S_ISREG(st.st_mode) ||
            ::chmod(QFile::encodeName(directory).constData(), 0700) != 0 ||
            !staged.open() || staged.write(bytes) != bytes.size() || !staged.flush() ||
            ::fsync(staged.handle()) != 0)
            return false;
        if (st.st_nlink > 1) {
            // chmod would also change a linked backup. Preserve independent
            // bytes and replace just this directory entry on commit.
            QFile original(path);
            QSaveFile saved(previous);
            if (!original.open(QIODevice::ReadOnly) || !saved.open(QIODevice::WriteOnly)
                || !saved.setPermissions(QFile::ReadOwner | QFile::WriteOwner))
                return false;
            char chunk[16384];
            for (;;) {
                const auto n = original.read(chunk, sizeof chunk);
                if (n < 0 || (n && saved.write(chunk, n) != n))
                    return false;
                if (!n)
                    break;
            }
            return saved.commit()
                && ::rename(QFile::encodeName(staged.fileName()).constData(), source.constData()) == 0
                && (!removeCopy || QFile::remove(previous));
        }
        if (::chmod(source.constData(), 0600) != 0 || ::rename(source.constData(), backup.constData()) != 0)
            return false;
        if (::rename(QFile::encodeName(staged.fileName()).constData(), source.constData()) != 0) {
            ::rename(backup.constData(), source.constData());
            return false;
        }
        staged.setAutoRemove(false);
    }
    return !removeCopy || !QFileInfo::exists(previous) || QFile::remove(previous);
}

bool clearForecastFiles(const QString &directory)
{
    if (QFileInfo(directory).isSymLink())
        return false;
    static const QRegularExpression forecast(R"(\A(?:met|openmeteo)-[cp]-[0-9a-f]{20}\.json\z)");
    const auto entries = QDir(directory).entryInfoList(QDir::Files | QDir::NoSymLinks);
    bool ok = true;
    for (const auto &file : entries)
        if (forecast.match(file.fileName()).hasMatch() && !QFile::remove(file.filePath()))
            ok = false;
    return ok;
}

} // namespace HyprShelld::Weather
