#include "note_image_export.h"

#include "note_image.h"
#include "note_local_file.h"

#include <QDir>
#include <QScopeGuard>
#include <QUuid>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld::NoteImageExport {
using namespace NoteLocalFile;
namespace {

constexpr int maxNames = 1000;

QByteArray extension(const QByteArray &type)
{
    if (type == "image/png")
        return ".png";
    if (type == "image/jpeg")
        return ".jpg";
    if (type == "image/webp")
        return ".webp";
    return {};
}

} // namespace

Result saveAll(const QUrl &parent, const QList<NoteLibrary::Image> &images)
{
    if (images.isEmpty() || images.size() > NoteLibrary::maxImages)
        return {{}, NoteLibrary::tr("Choose a note with 1 to 16 pictures.")};
    qsizetype remaining = NoteLibrary::maxTotalImageBytes;
    for (const auto &image : images) {
        if (image.bytes.size() > NoteLibrary::maxImageBytes || image.bytes.size() > remaining)
            return {{}, NoteLibrary::tr("Pictures exceed the limit of 8 MiB each or 32 MiB per note.")};
        remaining -= image.bytes.size();
    }

    const int folder = openPath(parent, Target::Folder);
    const auto unsupported = NoteLibrary::tr("Choose a local folder outside the Secret Folder and Notepadd storage, without symbolic links.");
    if (folder < 0)
        return {{}, unsupported};
    const auto close = qScopeGuard([&] { ::close(folder); });

    QList<Entry> files;
    for (const auto &image : images) {
        const auto suffix = extension(image.mimeType);
        if (suffix.isEmpty() || NoteImage::decode(image.bytes, image.mimeType).isNull())
            return {{}, NoteLibrary::tr("A picture is damaged or unsupported. No pictures were saved.")};
        files.append(Entry{"image-" + QByteArray::number(files.size() + 1).rightJustified(2, '0') + suffix});
    }

    // Stage on the destination filesystem. Only a complete, synced directory
    // receives a visible name, even when two exports pick the same parent.
    const Result failed{{}, NoteLibrary::tr("Could not save all pictures. Check permissions and free space.")};
    const Result changed{{}, NoteLibrary::tr("The destination changed. Choose the folder again.")};
    if (!stillSelected(parent, folder))
        return changed;
    Entry staging{".notepadd-" + QUuid::createUuid().toByteArray(QUuid::WithoutBraces)};
    if (::mkdirat(folder, staging.name.constData(), 0700)
        || ::fstatat(folder, staging.name.constData(), &staging.created, AT_SYMLINK_NOFOLLOW))
        return failed;

    const int stage = ::openat(folder, staging.name.constData(), O_DIRECTORY | O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    const auto closeStage = qScopeGuard([&] { if (stage >= 0) ::close(stage); });
    auto cleanup = qScopeGuard([&] {
        for (const auto &file : std::as_const(files))
            if (file.created.st_ino && file.present(stage))
                ::unlinkat(stage, file.name.constData(), 0);
        if (staging.created.st_uid == ::geteuid() && staging.present(folder))
            ::unlinkat(folder, staging.name.constData(), AT_REMOVEDIR);
    });
    struct stat pinned{};
    if (stage < 0 || ::fstat(stage, &pinned) || !same(pinned, staging.created)
        || pinned.st_uid != ::geteuid() || (pinned.st_mode & 0777) != 0700 || !localFilesystem(stage))
        return failed;
    for (qsizetype i = 0; i < files.size(); ++i)
        if (!writePrivate(stage, files[i], images[i].bytes))
            return failed;
    if (::fsync(stage))
        return failed;

    for (int i = 1; i <= maxNames; ++i) {
        const auto name = i == 1 ? QByteArray("Note Images") : "Note Images (" + QByteArray::number(i) + ')';
        struct stat existing{};
        if (!::fstatat(folder, name.constData(), &existing, AT_SYMLINK_NOFOLLOW))
            continue;
        if (errno != ENOENT)
            return failed;
        const auto child = QString::fromLatin1(name);
        if (!stillSelected(parent, folder) || !staging.present(folder)
            || !allowed(QDir(parent.toLocalFile()).filePath(child))
            || !std::all_of(files.cbegin(), files.cend(), [stage](const Entry &file) { return file.present(stage); }))
            return changed;
        if (!::renameat2(folder, staging.name.constData(), folder, name.constData(), RENAME_NOREPLACE)) {
            cleanup.dismiss();
            if (::fsync(folder))
                return {child, NoteLibrary::tr("Pictures were saved in %1 but could not be synced to disk.").arg(child)};
            return {child, {}};
        }
        if (errno != EEXIST && errno != ENOTEMPTY)
            return failed;
    }
    return {{}, NoteLibrary::tr("Too many Note Images folders already exist. Choose another destination.")};
}

} // namespace HyprShelld::NoteImageExport
