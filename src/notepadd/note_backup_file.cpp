#include "note_backup_file.h"

#include "note_backup_archive.h"
#include "note_local_file.h"

#include <QDate>
#include <QUuid>

#include <cerrno>
#include <cstdio>

namespace HyprShelld::NoteBackupFile {
using namespace NoteLocalFile;
namespace {

constexpr auto suffix = ".notepadd.zip";
constexpr int maxNames = 1000;

bool unchanged(const QUrl &file, const struct stat &before)
{
    const int fd = openPath(file, Target::File);
    if (fd < 0)
        return false;
    const auto close = qScopeGuard([&] { ::close(fd); });
    struct stat after{};
    return !::fstat(fd, &after) && same(before, after) && before.st_size == after.st_size
        && before.st_mtim.tv_sec == after.st_mtim.tv_sec && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec
        && before.st_ctim.tv_sec == after.st_ctim.tv_sec && before.st_ctim.tv_nsec == after.st_ctim.tv_nsec;
}

} // namespace

QByteArray read(const QUrl &file, QString &error)
{
    error = NoteLibrary::tr("Choose a local .notepadd.zip backup outside the Secret Folder and Notepadd storage, without symbolic links.");
    if (!file.fileName().endsWith(suffix, Qt::CaseInsensitive))
        return {};
    // Pin the file first so even a concurrent replacement cannot open a device or pipe.
    const int fd = openPath(file, Target::File);
    if (fd < 0)
        return {};
    const auto close = qScopeGuard([&] { ::close(fd); });
    struct stat before{};
    if (::fstat(fd, &before) || !S_ISREG(before.st_mode))
        return {};
    if (before.st_size <= 0 || before.st_size > NoteBackupArchive::maxArchiveBytes) {
        error = NoteLibrary::tr("Choose a nonempty backup up to 256 MiB.");
        return {};
    }

    QFile input(QStringLiteral("/proc/self/fd/%1").arg(fd));
    if (!input.open(QIODevice::ReadOnly)) {
        error = NoteLibrary::tr("Could not read the backup. Check its permissions.");
        return {};
    }
    const auto bytes = input.read(before.st_size + 1);
    if (input.error() != QFileDevice::NoError || bytes.size() != before.st_size || !unchanged(file, before)) {
        error = NoteLibrary::tr("The backup changed or could not be read completely. Select it again.");
        return {};
    }
    error.clear();
    return bytes;
}

QString save(const QUrl &folder, const QByteArray &bytes, QString &error)
{
    if (bytes.isEmpty() || bytes.size() > NoteBackupArchive::maxArchiveBytes) {
        error = NoteLibrary::tr("Backups must contain data and fit within 256 MiB.");
        return {};
    }
    const int parent = openPath(folder, Target::Folder);
    if (parent < 0) {
        error = NoteLibrary::tr("Choose a local folder outside the Secret Folder and Notepadd storage, without symbolic links.");
        return {};
    }
    const auto close = qScopeGuard([&] { ::close(parent); });
    Entry staging{".notepadd-" + QUuid::createUuid().toByteArray(QUuid::WithoutBraces)};
    auto cleanup = qScopeGuard([&] {
        if (staging.created.st_ino && staging.present(parent))
            ::unlinkat(parent, staging.name.constData(), 0);
    });
    error = NoteLibrary::tr("Could not save the backup. Check permissions and free space.");
    if (!writePrivate(parent, staging, bytes))
        return {};

    const auto stem = "Notepadd-" + QDate::currentDate().toString(Qt::ISODate);
    for (int i = 1; i <= maxNames; ++i) {
        const auto leaf = (i == 1 ? stem : stem + QStringLiteral(" (%1)").arg(i)) + suffix;
        if (!stillSelected(folder, parent) || !staging.present(parent)
            || !allowed(QDir(folder.toLocalFile()).filePath(leaf))) {
            error = NoteLibrary::tr("The destination changed. Choose the folder again.");
            return {};
        }
        if (!::renameat2(parent, staging.name.constData(), parent, QFile::encodeName(leaf), RENAME_NOREPLACE)) {
            cleanup.dismiss();
            error.clear();
            if (::fsync(parent))
                error = NoteLibrary::tr("The backup was saved as %1 but could not be synced to disk.").arg(leaf);
            return leaf;
        }
        if (errno != EEXIST && errno != ENOTEMPTY)
            return {};
    }
    error = NoteLibrary::tr("Too many backups for today. Choose a different folder.");
    return {};
}

} // namespace HyprShelld::NoteBackupFile
