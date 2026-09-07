#include "wallpaper_library.h"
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
constexpr qsizetype maximumCandidates = 4096;
bool imageFileName(const QString &name) {
    return !name.isEmpty() && !name.startsWith('.') && !name.contains('/')
        && (name.endsWith(".png", Qt::CaseInsensitive) || name.endsWith(".jpg", Qt::CaseInsensitive)
            || name.endsWith(".jpeg", Qt::CaseInsensitive));
}
}

WallpaperLibrary::WallpaperLibrary(QObject *parent) : WallpaperLibrary(parent, {}) {}
WallpaperLibrary::WallpaperLibrary(QObject *parent, const QString &helperExecutable)
    : QObject(parent), helperExecutable_(helperExecutable.isEmpty()
          ? WallpaperMediaProbe::imageHelperExecutable() : helperExecutable), media_(this, helperExecutable_) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("Reading the folder timed out. Refresh or choose a smaller local folder."));
    });
    connect(&media_, &WallpaperMediaProbe::finished, this,
        [this](uint token, const QString &path, bool valid, const QString &message) {
        if (!active_ || !imageToken_ || token != imageToken_ || imageGeneration_ != generation_
            || imageIndex_ >= entries_.size()
            || entries_[imageIndex_].toMap().value("path").toString() != path) return;
        const auto generation = generation_;
        imageToken_ = 0;
        auto entry = entries_[imageIndex_].toMap();
        const auto preview = valid ? media_.previewUrl(path) : QUrl{};
        const bool ready = valid && !preview.isEmpty();
        entry["status"] = ready ? QStringLiteral("ready") : QStringLiteral("error");
        entry["thumbnail"] = preview;
        entry["message"] = ready ? QString{} : valid
            ? QStringLiteral("A bounded thumbnail is unavailable. Refresh to try again.") : message.isEmpty()
            ? QStringLiteral("A thumbnail could not be read. Refresh to try again.") : message;
        entries_[imageIndex_] = entry;
        ++imageIndex_;
        emit entriesChanged();
        emit changed();
        QTimer::singleShot(0, this, [this, generation] { startNextImage(generation); });
    });
}

WallpaperLibrary::~WallpaperLibrary() { cancelWork(); }

void WallpaperLibrary::cancelWork() {
    ++generation_;
    imageToken_ = 0;
    timer_.stop();
    media_.cancel();
    media_.discardPreview();
    if (auto *process = enumeration_.data()) {
        enumeration_.clear();
        process->disconnect(this);
        if (process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(1000);
        }
        process->deleteLater();
    }
    response_.clear();
    busy_ = false;
}

void WallpaperLibrary::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    refresh();
}
void WallpaperLibrary::setFolder(const QString &folder) {
    if (folder_ == folder) return;
    folder_ = folder;
    refresh();
}
QString WallpaperLibrary::localFolderPath(const QUrl &url) const {
    if (!url.isValid() || !url.isLocalFile() || !url.host().isEmpty()
        || !url.userInfo().isEmpty() || url.port() != -1 || url.hasQuery() || url.hasFragment()) return {};
    const auto path = url.toLocalFile();
    return WallpaperSettings::isValidFolder(path) ? path : QString{};
}

void WallpaperLibrary::refresh() {
    cancelWork();
    candidates_.clear();
    entries_.clear();
    page_ = 0;
    errorMessage_.clear();
    notice_.clear();
    const auto refreshGeneration = generation_;
    emit entriesChanged();
    if (refreshGeneration != generation_) return;
    if (!active_) { emit changed(); return; }
    if (folder_.isEmpty()) {
        notice_ = QStringLiteral("Choose a folder to browse its PNG and JPEG images.");
        emit changed();
        return;
    }
    if (!WallpaperSettings::isValidFolder(folder_)) {
        fail(QStringLiteral("Choose an absolute local folder without dot segments."));
        return;
    }
    auto *process = new QProcess(this);
    enumeration_ = process;
    const auto generation = generation_;
    process->setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parentPid = ::getpid();
    process->setChildProcessModifier([process, parentPid] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid)
            process->failChildProcessModifier("wallpaper folder worker lifetime");
    });
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process, generation] {
        if (enumeration_ == process && generation == generation_) readEnumeration(process);
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, generation] {
        if (enumeration_ == process && generation == generation_)
            fail(QStringLiteral("The wallpaper folder helper is unavailable. Refresh to try again."));
    });
    connect(process, &QProcess::finished, this, [this, process, generation](int code, QProcess::ExitStatus status) {
        if (enumeration_ == process && generation == generation_)
            acceptEnumeration(process, generation, code, status);
    });
    process->setProgram(helperExecutable_);
    process->setArguments({QStringLiteral("--list-folder"), folder_});
    process->setStandardErrorFile(QProcess::nullDevice());
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    process->setProcessEnvironment(environment);
    busy_ = true;
    process->start();
    process->closeWriteChannel();
    timer_.start(6000);
    emit changed();
}

