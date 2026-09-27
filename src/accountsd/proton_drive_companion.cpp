#include "proton_drive_companion.h"

#include "component/strict_json.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

#include <algorithm>
#include <csignal>
#include <utility>

#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr auto supportedVersion = "0.8.0";
constexpr auto sessionSlot = "auth-session";
constexpr auto rootPath = "/my-files";

[[nodiscard]] bool pathTextIsSafe(const QString &path)
{
    if (path.isEmpty() || !path.startsWith(u'/') || path.size() > 4096 || QDir::cleanPath(path) != path
        || QString::fromUtf8(path.toUtf8()) != path)
        return false;
    for (const auto character : path) {
        if (character.isNull() || character.category() == QChar::Other_Control
            || character.category() == QChar::Separator_Line || character.category() == QChar::Separator_Paragraph)
            return false;
    }
    return true;
}

[[nodiscard]] bool sameTimespec(const timespec &left, const timespec &right)
{
    return left.tv_sec == right.tv_sec && left.tv_nsec == right.tv_nsec;
}

[[nodiscard]] QProcessEnvironment companionEnvironment()
{
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto &name : environment.keys()) {
        if (name.startsWith(QStringLiteral("PROTON_DRIVE_")) || name.startsWith(QStringLiteral("DYLD_"))
            || name.startsWith(QStringLiteral("NODE_")) || name.startsWith(QStringLiteral("BUN_")))
            environment.remove(name);
    }
    for (const auto *name : {"LD_PRELOAD", "LD_LIBRARY_PATH", "LD_AUDIT", "SSLKEYLOGFILE", "SSL_CERT_FILE",
                             "SSL_CERT_DIR", "OPENSSL_CONF", "OPENSSL_MODULES"})
        environment.remove(QString::fromLatin1(name));
    environment.insert(QStringLiteral("PROTON_DRIVE_CREDENTIALS_STORE"), QStringLiteral("keychain"));
    environment.insert(QStringLiteral("PROTON_DRIVE_LOG_LEVEL"), QStringLiteral("ERROR"));
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    return environment;
}

[[nodiscard]] bool validVersionOutput(const QByteArray &bytes)
{
    if (bytes.isEmpty() || QString::fromUtf8(bytes).toUtf8() != bytes)
        return false;
    auto text = QString::fromUtf8(bytes);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    if (text.contains(u'\r') || !text.endsWith(u'\n'))
        return false;
    text.chop(1);
    const auto lines = text.split(u'\n', Qt::KeepEmptyParts);
    static const QRegularExpression cliLine(QStringLiteral("\\AProton Drive CLI cli-drive@0\\.8\\.0"
                                                           "(?:\\+[0-9a-f]{8})?\\z"));
    if ((lines.size() != 2 && lines.size() != 3 && lines.size() != 4) || !cliLine.match(lines[0]).hasMatch())
        return false;
    static const QRegularExpression sdkLine(QStringLiteral("\\AProton Drive SDK "
                                                           "js@(?:0|[1-9][0-9]*)\\.(?:0|[1-9][0-9]*)\\."
                                                           "(?:0|[1-9][0-9]*)"
                                                           "(?:-[A-Za-z0-9.-]+)?(?:\\+[0-9a-f]{8})?\\z"));
    if (!sdkLine.match(lines[1]).hasMatch())
        return false;
    if (lines.size() == 3 && lines[2] != QStringLiteral("You are running the latest version."))
        return false;
    if (lines.size() == 4) {
        static const QRegularExpression updateLine(QStringLiteral("\\AA newer version is available: "
                                                                  "(?:0|[1-9][0-9]*)\\.(?:0|[1-9][0-9]*)\\."
                                                                  "(?:0|[1-9][0-9]*) \\(you have 0\\.8\\.0\\)\\.\\z"));
        if (!updateLine.match(lines[2]).hasMatch()
            || lines[3] != QStringLiteral("Download at https://proton.me/download/drive/cli/index.html"))
            return false;
    }
    for (const auto &line : std::as_const(lines)) {
        if (line.isEmpty() || line.size() > 512)
            return false;
        for (const auto character : line) {
            if (character.category() == QChar::Other_Control || character.category() == QChar::Separator_Line
                || character.category() == QChar::Separator_Paragraph)
                return false;
        }
    }
    return true;
}

[[nodiscard]] bool exactLoggedOutError(const QByteArray &standardOutput, QByteArray standardError)
{
    if (!standardOutput.isEmpty())
        return false;
    if (standardError.endsWith("\r\n"))
        standardError.chop(2);
    else if (standardError.endsWith('\n'))
        standardError.chop(1);
    return standardError == "You need to login first";
}

