#include "store.h"

#include "hyprland/desired_state.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <array>
#include <atomic>
#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Compositor {
namespace {

constexpr mode_t privateDirectoryMode = 0700;
constexpr mode_t privateFileMode = 0600;
constexpr qsizetype maximumMetadataBytes = 4 * 1024 * 1024;

std::atomic<quint64> temporaryCounter{0};

[[nodiscard]] bool retryFsync(int descriptor);

StoreOperationResult failure(QString code, QString message)
{
    return {
        .success = false,
        .errorCode = std::move(code),
        .errorMessage = std::move(message),
    };
}

[[nodiscard]] bool safePath(const QString &path)
{
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path
        || path != path.normalized(QString::NormalizationForm_C)
        || path.toUtf8().size() > 4096) {
        return false;
    }
    for (const auto point : path.toUcs4()) {
        const auto category = QChar::category(static_cast<char32_t>(point));
        if (category == QChar::Other_Control
            || category == QChar::Other_Format
            || category == QChar::Separator_Line
            || category == QChar::Separator_Paragraph) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] QString directoryProblem(
    const QString &path,
    const struct stat &info,
    const bool requirePrivate,
    const bool systemAncestor = false
)
{
    if (S_ISLNK(info.st_mode)) {
        return QStringLiteral("%1 is a symbolic link. Use a real folder.").arg(path);
    }
    if (!S_ISDIR(info.st_mode)) {
        return QStringLiteral("%1 is not a folder.").arg(path);
    }
    if (!systemAncestor && info.st_uid != ::geteuid()) {
        return QStringLiteral("%1 is owned by another user.").arg(path);
    }
    if ((info.st_mode & 0022) && !(systemAncestor && (info.st_mode & S_ISVTX))) {
        return requirePrivate
            ? QStringLiteral("%1 is writable by the group or others. Use mode 0700.").arg(path)
            : QStringLiteral("%1 is writable by the group or others.").arg(path);
    }
    if (requirePrivate && (info.st_mode & 07777) != privateDirectoryMode) {
        return QStringLiteral("%1 must have mode 0700.").arg(path);
    }
    return {};
}

[[nodiscard]] int openDirectoryTree(
    const QString &path,
    const bool create,
    const bool requirePrivate,
    QString &error,
    const QSet<QString> &seen = {}
)
{
    if (!safePath(path)) {
        error = QStringLiteral("The path is not a clean canonical absolute path: %1")
                    .arg(path);
        errno = EINVAL;
        return -1;
    }

    error.clear();
    int current = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (current < 0) {
        error = QStringLiteral("Cannot open the filesystem root: %1")
                    .arg(QString::fromLocal8Bit(std::strerror(errno)));
        return -1;
    }
    struct stat rootInfo {};
    if (::fstat(current, &rootInfo) != 0 || !S_ISDIR(rootInfo.st_mode)) {
        error = QStringLiteral("Cannot validate the filesystem root");
        ::close(current);
        errno = EPERM;
        return -1;
    }
    const auto rootOwner = rootInfo.st_uid;
    const auto home = QDir::homePath();
    bool inUserTree = false;
    const auto components = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString prefix;
    for (const auto &component : components) {
        prefix += '/' + component;
        const auto encoded = QFile::encodeName(component);
        int next = ::openat(
            current,
            encoded.constData(),
            O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW
        );
        if (next < 0 && errno == ENOENT && create && !seen.contains(prefix)) {
            if (::mkdirat(current, encoded.constData(), privateDirectoryMode)
                != 0 && errno != EEXIST) {
                error = QStringLiteral("Cannot create directory %1: %2")
                            .arg(prefix, QString::fromLocal8Bit(std::strerror(errno)));
                ::close(current);
                return -1;
            }
            next = ::openat(
                current,
                encoded.constData(),
                O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW
            );
        }
        // O_NOFOLLOW | O_DIRECTORY can report ENOTDIR for a link. Inspect
        // the name itself even if openat failed, without following it.
        const auto openError = errno;
        struct stat named {};
        const bool haveName = ::fstatat(current, encoded.constData(), &named,
                                         AT_SYMLINK_NOFOLLOW) == 0;
        if (haveName) {
            // Permit system ancestors such as /home and sticky /tmp only
            // before reaching the user's home or first user-owned folder.
            inUserTree = inUserTree || prefix == home
                || (named.st_uid == ::geteuid() && named.st_uid != rootOwner);
            const bool systemAncestor = !inUserTree && prefix != path
                && named.st_uid == rootOwner;
            error = directoryProblem(prefix, named, requirePrivate && prefix == path,
                                     systemAncestor);
        }
        if (next < 0) {
            if (error.isEmpty()) {
                error = QStringLiteral("Cannot safely open directory %1: %2")
                            .arg(prefix, QString::fromLocal8Bit(std::strerror(openError)));
            }
            ::close(current);
            errno = openError;
            return -1;
        }
        struct stat opened {};
        // A sibling mkdir/rmdir changes the parent link count without replacing it.
        const auto ancestrySafe = haveName && error.isEmpty()
            && ::fstat(next, &opened) == 0 && S_ISDIR(opened.st_mode)
            && opened.st_dev == named.st_dev && opened.st_ino == named.st_ino
            && opened.st_mode == named.st_mode && opened.st_uid == named.st_uid;
        if (!ancestrySafe) {
            if (error.isEmpty()) {
                error = QStringLiteral("Directory %1 changed while opening.").arg(prefix);
            }
            ::close(next);
            ::close(current);
            errno = EPERM;
            return -1;
        }
        if (create && (!retryFsync(next) || !retryFsync(current))) {
            error = QStringLiteral("Cannot durably create directory %1: %2")
                        .arg(prefix, QString::fromLocal8Bit(std::strerror(errno)));
            ::close(next);
            ::close(current);
            return -1;
        }
        ::close(current);
        current = next;
    }

    struct stat info {};
    error = ::fstat(current, &info) == 0
        ? directoryProblem(path, info, requirePrivate)
        : QStringLiteral("Cannot verify directory %1.").arg(path);
    if (!error.isEmpty()) {
        ::close(current);
        errno = EPERM;
        return -1;
    }
    return current;
}

[[nodiscard]] bool retryFsync(const int descriptor)
{
    while (::fsync(descriptor) != 0) {
        if (errno != EINTR) return false;
    }
    return true;
}

[[nodiscard]] bool sameSnapshot(const struct stat &left, const struct stat &right)
{
    return left.st_dev == right.st_dev
        && left.st_ino == right.st_ino
        && left.st_mode == right.st_mode
        && left.st_nlink == right.st_nlink
        && left.st_uid == right.st_uid
        && left.st_size == right.st_size
        && left.st_mtim.tv_sec == right.st_mtim.tv_sec
        && left.st_mtim.tv_nsec == right.st_mtim.tv_nsec
        && left.st_ctim.tv_sec == right.st_ctim.tv_sec
        && left.st_ctim.tv_nsec == right.st_ctim.tv_nsec;
}

} // namespace

