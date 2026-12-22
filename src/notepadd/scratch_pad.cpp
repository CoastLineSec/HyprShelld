#include "scratch_pad.h"

#include "files/local_filesystem.h"
#include "files/secret_paths.h"
#include "plain_text.h"
#include "state_directory.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QStringDecoder>
#include <QTemporaryFile>
#include <QUuid>

#include <algorithm>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr qsizetype maxText = 2 * 1024 * 1024;
constexpr auto fileName = "note";
constexpr auto signature = QByteArrayView("HSP1");
constexpr qsizetype versionSize = 16;
constexpr qsizetype checksumSize = 32;
constexpr qsizetype headerSize = signature.size() + versionSize + checksumSize;

bool supportedText(const QString &value)
{
    return value.isValidUtf16() && !value.contains(QChar::Null)
        && std::none_of(value.cbegin(), value.cend(), frameMarker);
}

QString padDirectory()
{
    const auto root = notepaddStateDirectory();
    return root.isEmpty() ? QString{} : root + "/scratch-pad";
}

// Lock the directory rather than the note, which gets replaced at commit.
// The editor's recovery database uses a separate lock on the parent.
class LockedPad {
public:
    explicit LockedPad(const QString &path)
    {
        if (path.isEmpty() || SecretPaths::protectedPath(path)
            || !QDir().mkpath(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            return;
        open_how how{};
        how.flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC;
        how.resolve = RESOLVE_NO_SYMLINKS;
        fd = ::syscall(SYS_openat2, AT_FDCWD, QFile::encodeName(path).constData(), &how, sizeof how);
        struct stat st{};
        if (fd < 0 || ::fstat(fd, &st) || st.st_uid != ::geteuid() || (st.st_mode & 0077)
            || !localFilesystem(fd))
            return;
        if (::flock(fd, LOCK_EX | LOCK_NB)) {
            busy = errno == EWOULDBLOCK;
            return;
        }
        valid = read();
    }

    ~LockedPad() { if (fd >= 0) ::close(fd); }
    Q_DISABLE_COPY_MOVE(LockedPad)

    bool write(const QString &value)
    {
        const auto content = value.toUtf8();
        const auto token = QUuid::createUuid().toRfc4122();
        const auto digest = QCryptographicHash::hash(token + content, QCryptographicHash::Sha256);
        const auto bytes = signature.toByteArray() + token + digest + content;
        QTemporaryFile staging(QStringLiteral("/proc/self/fd/%1/.pad-XXXXXX").arg(fd));
        if (!staging.open() || ::fchmod(staging.handle(), 0600) || staging.write(bytes) != bytes.size()
            || !staging.flush() || ::fsync(staging.handle()))
            return false;
        const auto tmp = QFile::encodeName(QFileInfo(staging.fileName()).fileName());
        if (tmp.isEmpty() || ::renameat(fd, tmp, fd, fileName))
            return false;
        staging.setAutoRemove(false);
        revision = QString::fromLatin1(token.toHex());
        text = value;
        return !::fsync(fd);
    }

    bool valid = false;
    bool busy = false;
    QString revision, text;

private:
    bool read()
    {
        const int input = ::openat(fd, fileName, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
        if (input < 0) {
            if (errno != ENOENT)
                return false;
            revision = QStringLiteral("initial");
            return true;
        }
        QFile file;
        if (!file.open(input, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            ::close(input);
            return false;
        }
        struct stat st{};
        if (::fstat(input, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != ::geteuid()
            || (st.st_mode & 0077) || !localFilesystem(input) || st.st_size < headerSize || st.st_size > headerSize + maxText)
            return false;
        const auto bytes = file.read(st.st_size);
        if (bytes.size() != st.st_size || !bytes.startsWith(signature))
            return false;
        const auto token = bytes.sliced(signature.size(), versionSize);
        const auto content = bytes.sliced(headerSize);
        if (QCryptographicHash::hash(token + content, QCryptographicHash::Sha256)
            != bytes.sliced(signature.size() + versionSize, checksumSize))
            return false;
        QStringDecoder decoder(QStringDecoder::Utf8,
            QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
        text = decoder.decode(content);
        revision = QString::fromLatin1(token.toHex());
        return !decoder.hasError() && supportedText(text);
    }

    int fd = -1;
};
} // namespace

ScratchPad::ScratchPad(QObject *parent) : QObject(parent), directory_(padDirectory())
{
    idle_.setInterval(120);
    deadline_.setInterval(1000);
    for (auto *timer : {&idle_, &deadline_}) {
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, &ScratchPad::flush);
    }
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, &ScratchPad::refresh);
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
        if (pending_) flush();
    });
    refresh();
}

ScratchPad::~ScratchPad()
{
    if (pending_ && !conflict_)
        flush();
}

void ScratchPad::setError(const QString &message)
{
    if (error_ == message)
        return;
    error_ = message;
    emit errorChanged();
}

void ScratchPad::setConflict(bool value)
{
    if (conflict_ == value)
        return;
    conflict_ = value;
    emit conflictChanged();
}

void ScratchPad::setPending(bool value)
{
    if (pending_ == value)
        return;
    pending_ = value;
    emit pendingChanged();
}

void ScratchPad::edit(const QString &value)
{
    if (value == text_)
        return;
    text_ = value;
    setPending(true);
    emit textChanged();
    if (!conflict_) {
        idle_.start();
        if (!deadline_.isActive())
            deadline_.start();
    }
}

void ScratchPad::refresh()
{
    sync(Action::Refresh);
}

void ScratchPad::reload()
{
    sync(Action::Reload);
}

bool ScratchPad::flush()
{
    idle_.stop();
    deadline_.stop();
    return sync(pending_ ? Action::Write : Action::Refresh);
}

bool ScratchPad::clear(const QString &expectedRevision)
{
    if (pending_ || expectedRevision.isEmpty() || expectedRevision != revision_) {
        setError(tr("The Scratch Pad changed. Review it before clearing."));
        return false;
    }
    return sync(Action::Clear);
}

bool ScratchPad::sync(Action action)
{
    LockedPad pad(directory_);
    if (pad.busy) {
        if (action == Action::Write)
            idle_.start();
        else if (action == Action::Refresh)
            QTimer::singleShot(60, this, &ScratchPad::refresh);
        if (action != Action::Refresh)
            setError(tr("The Scratch Pad is busy. Try again."));
        return false;
    }
    if (!pad.valid || (watcher_.directories().isEmpty() && !watcher_.addPath(directory_))) {
        setError(tr("Cannot access private Scratch Pad storage. Check permissions and retry."));
        return false;
    }

    // Compare under the same lock as the write. A new revision also marks
    // a clear, so a stale editor cannot re-create a note after it was cleared.
    if (pending_ && action != Action::Reload) {
        if (pad.revision != revision_ && text_ != pad.text
            && !(revision_.isEmpty() && pad.revision == "initial")) {
            setConflict(true);
            setError(tr("Another view changed the pad. Copy your edits before reloading."));
            return false;
        }
        if (action == Action::Refresh)
            return true;
    }

    const bool staleClear = action == Action::Clear && revision_ != pad.revision;
    if (!staleClear && (action == Action::Write || action == Action::Clear)) {
        const auto value = action == Action::Clear ? QString{} : text_;
        if (!supportedText(value)) {
            setError(tr("Remove unsupported characters before saving the Scratch Pad."));
            return false;
        }
        if (value.size() > maxText || value.toUtf8().size() > maxText) {
            setError(tr("The Scratch Pad holds up to 2 MiB of text. Shorten the note and retry."));
            return false;
        }
        if (!pad.write(value)) {
            setError(tr("Could not save the Scratch Pad. Check free space and retry."));
            return false;
        }
    }
    const bool changed = text_ != pad.text;
    const bool newRevision = revision_ != pad.revision;
    revision_ = pad.revision;
    text_ = pad.text;
    setConflict(false);
    setPending(false);
    setError(staleClear ? tr("The Scratch Pad changed. Review it before clearing.") : QString{});
    if (newRevision)
        emit revisionChanged();
    if (changed)
        emit textChanged();
    return !staleClear;
}

} // namespace HyprShelld