[[nodiscard]] bool validNodeUid(const QString &uid)
{
    static const QRegularExpression pattern(QStringLiteral("\\A(?:[A-Za-z0-9=_-]{88,108}|[A-Za-z0-9_-]{22})~"
                                                           "(?:[A-Za-z0-9=_-]{88,108}|[A-Za-z0-9_-]{22})\\z"));
    return pattern.match(uid).hasMatch();
}

} // namespace

struct ProtonDriveCompanion::ExecutableIdentity final {
    quint64 device = 0;
    quint64 inode = 0;
    quint64 owner = 0;
    quint64 mode = 0;
    qint64 size = 0;
    timespec modified{};
    timespec changed{};

    friend bool operator==(const ExecutableIdentity &left, const ExecutableIdentity &right)
    {
        return left.device == right.device && left.inode == right.inode && left.owner == right.owner
               && left.mode == right.mode && left.size == right.size && sameTimespec(left.modified, right.modified)
               && sameTimespec(left.changed, right.changed);
    }
};

std::unique_ptr<ProtonDriveCompanion::ExecutableIdentity> ProtonDriveCompanion::inspectExecutable(const QString &path)
{
    if (!pathTextIsSafe(path))
        return {};
    const QFileInfo file(path);
    if (file.isSymLink() || file.canonicalFilePath() != path)
        return {};

    const auto encoded = QFile::encodeName(path);
    struct stat status{};
    if (::lstat(encoded.constData(), &status) != 0 || !S_ISREG(status.st_mode)
        || (status.st_mode & (S_IWGRP | S_IWOTH)) != 0 || ::access(encoded.constData(), X_OK) != 0)
        return {};

    struct stat rootStatus{};
    if (::lstat("/", &rootStatus) != 0)
        return {};
    const auto effectiveUid = ::geteuid();
    const auto safeOwner = [effectiveUid, systemUid = rootStatus.st_uid](uid_t owner) {
        return owner == effectiveUid || owner == systemUid;
    };
    if (!safeOwner(status.st_uid))
        return {};

    auto parent = QFileInfo(path).absolutePath();
    while (true) {
        struct stat directoryStatus{};
        const auto encodedParent = QFile::encodeName(parent);
        if (::lstat(encodedParent.constData(), &directoryStatus) != 0 || !S_ISDIR(directoryStatus.st_mode)
            || (directoryStatus.st_mode & (S_IWGRP | S_IWOTH)) != 0 || !safeOwner(directoryStatus.st_uid))
            return {};
        if (parent == QStringLiteral("/"))
            break;
        const auto next = QFileInfo(parent).absolutePath();
        if (next == parent)
            return {};
        parent = next;
    }

    auto identity = std::make_unique<ExecutableIdentity>();
    identity->device = status.st_dev;
    identity->inode = status.st_ino;
    identity->owner = status.st_uid;
    identity->mode = status.st_mode;
    identity->size = status.st_size;
    identity->modified = status.st_mtim;
    identity->changed = status.st_ctim;
    return identity;
}

ProtonDriveCompanion::ProtonDriveCompanion(QObject *parent) : ProtonDriveCompanion(Options{}, parent) {}

ProtonDriveCompanion::ProtonDriveCompanion(const QString &executablePath, QObject *parent)
    : ProtonDriveCompanion(Options{.executablePath = executablePath}, parent)
{
}

ProtonDriveCompanion::ProtonDriveCompanion(Options options, QObject *parent)
    : QObject(parent), options_(std::move(options)), timer_(new QTimer(this))
{
    qRegisterMetaType<ProtonDriveCompanionResult>();
    options_.versionTimeoutMs = qBound(1, options_.versionTimeoutMs, 30000);
    options_.sessionTimeoutMs = qBound(1, options_.sessionTimeoutMs, 60000);
    options_.maximumOutputBytes = qBound(qsizetype(64), options_.maximumOutputBytes, qsizetype(256 * 1024));
    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, [this] { finishFailure(QStringLiteral("timed-out")); });

    const bool explicitlySelected = !options_.executablePath.isEmpty();
    executablePath_ =
        explicitlySelected ? options_.executablePath : QStandardPaths::findExecutable(QStringLiteral("proton-drive"));
    if (executablePath_.isEmpty()) {
        initialFailure_ = QStringLiteral("companion-unavailable");
        return;
    }
    executablePath_ = QDir::cleanPath(executablePath_);
    const bool executableExists = QFileInfo(executablePath_).exists();
    executableIdentity_ = inspectExecutable(executablePath_);
    if (!executableIdentity_)
        initialFailure_ = explicitlySelected && executableExists ? QStringLiteral("unsafe-executable")
                                                                 : QStringLiteral("companion-unavailable");
}

