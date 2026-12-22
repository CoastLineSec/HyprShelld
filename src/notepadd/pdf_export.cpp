#include "pdf_export.h"

#include "note_local_file.h"
#include "print_layout.h"

#include <QUuid>

#include <cerrno>
#include <cstdio>

namespace HyprShelld::PdfExport {

// Keep the inspected directory open while the user confirms a replacement.
struct Destination {
    Destination() = default;
    Q_DISABLE_COPY_MOVE(Destination)
    ~Destination() { if (folder >= 0) ::close(folder); }

    QUrl url;
    QByteArray name;
    int folder = -1;
    struct stat original{};
};

namespace {

bool unchanged(int folder, const QByteArray &name, const struct stat &expected, bool exchanged = false)
{
    struct stat now{};
    if (::fstatat(folder, name, &now, AT_SYMLINK_NOFOLLOW))
        return false;
    // Exchanging names changes ctime even when the contents stayed the same.
    return NoteLocalFile::same(now, expected) && now.st_size == expected.st_size
        && now.st_nlink == expected.st_nlink && now.st_mode == expected.st_mode
        && now.st_mtim.tv_sec == expected.st_mtim.tv_sec && now.st_mtim.tv_nsec == expected.st_mtim.tv_nsec
        && (exchanged || (now.st_ctim.tv_sec == expected.st_ctim.tv_sec
                          && now.st_ctim.tv_nsec == expected.st_ctim.tv_nsec));
}

} // namespace

Target inspect(const QUrl &file, const QList<QUrl> &sources, QString &error)
{
    error = NoteLibrary::tr("Choose a local PDF outside the Secret Folder and Notepadd storage, without symbolic links.");
    auto path = file.toLocalFile();
    if (!file.isValid() || !file.isLocalFile() || !file.authority().isEmpty() || file.hasQuery() || file.hasFragment()
        || !path.startsWith('/') || path != QDir::cleanPath(path) || file.fileName().isEmpty()
        || path.contains(QChar::Null) || QUrl::fromLocalFile(path) != file)
        return {};
    if (!path.endsWith(".pdf", Qt::CaseInsensitive))
        path += ".pdf";
    if (!NoteLocalFile::allowed(path))
        return {};

    auto dest = std::make_shared<Destination>();
    dest->url = QUrl::fromLocalFile(path);
    dest->name = QFile::encodeName(dest->url.fileName());
    if (dest->name.size() <= 4 || dest->name.size() > 255 || QFile::decodeName(dest->name) != dest->url.fileName()) {
        error = NoteLibrary::tr("Choose a valid filename ending in .pdf.");
        return {};
    }
    dest->folder = NoteLocalFile::openPath(dest->url.adjusted(QUrl::RemoveFilename), NoteLocalFile::Target::Folder);
    if (dest->folder < 0)
        return {};

    auto &original = dest->original;
    const bool exists = !::fstatat(dest->folder, dest->name, &original, AT_SYMLINK_NOFOLLOW);
    if (exists ? !S_ISREG(original.st_mode) : errno != ENOENT)
        return {};
    if (!exists)
        original = {};
    for (const auto &source : sources) {
        struct stat opened{};
        if (source == dest->url || (exists && source.isLocalFile()
            && !::lstat(QFile::encodeName(source.toLocalFile()), &opened) && NoteLocalFile::same(original, opened))) {
            error = NoteLibrary::tr("That file is open in Notepadd. Choose a different PDF name.");
            return {};
        }
    }
    if (exists && (original.st_nlink != 1 || original.st_uid != ::geteuid() || !(original.st_mode & 0222)
                   || ::faccessat(dest->folder, dest->name, W_OK, AT_EACCESS | AT_SYMLINK_NOFOLLOW))) {
        error = NoteLibrary::tr("This file is read-only or has multiple hard links. Choose a different PDF name.");
        return {};
    }

    error.clear();
    return {dest->url, exists, dest};
}

bool save(const Target &target, const QByteArray &pdf, bool overwrite, QString &error)
{
    if (!pdf.startsWith("%PDF-") || pdf.size() > PrintLayout::maxBytes) {
        error = NoteLibrary::tr("Could not export this PDF. Refresh the preview and try again.");
        return false;
    }
    error = NoteLibrary::tr("The destination changed. Choose the PDF file again.");
    if (!target.destination || target.url != target.destination->url)
        return false;
    const auto &dest = *target.destination;
    const int folder = dest.folder;
    const auto parent = target.url.adjusted(QUrl::RemoveFilename);
    const auto current = [&] {
        return NoteLocalFile::stillSelected(parent, folder) && NoteLocalFile::allowed(target.url.toLocalFile())
            && (!target.exists || unchanged(folder, dest.name, dest.original));
    };
    if (target.exists != bool(dest.original.st_mode) || !current())
        return false;
    if (target.exists && !overwrite) {
        error = NoteLibrary::tr("This PDF already exists. Confirm replacement or choose another name.");
        return false;
    }

    NoteLocalFile::Entry staging{".notepadd-" + QUuid::createUuid().toByteArray(QUuid::WithoutBraces)};
    auto cleanup = qScopeGuard([&] {
        if (staging.created.st_ino && staging.present(folder))
            ::unlinkat(folder, staging.name, 0);
    });
    const auto failed = NoteLibrary::tr("Could not save the PDF. Check folder permissions and available space.");
    if (!NoteLocalFile::writePrivate(folder, staging, pdf)) {
        error = failed;
        return false;
    }
    if (!current() || !staging.present(folder))
        return false;
    if (!target.exists) {
        if (::renameat2(folder, staging.name, folder, dest.name, RENAME_NOREPLACE)) {
            if (errno != EEXIST)
                error = failed;
            return false;
        }
    } else {
        // Preserve the actual occupant until we know the confirmed version was exchanged.
        const auto exchange = [&] { return ::renameat2(folder, staging.name, folder, dest.name, RENAME_EXCHANGE); };
        if (exchange()) {
            error = failed;
            return false;
        }
        if (!unchanged(folder, staging.name, dest.original, true)) {
            const NoteLocalFile::Entry published{dest.name, staging.created};
            if (!published.present(folder) || exchange()) {
                error = NoteLibrary::tr("The destination changed. Check the folder for a recovery copy named %1.")
                            .arg(QString::fromLatin1(staging.name));
            }
            return false;
        }
        if (::unlinkat(folder, staging.name, 0)) {
            error = NoteLibrary::tr("The PDF was saved. The previous file remains in the folder as %1.")
                        .arg(QString::fromLatin1(staging.name));
            return false;
        }
    }
    cleanup.dismiss();
    if (::fsync(folder)) {
        error = NoteLibrary::tr("The PDF was saved but could not be synced to disk.");
        return false;
    }
    error.clear();
    return true;
}

} // namespace HyprShelld::PdfExport
