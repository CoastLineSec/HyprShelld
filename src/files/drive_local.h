#pragma once

#include "secret_paths.h"
#include "transfer_engine.h"
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QUuid>

#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Drives {

inline constexpr qint64 fileLimit = 256LL * 1024 * 1024;

inline bool safePath(const QString &path)
{
    if (path == "/")
        return true;
    if (path.size() > 4096 || !path.startsWith('/') || path.endsWith('/') || !path.isValidUtf16()
        || path.contains('\\') || path.contains("//"))
        return false;
    // Forbid ambiguous paths even on servers that decode twice.
    static const QRegularExpression escaped("%[0-9a-fA-F]{2}");
    if (path.contains(escaped))
        return false;
    for (const auto &part : path.sliced(1).split('/')) {
        if (part == "." || part == ".." || part.toUtf8().size() > 255)
            return false;
        for (const auto ch : part)
            if (ch.category() == QChar::Other_Control || ch.category() == QChar::Other_Format
                || ch == QChar::ReplacementCharacter || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
                return false;
    }
    return true;
}

// A remote response cannot select a local path. Downloads use a private
// staging file and never replace an existing entry, including a symlink.
class LocalTransfer {
public:
    ~LocalTransfer()
    {
        if (directory_ >= 0) {
            if (staged())
                ::unlinkat(directory_, temporary_.constData(), 0);
            ::close(directory_);
        }
    }

    bool open(const QString &path, bool download)
    {
        const QFileInfo info(path);
        if (!info.isAbsolute() || path.contains(QChar::Null) || SecretPaths::protectedPath(path) || QDir::cleanPath(path) != path
            || QFile::decodeName(QFile::encodeName(path)) != path
            || info.fileName().isEmpty() || info.absoluteDir().canonicalPath() != info.absolutePath())
            return false;
        parent_ = QFile::encodeName(info.absolutePath());
        name_ = QFile::encodeName(info.fileName());
        directory_ = ::open(parent_, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (directory_ < 0)
            return false;
        if (download) {
            struct stat existing{};
            if (::fstatat(directory_, name_, &existing, AT_SYMLINK_NOFOLLOW) == 0 || errno != ENOENT)
                return false;
            temporary_ = ".hyprshelld-drive-" + QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
        }
        const int fd = ::openat(directory_, download ? temporary_ : name_,
            O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (download ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY), 0600);
        if (fd < 0)
            return false;
        struct stat st{};
        if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size > fileLimit
            || !file.open(fd, download ? QIODevice::WriteOnly : QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            ::close(fd);
            return false;
        }
        return true;
    }

    bool publish()
    {
        struct stat expected{}, actual{};
        if (!file.flush() || ::fsync(file.handle()) || ::fstat(directory_, &expected)
            || ::lstat(parent_, &actual) || expected.st_dev != actual.st_dev || expected.st_ino != actual.st_ino
            || !staged() || ::renameat2(directory_, temporary_, directory_, name_, RENAME_NOREPLACE))
            return false;
        temporary_.clear();
        return true;
    }

    QFile file;

private:
    bool staged() const
    {
        struct stat expected{}, actual{};
        return !temporary_.isEmpty() && file.isOpen() && !::fstat(file.handle(), &expected)
            && !::fstatat(directory_, temporary_, &actual, AT_SYMLINK_NOFOLLOW)
            && expected.st_dev == actual.st_dev && expected.st_ino == actual.st_ino;
    }
    int directory_ = -1;
    QByteArray parent_, name_, temporary_;
};

inline bool snapshot(QFile &file, QTemporaryFile &copy, const QString &expected = {})
{
    struct stat before{}, after{};
    if (::fstat(file.handle(), &before) || before.st_size < 0 || before.st_size > fileLimit
        || (!expected.isEmpty() && Transfers::identity(before) != expected) || !copy.open())
        return false;
    qint64 left = before.st_size;
    while (left > 0) {
        const auto chunk = file.read(qMin<qint64>(left, 256 * 1024));
        if (chunk.isEmpty() || copy.write(chunk) != chunk.size())
            return false;
        left -= chunk.size();
    }
    return !::fstat(file.handle(), &after) && before.st_size == after.st_size
        && before.st_ctim.tv_sec == after.st_ctim.tv_sec && before.st_ctim.tv_nsec == after.st_ctim.tv_nsec
        && copy.flush() && copy.seek(0);
}

} // namespace HyprShelld::Drives