StorePaths StorePaths::standard()
{
    const auto stateBase = QStandardPaths::writableLocation(
        QStandardPaths::GenericStateLocation
    );
    const auto configBase = QStandardPaths::writableLocation(
        QStandardPaths::GenericConfigLocation
    );
    const auto configRoot = QDir(configBase).filePath(QStringLiteral("hypr"));
    return {
        .stateRoot = QDir(stateBase).filePath(
            QStringLiteral("hyprshelld/compositor")
        ),
        .configRoot = configRoot,
        .managedConfigRoot = QDir(configRoot).filePath(
            QStringLiteral("hyprshelld")
        ),
    };
}

QString StorePaths::desiredPath() const
{
    return QDir(stateRoot).filePath(QStringLiteral("desired.json"));
}

QString StorePaths::lastGoodPath() const
{
    return QDir(stateRoot).filePath(QStringLiteral("last-good.json"));
}

QString StorePaths::activationPath() const
{
    return QDir(stateRoot).filePath(QStringLiteral("activation.json"));
}

QString StorePaths::pendingPath() const
{
    return QDir(stateRoot).filePath(QStringLiteral("pending.json"));
}

QString StorePaths::lockPath() const
{
    return QDir(stateRoot).filePath(QStringLiteral(".lock"));
}

QString StorePaths::userCustomPath() const
{
    return QDir(configRoot).filePath(QStringLiteral("user-custom.lua"));
}

QString StorePaths::stableEntrypointPath() const
{
    return QDir(configRoot).filePath(QStringLiteral("hyprland.lua"));
}

QString StorePaths::generationsPath() const
{
    return QDir(managedConfigRoot).filePath(QStringLiteral("generations"));
}

PersistentStore::PersistentStore(StorePaths paths)
    : paths_(std::move(paths))
{
}

