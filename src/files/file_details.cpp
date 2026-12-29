#include "file_details.h"
#include "secret_paths.h"
#include "file_model.h"
#include "file_recovery.h"
#include "transfer_engine.h"
#include "transfer_queue.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QMimeDatabase>
#include <QScopeGuard>

#include <fcntl.h>
#include <grp.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
QString revision(const struct stat &s)
{
    return Transfers::identity(s) + QStringLiteral(":%1:%2").arg(s.st_ctim.tv_sec).arg(s.st_ctim.tv_nsec);
}

QVariantList groups(gid_t current)
{
    QList<gid_t> ids;
    const int count = ::getgroups(0, nullptr);
    if (count > 0 && count <= 65536) {
        ids.resize(count);
        if (::getgroups(count, ids.data()) != count)
            ids.clear();
    }
    if (!ids.contains(::getegid()))
        ids.append(::getegid());
    if (!ids.contains(current))
        ids.prepend(current);
    QVariantList result;
    for (auto id : std::as_const(ids)) {
        const auto *group = ::getgrgid(id);
        const QString name = group ? QString::fromLocal8Bit(group->gr_name) : QString::number(id);
        result.append(QVariantMap{{"gid", id}, {"name", name}});
    }
    return result;
}
}

void FileDetails::setEnabled(bool enabled)
{
    enabled_ = enabled;
    if (!enabled) {
        outputs_.clear();
        error_.clear();
        emit changed();
    }
}

QVariantMap FileDetails::inspect(const QVariantMap &source)
{
    const auto path = source.value("path").toString();
    const auto bytes = QFile::encodeName(path);
    struct stat st{};
    if (!enabled_ || !QDir::isAbsolutePath(path) || path.contains(QChar::Null) || SecretPaths::protectedPath(path)
        || ::lstat(bytes.constData(), &st) != 0 || Transfers::identity(st) != source.value("identity").toString())
        return {{"error", tr("This item changed or is unavailable. Refresh and select it again.")}};
    QFileInfo f(path);
    const bool link = S_ISLNK(st.st_mode);
    const bool folder = S_ISDIR(st.st_mode);
    const auto type = link ? tr("Symbolic link") : folder ? tr("Folder")
        : QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).comment();
    const bool editable = (folder || S_ISREG(st.st_mode)) && path != "/" && (::geteuid() == st.st_uid || !::geteuid())
        && !(st.st_mode & (S_ISUID | S_ISGID | S_ISVTX));
    return {{"name", path == "/" ? path : f.fileName()}, {"path", path}, {"type", type},
            {"size", folder ? QStringLiteral("—") : QLocale().formattedDataSize(st.st_size)},
            {"modified", QDateTime::fromSecsSinceEpoch(st.st_mtime).toString(Qt::ISODate)},
            {"linkTarget", link ? f.symLinkTarget() : QString()}, {"mode", int(st.st_mode & 0777)},
            {"owner", link || f.owner().isEmpty() ? QString::number(st.st_uid) : f.owner()},
            {"group", link || f.group().isEmpty() ? QString::number(st.st_gid) : f.group()},
            {"uid", st.st_uid}, {"gid", st.st_gid}, {"editable", editable},
            {"ownerEditable", editable && !::geteuid()}, {"groups", groups(st.st_gid)},
            {"revision", revision(st)}, {"error", QString()}};
}

QString FileDetails::apply(const QVariantMap &info, int mode, qint64 uid, qint64 gid)
{
    const auto path = info.value("path").toString();
    if (!enabled_ || !QDir::isAbsolutePath(path) || path.contains(QChar::Null) || SecretPaths::protectedPath(path) || path == "/"
        || mode < 0 || mode > 0777 || uid < 0 || uid >= UINT32_MAX || gid < 0 || gid >= UINT32_MAX)
        return tr("Choose valid permissions and an available owner and group.");
    // Pin the inspected inode even if the directory entry is replaced during the edit.
    const int fd = ::open(QFile::encodeName(path).constData(), O_PATH | O_NOFOLLOW | O_CLOEXEC);
    const auto guard = qScopeGuard([fd] { if (fd >= 0) ::close(fd); });
    struct stat st{};
    if (fd < 0 || ::fstat(fd, &st) || revision(st) != info.value("revision").toString()
        || !(S_ISREG(st.st_mode) || S_ISDIR(st.st_mode)) || (st.st_mode & (S_ISUID | S_ISGID | S_ISVTX)))
        return tr("The item changed or has special permissions. Check its properties again.");
    if (::geteuid() && (uid != st.st_uid || ::geteuid() != st.st_uid))
        return tr("You cannot change this owner.");
    const auto pinned = QByteArray("/proc/self/fd/") + QByteArray::number(fd);
    const bool ownerChange = uid != st.st_uid || gid != st.st_gid;
    if (ownerChange && ::fchownat(fd, "", uid, gid, AT_EMPTY_PATH | AT_SYMLINK_NOFOLLOW))
        return tr("Could not change the owner or group. Check your permissions.");
    if (int(st.st_mode & 0777) != mode && ::chmod(pinned.constData(), mode))
        return ownerChange ? tr("Ownership changed, but permissions could not be saved. Reopen Properties.")
                           : tr("Could not change permissions. Check your access.");
    return {};
}

void FileDetails::clearError()
{
    error_.clear();
    emit changed();
}

void FileDetails::observe(FileModel *model, FileRecovery *recovery, TransferQueue *transfers)
{
    connect(model, &FileModel::itemChanged, this, [this, recovery](const QVariantMap &output, const QString &oldName) {
        recovery->clearUndo();
        outputs_ = output.isEmpty() ? QVariantList{} : QVariantList{output};
        names_ = oldName.isEmpty() ? QStringList{} : QStringList{oldName};
        destination_ = Transfers::describe(QFileInfo(output.value("path").toString()).absolutePath());
        clearError();
    });
    connect(recovery, &FileRecovery::mutationFinished, this, [this] {
        outputs_.clear();
        clearError();
    });
    connect(transfers, &TransferQueue::finishedOperation, this,
            [this, recovery](const QVariantList &outputs, const QStringList &names, const QVariantMap &destination) {
        recovery->clearUndo();
        outputs_ = outputs;
        names_ = names;
        destination_ = destination;
        clearError();
    });
}

void FileDetails::undo(QObject *trash, QObject *queue)
{
    auto *recovery = qobject_cast<FileRecovery *>(trash);
    auto *transfers = qobject_cast<TransferQueue *>(queue);
    if (!canUndo() || !recovery || !transfers || recovery->busy() || transfers->busy())
        return;
    for (const auto &output : std::as_const(outputs_)) {
        const auto path = output.toMap().value("path").toString();
        if (Transfers::describeForUndo(path) != output.toMap()) {
            error_ = tr("The result changed. Undo stopped to protect your files.");
            emit changed();
            return;
        }
    }
    if (names_.isEmpty()) {
        recovery->trash(outputs_);
    } else {
        for (const auto &name : std::as_const(names_)) {
            struct stat st{};
            const auto path = QDir(destination_.value("path").toString()).filePath(name);
            if (::lstat(QFile::encodeName(path).constData(), &st) == 0 || errno != ENOENT) {
                error_ = tr("The original name is unavailable. Move the item manually.");
                emit changed();
                return;
            }
        }
        if (!transfers->enqueue("move", outputs_, destination_, names_))
            return;
    }
    outputs_.clear();
    clearError();
}
} // namespace HyprShelld