ProtonDriveCompanion::~ProtonDriveCompanion()
{
    ++generation_;
    stage_ = Stage::Idle;
    timer_->stop();
    releaseProcess(true);
    // A cancelled process is reaped asynchronously during normal event-loop
    // operation.  Destruction may happen before that queued completion arrives.
    for (auto *process : findChildren<QProcess *>(QString{}, Qt::FindDirectChildrenOnly)) {
        process->disconnect();
        if (process->state() != QProcess::NotRunning) {
            const auto processId = process->processId();
            if (processId > 1)
                ::kill(-pid_t(processId), SIGKILL);
            process->kill();
            process->waitForFinished(1000);
        }
        delete process;
    }
}

bool ProtonDriveCompanion::available() const { return initialFailure_.isEmpty() && executableStillQualified(); }

QString ProtonDriveCompanion::qualifiedVersion() const { return available() ? qualifiedVersion_ : QString{}; }

bool ProtonDriveCompanion::busy() const { return stage_ != Stage::Idle; }

void ProtonDriveCompanion::checkSession()
{
    cancel();
    qualifiedVersion_.clear();
    stage_ = Stage::Version;
    if (!initialFailure_.isEmpty()) {
        const auto generation = generation_;
        QTimer::singleShot(0, this, [this, generation] {
            if (generation == generation_ && stage_ == Stage::Version)
                finishFailure(initialFailure_);
        });
        return;
    }
    start(Stage::Version, {QStringLiteral("version")}, options_.versionTimeoutMs);
}

void ProtonDriveCompanion::cancel()
{
    ++generation_;
    stage_ = Stage::Idle;
    timer_->stop();
    releaseProcess();
    standardOutput_.clear();
    standardError_.clear();
}

void ProtonDriveCompanion::start(Stage stage, const QStringList &arguments, int timeoutMs)
{
    stage_ = stage;
    standardOutput_.clear();
    standardError_.clear();
    if (!executableStillQualified()) {
        finishFailure(QStringLiteral("executable-changed"));
        return;
    }

    auto *process = new QProcess(this);
    process_ = process;
    const auto generation = generation_;
    process->setProgram(executablePath_);
    process->setArguments(arguments);
    process->setProcessChannelMode(QProcess::SeparateChannels);
    process->setProcessEnvironment(companionEnvironment());
    process->setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parentPid = ::getpid();
    process->setChildProcessModifier([process, parentPid] {
        if (::setpgid(0, 0) != 0 || ::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid)
            process->failChildProcessModifier("proton drive companion lifetime");
    });
    connect(process, &QProcess::started, this, [this, process, generation] {
        if (generation == generation_ && process_ == process && stage_ != Stage::Idle)
            processGroupId_ = process->processId();
    });
    connect(process, &QProcess::readyReadStandardOutput, this,
            [this, process, generation] { readStandardOutput(process, generation); });
    connect(process, &QProcess::readyReadStandardError, this,
            [this, process, generation] { readStandardError(process, generation); });
    connect(process, &QProcess::errorOccurred, this, [this, process, generation](QProcess::ProcessError error) {
        if (generation != generation_ || process_ != process || stage_ == Stage::Idle)
            return;
        if (error == QProcess::FailedToStart)
            finishFailure(QStringLiteral("companion-unavailable"));
    });
    connect(process, &QProcess::finished, this, [this, process, generation](int code, QProcess::ExitStatus status) {
        processFinished(process, generation, code, int(status));
    });
    process->start(QIODevice::ReadOnly);
    timer_->start(timeoutMs);
}

void ProtonDriveCompanion::readStandardOutput(QProcess *process, quint64 generation)
{
    if (generation != generation_ || process_ != process || stage_ == Stage::Idle)
        return;
    process->setReadChannel(QProcess::StandardOutput);
    const auto remaining = options_.maximumOutputBytes - standardOutput_.size();
    standardOutput_.append(process->read(std::max<qsizetype>(1, remaining + 1)));
    if (standardOutput_.size() > options_.maximumOutputBytes)
        finishFailure(QStringLiteral("invalid-response"));
}

