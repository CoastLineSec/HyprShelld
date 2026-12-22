#include "text_document.h"

#include "draft_store.h"
#include "note_local_file.h"
#include "plain_text.h"
#include "scratch_pad.h"
#include "files/local_filesystem.h"
#include "files/secret_paths.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <QTemporaryFile>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <limits.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr qsizetype maxBytes = 2 * 1024 * 1024;
constexpr qsizetype maxDraftText = 4 * 1024 * 1024;
constexpr quint8 draftVersion = 1;
enum DraftFlag : quint8 { Signature = 1, CrLf = 2, Conflict = 4 };
constexpr auto bom = "\xef\xbb\xbf";

QString changed()
{
    return TextDocument::tr("The file changed on disk. Save a copy or reopen it to see the latest version.");
}

QString tooLarge()
{
    return TextDocument::tr("Notepadd supports text files up to 2 MiB.");
}

QString unsupported()
{
    return TextDocument::tr("Choose a local file outside the Secret Folder and Notepadd storage, without symbolic links.");
}

QList<quint64> versionOf(const struct stat &file)
{
    return {file.st_dev, file.st_ino, quint64(file.st_size),
            quint64(file.st_mtim.tv_sec), quint64(file.st_mtim.tv_nsec),
            quint64(file.st_ctim.tv_sec), quint64(file.st_ctim.tv_nsec)};
}

bool sameFile(const struct stat &left, const struct stat &right)
{
    return left.st_dev == right.st_dev && left.st_ino == right.st_ino;
}

bool validPath(const QString &path)
{
    return path.startsWith('/') && !path.contains(QChar::Null) && path == QDir::cleanPath(path)
        && QFile::decodeName(QFile::encodeName(path)) == path;
}

// Keep the parent directory pinned while reading, staging and replacing a file.
class Target {
public:
    explicit Target(const QUrl &url)
    {
        if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment())
            return;
        path = url.toLocalFile();
        if (!validPath(path) || QUrl::fromLocalFile(path) != url || SecretPaths::protectedPath(path))
            return;
        for (const auto &folder : {DraftStore::directoryPath(), NoteLibrary::directoryPath()})
            if (!folder.isEmpty() && (path == folder || path.startsWith(folder + '/')))
                return;

        const QFileInfo info(path);
        parent = QFile::encodeName(info.path());
        name = QFile::encodeName(info.fileName());
        open_how how{};
        how.flags = O_DIRECTORY | O_CLOEXEC | O_PATH;
        how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
        directory = ::syscall(SYS_openat2, AT_FDCWD, parent.constData(), &how, sizeof how);
        if (directory < 0 || !localFilesystem(directory))
            return;

        exists = ::fstatat(directory, name, &initial, AT_SYMLINK_NOFOLLOW) == 0;
        valid = exists ? S_ISREG(initial.st_mode) : errno == ENOENT && !name.isEmpty();
    }

    ~Target() { if (directory >= 0) ::close(directory); }
    Q_DISABLE_COPY_MOVE(Target)

    bool current() const
    {
        struct stat pinned{}, folder{}, file{};
        if (::fstat(directory, &pinned) || ::lstat(parent, &folder) || !sameFile(pinned, folder)
            || SecretPaths::protectedPath(path))
            return false;
        if (::fstatat(directory, name, &file, AT_SYMLINK_NOFOLLOW))
            return !exists && errno == ENOENT;
        return exists && versionOf(initial) == versionOf(file);
    }

    int directory = -1;
    QByteArray name;
    bool valid = false;
    bool exists = false;
    struct stat initial{};

private:
    QString path;
    QByteArray parent;
};

QString writeLocal(const Target &target, QByteArrayView bytes, struct stat &written)
{
    // Always stage beside the destination. Never truncate the old file as a fallback.
    QTemporaryFile output(QStringLiteral("/proc/self/fd/%1/.notepadd-XXXXXX").arg(target.directory));
    if (!output.open() || output.write(bytes.data(), bytes.size()) != bytes.size() || !output.flush()
        || (target.exists && ::fchmod(output.handle(), target.initial.st_mode & 0777))
        || ::fsync(output.handle()))
        return TextDocument::tr("Could not write the file. Check permissions and available space.");
    const auto temporary = QFile::encodeName(QFileInfo(output.fileName()).fileName());
    struct stat staged{};
    if (temporary.isEmpty() || ::fstat(output.handle(), &written)
        || ::fstatat(target.directory, temporary, &staged, AT_SYMLINK_NOFOLLOW)
        || !sameFile(written, staged) || !target.current())
        return changed();
    const int folder = ::openat(target.directory, ".", O_DIRECTORY | O_CLOEXEC | O_RDONLY);
    if (folder < 0)
        return TextDocument::tr("Cannot sync this folder. Choose a different location.");
    output.setAutoRemove(false);
    const NoteLocalFile::Entry staging{temporary, staged};
    const auto cleanup = qScopeGuard([&] {
        if (staging.present(folder))
            ::unlinkat(folder, temporary, 0);
        ::close(folder);
    });
    const auto error = NoteLocalFile::publish(folder, staging, target.name, target.exists ? &target.initial : nullptr);
    if (!error.isEmpty())
        return error;
    const NoteLocalFile::Entry published{target.name, staged};
    if (::fstat(output.handle(), &written) || !published.present(folder))
        return TextDocument::tr("The file was written, but the saved version could not be verified.");
    return {};
}