PersistentStore::~PersistentStore()
{
    shutdown();
}

void PersistentStore::shutdown() noexcept
{
    if (managedDirectoryFd_ >= 0) ::close(managedDirectoryFd_);
    if (configDirectoryFd_ >= 0) ::close(configDirectoryFd_);
    if (leaseFd_ >= 0) ::close(leaseFd_);
    if (stateDirectoryFd_ >= 0) ::close(stateDirectoryFd_);
    if (stateParentDirectoryFd_ >= 0) ::close(stateParentDirectoryFd_);
    managedDirectoryFd_ = -1;
    configDirectoryFd_ = -1;
    leaseFd_ = -1;
    stateDirectoryFd_ = -1;
    stateParentDirectoryFd_ = -1;
    stateRootName_.clear();
}

StoreOperationResult PersistentStore::initialize()
{
    if (initialized()) {
        return failure(
            QStringLiteral("store.already-initialized"),
            QStringLiteral("The compositor store is already initialized")
        );
    }
    if (QDir(paths_.configRoot).filePath(QStringLiteral("hyprshelld"))
        != paths_.managedConfigRoot) {
        return failure(
            QStringLiteral("store.invalid-layout"),
            QStringLiteral("The managed compositor root must be configRoot/hyprshelld")
        );
    }
    const auto failAndClose = [this](StoreOperationResult result) {
        if (managedDirectoryFd_ >= 0) ::close(managedDirectoryFd_);
        if (configDirectoryFd_ >= 0) ::close(configDirectoryFd_);
        if (leaseFd_ >= 0) ::close(leaseFd_);
        if (stateDirectoryFd_ >= 0) ::close(stateDirectoryFd_);
        if (stateParentDirectoryFd_ >= 0) ::close(stateParentDirectoryFd_);
        managedDirectoryFd_ = -1;
        configDirectoryFd_ = -1;
        leaseFd_ = -1;
        stateDirectoryFd_ = -1;
        stateParentDirectoryFd_ = -1;
        stateRootName_.clear();
        return result;
    };
    QString error;
    if (!safePath(paths_.stateRoot)) {
        return failAndClose(failure(
            QStringLiteral("store.unsafe-state-root"),
            QStringLiteral("The state root is not a canonical absolute path")
        ));
    }
    const QFileInfo stateRootInfo(paths_.stateRoot);
    const auto stateParentPath = stateRootInfo.absolutePath();
    stateRootName_ = QFile::encodeName(stateRootInfo.fileName());
    if (stateRootName_.isEmpty()
        || QDir(stateParentPath).filePath(stateRootInfo.fileName())
            != paths_.stateRoot) {
        return failAndClose(failure(
            QStringLiteral("store.unsafe-state-root"),
            QStringLiteral("The state root has no safe parent/basename identity")
        ));
    }
    stateParentDirectoryFd_ = openDirectoryTree(
        stateParentPath, true, false, error, paths_.previouslyPresent
    );
    if (stateParentDirectoryFd_ < 0) {
        return failAndClose(failure(QStringLiteral("store.unsafe-state-root"), error));
    }
    if (::flock(stateParentDirectoryFd_, LOCK_EX | LOCK_NB) != 0) {
        return failAndClose(failure(
            errno == EWOULDBLOCK
                ? QStringLiteral("store.busy")
                : QStringLiteral("store.lease-unavailable"),
            errno == EWOULDBLOCK
                ? QStringLiteral("Another compositord instance owns the state parent")
                : QStringLiteral("Cannot acquire the compositor state-parent lease: %1")
                      .arg(QString::fromLocal8Bit(std::strerror(errno)))
        ));
    }
    if (!paths_.previouslyPresent.contains(paths_.stateRoot)
        && ::mkdirat(
            stateParentDirectoryFd_, stateRootName_.constData(),
            privateDirectoryMode
        ) != 0 && errno != EEXIST) {
        return failAndClose(failure(
            QStringLiteral("store.unsafe-state-root"),
            QStringLiteral("Cannot create the private folder %1.").arg(paths_.stateRoot)
        ));
    }
    stateDirectoryFd_ = ::openat(
        stateParentDirectoryFd_, stateRootName_.constData(),
        O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW
    );
    struct stat stateOpened {};
    struct stat stateNamed {};
    const auto stateNamedValid = ::fstatat(
        stateParentDirectoryFd_, stateRootName_.constData(),
        &stateNamed, AT_SYMLINK_NOFOLLOW
    ) == 0;
    if (stateNamedValid) {
        error = directoryProblem(paths_.stateRoot, stateNamed, true);
    }
    const auto stateRootSafe = stateDirectoryFd_ >= 0 && stateNamedValid
        && error.isEmpty() && ::fstat(stateDirectoryFd_, &stateOpened) == 0
        && S_ISDIR(stateOpened.st_mode)
        && stateOpened.st_dev == stateNamed.st_dev
        && stateOpened.st_ino == stateNamed.st_ino
        && stateOpened.st_mode == stateNamed.st_mode
        && stateOpened.st_uid == stateNamed.st_uid;
    if (!stateRootSafe
        || !retryFsync(stateDirectoryFd_)
        || !retryFsync(stateParentDirectoryFd_)) {
        return failAndClose(failure(
            QStringLiteral("store.unsafe-state-root"),
            error.isEmpty()
                ? QStringLiteral("Cannot safely open or sync %1.").arg(paths_.stateRoot)
                : error
        ));
    }

    leaseFd_ = ::openat(
        stateDirectoryFd_, ".lock",
        O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW,
        privateFileMode
    );
    if (leaseFd_ < 0) {
        return failAndClose(failure(
            QStringLiteral("store.lease-unavailable"),
            QStringLiteral("Cannot safely open the compositor lease: %1")
                .arg(QString::fromLocal8Bit(std::strerror(errno)))
        ));
    }
    struct stat leaseInfo {};
    if (::fstat(leaseFd_, &leaseInfo) != 0
        || !S_ISREG(leaseInfo.st_mode) || leaseInfo.st_nlink != 1
        || leaseInfo.st_uid != ::geteuid()
        || (leaseInfo.st_mode & 0777) != privateFileMode) {
        return failAndClose(failure(
            QStringLiteral("store.unsafe-lease"),
            QStringLiteral("The compositor lease is not a private regular file")
        ));
    }
    if (::flock(leaseFd_, LOCK_EX | LOCK_NB) != 0) {
        return failAndClose(failure(
            errno == EWOULDBLOCK
                ? QStringLiteral("store.busy")
                : QStringLiteral("store.lease-unavailable"),
            errno == EWOULDBLOCK
                ? QStringLiteral("Another compositord instance owns the store")
                : QStringLiteral("Cannot acquire the compositor lease: %1")
                      .arg(QString::fromLocal8Bit(std::strerror(errno)))
        ));
    }
    // The named file proves ownership and mode, while the retained directory
    // inode prevents unlinking/replacing `.lock` from manufacturing a second
    // lease winner inside the same state root.
    if (::flock(stateDirectoryFd_, LOCK_EX | LOCK_NB) != 0) {
        return failAndClose(failure(
            errno == EWOULDBLOCK
                ? QStringLiteral("store.busy")
                : QStringLiteral("store.lease-unavailable"),
            errno == EWOULDBLOCK
                ? QStringLiteral("Another compositord instance owns the store directory")
                : QStringLiteral("Cannot acquire the compositor directory lease: %1")
                      .arg(QString::fromLocal8Bit(std::strerror(errno)))
        ));
    }
    struct stat leasePathInfo {};
    if (::fstatat(stateDirectoryFd_, ".lock", &leasePathInfo,
                  AT_SYMLINK_NOFOLLOW) != 0
        || leasePathInfo.st_dev != leaseInfo.st_dev
        || leasePathInfo.st_ino != leaseInfo.st_ino
        || leasePathInfo.st_mode != leaseInfo.st_mode
        || leasePathInfo.st_uid != leaseInfo.st_uid
        || leasePathInfo.st_nlink != leaseInfo.st_nlink) {
        return failAndClose(failure(
            QStringLiteral("store.lease-path-changed"),
            QStringLiteral("The locked compositor lease is no longer named by .lock")
        ));
    }
    if (!retryFsync(leaseFd_) || !retryFsync(stateDirectoryFd_)
        || !leaseStillNamed()) {
        return failAndClose(failure(
            QStringLiteral("store.lease-path-changed"),
            QStringLiteral("The compositor lease or canonical state root is not durably anchored")
        ));
    }

    configDirectoryFd_ = openDirectoryTree(
        paths_.configRoot, true, false, error, paths_.previouslyPresent
    );
    if (configDirectoryFd_ < 0) {
        return failAndClose(failure(QStringLiteral("store.unsafe-config-root"), error));
    }
    managedDirectoryFd_ = openDirectoryTree(
        paths_.managedConfigRoot, true, true, error, paths_.previouslyPresent
    );
    if (managedDirectoryFd_ < 0) {
        return failAndClose(failure(QStringLiteral("store.unsafe-managed-root"), error));
    }
    if (!managedDirectoryStillNamed()) {
        return failAndClose(failure(
            QStringLiteral("store.unsafe-managed-root"),
            QStringLiteral("Directory %1 changed while opening.").arg(paths_.managedConfigRoot)
        ));
    }
    return {.success = true};
}

