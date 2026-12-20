#include <QCoreApplication>
#include "color/color_core.h"
#include "login/asset.h"
#include <QColorSpace>
#include <QCryptographicHash>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>
#include <cerrno>
#include <csignal>
#include <cmath>
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <cstring>
#include <unistd.h>

namespace {
constexpr qsizetype maximumFolderResponseBytes = 2 * 1024 * 1024;
constexpr qsizetype maximumFolderCandidates = 4096;
constexpr qsizetype maximumDirectoryEntries = 20000;
constexpr qint64 maximumTransitionPixels = 8 * 1024 * 1024;
constexpr qsizetype maximumTransitionPngBytes = 32 * 1024 * 1024;

bool validLocalPath(const QString &path) {
    if (!path.startsWith('/') || path.toUtf8().size() > 4096 || QDir::cleanPath(path) != path
        || QString::fromUtf8(path.toUtf8()) != path) return false;
    for (const auto character : path)
        if (character.isNull() || character.category() == QChar::Other_Control) return false;
    return true;
}
// hyprpaper leaves its Unix socket behind on exit. A hard link keeps the
// authenticated inode alive through shutdown, even if the name is reused.
bool ownedSocket(const QByteArray &path, struct stat &info) {
    if (::lstat(path.constData(), &info) != 0) return false;
    if (S_ISSOCK(info.st_mode) && info.st_uid == ::geteuid()) return true;
    errno = EINVAL;
    return false;
}

bool sameSocket(const QByteArray &path, const struct stat &expected) {
    struct stat info{};
    return ownedSocket(path, info) && info.st_dev == expected.st_dev
        && info.st_ino == expected.st_ino;
}

bool rendererSocket(const QByteArray &path, bool pin) {
    const auto id = qEnvironmentVariable("INVOCATION_ID");
    if (!QRegularExpression("^[0-9a-f]{32}$").match(id).hasMatch())
        return false;
    const auto marker = path + "." + id.toLatin1();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof(address.sun_path))) return false;
    std::memcpy(address.sun_path, path.constData(), path.size());
    struct stat saved{};
    if (!pin) {
        if (!ownedSocket(marker, saved)) return errno == ENOENT;
        if (sameSocket(path, saved)) {
            const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
            if (fd < 0) return false;
            const bool closed = ::connect(fd, reinterpret_cast<sockaddr *>(&address),
                                          sizeof(address)) != 0 && errno == ECONNREFUSED;
            ::close(fd);
            if (closed && sameSocket(path, saved) && ::unlink(path.constData()) != 0)
                return false;
        }
        return sameSocket(marker, saved) && ::unlink(marker.constData()) == 0;
    }

    const auto pid = qEnvironmentVariableIntValue("MAINPID");
    if (pid <= 0) return false;
    for (int attempt = 0; attempt < 40; ++attempt) {
        if (!ownedSocket(path, saved)) {
            if (errno != ENOENT) return false;
        } else {
            const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
            if (fd < 0) return false;
            if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0) {
                ucred peer{};
                socklen_t length = sizeof(peer);
                const bool trusted = ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &length) == 0
                    && length == sizeof(peer) && peer.uid == ::geteuid() && peer.pid == pid;
                ::close(fd);
                if (!trusted || !sameSocket(path, saved)) return false;
                const auto provisional = marker + ".pending";
                if (::link(path.constData(), provisional.constData()) != 0) return false;
                if (sameSocket(provisional, saved)
                    && ::renameat2(AT_FDCWD, provisional.constData(), AT_FDCWD,
                                   marker.constData(), RENAME_NOREPLACE) == 0)
                    return true;
                ::unlink(provisional.constData());
                return false;
            }
            const auto failure = errno;
            ::close(fd);
            if (failure != ENOENT && failure != ECONNREFUSED) return false;
        }
        ::usleep(50000);
    }
    return false;
}

