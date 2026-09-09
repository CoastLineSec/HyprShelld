#include "transition_images.h"
#include "media_probe.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <cmath>
#include <csignal>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr qsizetype maximumResponseBytes = 48 * 1024 * 1024;
constexpr qsizetype maximumPngBytes = 32 * 1024 * 1024;
constexpr qint64 maximumPixels = 8 * 1024 * 1024;
bool validFit(const QString &fit) { return fit == "cover" || fit == "contain" || fit == "tile"; }
bool validPath(const QString &path) {
    if (!path.startsWith('/') || path.toUtf8().size() > 4096 || QDir::cleanPath(path) != path
        || QString::fromUtf8(path.toUtf8()) != path) return false;
    for (const auto character : path)
        if (character.isNull() || character.category() == QChar::Other_Control) return false;
    return true;
}
}

WallpaperTransitionImages::WallpaperTransitionImages(QObject *parent, const QString &helperExecutable)
    : QObject(parent), helperExecutable_(helperExecutable.isEmpty()
          ? WallpaperMediaProbe::imageHelperExecutable() : helperExecutable) {
    process_.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
    const auto parentPid = ::getpid();
    process_.setChildProcessModifier([this, parentPid] {
        if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid)
            process_.failChildProcessModifier("wallpaper transition image worker lifetime");
    });
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] {
        finish(false, QStringLiteral("Wallpaper transition preparation timed out."));
    });
    connect(&process_, &QProcess::readyReadStandardOutput, this, [this] {
        if (!pending_) return;
        response_ += process_.read(maximumResponseBytes + 1 - response_.size());
        if (response_.size() > maximumResponseBytes)
            finish(false, QStringLiteral("Wallpaper transition images exceed their response limit."));
    });
    connect(&process_, &QProcess::errorOccurred, this, [this] {
        finish(false, QStringLiteral("The wallpaper image helper is unavailable."));
    });
    connect(&process_, &QProcess::finished, this, &WallpaperTransitionImages::completeImage);
}

WallpaperTransitionImages::~WallpaperTransitionImages() { cancel(); }

QString WallpaperTransitionImages::identityForPath(const QString &path) {
    if (!validPath(path)) return {};
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) != 0 || !S_ISREG(info.st_mode)
        || info.st_size <= 0 || info.st_size > 32 * 1024 * 1024) return {};
    return QStringList{QString::number(info.st_dev), QString::number(info.st_ino), QString::number(info.st_size),
        QString::number(info.st_mtim.tv_sec), QString::number(info.st_mtim.tv_nsec),
        QString::number(info.st_ctim.tv_sec), QString::number(info.st_ctim.tv_nsec)}.join(':');
}

bool WallpaperTransitionImages::sourcesCurrent() const {
    return !oldIdentity_.isEmpty() && !newIdentity_.isEmpty()
        && identityForPath(oldPath_) == oldIdentity_ && identityForPath(newPath_) == newIdentity_;
}

uint WallpaperTransitionImages::prepare(const QString &oldPath, const QString &oldFit, const QString &newPath,
    const QString &newFit, const QSize &physicalSize, qreal outputScale) {
    cancel();
    if (++token_ == 0) ++token_;
    oldPath_ = oldPath; newPath_ = newPath; oldFit_ = oldFit; newFit_ = newFit;
    size_ = physicalSize; scale_ = outputScale;
    pending_ = true;
    preparingOld_ = true;
    const auto token = token_;
    // Always complete asynchronously, including invalid arguments, so callers
    // can bind the returned request token before observing completion.
    QTimer::singleShot(0, this, [this, token] {
        if (!pending_ || token != token_) return;
        if (!validFit(oldFit_) || !validFit(newFit_) || size_.width() < 1 || size_.height() < 1
            || size_.width() > 4096 || size_.height() > 4096 || qint64(size_.width()) * size_.height() > maximumPixels
            || !std::isfinite(scale_) || scale_ < 0.1 || scale_ > 10) {
            finish(false, QStringLiteral("Wallpaper transitions support outputs up to 4096 pixels per side and 8 megapixels."));
            return;
        }
        oldIdentity_ = identityForPath(oldPath_);
        newIdentity_ = identityForPath(newPath_);
        if (oldIdentity_.isEmpty() || newIdentity_.isEmpty()) {
            finish(false, QStringLiteral("The previous or next wallpaper image is unavailable."));
            return;
        }
        startImage();
    });
    return token;
}