bool PersistentStore::managedDirectoryStillNamed() const
{
    if (configDirectoryFd_ < 0 || managedDirectoryFd_ < 0) return false;
    struct stat configOpened {};
    struct stat managedOpened {};
    struct stat named {};
    if (::fstat(configDirectoryFd_, &configOpened) != 0
        || ::fstat(managedDirectoryFd_, &managedOpened) != 0
        || ::fstatat(configDirectoryFd_, "hyprshelld", &named,
                     AT_SYMLINK_NOFOLLOW) != 0
        || !S_ISDIR(managedOpened.st_mode) || !S_ISDIR(named.st_mode)
        || managedOpened.st_dev != named.st_dev
        || managedOpened.st_ino != named.st_ino
        || managedOpened.st_mode != named.st_mode
        || managedOpened.st_uid != named.st_uid
        || managedOpened.st_uid != ::geteuid()
        || (managedOpened.st_mode & 07777) != privateDirectoryMode) {
        return false;
    }

    QString error;
    const auto canonicalConfig = openDirectoryTree(
        paths_.configRoot, false, false, error
    );
    if (canonicalConfig < 0) return false;
    struct stat canonicalConfigInfo {};
    const auto configMatches = ::fstat(
        canonicalConfig, &canonicalConfigInfo
    ) == 0
        && configOpened.st_dev == canonicalConfigInfo.st_dev
        && configOpened.st_ino == canonicalConfigInfo.st_ino
        && configOpened.st_mode == canonicalConfigInfo.st_mode
        && configOpened.st_uid == canonicalConfigInfo.st_uid;
    ::close(canonicalConfig);
    if (!configMatches) return false;

    const auto canonicalManaged = openDirectoryTree(
        paths_.managedConfigRoot, false, true, error
    );
    if (canonicalManaged < 0) return false;
    struct stat canonicalManagedInfo {};
    const auto managedMatches = ::fstat(
        canonicalManaged, &canonicalManagedInfo
    ) == 0
        && managedOpened.st_dev == canonicalManagedInfo.st_dev
        && managedOpened.st_ino == canonicalManagedInfo.st_ino
        && managedOpened.st_mode == canonicalManagedInfo.st_mode
        && managedOpened.st_uid == canonicalManagedInfo.st_uid;
    ::close(canonicalManaged);
    return managedMatches;
}

