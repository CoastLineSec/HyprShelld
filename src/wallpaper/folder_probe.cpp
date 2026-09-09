#include "folder_probe.h"
#include "media_probe.h"
#include "config/wallpaper_config.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumResponseBytes = 2 * 1024 * 1024;
bool imageFileName(const QString &name) {
    return !name.isEmpty() && !name.startsWith('.') && !name.contains('/')
        && (name.endsWith(".png", Qt::CaseInsensitive) || name.endsWith(".jpg", Qt::CaseInsensitive)
            || name.endsWith(".jpeg", Qt::CaseInsensitive));
}
}
WallpaperFolderProbe::WallpaperFolderProbe(QObject *parent, const QString &helperExecutable)
    : QObject(parent), executable_(helperExecutable.isEmpty()
          ? WallpaperMediaProbe::imageHelperExecutable() : helperExecutable) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("Reading the folder timed out. Try again or choose a smaller local folder."));
    });
}
WallpaperFolderProbe::~WallpaperFolderProbe() { cancel(); }
void WallpaperFolderProbe::cancel() {
    if (++token_ == 0) ++token_;
    timer_.stop();
    if (auto *process = process_.data()) {
        process_.clear();
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(1000);
        }
        process->deleteLater();
    }
    response_.clear();
}
uint WallpaperFolderProbe::read(const QString &folder) {
    cancel();
    if (++token_ == 0) ++token_;
    const auto token = token_;
    folder_ = folder;
    if (!WallpaperSettings::isValidFolder(folder)) {
        QTimer::singleShot(0, this, [this, token] {
            if (token == token_) fail(QStringLiteral("Choose an absolute local folder without dot segments."));
        });
        return token;
    }
    auto *process = new QProcess(this);
    process_ = process;
    process->setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parentPid = ::getpid();
    process->setChildProcessModifier([process, parentPid] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid)
            process->failChildProcessModifier("wallpaper folder worker lifetime");
    });
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process] {
        if (process_ == process) readOutput();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process] {
        if (process_ == process) fail(QStringLiteral("The wallpaper folder helper is unavailable. Try again."));
    });
    connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus status) {
        if (process_ == process) finish(code, status);
    });
    process->setProgram(executable_);
    process->setArguments({QStringLiteral("--list-folder"), folder});
    process->setStandardErrorFile(QProcess::nullDevice());
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    process->setProcessEnvironment(environment);
    process->start();
    process->closeWriteChannel();
    timer_.start(6000);
    return token;
}
void WallpaperFolderProbe::readOutput() {
    if (!process_) return;
    response_ += process_->read(maximumResponseBytes + 1 - response_.size());
    if (response_.size() > maximumResponseBytes)
        fail(QStringLiteral("The folder inventory exceeds 2 MiB. Choose a smaller folder or shorter paths."));
}
void WallpaperFolderProbe::fail(const QString &error) {
    const auto token = token_;
    cancel();
    emit finished(token, {}, error);
}
void WallpaperFolderProbe::finish(int code, QProcess::ExitStatus status) {
    readOutput();
    if (!process_) return;
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(response_, &parse);
    const auto object = document.object();
    if (parse.error != QJsonParseError::NoError || !document.isObject() || object.size() != 2
        || !object.value("entries").isArray() || !object.value("error").isString()
        || object.value("error").toString().size() > 512 || status != QProcess::NormalExit) {
        fail(QStringLiteral("The folder helper returned an invalid inventory. Try again."));
        return;
    }
    const auto values = object.value("entries").toArray();
    if (code != 0 || !object.value("error").toString().isEmpty()) {
        fail(object.value("error").toString().isEmpty()
            ? QStringLiteral("The folder could not be read completely. Try again.") : object.value("error").toString());
        return;
    }
    if (values.size() > 4096) {
        fail(QStringLiteral("This folder exceeds 4,096 PNG/JPEG candidates. Choose a smaller folder."));
        return;
    }
    static const QRegularExpression identityPattern(QStringLiteral("\\A[0-9]+:[0-9]+:[0-9]+:[0-9]+:[0-9]+:-?[0-9]+:[0-9]+:-?[0-9]+:[0-9]+\\z"));
    QList<WallpaperFolderEntry> entries;
    QString previous;
    for (const auto &value : values) {
        const auto entry = value.toObject();
        const auto name = entry.value("fileName").toString();
        const auto path = entry.value("path").toString();
        const auto identity = entry.value("identity").toString();
        const auto expectedPath = folder_ == "/" ? folder_ + name : folder_ + '/' + name;
        if (!value.isObject() || entry.size() != 3 || !entry.value("fileName").isString()
            || !entry.value("path").isString() || !entry.value("identity").isString()
            || !imageFileName(name) || path != expectedPath || !WallpaperSettings::isValidFolder(path)
            || (!previous.isEmpty() && name <= previous) || identity.size() > 192
            || !identityPattern.match(identity).hasMatch()) {
            fail(QStringLiteral("The folder helper returned an invalid image entry. Try again."));
            return;
        }
        entries.append({path, name, identity});
        previous = name;
    }
    const auto token = token_;
    cancel();
    emit finished(token, entries, {});
}
}
