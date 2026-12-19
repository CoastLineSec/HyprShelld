#pragma once

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::SecretPaths {

inline QString mountRecord()
{
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return runtime.startsWith('/') ? QDir(runtime).filePath("hyprshelld-secret-mount") : QString{};
}

inline QString activeMount()
{
    const auto record = mountRecord();
    if (record.isEmpty())
        return {};
    const int fd = ::open(QFile::encodeName(record).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return {};
    struct stat st{};
    QByteArray data;
    if (!::fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == ::geteuid() && !(st.st_mode & 0022)
        && st.st_size > 1 && st.st_size <= 4096) {
        data.resize(st.st_size);
        if (::read(fd, data.data(), data.size()) != data.size())
            data.clear();
    }
    ::close(fd);
    const auto path = QString::fromUtf8(data);
    return path.startsWith('/') && !path.contains(QChar::Null) && path == QDir::cleanPath(path) ? path : QString{};
}

// A scan can examine thousands of entries. Read the session record once per
// operation and check the reserved UDisks label even before the record exists.
class Snapshot {
public:
    Snapshot()
        : storage_(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/hyprshelld/secret-folder"),
          mount_(activeMount())
    {
    }

    bool excludes(const QString &path) const
    {
        if (below(path, storage_) || below(path, mount_))
            return true;
        const auto offset = path.startsWith("/run/media/") ? 11 : path.startsWith("/media/") ? 7 : -1;
        if (offset < 0)
            return false;
        const auto slash = path.indexOf('/', offset);
        return QStringView(path).sliced(offset).startsWith(u"HyprSecret")
            || (slash >= 0 && QStringView(path).sliced(slash + 1).startsWith(u"HyprSecret"));
    }

    bool protects(const QString &path, bool tree = false) const
    {
        if (!path.startsWith('/'))
            return false;
        const auto check = [&](const QString &candidate) {
            return excludes(candidate) || (tree && (below(mount_, candidate)
                || (below(storage_, candidate) && QFileInfo::exists(storage_))));
        };
        if (check(QDir::cleanPath(path)))
            return true;
        const QFileInfo file(path);
        const auto target = file.canonicalFilePath();
        if (!target.isEmpty())
            return check(target);
        // A download or move may be creating the final component through
        // an alias to a private directory.
        const auto parent = file.dir().canonicalPath();
        return !parent.isEmpty() && check(QDir(parent).filePath(file.fileName()));
    }

private:
    static bool below(const QString &path, const QString &base)
    {
        return !base.isEmpty() && path.startsWith(base)
            && (path.size() == base.size() || base == "/" || path.at(base.size()) == '/');
    }

    QString storage_, mount_;
};

inline bool protectedPath(const QString &path) { return Snapshot{}.protects(path); }
inline bool protectedTree(const QString &path) { return Snapshot{}.protects(path, true); }

} // namespace HyprShelld::SecretPaths