bool PersistentStore::rootsStillNamed() const
{
    return leaseStillNamed() && managedDirectoryStillNamed();
}

const char *PersistentStore::fileName(const StoreFile file) const
{
    switch (file) {
    case StoreFile::Desired: return "desired.json";
    case StoreFile::LastGood: return "last-good.json";
    case StoreFile::Activation: return "activation.json";
    case StoreFile::Pending: return "pending.json";
    case StoreFile::PreviousDesired: return "previous-desired.json";
    case StoreFile::PreviousLastGood: return "previous-last-good.json";
    case StoreFile::PreviousActivation: return "previous-activation.json";
    case StoreFile::Resolution: return "resolution.pending";
    case StoreFile::NextLogin: return "next-login.json";
    case StoreFile::CloseShortcutAttempt: return "close-shortcut.pending";
    case StoreFile::CloseShortcutProfile: return "close-shortcut.checked";
    }
    return "";
}

bool PersistentStore::leaseStillNamed() const
{
    if (leaseFd_ < 0 || stateParentDirectoryFd_ < 0
        || stateDirectoryFd_ < 0 || stateRootName_.isEmpty()) return false;
    struct stat stateOpened {};
    struct stat stateNamed {};
    if (::fstat(stateDirectoryFd_, &stateOpened) != 0
        || ::fstatat(
               stateParentDirectoryFd_, stateRootName_.constData(),
               &stateNamed, AT_SYMLINK_NOFOLLOW
           ) != 0
        || !S_ISDIR(stateOpened.st_mode) || !S_ISDIR(stateNamed.st_mode)
        || stateOpened.st_dev != stateNamed.st_dev
        || stateOpened.st_ino != stateNamed.st_ino
        || stateOpened.st_mode != stateNamed.st_mode
        || stateOpened.st_uid != stateNamed.st_uid
        || stateOpened.st_uid != ::geteuid()
        || (stateOpened.st_mode & 07777) != privateDirectoryMode) {
        return false;
    }
    QString canonicalError;
    const auto canonical = openDirectoryTree(
        paths_.stateRoot, false, true, canonicalError
    );
    if (canonical < 0) return false;
    struct stat canonicalState {};
    const auto canonicalMatches = ::fstat(canonical, &canonicalState) == 0
        && canonicalState.st_dev == stateOpened.st_dev
        && canonicalState.st_ino == stateOpened.st_ino
        && canonicalState.st_mode == stateOpened.st_mode
        && canonicalState.st_uid == stateOpened.st_uid;
    ::close(canonical);
    if (!canonicalMatches) return false;
    struct stat opened {};
    struct stat named {};
    return ::fstat(leaseFd_, &opened) == 0
        && ::fstatat(stateDirectoryFd_, ".lock", &named,
                     AT_SYMLINK_NOFOLLOW) == 0
        && S_ISREG(opened.st_mode) && S_ISREG(named.st_mode)
        && opened.st_dev == named.st_dev && opened.st_ino == named.st_ino
        && opened.st_mode == named.st_mode && opened.st_uid == named.st_uid
        && opened.st_nlink == named.st_nlink && opened.st_nlink == 1
        && opened.st_uid == ::geteuid()
        && (opened.st_mode & 0777) == privateFileMode;
}

