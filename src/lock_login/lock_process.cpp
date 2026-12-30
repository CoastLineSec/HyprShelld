#include "lock_process.h"
#include "lock_admission.h"

#include <QDir>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QRegularExpression>
#include <QTextStream>

#include <cerrno>
#include <csignal>
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr int preparationMs = 1500;
constexpr int compositorMs = 250;

class Descriptor {
public:
    explicit Descriptor(int fd = -1) : fd_(fd) {}
    ~Descriptor() { if (fd_ >= 0) ::close(fd_); }
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
    int get() const { return fd_; }
private:
    int fd_;
};

bool privateDirectory(int fd)
{
    struct stat st{};
    return fd >= 0 && ::fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)
        && st.st_uid == ::geteuid() && (st.st_mode & 0077) == 0;
}

bool privateFile(int fd, off_t maximum)
{
    struct stat st{};
    return fd >= 0 && ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode)
        && st.st_uid == ::geteuid() && (st.st_mode & 0077) == 0
        && st.st_nlink == 1 && st.st_size >= 0 && st.st_size <= maximum;
}

enum class LockObservation { Unknown, NotLocked, ExistingLock };

LockObservation observeExistingLock(const QString &runtime, const QString &signature, pid_t *compositor = nullptr)
{
    static const QRegularExpression signaturePattern(QStringLiteral("^[A-Za-z0-9_-]{1,128}$"));
    if (!signaturePattern.match(signature).hasMatch())
        return LockObservation::Unknown;
    QLocalSocket socket;
    QElapsedTimer elapsed;
    elapsed.start();
    auto remaining = [&] { return std::max(0, compositorMs - static_cast<int>(elapsed.elapsed())); };
    socket.connectToServer(runtime + QStringLiteral("/hypr/") + signature + QStringLiteral("/.socket.sock"));
    if (!socket.waitForConnected(remaining()))
        return LockObservation::Unknown;
    ucred peer{};
    socklen_t length = sizeof(peer);
    if (::getsockopt(static_cast<int>(socket.socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &peer, &length) != 0
        || length != sizeof(peer) || peer.uid != ::geteuid())
        return LockObservation::Unknown;
    // A stale systemd environment must not inspect one compositor and then
    // send the real locker to a different Wayland session.
    const auto display = qEnvironmentVariable("WAYLAND_DISPLAY");
    static const QRegularExpression displayPattern(QStringLiteral("^[A-Za-z0-9_-][A-Za-z0-9_.-]{0,100}$"));
    if (!displayPattern.match(display).hasMatch())
        return LockObservation::Unknown;
    QLocalSocket wayland;
    wayland.connectToServer(runtime + u'/' + display);
    if (!wayland.waitForConnected(remaining()))
        return LockObservation::Unknown;
    ucred displayPeer{};
    length = sizeof(displayPeer);
    if (::getsockopt(static_cast<int>(wayland.socketDescriptor()), SOL_SOCKET, SO_PEERCRED, &displayPeer, &length) != 0
        || length != sizeof(displayPeer) || displayPeer.uid != peer.uid || displayPeer.pid != peer.pid)
        return LockObservation::Unknown;
    if (compositor)
        *compositor = peer.pid;
    wayland.abort();
    // This snapshot is a competing-lock admission guard, not a lock receipt.
    // Hyprland sets it before delivering ext_session_lock_v1.locked.
    if (socket.write("j/locked", 8) != 8 || !socket.waitForBytesWritten(remaining()))
        return LockObservation::Unknown;
    QByteArray reply;
    while (remaining() > 0) {
        if (socket.bytesAvailable() == 0 && !socket.waitForReadyRead(remaining()))
            break;
        reply += socket.read(257 - reply.size());
        if (reply.size() > 256)
            return LockObservation::Unknown;
        if (socket.state() == QLocalSocket::UnconnectedState)
            break;
    }
    reply += socket.read(257 - reply.size());
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(reply, &error);
    if (reply.size() > 256 || error.error != QJsonParseError::NoError || !document.isObject())
        return LockObservation::Unknown;
    const auto object = document.object();
    if (object.size() != 1 || !object.value(QStringLiteral("locked")).isBool())
        return LockObservation::Unknown;
    return object.value(QStringLiteral("locked")).toBool()
        ? LockObservation::ExistingLock : LockObservation::NotLocked;
}

QString validatedPresentation(int directory, const QString &root, const QByteArray &line, bool nativeControls)
{
    if (!line.endsWith('\n') || line.count('\n') != 1 || line.size() > 4096 || line.contains('\0'))
        return {};
    const QString path = QString::fromUtf8(line.first(line.size() - 1));
    if (path.toUtf8() + '\n' != line || !path.startsWith(root + u'/'))
        return {};
    const auto relative = path.sliced(root.size() + 1);
    static const QRegularExpression pattern(QStringLiteral("^presentation-[A-Za-z0-9]{6}/hyprlock\\.conf$"));
    if (!pattern.match(relative).hasMatch())
        return {};
    const auto generation = relative.section(u'/', 0, 0).toUtf8();
    Descriptor generationFd(::openat(directory, generation.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateDirectory(generationFd.get()))
        return {};
    Descriptor configFd(::openat(generationFd.get(), "hyprlock.conf", O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateFile(configFd.get(), 65536))
        return {};
    Descriptor checksumFd(::openat(generationFd.get(), "config.sha256", O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateFile(checksumFd.get(), 65))
        return {};
    QByteArray checksum(66, Qt::Uninitialized);
    const auto checksumSize = ::read(checksumFd.get(), checksum.data(), 66);
    if (checksumSize != 65)
        return {};
    checksum.resize(checksumSize);
    QByteArray contents(65537, Qt::Uninitialized);
    const auto configSize = ::read(configFd.get(), contents.data(), 65537);
    if (configSize <= 0 || configSize > 65536)
        return {};
    contents.resize(configSize);
    // A private checksum detects damaged/incomplete cache bytes. It is not
    // authentication against another program running as the same user.
    if (QCryptographicHash::hash(contents, QCryptographicHash::Sha256).toHex() + '\n' != checksum)
        return {};
    if (!nativeControls && contents.contains("\nhsd-controls {"))
        return {}; // Do not feed extension-only configuration to stock Hyprlock.
    return path;
}

QByteArray readPrivateFile(int directory, const char *name, int limit)
{
    Descriptor fd(::openat(directory, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateFile(fd.get(), limit))
        return {};
    QByteArray bytes(limit + 1, Qt::Uninitialized);
    const auto count = ::read(fd.get(), bytes.data(), static_cast<size_t>(bytes.size()));
    if (count < 0 || count > limit)
        return {};
    bytes.resize(count);
    return bytes;
}

void prunePreparedPresentations(int directory, const QStringList &retained)
{
    Descriptor listingFd(::openat(directory, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    DIR *listing = ::fdopendir(::dup(listingFd.get()));
    if (!listing)
        return;
    static const QRegularExpression generationPattern(QStringLiteral("^presentation-[A-Za-z0-9]{6}$"));
    static const QRegularExpression imagePattern(QStringLiteral("^[0-9a-f]{64}\\.png$"));
    int visited = 0;
    while (const auto *entry = ::readdir(listing)) {
        if (++visited > 512)
            break;
        const auto name = QString::fromUtf8(entry->d_name);
        if (!generationPattern.match(name).hasMatch() || retained.contains(name))
            continue;
        Descriptor generation(::openat(directory, entry->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
        if (!privateDirectory(generation.get()))
            continue;
        DIR *files = ::fdopendir(::dup(generation.get()));
        if (!files)
            continue;
        QList<QByteArray> removals;
        bool valid = true;
        qint64 bytes = 0;
        while (const auto *file = ::readdir(files)) {
            const QByteArray child(file->d_name);
            if (child == "." || child == "..")
                continue;
            const auto childName = QString::fromUtf8(child);
            const bool image = imagePattern.match(childName).hasMatch();
            const auto limit = image ? 16 * 1024 * 1024 : child == "hyprlock.conf" ? 65536
                : child == "config.sha256" ? 65 : child == "status" ? 32 : -1;
            struct stat st{};
            if (limit < 0 || removals.size() >= 36 || ::fstatat(generation.get(), child.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0
                || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid() || (st.st_mode & 0077) != 0
                || st.st_nlink != 1 || st.st_size < 0 || st.st_size > limit || (bytes += st.st_size) > 64 * 1024 * 1024) {
                valid = false;
                break;
            }
            removals.append(child);
        }
        ::closedir(files);
        if (!valid)
            continue;
        for (const auto &child : removals)
            ::unlinkat(generation.get(), child.constData(), 0);
        ::unlinkat(directory, entry->d_name, AT_REMOVEDIR);
    }
    ::closedir(listing);
}

bool supportsNativeControls(const QString &executable, const QString &helper)
{
    if (executable.isEmpty() || !QFileInfo(executable).isAbsolute() || !QFileInfo(executable).isExecutable()
        || !QFileInfo(helper).isAbsolute() || helper.contains(u'\n') || helper.contains(u'\r'))
        return false;
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    process.start(executable, {QStringLiteral("--hsd-controls-version")}, QIODevice::ReadOnly);
    if (!process.waitForStarted(100) || !process.waitForFinished(250)) {
        process.kill();
        process.waitForFinished(100);
        return false;
    }
    return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0
        && process.read(4096) == QByteArray("hyprshelld-native-controls-v1\n") + helper.toUtf8() + '\n' && process.atEnd();
}

QByteArray preparePresentation(const QString &executable, bool nativeControls)
{
    QProcess process;
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.setStandardErrorFile(QProcess::nullDevice());
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parent = ::getpid();
    process.setChildProcessModifier([&process, parent] {
        if (::setpgid(0, 0) != 0 || ::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parent)
            process.failChildProcessModifier("Cannot isolate appearance preparation", errno);
    });
    QElapsedTimer elapsed;
    elapsed.start();
    process.start(executable, nativeControls ? QStringList{QStringLiteral("--native-controls")} : QStringList{}, QIODevice::ReadOnly);
    if (!process.waitForStarted(preparationMs))
        return {};
    const auto group = static_cast<pid_t>(process.processId());
    QByteArray output;
    while (process.state() != QProcess::NotRunning && elapsed.elapsed() < preparationMs) {
        process.waitForFinished(std::min(25, preparationMs - static_cast<int>(elapsed.elapsed())));
        output += process.read(4097 - output.size());
        if (output.size() > 4096)
            break;
    }
    const bool complete = process.state() == QProcess::NotRunning;
    if (!complete) {
        // Retire this invocation's helper and its image workers together. A
        // completed helper has already joined its workers; do not signal a
        // process group after reaping its leader and allowing PID reuse.
        ::kill(-group, SIGKILL);
        process.kill();
        process.waitForFinished(200);
        return {};
    }
    output += process.read(4097 - output.size());
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 || output.size() > 4096)
        return {};
    return output;
}

int refuse(const char *message)
{
    QTextStream(stderr) << message << '\n';
    return EXIT_FAILURE;
}
}

int runLockProcess(const LockProcessPaths &paths)
{
    if (::geteuid() == 0 || ::getuid() != ::geteuid())
        return refuse("Run the lock screen as your ordinary desktop user.");
    const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!QDir::isAbsolutePath(runtime) || QDir::cleanPath(runtime) != runtime
        || QFileInfo(runtime).canonicalFilePath() != runtime)
        return refuse("The desktop runtime directory is unavailable; no lock was started.");
    Descriptor runtimeFd(::open(QFile::encodeName(runtime).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateDirectory(runtimeFd.get()))
        return refuse("The desktop runtime directory is unavailable; no lock was started.");
    if (::mkdirat(runtimeFd.get(), "hyprshelld-lock", 0700) != 0 && errno != EEXIST)
        return refuse("The lock request could not reserve its runtime directory.");
    Descriptor directory(::openat(runtimeFd.get(), "hyprshelld-lock", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (!privateDirectory(directory.get()))
        return refuse("The lock request could not reserve its runtime directory.");
    // Intentionally inherited across exec so an active native locker retains
    // the duplicate-request lease independently of the shell or Settings.
    Descriptor lease(::openat(directory.get(), "run.lock", O_RDWR | O_CREAT | O_NOFOLLOW, 0600));
    if (!privateFile(lease.get(), 0))
        return refuse("The lock request could not reserve its process lease.");
    if (::flock(lease.get(), LOCK_EX | LOCK_NB) != 0) {
        if (errno == EWOULDBLOCK) {
            QTextStream(stdout) << "A HyprShelld lock request is already running; locking is not independently confirmed.\n";
            return EXIT_SUCCESS;
        }
        return refuse("The lock request could not reserve its process lease.");
    }
    const auto observation = observeExistingLock(runtime, qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE"));
    if (observation == LockObservation::ExistingLock)
        return refuse("Hyprland reports an existing lock. HyprShelld will not replace it.");
    if (observation == LockObservation::Unknown)
        return refuse("Could not check for a competing lock in this Hyprland session; no lock was started.");

    const auto root = runtime + QStringLiteral("/hyprshelld-lock");
    const bool nativeControls = supportsNativeControls(paths.controls, paths.controlHelper);
    auto config = validatedPresentation(directory.get(), root, preparePresentation(paths.prepare, nativeControls), nativeControls);
    const auto lastGood = validatedPresentation(directory.get(), root, readPrivateFile(directory.get(), "last-good", 4096), nativeControls);
    if (config.isEmpty())
        config = lastGood;
    if (config.isEmpty())
        config = paths.fallback;
    pid_t compositor = 0;
    const auto finalObservation = observeExistingLock(runtime, qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE"), &compositor);
    if (finalObservation == LockObservation::ExistingLock)
        return refuse("Hyprland reports an existing lock. HyprShelld will not replace it.");
    if (finalObservation == LockObservation::Unknown)
        return refuse("Could not check for a competing lock in this Hyprland session; no lock was started.");
    // The exclusive process lease guarantees no HyprShelld native lock is
    // still using a retired generation. Unrecognized files remain untouched.
    prunePreparedPresentations(directory.get(), {QFileInfo(config).dir().dirName(), QFileInfo(lastGood).dir().dirName()});

    const auto executable = QFile::encodeName(nativeControls ? paths.controls : paths.hyprlock);
    const auto configuration = QFile::encodeName(config);
    const char *arguments[] = {executable.constData(), "--grace", "0", "--immediate-render", "--config", configuration.constData(), nullptr};
    // A parallel observer may see a replay of an unrelated lock even
    // when we refused the request. Only arm it here, after both guards.
    if (!markLockAdmission(lease.get(), compositor))
        QTextStream(stderr) << "Cannot mark this lock attempt for LockedHint reporting.\n";
    ::execv(executable.constData(), const_cast<char *const *>(arguments));
    if (nativeControls) {
        // A package replacement can invalidate the derivative after its probe.
        // Stock Hyprlock still gets an attempt with configuration it understands.
        const auto stock = QFile::encodeName(paths.hyprlock);
        const auto fallback = QFile::encodeName(paths.fallback);
        const char *stockArguments[] = {stock.constData(), "--grace", "0", "--immediate-render", "--config", fallback.constData(), nullptr};
        ::execv(stock.constData(), const_cast<char *const *>(stockArguments));
    }
    return refuse("Could not start Hyprlock. Check that the required dependency is installed.");
}

} // namespace HyprShelld