bool imageFileName(const QString &name) {
    return name.endsWith(".png", Qt::CaseInsensitive) || name.endsWith(".jpg", Qt::CaseInsensitive)
        || name.endsWith(".jpeg", Qt::CaseInsensitive);
}
QString sourceIdentity(const struct stat &directory, const struct stat &file) {
    return QStringList{QString::number(directory.st_dev), QString::number(directory.st_ino),
        QString::number(file.st_dev), QString::number(file.st_ino), QString::number(file.st_size),
        QString::number(file.st_mtim.tv_sec), QString::number(file.st_mtim.tv_nsec),
        QString::number(file.st_ctim.tv_sec), QString::number(file.st_ctim.tv_nsec)}.join(':');
}
QString imageIdentity(const struct stat &file) {
    return QStringList{QString::number(file.st_dev), QString::number(file.st_ino), QString::number(file.st_size),
        QString::number(file.st_mtim.tv_sec), QString::number(file.st_mtim.tv_nsec),
        QString::number(file.st_ctim.tv_sec), QString::number(file.st_ctim.tv_nsec)}.join(':');
}
int folderResult(const QJsonArray &entries, const QString &message = {}) {
    const auto bytes = QJsonDocument(QJsonObject{{"entries", entries}, {"error", message}})
        .toJson(QJsonDocument::Compact);
    QFile output;
    if (!output.open(STDOUT_FILENO, QIODevice::WriteOnly)
        || output.write(bytes) != bytes.size() || !output.flush()) return 1;
    return message.isEmpty() ? 0 : 1;
}
int listFolder(const QString &path) {
    if (!validLocalPath(path)) return folderResult({}, QStringLiteral("Choose an absolute local folder without dot segments."));
    const auto encodedPath = QFile::encodeName(path);
    const int descriptor = open(encodedPath.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0) return folderResult({}, QStringLiteral("The folder cannot be opened, or is a symbolic link."));
    DIR *rawDirectory = fdopendir(descriptor);
    if (!rawDirectory) { close(descriptor); return folderResult({}, QStringLiteral("The folder cannot be read.")); }
    const auto closeDirectory = [](DIR *value) { closedir(value); };
    const std::unique_ptr<DIR, decltype(closeDirectory)> directory(rawDirectory, closeDirectory);
    struct stat before{};
    if (fstat(descriptor, &before) != 0) return folderResult({}, QStringLiteral("The folder cannot be read."));
    QList<QJsonObject> candidates;
    qsizetype scanned = 0;
    qsizetype responseBytes = QJsonDocument(QJsonObject{{"entries", QJsonArray{}}, {"error", ""}})
        .toJson(QJsonDocument::Compact).size();
    for (;;) {
        errno = 0;
        const auto *entry = readdir(directory.get());
        if (!entry) {
            if (errno != 0) return folderResult({}, QStringLiteral("The folder could not be read completely. Refresh to try again."));
            break;
        }
        const QByteArray nameBytes(entry->d_name);
        if (nameBytes == "." || nameBytes == "..") continue;
        if (++scanned > maximumDirectoryEntries)
            return folderResult({}, QStringLiteral("This folder exceeds 20,000 entries. Choose a smaller folder."));
        if (nameBytes.startsWith('.')) continue;
        const auto name = QString::fromUtf8(nameBytes);
        if (!imageFileName(name)) continue;
        const auto entryPath = path == "/" ? path + name : path + '/' + name;
        if (name.toUtf8() != nameBytes || !validLocalPath(entryPath))
            return folderResult({}, QStringLiteral("An image filename cannot be represented safely. Rename it or choose another folder."));
        struct stat info{};
        if (fstatat(descriptor, entry->d_name, &info, AT_SYMLINK_NOFOLLOW) != 0)
            return folderResult({}, QStringLiteral("An image entry changed or could not be inspected. Refresh to try again."));
        if (!S_ISREG(info.st_mode)) continue;
        if (candidates.size() == maximumFolderCandidates)
            return folderResult({}, QStringLiteral("This folder exceeds 4,096 PNG/JPEG candidates. Choose a smaller folder."));
        const QJsonObject candidate{{"path", entryPath}, {"fileName", name}, {"identity", sourceIdentity(before, info)}};
        responseBytes += QJsonDocument(candidate).toJson(QJsonDocument::Compact).size() + (candidates.isEmpty() ? 0 : 1);
        if (responseBytes > maximumFolderResponseBytes)
            return folderResult({}, QStringLiteral("This folder inventory exceeds 2 MiB. Choose a smaller folder or shorter paths."));
        candidates.append(candidate);
    }
    struct stat after{}, current{};
    if (fstat(descriptor, &after) != 0 || lstat(encodedPath.constData(), &current) != 0
        || !S_ISDIR(current.st_mode) || before.st_dev != current.st_dev || before.st_ino != current.st_ino
        || before.st_mtim.tv_sec != after.st_mtim.tv_sec || before.st_mtim.tv_nsec != after.st_mtim.tv_nsec
        || before.st_ctim.tv_sec != after.st_ctim.tv_sec || before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
        return folderResult({}, QStringLiteral("The folder changed while it was read. Refresh to try again."));
    std::sort(candidates.begin(), candidates.end(), [](const auto &left, const auto &right) {
        return left.value("fileName").toString() < right.value("fileName").toString();
    });
    QJsonArray entries;
    for (const auto &candidate : candidates) entries.append(candidate);
    return folderResult(entries);
}
int result(bool valid, const QString &message, QSize size = {}, const QByteArray &preview = {}, const QString &identity = {}) {
    QFile output;
    if (!output.open(STDOUT_FILENO, QIODevice::WriteOnly)) return 1;
    QJsonObject object{{"valid", valid}, {"message", message},
        {"width", size.width()}, {"height", size.height()},
        {"preview", QString::fromLatin1(preview.toBase64())}};
    if (!identity.isEmpty()) object.insert("identity", identity);
    const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (output.write(bytes) != bytes.size() || !output.flush()) return 1;
    return valid ? 0 : 1;
}
QImage prepareImage(const QImage &image, const QSize &size, const QString &fit, double scale) {
    QImage output(size, QImage::Format_RGB32);
    if (output.isNull()) return {};
    output.fill(Qt::black);
    QPainter painter(&output);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (fit == "tile") {
        // Hyprpaper repeats source pixels in logical, not physical, units.
        QBrush brush(image);
        brush.setTransform(QTransform::fromScale(scale, scale));
        painter.fillRect(output.rect(), brush);
    } else if (fit == "contain") {
        const double ratio = std::min(double(size.width()) / image.width(), double(size.height()) / image.height());
        const double width = image.width() * ratio;
        const double height = image.height() * ratio;
        const double x = (size.width() - width) / 2;
        const double y = (size.height() - height) / 2;
        // Hyprtoolkit rounds each physical edge, then derives the extent.
        // Rounding width independently can shift the far edge by one pixel.
        const QRect target(qRound(x), qRound(y), qRound(x + width) - qRound(x), qRound(y + height) - qRound(y));
        painter.drawImage(target, image);
    } else {
        const double ratio = std::max(double(size.width()) / image.width(), double(size.height()) / image.height());
        const double width = size.width() / ratio;
        const double height = size.height() / ratio;
        painter.drawImage(QRectF(output.rect()), image,
            QRectF((image.width() - width) / 2, (image.height() - height) / 2, width, height));
    }
    return output;
}
bool limits() {
    const rlimit memory{512ULL * 1024 * 1024, 512ULL * 1024 * 1024};
    const rlimit cpu{4, 4}, core{0, 0}, files{64, 64};
    return setrlimit(RLIMIT_AS, &memory) == 0 && setrlimit(RLIMIT_CPU, &cpu) == 0
        && setrlimit(RLIMIT_CORE, &core) == 0 && setrlimit(RLIMIT_NOFILE, &files) == 0
        && prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    ::signal(SIGPIPE, SIG_IGN);
    ::alarm(6);
    const auto args = app.arguments();
    if (args.size() == 2 && (args[1] == "--check-start" || args[1] == "--pin-socket"
                             || args[1] == "--release-socket")) {
        const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        const auto instance = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
        if (!runtime.startsWith('/') || !QRegularExpression("^[A-Za-z0-9_-]{1,128}$").match(instance).hasMatch())
            return result(false, QStringLiteral("No valid Hyprland session."));
        struct stat info{};
        const auto socket = QFile::encodeName(runtime + "/hypr/" + instance + "/.hyprpaper.sock");
        if (args[1] != "--check-start")
            return rendererSocket(socket, args[1] == "--pin-socket") ? 0 : 1;
        // Upstream removes this shared socket on startup. Never authorize that
        // removal, including a stale/foreign inode; manual resolution is explicit.
        if (lstat(socket.constData(), &info) == 0 || errno != ENOENT)
            return result(false, QStringLiteral("An existing hyprpaper socket blocks startup."));
        return result(true, {});
    }
    if (args.size() == 3 && args[1] == "--list-folder") {
        if (!limits()) return folderResult({}, QStringLiteral("Folder browsing is unavailable."));
        return listFolder(args[2]);
    }
    const bool libraryEntry = args.size() == 4 && args[1] == "--validate-entry";
    const bool preparation = args.size() == 7 && args[1] == "--prepare";
    const bool extraction = args.size() == 3 && args[1] == "--colors";
    const bool loginExport = args.size() == 3 && args[1] == "--login-export";
    if ((!preparation && !libraryEntry && !extraction && !loginExport && (args.size() != 3 || args[1] != "--validate"))
        || !args[2].startsWith('/') || !limits())
        return result(false, QStringLiteral("Wallpaper validation is unavailable."));
    QSize preparationSize;
    double preparationScale = 1;
    if (preparation) {
        bool widthValid = false, heightValid = false, scaleValid = false;
        preparationSize = QSize(args[3].toInt(&widthValid), args[4].toInt(&heightValid));
        preparationScale = args[6].toDouble(&scaleValid);
        if (!validLocalPath(args[2]) || !widthValid || !heightValid || preparationSize.width() < 1
            || preparationSize.height() < 1 || preparationSize.width() > 4096 || preparationSize.height() > 4096
            || qint64(preparationSize.width()) * preparationSize.height() > maximumTransitionPixels
            || !scaleValid || !std::isfinite(preparationScale) || preparationScale < 0.1 || preparationScale > 10
            || (args[5] != "cover" && args[5] != "contain" && args[5] != "tile"))
            return result(false, QStringLiteral("Transition images require Cover, Contain or Tile and an output up to 4096 pixels per side and 8 megapixels."));
    }
    int directoryDescriptor = -1;
    struct stat directoryInfo{};
    QByteArray leaf;
    QString directoryPath;
    if (libraryEntry) {
        if (!validLocalPath(args[2])) return result(false, QStringLiteral("The library image path is invalid."));
        const auto separator = args[2].lastIndexOf('/');
        directoryPath = separator == 0 ? QStringLiteral("/") : args[2].left(separator);
        leaf = QFile::encodeName(args[2].mid(separator + 1));
        directoryDescriptor = open(QFile::encodeName(directoryPath).constData(),
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        if (directoryDescriptor < 0 || fstat(directoryDescriptor, &directoryInfo) != 0)
            return result(false, QStringLiteral("The library folder changed or is unavailable. Refresh the folder."));
    }
    const int descriptor = libraryEntry
        ? openat(directoryDescriptor, leaf.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK)
        : open(QFile::encodeName(args[2]).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0) return result(false, QStringLiteral("The image cannot be opened."));
    struct stat info{};
    if (fstat(descriptor, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0
        || info.st_size > 32 * 1024 * 1024) {
        close(descriptor);
        return result(false, QStringLiteral("Choose a regular image file no larger than 32 MiB."));
    }
    if (libraryEntry && sourceIdentity(directoryInfo, info) != args[3]) {
        close(descriptor);
        return result(false, QStringLiteral("The library image changed. Refresh the folder."));
    }
    QFile file;
    if (!file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        close(descriptor);
        return result(false, QStringLiteral("The image cannot be read."));
    }
    QImageReader::setAllocationLimit(128);
    QImageReader reader(&file);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const auto format = reader.format();
    const auto size = reader.size();
    if ((format != "png" && format != "jpeg" && format != "jpg") || !size.isValid()
        || size.width() > 16384 || size.height() > 16384
        || qint64(size.width()) * size.height() > 32'000'000)
        return result(false, QStringLiteral("Choose a PNG or JPEG up to 32 megapixels and 16384 pixels per side."));
    // Actually decode: a readable header/extension is not image validation.
    if (format == "jpeg" || format == "jpg") {
        // libjpeg may synthesize an EOI for a truncated image and return
        // partial pixels. Require the encoded stream's own closing marker.
        const auto position = file.pos();
        if (!file.seek(info.st_size - 2) || file.read(2) != QByteArray::fromHex("ffd9")
            || !file.seek(position))
            return result(false, QStringLiteral("The JPEG is incomplete or has an unsupported ending."));
    }
    auto image = reader.read();
    if (image.isNull()) return result(false, QStringLiteral("The image is corrupt or exceeds decoding limits."));
    struct stat after{}, current{};
    if (fstat(descriptor, &after) != 0 || info.st_size != after.st_size
        || info.st_mtim.tv_sec != after.st_mtim.tv_sec || info.st_mtim.tv_nsec != after.st_mtim.tv_nsec
        || info.st_ctim.tv_sec != after.st_ctim.tv_sec || info.st_ctim.tv_nsec != after.st_ctim.tv_nsec
        || (libraryEntry ? fstatat(directoryDescriptor, leaf.constData(), &current, AT_SYMLINK_NOFOLLOW)
                         : stat(QFile::encodeName(args[2]).constData(), &current)) != 0
        || !S_ISREG(current.st_mode)
        || info.st_dev != current.st_dev || info.st_ino != current.st_ino
        || info.st_size != current.st_size || info.st_mtim.tv_sec != current.st_mtim.tv_sec
        || info.st_mtim.tv_nsec != current.st_mtim.tv_nsec || info.st_ctim.tv_sec != current.st_ctim.tv_sec
        || info.st_ctim.tv_nsec != current.st_ctim.tv_nsec)
        return result(false, QStringLiteral("The image changed during validation. Try again."));
    if (libraryEntry) {
        struct stat currentDirectory{};
        if (lstat(QFile::encodeName(directoryPath).constData(), &currentDirectory) != 0
            || !S_ISDIR(currentDirectory.st_mode)
            || sourceIdentity(currentDirectory, current) != args[3]
            || sourceIdentity(directoryInfo, after) != args[3])
            return result(false, QStringLiteral("The library image or folder changed. Refresh the folder."));
        close(directoryDescriptor);
    }
    if (loginExport) {
        const auto bytes = HyprShelld::Login::sanitizeImage(image);
        if (bytes.isEmpty() || fstat(descriptor, &after) != 0
            || stat(QFile::encodeName(args[2]).constData(), &current) != 0
            || imageIdentity(info) != imageIdentity(after) || imageIdentity(info) != imageIdentity(current)) return 1;
        QFile output;
        return output.open(STDOUT_FILENO, QIODevice::WriteOnly)
            && output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
    }
    if (extraction) {
        if (image.colorSpace().isValid()) {
            image = image.convertedToColorSpace(QColorSpace::SRgb);
            if (image.isNull()) return result(false, QStringLiteral("The image color profile cannot be converted to sRGB."));
        }
        const auto sample = image.scaled(QSize(150, 150), Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                .convertToFormat(QImage::Format_RGBA8888);
        QVector<HyprShelld::Colors::HistogramColor> pixels;
        pixels.reserve(sample.width() * sample.height());
        for (int y = 0; y < sample.height(); ++y) {
            const auto *row = sample.constScanLine(y);
            for (int x = 0; x < sample.width(); ++x) {
                const auto *p = row + x * 4;
                pixels.append({{p[0] / 255.0, p[1] / 255.0, p[2] / 255.0, p[3] / 255.0}, 1});
            }
        }
        const auto histogram = HyprShelld::Colors::quantize(pixels);
        if (histogram.isEmpty()) return result(false, QStringLiteral("The image has no visible pixels to sample."));
        QJsonArray swatches;
        for (const auto &entry : histogram)
            swatches.append(QJsonObject{{"color", HyprShelld::Colors::colorToJson(entry.color)}, {"population", entry.population}});
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.seek(0) || !hash.addData(&file))
            return result(false, QStringLiteral("The image could not be read completely."));
        if (fstat(descriptor, &after) != 0 || stat(QFile::encodeName(args[2]).constData(), &current) != 0
            || imageIdentity(info) != imageIdentity(after) || imageIdentity(info) != imageIdentity(current))
            return result(false, QStringLiteral("The image changed during color extraction. Try again."));
        const auto bytes = QJsonDocument(QJsonObject{{"valid", true}, {"identity", imageIdentity(info)},
            {"sha256", QString::fromLatin1(hash.result().toHex())}, {"swatches", swatches},
            {"algorithmVersion", HyprShelld::Colors::AlgorithmVersion}}).toJson(QJsonDocument::Compact);
        QFile output;
        return output.open(STDOUT_FILENO, QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
    }
    if (preparation) {
        const auto prepared = prepareImage(image, preparationSize, args[5], preparationScale);
        image = {};
        if (prepared.isNull()) return result(false, QStringLiteral("The transition image exceeds preparation limits."));
        QByteArray png;
        QBuffer buffer(&png);
        QImageWriter writer(&buffer, "PNG");
        // Ephemeral preparation favors fast, lossless encoding within the same byte cap.
        writer.setCompression(11);
        if (!buffer.open(QIODevice::WriteOnly) || !writer.write(prepared) || png.size() > maximumTransitionPngBytes)
            return result(false, QStringLiteral("A bounded transition image could not be created."));
        // Encoding may take time; do not publish stale source identity after it.
        if (fstat(descriptor, &after) != 0 || stat(QFile::encodeName(args[2]).constData(), &current) != 0
            || imageIdentity(info) != imageIdentity(after) || imageIdentity(info) != imageIdentity(current))
            return result(false, QStringLiteral("The image changed during preparation. Try again."));
        return result(true, QStringLiteral("Transition image prepared."), preparationSize, png, imageIdentity(info));
    }
    const auto thumbnail = image.scaled(QSize(512, 512), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray preview;
    QBuffer buffer(&preview);
    if (!buffer.open(QIODevice::WriteOnly) || !thumbnail.save(&buffer, "PNG") || preview.size() > 1400000)
        return result(false, QStringLiteral("A bounded image preview could not be created."));
    return result(true, QStringLiteral("Image validated."), image.size(), preview);
}