StoreReadResult PersistentStore::read(const StoreFile file) const
{
    if (!initialized() || !leaseStillNamed()) {
        return {
            .status = StoreReadStatus::Unreadable,
            .errorCode = QStringLiteral("store.uninitialized"),
            .errorMessage = QStringLiteral("The compositor store lease is unavailable or no longer named"),
        };
    }
    const auto descriptor = ::openat(
        stateDirectoryFd_, fileName(file),
        O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK
    );
    if (descriptor < 0) {
        if (errno == ENOENT) return {};
        return {
            .status = errno == ELOOP ? StoreReadStatus::Unsafe
                                     : StoreReadStatus::Unreadable,
            .errorCode = errno == ELOOP
                ? QStringLiteral("store.unsafe-file")
                : QStringLiteral("store.read-failed"),
            .errorMessage = QStringLiteral("Cannot safely read %1: %2")
                .arg(QString::fromLatin1(fileName(file)),
                     QString::fromLocal8Bit(std::strerror(errno))),
        };
    }
    struct stat before {};
    if (::fstat(descriptor, &before) != 0 || !S_ISREG(before.st_mode)
        || before.st_nlink != 1 || before.st_uid != ::geteuid()
        || (before.st_mode & 0777) != privateFileMode) {
        ::close(descriptor);
        return {
            .status = StoreReadStatus::Unsafe,
            .errorCode = QStringLiteral("store.unsafe-file"),
            .errorMessage = QStringLiteral("A persistent compositor file is not private and regular"),
        };
    }
    const qsizetype maximum = file == StoreFile::Pending
        ? 2 * Hyprland::maximumDesiredStateBytes + 64 * 1024
        : file == StoreFile::NextLogin
        ? Hyprland::maximumDesiredStateBytes + 64 * 1024
        : file == StoreFile::Desired
        || file == StoreFile::LastGood
        ? Hyprland::maximumDesiredStateBytes : maximumMetadataBytes;
    if (before.st_size < 0 || before.st_size > maximum) {
        ::close(descriptor);
        return {
            .status = StoreReadStatus::Oversized,
            .errorCode = QStringLiteral("store.file-oversized"),
            .errorMessage = QStringLiteral("A persistent compositor file exceeds its size limit"),
        };
    }
    QByteArray bytes;
    bytes.reserve(static_cast<qsizetype>(before.st_size));
    std::array<char, 64 * 1024> buffer{};
    while (true) {
        const auto count = ::read(descriptor, buffer.data(), buffer.size());
        if (count == 0) break;
        if (count < 0) {
            if (errno == EINTR) continue;
            ::close(descriptor);
            return {
                .status = StoreReadStatus::Unreadable,
                .errorCode = QStringLiteral("store.read-failed"),
                .errorMessage = QStringLiteral("Cannot read a persistent compositor file"),
            };
        }
        if (bytes.size() > maximum - count) {
            ::close(descriptor);
            return {
                .status = StoreReadStatus::Oversized,
                .errorCode = QStringLiteral("store.file-oversized"),
                .errorMessage = QStringLiteral("A persistent compositor file exceeds its size limit"),
            };
        }
        bytes.append(buffer.data(), count);
    }
    struct stat after {};
    struct stat named {};
    const auto stable = ::fstat(descriptor, &after) == 0
        && sameSnapshot(before, after)
        && ::fstatat(stateDirectoryFd_, fileName(file), &named,
                     AT_SYMLINK_NOFOLLOW) == 0
        && named.st_dev == after.st_dev && named.st_ino == after.st_ino
        && named.st_mode == after.st_mode && named.st_uid == after.st_uid
        && named.st_nlink == after.st_nlink
        && bytes.size() == after.st_size;
    ::close(descriptor);
    if (!stable) {
        return {
            .status = StoreReadStatus::Unsafe,
            .errorCode = QStringLiteral("store.file-changed"),
            .errorMessage = QStringLiteral("A persistent compositor file changed while being read"),
        };
    }
    return {.status = StoreReadStatus::Present, .bytes = std::move(bytes)};
}

