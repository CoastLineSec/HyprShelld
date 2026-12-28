#include "media_probe.h"
#include "hyprland/monitor_profile.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <csignal>
#include <sys/prctl.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumImageResponseBytes = 2 * 1024 * 1024;
QString imageHelper() {
    // Installed executable lives beside the coordinator/Settings. A development
    // build has sibling target directories; never search a user-controlled PATH.
    const auto directory = QCoreApplication::applicationDirPath();
    for (const auto &path : {directory + "/hyprshelld-wallpaper-image",
             directory + "/../wallpaper/hyprshelld-wallpaper-image",
             QStringLiteral(HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE)})
        if (QFileInfo(path).isExecutable()) return QDir::cleanPath(path);
    return QStringLiteral(HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE);
}
void stop(QProcess &process) {
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
    }
}
}
WallpaperMediaProbe::WallpaperMediaProbe(QObject *parent, const QString &helperExecutable)
    : QObject(parent), helperExecutable_(helperExecutable.isEmpty() ? imageHelper() : helperExecutable) {
    process_.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parentPid = ::getpid();
    process_.setChildProcessModifier([this, parentPid] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid)
            process_.failChildProcessModifier("wallpaper image worker lifetime");
    });
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] { finish(false, QStringLiteral("Image validation timed out.")); });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
        response_ += process_.read(maximumImageResponseBytes + 1 - response_.size());
        if (response_.size() > maximumImageResponseBytes) finish(false, QStringLiteral("Image validation failed."));
    });
    connect(&process_, &QProcess::errorOccurred, this, [this] { finish(false, QStringLiteral("The wallpaper image helper is unavailable.")); });
    connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        response_ += process_.read(maximumImageResponseBytes + 1 - response_.size());
        QJsonParseError parse;
        const auto document = QJsonDocument::fromJson(response_, &parse);
        const auto object = document.object();
        const auto width = object.value("width").toInt(-1);
        const auto height = object.value("height").toInt(-1);
        const bool readable = response_.size() <= maximumImageResponseBytes && parse.error == QJsonParseError::NoError
            && document.isObject() && (object.size() == 4 || object.size() == 5) && object.value("valid").isBool()
            && object.value("message").isString() && object.value("message").toString().size() <= 512;
        const bool valid = readable && status == QProcess::NormalExit && code == 0
            && object.value("valid").toBool() && width > 0 && height > 0
            && width <= 16384 && height <= 16384 && qint64(width) * height <= 32'000'000;
        previewPath_.clear(); preview_ = QUrl{};
        if (valid && object.value("preview").isString() && !object.value("preview").toString().isEmpty()) {
            const auto encoded = object.value("preview").toString().toLatin1();
            const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
            const auto &png = decoded.decoded;
            if (!decoded || png.size() < 24 || !png.startsWith(QByteArray::fromHex("89504e470d0a1a0a"))
                || png.mid(12, 4) != "IHDR") {
                finish(false, QStringLiteral("Image preview validation failed."));
                return;
            }
            const auto dimension = [&png](int at) {
                return (quint32(quint8(png[at])) << 24) | (quint32(quint8(png[at + 1])) << 16)
                    | (quint32(quint8(png[at + 2])) << 8) | quint32(quint8(png[at + 3]));
            };
            if (dimension(16) == 0 || dimension(20) == 0 || dimension(16) > 512 || dimension(20) > 512) {
                finish(false, QStringLiteral("Image preview exceeds its size limit."));
                return;
            }
            previewPath_ = path_;
            previewSize_ = QSize(width, height);
            preview_ = QUrl(QStringLiteral("data:image/png;base64,") + QString::fromLatin1(encoded));
        }
        finish(valid, readable ? object.value("message").toString() : QStringLiteral("Image validation failed."));
    });
}
WallpaperMediaProbe::~WallpaperMediaProbe() { cancel(); }
QString WallpaperMediaProbe::imageHelperExecutable() { return imageHelper(); }
uint WallpaperMediaProbe::validate(const QString &path) {
    return startValidation(path, {QStringLiteral("--validate"), path});
}
uint WallpaperMediaProbe::validateLibraryEntry(const QString &path, const QString &identity) {
    return startValidation(path, {QStringLiteral("--validate-entry"), path, identity});
}
uint WallpaperMediaProbe::startValidation(const QString &path, const QStringList &arguments) {
    cancel();
    discardPreview();
    if (++token_ == 0) ++token_;
    path_ = path;
    pending_ = true;
    response_.clear();
    process_.setProgram(helperExecutable_);
    process_.setArguments(arguments);
    process_.setStandardErrorFile(QProcess::nullDevice());
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    process_.setProcessEnvironment(environment);
    process_.start();
    process_.closeWriteChannel();
    timer_.start(6000);
    return token_;
}
QUrl WallpaperMediaProbe::previewUrl(const QString &path) const {
    return path == previewPath_ ? preview_ : QUrl{};
}
void WallpaperMediaProbe::discardPreview() { previewPath_.clear(); preview_ = QUrl{}; previewSize_ = {}; }
void WallpaperMediaProbe::cancel() {
    pending_ = false;
    timer_.stop();
    stop(process_);
}
void WallpaperMediaProbe::finish(bool valid, const QString &message) {
    if (!pending_) return;
    const auto token = token_;
    const auto path = path_;
    cancel();
    emit finished(token, path, valid, message);
}
WallpaperDisplayDiscovery::WallpaperDisplayDiscovery(QObject *parent, const QString &executable)
    : QObject(parent), executable_(executable) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] { finish(QStringLiteral("Display discovery timed out.")); });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
        response_ += process_.readAllStandardOutput();
        if (response_.size() > 512 * 1024) finish(QStringLiteral("Display discovery exceeded its limit."));
    });
    connect(&process_, &QProcess::errorOccurred, this, [this] { finish(QStringLiteral("Hyprland display discovery is unavailable.")); });
    connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit && code == 0 ? QString{} : QStringLiteral("Cannot read connected displays."));
    });
}
WallpaperDisplayDiscovery::~WallpaperDisplayDiscovery() { pending_ = false; stop(process_); }
QVariantMap WallpaperDisplayDiscovery::geometryForOutput(const QString &name) const {
    return geometries_.value(name);
}
void WallpaperDisplayDiscovery::refresh() {
    if (pending_) return;
    geometries_.clear();
    if (qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")) {
        emit finished({}, QStringLiteral("No Hyprland session is available."));
        return;
    }
    pending_ = true;
    response_.clear();
    process_.setProgram(executable_.isEmpty() ? QStringLiteral(HYPRCTL_EXECUTABLE) : executable_);
    process_.setArguments({QStringLiteral("-j"), QStringLiteral("monitors"), QStringLiteral("all")});
    process_.setStandardErrorFile(QProcess::nullDevice());
    process_.start();
    process_.closeWriteChannel();
    timer_.start(4000);
}
void WallpaperDisplayDiscovery::finish(const QString &error) {
    if (!pending_) return;
    pending_ = false;
    timer_.stop();
    response_ += process_.readAllStandardOutput();
    stop(process_);
    QVariantList displays;
    geometries_.clear();
    QString message = error;
    if (message.isEmpty() && response_.size() <= 512 * 1024) {
        const auto parsed = Hyprland::parseConnectedDisplayTopology(response_);
        if (!parsed) message = QStringLiteral("Hyprland returned an unsupported display inventory.");
        else for (const auto &display : parsed.value->outputs) {
            if (!display.enabled) continue;
            const auto width = display.transform % 2 ? display.height : display.width;
            const auto height = display.transform % 2 ? display.width : display.height;
            displays.append(QVariantMap{{"name", display.selector}, {"description", display.description},
                {"width", width}, {"height", height}});
            // QScreen may expose an integer backing scale even when Hyprland
            // renders at a fractional scale. Keep native geometry internally;
            // the existing four-field Settings display projection is unchanged.
            geometries_.insert(display.selector, QVariantMap{{"width", width}, {"height", height}, {"scale", display.scale}});
        }
    } else if (message.isEmpty()) message = QStringLiteral("Display discovery exceeded its limit.");
    emit finished(displays, message);
}
}
