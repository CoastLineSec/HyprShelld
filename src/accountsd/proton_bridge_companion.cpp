#include "proton_bridge_companion.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>

#include <cerrno>
#include <csignal>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace HyprShelld::Accounts {
namespace {

constexpr int qualificationTimeoutMs = 2000;
constexpr qsizetype maximumStandardOutput = 256;
constexpr qsizetype maximumStandardError = 4096;

bool numericVersion(const QString &version)
{
    const auto parts = version.split(QLatin1Char('.'));
    if (parts.size() != 3)
        return false;
    for (const auto &part : parts) {
        if (part.isEmpty() || (part.size() > 1 && part.startsWith(QLatin1Char('0'))))
            return false;
        for (const auto character : part) {
            if (!character.isDigit())
                return false;
        }
    }
    return true;
}

bool supportedVersion(const QString &version)
{
    return version == QStringLiteral("3.26.0") || version == QStringLiteral("3.27.0");
}

bool safeOwner(uid_t owner, uid_t expectedOwnerUid)
{
    struct stat rootStatus{};
    return lstat("/", &rootStatus) == 0 && (owner == rootStatus.st_uid || owner == expectedOwnerUid);
}

bool safeParentChain(const QString &path, uid_t expectedOwnerUid)
{
    struct stat rootStatus{};
    if (lstat("/", &rootStatus) != 0)
        return false;
    const auto ownerIsSafe = [expectedOwnerUid, systemUid = rootStatus.st_uid](uid_t owner) {
        return owner == systemUid || owner == expectedOwnerUid;
    };
    auto parent = QFileInfo(path).absolutePath();
    while (true) {
        const auto encodedParent = QFile::encodeName(parent);
        struct stat status{};
        if (lstat(encodedParent.constData(), &status) != 0 || !S_ISDIR(status.st_mode)
            || (status.st_mode & (S_IWGRP | S_IWOTH)) != 0 || !ownerIsSafe(status.st_uid))
            return false;
        if (parent == QStringLiteral("/"))
            return true;
        const auto next = QFileInfo(parent).absolutePath();
        if (next == parent)
            return false;
        parent = next;
    }
}

} // namespace

struct ProtonBridgeCompanion::ExecutableIdentity final {
    dev_t device = 0;
    ino_t inode = 0;
    uid_t owner = 0;
    mode_t mode = 0;
    off_t size = 0;
    timespec modified{};
    timespec changed{};
};

ProtonBridgeCompanion::ProtonBridgeCompanion(QString executablePath, QObject *parent)
    : QObject(parent), executablePath_(executablePath.isEmpty() ? QStringLiteral("/usr/lib/protonmail/bridge/bridge")
                                                                : std::move(executablePath)),
      process_(new QProcess(this)), timer_(new QTimer(this))
{
    qRegisterMetaType<ProtonBridgeCompanionError>();
    qRegisterMetaType<ProtonBridgeCompanionResult>();

    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, [this] {
        if (!busy_)
            return;
        pendingError_ = ProtonBridgeCompanionError::TimedOut;
        terminateProcess();
        if (process_->state() == QProcess::NotRunning)
            complete(pendingError_);
    });
    connect(process_, &QProcess::readyReadStandardOutput, this, &ProtonBridgeCompanion::appendStandardOutput);
    connect(process_, &QProcess::readyReadStandardError, this, &ProtonBridgeCompanion::appendStandardError);
    connect(process_, &QProcess::started, this, [this] {
        if (busy_)
            processGroupId_ = process_->processId();
    });
    connect(process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (!busy_)
            return;
        if (error == QProcess::FailedToStart) {
            complete(ProtonBridgeCompanionError::FailedToStart);
            return;
        }
        if (pendingError_ == ProtonBridgeCompanionError::None)
            pendingError_ = ProtonBridgeCompanionError::FailedToStart;
        if (process_->state() != QProcess::NotRunning)
            terminateProcess();
    });
    connect(process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
                processFinished(exitCode, static_cast<int>(exitStatus));
            });
}

ProtonBridgeCompanion::~ProtonBridgeCompanion()
{
    disconnect(process_, nullptr, this, nullptr);
    terminateProcess(true);
}

