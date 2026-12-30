#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QDir>
#include <QSet>
#include <QString>

#include <functional>

namespace HyprShelld::Compositor {

enum class StoreFile {
    Desired,
    LastGood,
    Activation,
    Pending,
    PreviousDesired,
    PreviousLastGood,
    PreviousActivation,
    Resolution,
    NextLogin,
    CloseShortcutAttempt,
    CloseShortcutProfile,
};

enum class StoreFaultPoint {
    BeforePublishRename,
    AfterPublishRenameBeforeDirectorySync,
    AfterRemoveBeforeDirectorySync,
};

struct StorePaths final {
    QString stateRoot;
    QString configRoot;
    QString managedConfigRoot;
    // Null in production. Focused tests use this narrow seam to distinguish
    // pre-namespace failures from post-rename/unlink durability uncertainty.
    std::function<bool(StoreFaultPoint, StoreFile)> faultHook;

    // Process-local only. Never recreate a path seen before a failed start.
    QSet<QString> previouslyPresent;

    [[nodiscard]] static StorePaths standard();

    [[nodiscard]] QString desiredPath() const { return QDir(stateRoot).filePath(QStringLiteral("desired.json")); }
    [[nodiscard]] QString lastGoodPath() const { return QDir(stateRoot).filePath(QStringLiteral("last-good.json")); }
    [[nodiscard]] QString activationPath() const { return QDir(stateRoot).filePath(QStringLiteral("activation.json")); }
    [[nodiscard]] QString pendingPath() const { return QDir(stateRoot).filePath(QStringLiteral("pending.json")); }
    [[nodiscard]] QString lockPath() const;
    [[nodiscard]] QString userCustomPath() const { return QDir(configRoot).filePath(QStringLiteral("user-custom.lua")); }
    [[nodiscard]] QString stableEntrypointPath() const { return QDir(configRoot).filePath(QStringLiteral("hyprland.lua")); }
    [[nodiscard]] QString generationsPath() const { return QDir(managedConfigRoot).filePath(QStringLiteral("generations")); }
    [[nodiscard]] QString ownershipPath() const
    {
        return QDir(managedConfigRoot).filePath(QStringLiteral("entrypoint-ownership.json"));
    }
    [[nodiscard]] QString nextLoginPath() const
    {
        return QDir(stateRoot).filePath(QStringLiteral("next-login.json"));
    }
};

enum class StoreReadStatus {
    Missing,
    Present,
    Unsafe,
    Unreadable,
    Oversized,
};

struct StoreReadResult final {
    StoreReadStatus status = StoreReadStatus::Missing;
    QByteArray bytes;
    QString errorCode;
    QString errorMessage;

    [[nodiscard]] bool present() const
    {
        return status == StoreReadStatus::Present;
    }
};

struct StoreOperationResult final {
    bool success = false;
    // The namespace mutation happened, but syncing its parent directory
    // failed. Callers must treat their in-memory view as unavailable and must
    // not retry a non-idempotent transition in the current process.
    bool committedButNotDurable = false;
    QString errorCode;
    QString errorMessage;
};

// Descriptor-anchored durable storage. initialize() is deliberately separate
// from construction so compositord can acquire its public D-Bus name first.
class PersistentStore final {
public:
    explicit PersistentStore(StorePaths paths);
    ~PersistentStore();

    PersistentStore(const PersistentStore &) = delete;
    PersistentStore &operator=(const PersistentStore &) = delete;
    PersistentStore(PersistentStore &&) = delete;
    PersistentStore &operator=(PersistentStore &&) = delete;

    [[nodiscard]] StoreOperationResult initialize();
    void shutdown() noexcept;
    [[nodiscard]] StoreReadResult read(StoreFile file) const;
    [[nodiscard]] StoreOperationResult write(
        StoreFile file,
        QByteArrayView bytes
    );
    [[nodiscard]] StoreOperationResult remove(StoreFile file);
    [[nodiscard]] StoreOperationResult closeDisplayPreview(
        QByteArrayView preparedJournal, bool alreadyUnlinked
    );

    [[nodiscard]] bool initialized() const { return leaseFd_ >= 0; }
    [[nodiscard]] const StorePaths &paths() const { return paths_; }
    [[nodiscard]] int stateDirectoryFd() const { return stateDirectoryFd_; }
    [[nodiscard]] int configDirectoryFd() const { return configDirectoryFd_; }
    [[nodiscard]] int managedDirectoryFd() const { return managedDirectoryFd_; }
    [[nodiscard]] bool managedDirectoryStillNamed() const;
    [[nodiscard]] bool rootsStillNamed() const;

private:
    [[nodiscard]] const char *fileName(StoreFile file) const;
    [[nodiscard]] bool leaseStillNamed() const;
    [[nodiscard]] StoreOperationResult syncRemoval(StoreFile file);

    StorePaths paths_;
    QByteArray stateRootName_;
    int stateParentDirectoryFd_ = -1;
    int stateDirectoryFd_ = -1;
    int configDirectoryFd_ = -1;
    int managedDirectoryFd_ = -1;
    int leaseFd_ = -1;
};

} // namespace HyprShelld::Compositor
