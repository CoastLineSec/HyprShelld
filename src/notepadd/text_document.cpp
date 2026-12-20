#include "text_document.h"

#include "files/local_filesystem.h"
#include "files/secret_paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr qsizetype maxBytes = 2 * 1024 * 1024;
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
    return TextDocument::tr("Choose a local text file outside the Secret Folder, without symbolic links.");
}

bool plainText(const QString &text)
{
    if (!text.isValidUtf16())
        return false;
    for (const auto ch : text) {
        if (ch == QChar::ParagraphSeparator || (ch.category() == QChar::Other_Control
            && ch != u'\n' && ch != u'\t'))
            return false;
    }
    return true;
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

// Keep the parent directory pinned while reading, staging and replacing a file.
class Target {
public:
    explicit Target(const QUrl &url)
    {
        if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment())
            return;
        path = url.toLocalFile();
        if (!path.startsWith('/') || path.contains(QChar::Null) || path != QDir::cleanPath(path)
            || QFile::decodeName(QFile::encodeName(path)) != path || QUrl::fromLocalFile(path) != url
            || SecretPaths::protectedPath(path))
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
} // namespace

void TextDocument::setText(const QString &text)
{
    if (text_ == text)
        return;
    text_ = text;
    const bool previous = modified_;
    modified_ = text_ != savedText_;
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

bool TextDocument::fail(const QString &reason)
{
    if (error_ != reason) {
        error_ = reason;
        emit errorChanged();
    }
    return false;
}

void TextDocument::accept(const QUrl &url, const QString &text, const QList<quint64> &version, bool bom, bool crlf)
{
    const bool contentChanged = text != text_;
    const bool pathChanged = fileUrl_ != url;
    const bool wasModified = modified_;
    const bool endingChanged = crlf_ != crlf;
    fileUrl_ = url;
    text_ = savedText_ = text;
    modified_ = false;
    version_ = version;
    bom_ = bom;
    crlf_ = crlf;
    clearError();
    if (pathChanged) {
        emit fileUrlChanged();
        emit titleChanged();
    }
    if (contentChanged)
        emit textChanged();
    if (wasModified)
        emit modifiedChanged();
    if (endingChanged)
        emit lineEndingChanged();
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

bool TextDocument::save()
{
    if (fileUrl_.isEmpty())
        return fail(tr("Choose a file name with Save As."));
    return saveAs(fileUrl_, true);
}

bool TextDocument::saveAs(const QUrl &url, bool overwrite)
{
    const Target target(url);
    if (!target.valid)
        return fail(unsupported());
    // A second path to the same file must not bypass the revision check.
    struct stat current{};
    const bool ownFile = !fileUrl_.isEmpty() && (url == fileUrl_
        || (target.exists && !::lstat(QFile::encodeName(fileUrl_.toLocalFile()), &current)
            && sameFile(target.initial, current)));
    if (ownFile && (!target.exists || version_ != versionOf(target.initial)))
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

    // Always stage beside the destination. Never truncate the old file as a fallback.
    QTemporaryFile output(QStringLiteral("/proc/self/fd/%1/.notepadd-XXXXXX").arg(target.directory));
    if (!output.open() || output.write(bytes) != bytes.size() || !output.flush()
        || (target.exists && ::fchmod(output.handle(), target.initial.st_mode & 0777))
        || ::fsync(output.handle()))
        return fail(tr("Could not write the file. Check permissions and available space."));
    const auto temporary = QFile::encodeName(QFileInfo(output.fileName()).fileName());
    struct stat written{}, staged{};
    if (temporary.isEmpty() || ::fstat(output.handle(), &written)
        || ::fstatat(target.directory, temporary, &staged, AT_SYMLINK_NOFOLLOW)
        || !sameFile(written, staged) || !target.current())
        return fail(changed());
    if (::renameat2(target.directory, temporary, target.directory, target.name,
                    target.exists ? 0 : RENAME_NOREPLACE))
        return fail(tr("Could not put the saved file in place. Check the destination and try again."));
    output.setAutoRemove(false);
    if (::fstat(output.handle(), &written))
        return fail(tr("The file was written, but the saved version could not be verified."));

    accept(url, text_, versionOf(written), signature, crlf_);
    return true;
}
} // namespace HyprShelld