bool ProtonBridgeCompanion::available() const
{
    if (executablePath_.isEmpty() || !QFileInfo(executablePath_).isAbsolute()
        || QDir::cleanPath(executablePath_) != executablePath_)
        return false;

    const auto encodedPath = QFile::encodeName(executablePath_);
    struct stat status{};
    if (lstat(encodedPath.constData(), &status) != 0)
        return false;
    return !S_ISLNK(status.st_mode) && S_ISREG(status.st_mode)
           && QFileInfo(executablePath_).canonicalFilePath() == executablePath_
           && (status.st_mode & (S_IWGRP | S_IWOTH)) == 0 && safeOwner(status.st_uid, geteuid())
           && access(encodedPath.constData(), X_OK) == 0 && safeParentChain(executablePath_, geteuid());
}

QString ProtonBridgeCompanion::qualifiedVersion() const { return qualifiedVersion_; }

bool ProtonBridgeCompanion::busy() const { return busy_; }

void ProtonBridgeCompanion::qualify(uint expectedOwnerUid)
{
    if (busy_) {
        emit qualificationFinished({ProtonBridgeCompanionError::Busy});
        return;
    }

    busy_ = true;
    expectedOwnerUid_ = expectedOwnerUid;
    qualifiedVersion_.clear();
    standardOutput_.clear();
    standardError_.clear();
    pendingError_ = ProtonBridgeCompanionError::None;
    executableIdentity_.reset();
    processGroupId_ = 0;

    if (expectedOwnerUid_ != static_cast<uint>(geteuid())) {
        complete(ProtonBridgeCompanionError::SessionOwnerMismatch);
        return;
    }
    const auto inspection = inspectExecutable();
    if (inspection != ProtonBridgeCompanionError::None) {
        complete(inspection);
        return;
    }

    QProcessEnvironment environment;
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
    process_->setProcessEnvironment(environment);
    process_->setWorkingDirectory(QStringLiteral("/"));
    process_->setProcessChannelMode(QProcess::SeparateChannels);
    process_->setStandardInputFile(QProcess::nullDevice());
    process_->setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parentPid = ::getpid();
    process_->setChildProcessModifier([process = process_, parentPid] {
        if (::setpgid(0, 0) != 0 || ::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid)
            process->failChildProcessModifier("proton bridge companion lifetime");
    });
    process_->setProgram(executablePath_);
    process_->setArguments({QStringLiteral("--version")});
    timer_->start(qualificationTimeoutMs);
    process_->start(QIODevice::ReadOnly);
}

void ProtonBridgeCompanion::cancel()
{
    if (!busy_)
        return;
    pendingError_ = ProtonBridgeCompanionError::Cancelled;
    timer_->stop();
    terminateProcess();
    if (process_->state() == QProcess::NotRunning)
        complete(pendingError_);
}

void ProtonBridgeCompanion::appendStandardOutput()
{
    const auto bytes = process_->readAllStandardOutput();
    if (standardOutput_.size() + bytes.size() > maximumStandardOutput) {
        pendingError_ = ProtonBridgeCompanionError::MalformedVersion;
        terminateProcess();
        return;
    }
    standardOutput_.append(bytes);
}

void ProtonBridgeCompanion::appendStandardError()
{
    const auto bytes = process_->readAllStandardError();
    if (standardError_.size() + bytes.size() > maximumStandardError) {
        pendingError_ = ProtonBridgeCompanionError::MalformedVersion;
        terminateProcess();
        return;
    }
    standardError_.append(bytes);
}

void ProtonBridgeCompanion::processFinished(int exitCode, int exitStatus)
{
    if (!busy_)
        return;
    appendStandardOutput();
    appendStandardError();
    timer_->stop();

    if (pendingError_ != ProtonBridgeCompanionError::None) {
        complete(pendingError_);
        return;
    }
    if (exitStatus != static_cast<int>(QProcess::NormalExit) || exitCode != 0) {
        complete(ProtonBridgeCompanionError::FailedToStart);
        return;
    }
    if (!executableUnchanged()) {
        complete(ProtonBridgeCompanionError::UnsafeExecutable);
        return;
    }
    if (!standardError_.isEmpty() || !standardOutput_.startsWith("Proton Mail Bridge ")
        || !standardOutput_.endsWith('\n') || standardOutput_.count('\n') != 1 || standardOutput_.contains('\r')) {
        complete(ProtonBridgeCompanionError::MalformedVersion);
        return;
    }

    constexpr qsizetype prefixSize = sizeof("Proton Mail Bridge ") - 1;
    const auto version = QString::fromLatin1(standardOutput_.mid(prefixSize, standardOutput_.size() - prefixSize - 1));
    if (!numericVersion(version)) {
        complete(ProtonBridgeCompanionError::MalformedVersion);
        return;
    }
    if (!supportedVersion(version)) {
        complete(ProtonBridgeCompanionError::UnsupportedVersion);
        return;
    }
    complete(ProtonBridgeCompanionError::None, version);
}