QString writeOriginal(const QUrl &file, QByteArrayView bytes)
{
    const Target target(file);
    if (!target.valid)
        return unsupported();
    if (target.exists)
        return TextDocument::tr("Choose a new filename. Existing files are never replaced.");
    struct stat written{};
    return writeLocal(target, bytes, written);
}
} // namespace

QString TextDocument::saveOriginalMessage(const QUrl &file, QByteArrayView bytes)
{
    if (!file.toLocalFile().endsWith(".eml", Qt::CaseInsensitive))
        return tr("Choose a local file ending in .eml.");
    return writeOriginal(file, bytes);
}

QString TextDocument::saveOriginalImage(const QUrl &file, QByteArrayView bytes, QByteArrayView mimeType)
{
    if (bytes.isEmpty())
        return tr("The original image is unavailable.");
    const auto path = file.toLocalFile();
    if (mimeType == "image/png") {
        if (!path.endsWith(".png", Qt::CaseInsensitive))
            return tr("Choose a filename ending in .png for this image.");
    } else if (mimeType == "image/jpeg") {
        if (!path.endsWith(".jpg", Qt::CaseInsensitive) && !path.endsWith(".jpeg", Qt::CaseInsensitive))
            return tr("Choose a filename ending in .jpg or .jpeg for this image.");
    } else if (mimeType == "image/webp") {
        if (!path.endsWith(".webp", Qt::CaseInsensitive))
            return tr("Choose a filename ending in .webp for this image.");
    } else {
        return tr("This image format cannot be saved.");
    }
    return writeOriginal(file, bytes);
}

TextDocument::TextDocument(ScratchPad *pad, QObject *parent)
    : QObject(parent), text_(pad->text()), pad_(pad)
{
    connect(pad_, &ScratchPad::textChanged, this, [this] {
        text_ = pad_->text();
        emit textChanged();
    });
}

QObject *TextDocument::pad() const
{
    return pad_;
}

QString TextDocument::title() const
{
    if (!note_.id.isEmpty())
        return note_.title;
    return pad_ ? tr("Scratch Pad") : fileUrl_.isEmpty() ? tr("Untitled") : fileUrl_.fileName();
}

void TextDocument::acceptNote(const NoteLibrary::Note &note)
{
    accept({}, note.text, {}, false, false, nullptr, note);
}

QString TextDocument::replacementError(const QString &value) const
{
    if (lockedNote())
        return tr("This note is read-only.");
    if (!plainText(value))
        return tr("The replacement contains unsupported characters.");
    // A replacement must still fit when the original file encoding is restored.
    auto bytes = value.toUtf8().size();
    if (!pad_ && note_.id.isEmpty()) {
        if (crlf_)
            bytes += value.count(u'\n');
        if (bom_ || value.startsWith(QChar::ByteOrderMark))
            bytes += 3;
    }
    return bytes > maxBytes ? tooLarge() : QString{};
}

void TextDocument::setText(const QString &text)
{
    if (text_ == text || note_.readOnly)
        return;
    // The shared pad has its own durable copy. It never enters file recovery.
    if (pad_) {
        pad_->edit(text);
        return;
    }
    text_ = text;
    const bool previous = modified_;
    modified_ = originalChanged_ || text_ != savedText_;
    setNoteError({});
    if (recovered_ && !modified_) {
        recovered_ = false;
        emit recoveryChanged();
    }
    emit textChanged();
    if (previous != modified_)
        emit modifiedChanged();
}

void TextDocument::clearError()
{
    if (!error_.isEmpty()) {
        error_.clear();
        emit errorChanged();
    }
}