void ProtonDriveCompanion::readStandardError(QProcess *process, quint64 generation)
{
    if (generation != generation_ || process_ != process || stage_ == Stage::Idle)
        return;
    process->setReadChannel(QProcess::StandardError);
    const auto remaining = options_.maximumOutputBytes - standardError_.size();
    standardError_.append(process->read(std::max<qsizetype>(1, remaining + 1)));
    if (standardError_.size() > options_.maximumOutputBytes)
        finishFailure(QStringLiteral("invalid-response"));
}

void ProtonDriveCompanion::processFinished(QProcess *process, quint64 generation, int exitCode, int exitStatus)
{
    if (generation != generation_ || process_ != process || stage_ == Stage::Idle)
        return;
    readStandardOutput(process, generation);
    if (process_ != process)
        return;
    readStandardError(process, generation);
    if (process_ != process)
        return;

    timer_->stop();
    const auto completedStage = stage_;
    const auto standardOutput = standardOutput_;
    const auto standardError = standardError_;
    releaseProcess();
    if (!executableStillQualified()) {
        finishFailure(QStringLiteral("executable-changed"));
        return;
    }
    if (exitStatus != int(QProcess::NormalExit)) {
        finishFailure(QStringLiteral("session-unavailable"));
        return;
    }

    if (completedStage == Stage::Version) {
        if (exitCode != 0) {
            finishFailure(QStringLiteral("companion-unavailable"));
            return;
        }
        if (!standardError.isEmpty() || !validVersionOutput(standardOutput)) {
            finishFailure(QStringLiteral("unsupported-version"));
            return;
        }
        qualifiedVersion_ = QString::fromLatin1(supportedVersion);
        start(Stage::RootInfo,
              {QStringLiteral("filesystem"), QStringLiteral("info"), QString::fromLatin1(rootPath),
               QStringLiteral("--json")},
              options_.sessionTimeoutMs);
        return;
    }

    if (completedStage != Stage::RootInfo) {
        finishFailure(QStringLiteral("session-unavailable"));
        return;
    }
    if (exitCode != 0) {
        finishFailure(exitCode == 1 && exactLoggedOutError(standardOutput, standardError)
                          ? QStringLiteral("session-not-connected")
                          : QStringLiteral("session-unavailable"));
        return;
    }

    const auto parsed = Components::parseStrictJsonObject(standardOutput, {options_.maximumOutputBytes, 24});
    if (!parsed) {
        finishFailure(QStringLiteral("invalid-response"));
        return;
    }
    const auto uidValue = parsed.value->value(QStringLiteral("uid"));
    const auto typeValue = parsed.value->value(QStringLiteral("type"));
    if (!uidValue.isString() || !validNodeUid(uidValue.toString()) || !typeValue.isString()
        || typeValue.toString() != QStringLiteral("folder")) {
        finishFailure(QStringLiteral("invalid-response"));
        return;
    }

    ProtonDriveCompanionResult result;
    result.version = qualifiedVersion_;
    result.sessionOwnerUid = quint64(::geteuid());
    result.sessionSlot = QString::fromLatin1(sessionSlot);
    result.displayName = QStringLiteral("Proton Drive");
    result.resourceId = uidValue.toString();
    stage_ = Stage::Idle;
    standardOutput_.clear();
    standardError_.clear();
    emit checked(result);
}

void ProtonDriveCompanion::finishFailure(const QString &code)
{
    if (stage_ == Stage::Idle)
        return;
    ++generation_;
    stage_ = Stage::Idle;
    timer_->stop();
    releaseProcess();
    standardOutput_.clear();
    standardError_.clear();
    emit failed(code);
}

void ProtonDriveCompanion::releaseProcess(bool waitForExit)
{
    auto *process = std::exchange(process_, nullptr);
    const auto processGroupId = std::exchange(processGroupId_, 0);
    if (processGroupId > 1)
        ::kill(-pid_t(processGroupId), SIGKILL);
    if (!process)
        return;
    process->disconnect(this);
    if (process->state() != QProcess::NotRunning) {
        process->kill();
        if (waitForExit)
            process->waitForFinished(1000);
    }
    if (waitForExit || process->state() == QProcess::NotRunning) {
        if (waitForExit)
            delete process;
        else
            process->deleteLater();
        return;
    }
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), process, &QObject::deleteLater);
}

bool ProtonDriveCompanion::executableStillQualified() const
{
    if (!executableIdentity_)
        return false;
    const auto current = inspectExecutable(executablePath_);
    return current && *current == *executableIdentity_;
}

} // namespace HyprShelld
