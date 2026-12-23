#pragma once

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Clock::StateFile {

constexpr int defaultLimit = 128 * 1024;

inline bool validLabel(const QString &label)
{
    return label.size() <= 80 && label.isValidUtf16() &&
           std::none_of(label.cbegin(), label.cend(), [](QChar c) {
               return c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
                      c == QChar::ParagraphSeparator;
           });
}

inline bool privateDirectory(const QString &directory)
{
    if (!QDir::isAbsolutePath(directory))
        return false;
    const auto path = QFile::encodeName(directory);
    struct stat status{};
    if (::lstat(path.constData(), &status) != 0) {
        if (errno != ENOENT || !QDir().mkpath(QFileInfo(directory).absolutePath()) ||
            ::mkdir(path.constData(), 0700) != 0 || ::lstat(path.constData(), &status) != 0)
            return false;
    }
    return S_ISDIR(status.st_mode) && status.st_uid == geteuid() && !(status.st_mode & 0077);
}

inline bool privateFile(const QString &name, bool &exists, int maxBytes)
{
    struct stat status{};
    const auto path = QFile::encodeName(name);
    exists = ::lstat(path.constData(), &status) == 0;
    if (!exists)
        return errno == ENOENT;
    return S_ISREG(status.st_mode) && status.st_nlink == 1 && status.st_uid == geteuid() &&
           !(status.st_mode & 0077) && status.st_size <= maxBytes;
}

// Missing files mean first use. Never conflate an unreadable or damaged file with an empty store.
inline bool read(const QString &directory, const QString &name, QJsonObject &data,
                 int maxBytes = defaultLimit)
{
    QFile file(QDir(directory).filePath(name));
    bool exists;
    if (!privateDirectory(directory) || !privateFile(file.fileName(), exists, maxBytes))
        return false;
    if (!exists) {
        data = {};
        return true;
    }
    if (!file.open(QFile::ReadOnly))
        return false;
    data = QJsonDocument::fromJson(file.read(maxBytes + 1)).object();
    return !data.isEmpty();
}

inline bool write(const QString &directory, const QString &name, const QJsonObject &data,
                  int maxBytes = defaultLimit)
{
    QSaveFile file(QDir(directory).filePath(name));
    bool exists;
    if (!privateDirectory(directory) || !privateFile(file.fileName(), exists, maxBytes))
        return false;
    const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
    return bytes.size() <= maxBytes && file.open(QFile::WriteOnly) &&
           file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
           file.write(bytes) == bytes.size() && file.commit();
}

} // namespace HyprShelld::Clock::StateFile