void TextDocument::setNoteError(const QString &message)
{
    if (message != noteError_) {
        noteError_ = message;
        emit noteErrorChanged();
    }
}

bool TextDocument::fail(const QString &reason)
{
    if (error_ != reason) {
        error_ = reason;
        emit errorChanged();
    }
    return false;
}

void TextDocument::accept(const QUrl &url, const QString &text, const QList<quint64> &version,
                          bool bom, bool crlf, const TextDocument *original, const NoteLibrary::Note &note)
{
    const bool titleChangedNow = pad_ || note.id != note_.id || note.title != note_.title;
    const bool syncChangedNow = note_.revision != note.revision;
    note_ = note;
    if (pad_) {
        pad_->disconnect(this);
        pad_ = nullptr;
    }
    const bool contentChanged = text != text_;
    const bool pathChanged = fileUrl_ != url;
    const bool wasModified = modified_;
    const bool wasRecovered = recovered_;
    const bool wasChanged = originalChanged_;
    const bool endingChanged = crlf_ != crlf;
    fileUrl_ = url;
    originalChanged_ = original && original->version_ != version;
    text_ = text;
    savedText_ = original ? original->text_ : text;
    if (originalChanged_)
        savedText_.clear();
    modified_ = originalChanged_ || text_ != savedText_;
    recovered_ = modified_;
    version_ = version;
    bom_ = bom;
    crlf_ = crlf;
    clearError();
    setNoteError({});
    if (pathChanged)
        emit fileUrlChanged();
    if (pathChanged || titleChangedNow)
        emit titleChanged();
    if (syncChangedNow)
        emit syncChanged();
    if (contentChanged)
        emit textChanged();
    if (wasModified != modified_)
        emit modifiedChanged();
    if (wasRecovered != recovered_ || wasChanged != originalChanged_)
        emit recoveryChanged();
    if (endingChanged)
        emit lineEndingChanged();
}

QByteArray TextDocument::draft() const
{
    // Allow recovery of an oversized paste so the user can trim it before saving.
    if (!modified_ || !note_.id.isEmpty() || text_.size() > maxDraftText || !plainText(text_))
        return {};
    const auto path = fileUrl_.toLocalFile().toUtf8();
    const auto value = text_.toUtf8();
    if (path.size() > PATH_MAX + NAME_MAX || value.size() > maxDraftText)
        return {};

    const quint8 flags = (bom_ ? Signature : 0) | (crlf_ ? CrLf : 0) | (originalChanged_ ? Conflict : 0);
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream << draftVersion << flags << quint16(path.size()) << quint32(value.size());
    for (auto part : version_)
        stream << part;
    stream.writeRawData(path.constData(), path.size());
    stream.writeRawData(value.constData(), value.size());
    return stream.status() == QDataStream::Ok ? bytes : QByteArray{};
}

void TextDocument::requireSaveAs()
{
    if (recovered_ && !originalChanged_) {
        originalChanged_ = true;
        savedText_.clear();
        emit recoveryChanged();
    }
}