StoreOperationResult PersistentStore::write(
    const StoreFile file,
    const QByteArrayView bytes
)
{
    if (!initialized() || !leaseStillNamed()) {
        return failure(QStringLiteral("store.uninitialized"),
                       QStringLiteral("The compositor store lease is unavailable or no longer named"));
    }
    const qsizetype maximum = file == StoreFile::Pending
        ? 2 * Hyprland::maximumDesiredStateBytes + 64 * 1024
        : file == StoreFile::NextLogin
        ? Hyprland::maximumDesiredStateBytes + 64 * 1024
        : file == StoreFile::Desired
        || file == StoreFile::LastGood
        ? Hyprland::maximumDesiredStateBytes : maximumMetadataBytes;
    if (bytes.isEmpty() || bytes.size() > maximum) {
        return failure(QStringLiteral("store.invalid-write"),
                       QStringLiteral("The persistent payload is empty or oversized"));
    }
    struct stat existing {};
    if (::fstatat(stateDirectoryFd_, fileName(file), &existing,
                  AT_SYMLINK_NOFOLLOW) == 0) {
        if (!S_ISREG(existing.st_mode) || existing.st_nlink != 1
            || existing.st_uid != ::geteuid()
            || (existing.st_mode & 0777) != privateFileMode) {
            return failure(QStringLiteral("store.unsafe-target"),
                           QStringLiteral("Refusing to replace an unsafe persistent target"));
        }
    } else if (errno != ENOENT) {
        return failure(QStringLiteral("store.target-probe-failed"),
                       QStringLiteral("Cannot inspect the persistent target"));
    }

    QByteArray temporary;
    int descriptor = -1;
    for (int attempt = 0; attempt < 32 && descriptor < 0; ++attempt) {
        temporary = QByteArrayLiteral(".tmp-")
            + QByteArray::number(static_cast<qulonglong>(::getpid())) + '-'
            + QByteArray::number(temporaryCounter.fetch_add(1));
        descriptor = ::openat(
            stateDirectoryFd_, temporary.constData(),
            O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
            privateFileMode
        );
        if (descriptor < 0 && errno != EEXIST) break;
    }
    if (descriptor < 0) {
        return failure(QStringLiteral("store.temp-create-failed"),
                       QStringLiteral("Cannot create a private temporary persistent file"));
    }
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        const auto count = ::write(
            descriptor, bytes.data() + offset,
            static_cast<size_t>(bytes.size() - offset)
        );
        if (count < 0) {
            if (errno == EINTR) continue;
            break;
        }
        offset += count;
    }
    const auto savedWriteError = errno;
    const auto written = offset == bytes.size()
        && ::fchmod(descriptor, privateFileMode) == 0
        && retryFsync(descriptor);
    ::close(descriptor);
    if (!written) {
        if (::unlinkat(stateDirectoryFd_, temporary.constData(), 0) == 0) {
            (void)retryFsync(stateDirectoryFd_);
        }
        return failure(QStringLiteral("store.write-failed"),
                       QStringLiteral("Cannot durably write persistent data: %1")
                           .arg(QString::fromLocal8Bit(std::strerror(savedWriteError))));
    }
    if (paths_.faultHook
        && paths_.faultHook(StoreFaultPoint::BeforePublishRename, file)) {
        if (::unlinkat(stateDirectoryFd_, temporary.constData(), 0) == 0) {
            (void)retryFsync(stateDirectoryFd_);
        }
        return failure(
            QStringLiteral("store.injected-pre-publish-failure"),
            QStringLiteral("Injected failure before persistent publication")
        );
    }
    if (::renameat(stateDirectoryFd_, temporary.constData(),
                   stateDirectoryFd_, fileName(file)) != 0) {
        ::unlinkat(stateDirectoryFd_, temporary.constData(), 0);
        return failure(QStringLiteral("store.rename-failed"),
                       QStringLiteral("Cannot publish persistent data atomically"));
    }
    const auto injectedPostRename = paths_.faultHook
        && paths_.faultHook(
            StoreFaultPoint::AfterPublishRenameBeforeDirectorySync, file
        );
    if (injectedPostRename || !retryFsync(stateDirectoryFd_)) {
        return {
            .success = false,
            .committedButNotDurable = true,
            .errorCode = QStringLiteral("store.directory-sync-failed"),
            .errorMessage = QStringLiteral("Persistent data was published, but its directory sync failed"),
        };
    }
    return {.success = true};
}

