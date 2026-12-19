#include "file_session.h"
#include "secret_paths.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QStandardPaths>

#include <fcntl.h>
#include "local_filesystem.h"
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr int maxTabs = 48;
constexpr int maxBytes = 512 * 1024;

QString sessionPath(bool create)
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    if (!root.startsWith('/'))
        return {};
    const auto dir = root + "/hyprshelld/files";
    if (create && !QDir().mkpath(dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
        return {};
    const QFileInfo parent(dir);
    if (parent.isSymLink() || (parent.exists() && (!parent.isDir() || parent.ownerId() != ::geteuid()
        || (parent.permissions() & (QFile::WriteGroup | QFile::WriteOther)))))
        return {};
    return dir + "/tabs.json";
}

bool privateFile(const QFileInfo &file)
{
    return !file.isSymLink() && file.isFile() && file.ownerId() == ::geteuid()
        && !(file.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther));
}
}

bool FileSession::localFolder(const QString &path)
{
    if (path.size() > 4096 || !path.startsWith('/') || path.contains("/.") || path.contains("//")
        || path.contains(QChar::Null) || path == "/run" || path.startsWith("/run/")
        || SecretPaths::Snapshot{}.excludes(path) || path != QDir::cleanPath(path) || QFile::decodeName(QFile::encodeName(path)) != path)
        return false;

    // Never traverse a link, automount or network mount while restoring. Home
    // and /tmp can be separate local filesystems on an otherwise local system.
    const auto home = QDir::homePath();
    const QString base = path == home || path.startsWith(home + '/') ? home
        : path == "/tmp" || path.startsWith("/tmp/") ? QStringLiteral("/tmp") : QStringLiteral("/");
    open_how how{};
    how.flags = O_PATH | O_DIRECTORY | O_CLOEXEC;
    how.resolve = RESOLVE_NO_SYMLINKS;
    const int root = ::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(base).constData(), &how, sizeof how);
    if (root < 0)
        return false;
    const auto close = qScopeGuard([&] { ::close(root); });
    if (!localFilesystem(root))
        return false;
    const auto name = path == base ? QByteArray(".") : QFile::encodeName(path.mid(base == "/" ? 1 : base.size() + 1));
    how.resolve |= RESOLVE_NO_XDEV | RESOLVE_BENEATH;
    how.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NONBLOCK;
    const int fd = ::syscall(SYS_openat2, root, name.constData(), &how, sizeof how);
    if (fd < 0)
        return false;
    const auto release = qScopeGuard([&] { ::close(fd); });
    return !::faccessat(fd, ".", X_OK, AT_EACCESS);
}

QVariantMap FileSession::available(const QVariantMap &tab) const
{
    auto location = tab.value("location").toString();
    auto other = tab.value("other").toString();
    if (!localFolder(other))
        other.clear();
    if (!localFolder(location)) {
        if (other.isEmpty())
            return {};
        location = other;
        other.clear();
    }
    return {{"location", location}, {"other", other}, {"secondary", !other.isEmpty() && tab.value("secondary").toBool()}};
}

QVariantMap FileSession::filtered(const QVariantList &tabs, int current) const
{
    if (tabs.size() > maxTabs || current < 0 || current >= tabs.size())
        return {};
    QVariantList kept;
    int selected = 0;
    for (int i = 0; i < tabs.size(); ++i) {
        const auto tab = available(tabs.at(i).toMap());
        if (!tab.isEmpty()) {
            if (i <= current)
                selected = kept.size();
            kept.append(tab);
        }
    }
    if (kept.isEmpty())
        return {};
    return {{"version", 1}, {"tabs", kept}, {"current", selected}};
}

QVariantMap FileSession::startup(const QVariantMap &options) const
{
    const auto mode = options.value("startup").toString();
    if (mode == "folder")
        return filtered({QVariantMap{{"location", options.value("startupFolder")}}}, 0);
    if (mode != "restore")
        return {};
    QFile file(sessionPath(false));
    if (file.fileName().isEmpty() || !privateFile(QFileInfo(file)) || !file.open(QIODevice::ReadOnly))
        return {};
    const auto data = file.read(maxBytes + 1);
    if (data.size() > maxBytes)
        return {};
    const auto state = QJsonDocument::fromJson(data).object();
    const auto tabs = state.value("tabs").toArray();
    if (state.value("version").toInt() != 1 || tabs.size() > maxTabs)
        return {};
    return filtered(tabs.toVariantList(), state.value("current").toInt(-1));
}

bool FileSession::save(const QVariantMap &options, const QVariantList &tabs, int current) const
{
    if (options.value("startup") != "restore" || tabs.size() > maxTabs || current < 0 || current >= tabs.size())
        return false;
    const auto state = filtered(tabs, current);
    if (state.isEmpty())
        return clear();
    const auto data = QJsonDocument::fromVariant(state).toJson(QJsonDocument::Compact);
    const auto path = sessionPath(true);
    if (path.isEmpty() || data.size() > maxBytes)
        return false;
    const QFileInfo previous(path);
    if (previous.isSymLink() || (previous.exists() && !privateFile(previous)))
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        && file.write(data) == data.size() && file.commit();
}

bool FileSession::clear()
{
    const auto path = sessionPath(false);
    if (path.isEmpty())
        return false;
    const QFileInfo file(path);
    return !file.isSymLink() && (!file.exists() || (file.isFile() && file.ownerId() == ::geteuid() && QFile::remove(path)));
}
} // namespace HyprShelld