void WallpaperTransitionImages::startImage() {
    response_ = {};
    process_.setProgram(helperExecutable_);
    process_.setArguments({QStringLiteral("--prepare"), preparingOld_ ? oldPath_ : newPath_,
        QString::number(size_.width()), QString::number(size_.height()), preparingOld_ ? oldFit_ : newFit_,
        QString::number(scale_, 'g', 17)});
    process_.setStandardErrorFile(QProcess::nullDevice());
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    process_.setProcessEnvironment(environment);
    process_.start();
    process_.closeWriteChannel();
    timer_.start(6500);
}

void WallpaperTransitionImages::completeImage(int code, QProcess::ExitStatus status) {
    if (!pending_) return;
    timer_.stop();
    response_ += process_.read(maximumResponseBytes + 1 - response_.size());
    if (response_.size() > maximumResponseBytes) {
        finish(false, QStringLiteral("Wallpaper transition images exceed their response limit."));
        return;
    }
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(response_, &parse);
    const auto object = document.object();
    response_ = {};
    const auto expectedIdentity = preparingOld_ ? oldIdentity_ : newIdentity_;
    const auto message = object.value("message").toString();
    if (parse.error != QJsonParseError::NoError || !document.isObject() || status != QProcess::NormalExit || code != 0
        || object.size() != 6 || !object.value("valid").isBool() || !object.value("valid").toBool()
        || !object.value("message").isString() || message.size() > 512
        || object.value("width").toDouble() != size_.width() || object.value("height").toDouble() != size_.height()
        || !object.value("identity").isString() || object.value("identity").toString() != expectedIdentity
        || !object.value("preview").isString()) {
        finish(false, QStringLiteral("The wallpaper image could not be prepared for a transition."));
        return;
    }
    const auto encoded = object.value("preview").toString().toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
    const auto &png = decoded.decoded;
    if (!decoded || png.size() < 33 || png.size() > maximumPngBytes
        || !png.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) || png.mid(8, 8) != QByteArray::fromHex("0000000d49484452")) {
        finish(false, QStringLiteral("Wallpaper transition image validation failed."));
        return;
    }
    const auto dimension = [&png](int at) {
        return (quint32(quint8(png[at])) << 24) | (quint32(quint8(png[at + 1])) << 16)
            | (quint32(quint8(png[at + 2])) << 8) | quint32(quint8(png[at + 3]));
    };
    // The isolated helper emits opaque 8-bit RGB PNGs at exactly the requested
    // render size. QML never decodes an original or a wider texture here.
    if (dimension(16) != quint32(size_.width()) || dimension(20) != quint32(size_.height())
        || png[24] != 8 || png[25] != 2) {
        finish(false, QStringLiteral("Wallpaper transition image dimensions or format are invalid."));
        return;
    }
    const QUrl url(QStringLiteral("data:image/png;base64,") + QString::fromLatin1(encoded));
    if (preparingOld_) {
        oldImage_ = url;
        preparingOld_ = false;
        // Retire this response's large parse/PNG buffers before decoding the
        // second image, and ignore this queued start if the request is replaced.
        const auto token = token_;
        QTimer::singleShot(0, this, [this, token] { if (pending_ && token == token_) startImage(); });
        return;
    }
    newImage_ = url;
    if (!sourcesCurrent()) {
        finish(false, QStringLiteral("A wallpaper image changed during transition preparation."));
        return;
    }
    finish(true, QStringLiteral("Wallpaper transition images are ready."));
}

void WallpaperTransitionImages::stop() {
    timer_.stop();
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(1000);
    }
    response_ = {};
}

void WallpaperTransitionImages::discard() { cancel(); }

void WallpaperTransitionImages::cancel() {
    pending_ = false;
    stop();
    oldImage_ = QUrl{}; newImage_ = QUrl{};
    oldIdentity_.clear(); newIdentity_.clear();
    oldPath_.clear(); newPath_.clear();
}

void WallpaperTransitionImages::finish(bool valid, const QString &message) {
    if (!pending_) return;
    pending_ = false;
    stop();
    if (!valid) {
        oldImage_ = QUrl{}; newImage_ = QUrl{};
        oldIdentity_.clear(); newIdentity_.clear();
    }
    emit finished(token_, valid, message);
}

}