StoreOperationResult PersistentStore::remove(const StoreFile file)
{
    if (!initialized() || !leaseStillNamed()) {
        return failure(QStringLiteral("store.uninitialized"),
                       QStringLiteral("The compositor store lease is unavailable or no longer named"));
    }
    struct stat existing {};
    if (::fstatat(stateDirectoryFd_, fileName(file), &existing,
                  AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno == ENOENT) return {.success = true};
        return failure(QStringLiteral("store.target-probe-failed"),
                       QStringLiteral("Cannot inspect the persistent target"));
    }
    if (!S_ISREG(existing.st_mode) || existing.st_nlink != 1
        || existing.st_uid != ::geteuid()
        || (existing.st_mode & 0777) != privateFileMode) {
        return failure(QStringLiteral("store.unsafe-target"),
                       QStringLiteral("Refusing to remove an unsafe persistent target"));
    }
    if (::unlinkat(stateDirectoryFd_, fileName(file), 0) != 0) {
        return failure(QStringLiteral("store.remove-failed"),
                       QStringLiteral("Cannot remove persistent transaction state"));
    }
    return syncRemoval(file);
}

StoreOperationResult PersistentStore::closeDisplayPreview(
    const QByteArrayView preparedJournal,
    const bool alreadyUnlinked
)
{
    constexpr auto file = StoreFile::Pending;
    const auto journal = read(file);
    // Unlike ordinary idempotent removal, absence is proof only after
    // this process unlinked the exact prepared transaction under its lease.
    if (alreadyUnlinked ? journal.status != StoreReadStatus::Missing
                        : !journal.present() || journal.bytes != preparedJournal) {
        return failure(QStringLiteral("store.unexpected-journal"),
                       QStringLiteral("The display preview journal changed"));
    }
    if (!alreadyUnlinked && ::unlinkat(stateDirectoryFd_, fileName(file), 0) != 0) {
        return failure(QStringLiteral("store.remove-failed"),
                       QStringLiteral("Cannot remove the display preview journal"));
    }
    const auto synced = syncRemoval(file);
    if (synced.success && read(file).status != StoreReadStatus::Missing) {
        return {
            .success = false,
            .committedButNotDurable = true,
            .errorCode = QStringLiteral("store.unexpected-journal"),
            .errorMessage = QStringLiteral("Cannot verify display journal removal"),
        };
    }
    return synced;
}

StoreOperationResult PersistentStore::syncRemoval(const StoreFile file)
{
    const auto injectedPostRemove = paths_.faultHook
        && paths_.faultHook(
            StoreFaultPoint::AfterRemoveBeforeDirectorySync, file
        );
    if (injectedPostRemove || !retryFsync(stateDirectoryFd_)) {
        return {
            .success = false,
            .committedButNotDurable = true,
            .errorCode = QStringLiteral("store.directory-sync-failed"),
            .errorMessage = QStringLiteral("Persistent data was removed, but its directory sync failed"),
        };
    }
    return {.success = true};
}

} // namespace HyprShelld::Compositor