void WallpaperLibrary::readEnumeration(QProcess *process) {
    response_ += process->read(maximumResponseBytes + 1 - response_.size());
    if (response_.size() > maximumResponseBytes)
        fail(QStringLiteral("The folder inventory exceeds 2 MiB. Choose a smaller folder or shorter paths."));
}
void WallpaperLibrary::fail(const QString &message) {
    cancelWork();
    candidates_.clear();
    entries_.clear();
    page_ = 0;
    notice_.clear();
    errorMessage_ = message;
    emit entriesChanged();
    emit changed();
}
void WallpaperLibrary::acceptEnumeration(QProcess *process, quint64 generation, int code, QProcess::ExitStatus status) {
    readEnumeration(process);
    if (enumeration_ != process || generation != generation_) return;
    timer_.stop();
    enumeration_.clear();
    process->deleteLater();
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(response_, &parse);
    response_.clear();
    const auto object = document.object();
    if (parse.error != QJsonParseError::NoError || !document.isObject() || object.size() != 2
        || !object.value("entries").isArray() || !object.value("error").isString()
        || object.value("error").toString().size() > 512 || status != QProcess::NormalExit) {
        fail(QStringLiteral("The folder helper returned an invalid inventory. Refresh to try again."));
        return;
    }
    const auto values = object.value("entries").toArray();
    if (code != 0 || !object.value("error").toString().isEmpty()) {
        fail(object.value("error").toString().isEmpty()
            ? QStringLiteral("The folder could not be read completely. Refresh to try again.") : object.value("error").toString());
        return;
    }
    if (values.size() > maximumCandidates) {
        fail(QStringLiteral("This folder exceeds 4,096 PNG/JPEG candidates. Choose a smaller folder."));
        return;
    }
    static const QRegularExpression identityPattern(QStringLiteral("\\A[0-9]+:[0-9]+:[0-9]+:[0-9]+:[0-9]+:-?[0-9]+:[0-9]+:-?[0-9]+:[0-9]+\\z"));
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
            fail(QStringLiteral("The folder helper returned an invalid image entry. Refresh to try again."));
            return;
        }
        candidates_.append({path, name, identity});
        previous = name;
    }
    showPage(0);
}

void WallpaperLibrary::showPage(int page) {
    cancelWork();
    entries_.clear();
    errorMessage_.clear();
    page_ = page;
    imageIndex_ = 0;
    notice_ = candidates_.isEmpty()
        ? QStringLiteral("No visible PNG or JPEG files were found. Subfolders and symbolic links are not browsed.")
        : QStringLiteral("PNG/JPEG filenames only; each image is checked before selection. Hidden files, subfolders and symbolic links are excluded.");
    const auto end = qMin((page_ + 1) * pageSize, totalCount());
    for (auto index = page_ * pageSize; index < end; ++index) {
        const auto &candidate = candidates_[index];
        entries_.append(QVariantMap{{"path", candidate.path}, {"fileName", candidate.fileName},
            {"thumbnail", QUrl{}}, {"status", QStringLiteral("loading")}, {"message", QString{}}});
    }
    busy_ = !entries_.isEmpty();
    const auto generation = generation_;
    emit entriesChanged();
    emit changed();
    QTimer::singleShot(0, this, [this, generation] { startNextImage(generation); });
}
void WallpaperLibrary::startNextImage(quint64 generation) {
    if (!active_ || generation != generation_ || imageToken_) return;
    if (imageIndex_ >= entries_.size()) {
        if (busy_) { busy_ = false; emit changed(); }
        return;
    }
    const auto &candidate = candidates_[page_ * pageSize + imageIndex_];
    imageGeneration_ = generation;
    imageToken_ = media_.validateLibraryEntry(candidate.path, candidate.identity);
}
void WallpaperLibrary::previousPage() {
    if (active_ && page_ > 0) showPage(page_ - 1);
}
void WallpaperLibrary::nextPage() {
    if (active_ && page_ + 1 < pageCount()) showPage(page_ + 1);
}

} // namespace HyprShelld