bool TextDocument::restoreDraft(const QByteArray &bytes)
{
    if (bytes.size() > maxDraftBytes)
        return false;
    QDataStream stream(bytes);
    quint8 schema{}, flags{};
    quint16 pathSize{};
    quint32 textSize{};
    stream >> schema >> flags >> pathSize >> textSize;
    if (stream.status() != QDataStream::Ok || schema != draftVersion || flags & ~(Signature | CrLf | Conflict)
        || pathSize > PATH_MAX + NAME_MAX || textSize > maxDraftText || (!pathSize && (flags || !textSize)))
        return false;

    // Read fixed-width fields only. Never allocate from a length in a damaged file.
    QList<quint64> version;
    if (pathSize) {
        version.resize(7);
        for (auto &part : version)
            stream >> part;
        if (stream.status() != QDataStream::Ok || version[2] > maxBytes
            || version[4] >= 1000000000 || version[6] >= 1000000000)
            return false;
    }
    if (stream.device()->bytesAvailable() != pathSize + textSize)
        return false;
    const auto body = QByteArrayView(bytes).sliced(stream.device()->pos());
    const auto path = body.first(pathSize);
    const auto url = pathSize ? QUrl::fromLocalFile(QString::fromUtf8(path)) : QUrl{};
    if (pathSize && (!validPath(url.toLocalFile()) || url.toLocalFile().toUtf8() != path))
        return false;
    QStringDecoder decoder(QStringDecoder::Utf8,
                           QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    const QString text = decoder.decode(body.sliced(pathSize));
    if (decoder.hasError() || !plainText(text))
        return false;

    // Reuse normal file checks. A missing or unsafe source leaves an empty
    // version, which cannot match a named draft's saved revision.
    TextDocument original;
    if (pathSize && !(flags & Conflict))
        original.open(url);
    accept(url, text, version, flags & Signature, flags & CrLf, &original);
    return true;
}

void TextDocument::newDocument()
{
    accept({}, {}, {}, false, false);
}

bool TextDocument::open(const QUrl &url)
{
    const Target target(url);
    if (!target.valid)
        return fail(unsupported());
    if (!target.exists)
        return fail(tr("The file could not be found."));
    if (target.initial.st_size > maxBytes)
        return fail(tooLarge());

    QFile file;
    const int fd = ::openat(target.directory, target.name, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return fail(tr("Could not open the file for reading."));
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return fail(tr("Could not open the file for reading."));
    }
    struct stat actual{};
    if (::fstat(fd, &actual) || versionOf(actual) != versionOf(target.initial) || !localFilesystem(fd))
        return fail(changed());
    const auto bytes = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() != actual.st_size || !target.current())
        return fail(changed());
    if (!bytes.isValidUtf8())
        return fail(tr("This file is not valid UTF-8. Open it in an editor that supports other encodings."));

    // QString removes one initial UTF-8 signature. Restore it on disk only.
    QString value = QString::fromUtf8(bytes);
    const bool crlf = value.contains(u'\r');
    if (crlf) {
        const auto pairs = value.count(QStringLiteral("\r\n"));
        if (pairs != value.count(u'\n') || pairs != value.count(u'\r'))
            return fail(tr("Choose a file with consistent LF or CRLF line endings."));
        value.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    }
    if (!plainText(value))
        return fail(tr("This file contains binary data or unsupported characters."));

    accept(url, value, versionOf(actual), bytes.startsWith(bom), crlf);
    return true;
}

bool TextDocument::prepareReplacement(const QUrl &url)
{
    cancelReplacement();
    const Target target(url);
    if (!target.valid || !target.exists || url == fileUrl_)
        return false;
    replacementUrl_ = url;
    replacementVersion_ = versionOf(target.initial);
    return true;
}

void TextDocument::cancelReplacement()
{
    replacementUrl_.clear();
    replacementVersion_.clear();
}

bool TextDocument::save()
{
    if (fileUrl_.isEmpty())
        return fail(tr("Choose a file name with Save As."));
    return saveAs(fileUrl_);
}

bool TextDocument::saveAs(const QUrl &url, bool overwrite)
{
    const Target target(url);
    const bool confirmed = overwrite && url == replacementUrl_ && target.exists
        && replacementVersion_ == versionOf(target.initial);
    cancelReplacement();
    if (overwrite && !confirmed)
        return fail(tr("The destination changed. Review it and choose Save As again."));
    if (!target.valid)
        return fail(unsupported());
    // A second path to the same file must not bypass the revision check.
    struct stat current{};
    const bool ownFile = !fileUrl_.isEmpty() && (url == fileUrl_
        || (target.exists && !::lstat(QFile::encodeName(fileUrl_.toLocalFile()), &current)
            && sameFile(target.initial, current)));
    if (ownFile && (originalChanged_ || !target.exists || version_ != versionOf(target.initial)))
        return fail(changed());
    if (target.exists && !ownFile && !overwrite)
        return fail(tr("A file already exists here. Confirm replacement or choose another name."));
    if (target.exists && target.initial.st_nlink > 1)
        return fail(tr("This file has multiple hard links. Use Save As to create a separate copy."));
    if (target.exists && (target.initial.st_uid != ::geteuid() || !(target.initial.st_mode & 0222)
        || ::faccessat(target.directory, target.name, W_OK, AT_EACCESS)))
        return fail(tr("This file is read-only. Use Save As to create a writable copy."));

    if (text_.size() > maxBytes)
        return fail(tooLarge());
    if (!plainText(text_))
        return fail(tr("Remove unsupported characters before saving."));
    const bool signature = bom_ || text_.startsWith(QChar::ByteOrderMark);
    auto bytes = text_.toUtf8();
    if (crlf_)
        bytes.replace("\n", "\r\n");
    if (signature)
        bytes.prepend(bom);
    if (bytes.size() > maxBytes)
        return fail(tooLarge());

    struct stat written{};
    if (const auto error = writeLocal(target, bytes, written); !error.isEmpty())
        return fail(error);
    accept(url, text_, versionOf(written), signature, crlf_);
    return true;
}
} // namespace HyprShelld