void ProtonBridgeCompanion::terminateProcess(bool waitForExit)
{
    const auto processGroupId = std::exchange(processGroupId_, 0);
    if (processGroupId > 1)
        ::kill(-pid_t(processGroupId), SIGKILL);
    if (process_->state() != QProcess::NotRunning)
        process_->kill();
    if (waitForExit && process_->state() != QProcess::NotRunning)
        process_->waitForFinished(1000);
}

void ProtonBridgeCompanion::complete(ProtonBridgeCompanionError error, const QString &version)
{
    if (!busy_)
        return;
    timer_->stop();
    // The direct probe may have exited after leaving helpers in its process
    // group.  End that complete invocation tree before accepting its output.
    terminateProcess();
    busy_ = false;
    pendingError_ = ProtonBridgeCompanionError::None;
    executableIdentity_.reset();

    ProtonBridgeCompanionResult result;
    result.error = error;
    if (error == ProtonBridgeCompanionError::None) {
        qualifiedVersion_ = version;
        result.version = version;
        result.sessionOwnerUid = expectedOwnerUid_;
        result.sessionSlot = QStringLiteral("default");
        result.displayName = QStringLiteral("Proton Mail Bridge");
    } else {
        qualifiedVersion_.clear();
    }
    emit qualificationFinished(result);
}

ProtonBridgeCompanionError ProtonBridgeCompanion::inspectExecutable()
{
    if (executablePath_.isEmpty() || !QFileInfo(executablePath_).isAbsolute()
        || QDir::cleanPath(executablePath_) != executablePath_)
        return ProtonBridgeCompanionError::UnsafeExecutable;

    const auto encodedPath = QFile::encodeName(executablePath_);
    struct stat status{};
    if (lstat(encodedPath.constData(), &status) != 0) {
        return errno == ENOENT || errno == ENOTDIR ? ProtonBridgeCompanionError::NotInstalled
                                                   : ProtonBridgeCompanionError::UnsafeExecutable;
    }

    const QFileInfo info(executablePath_);
    if (S_ISLNK(status.st_mode) || !S_ISREG(status.st_mode) || info.canonicalFilePath() != executablePath_
        || (status.st_mode & (S_IWGRP | S_IWOTH)) != 0 || !safeOwner(status.st_uid, expectedOwnerUid_)
        || access(encodedPath.constData(), X_OK) != 0 || !safeParentChain(executablePath_, expectedOwnerUid_))
        return ProtonBridgeCompanionError::UnsafeExecutable;

    auto identity = std::make_unique<ExecutableIdentity>();
    identity->device = status.st_dev;
    identity->inode = status.st_ino;
    identity->owner = status.st_uid;
    identity->mode = status.st_mode;
    identity->size = status.st_size;
    identity->modified = status.st_mtim;
    identity->changed = status.st_ctim;
    executableIdentity_ = std::move(identity);
    return ProtonBridgeCompanionError::None;
}

bool ProtonBridgeCompanion::executableUnchanged() const
{
    if (!executableIdentity_)
        return false;
    const auto encodedPath = QFile::encodeName(executablePath_);
    struct stat status{};
    if (lstat(encodedPath.constData(), &status) != 0 || S_ISLNK(status.st_mode) || !S_ISREG(status.st_mode)
        || QFileInfo(executablePath_).canonicalFilePath() != executablePath_
        || !safeParentChain(executablePath_, expectedOwnerUid_))
        return false;
    return status.st_dev == executableIdentity_->device && status.st_ino == executableIdentity_->inode
           && status.st_uid == executableIdentity_->owner && status.st_mode == executableIdentity_->mode
           && status.st_size == executableIdentity_->size
           && status.st_mtim.tv_sec == executableIdentity_->modified.tv_sec
           && status.st_mtim.tv_nsec == executableIdentity_->modified.tv_nsec
           && status.st_ctim.tv_sec == executableIdentity_->changed.tv_sec
           && status.st_ctim.tv_nsec == executableIdentity_->changed.tv_nsec;
}

} // namespace HyprShelld::Accounts
