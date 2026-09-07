#include <QCoreApplication>
#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
int result(bool valid, const QString &message, QSize size = {}, const QByteArray &preview = {}) {
    QFile output;
    if (!output.open(STDOUT_FILENO, QIODevice::WriteOnly)) return 1;
    const auto bytes = QJsonDocument(QJsonObject{{"valid", valid}, {"message", message},
        {"width", size.width()}, {"height", size.height()},
        {"preview", QString::fromLatin1(preview.toBase64())}}).toJson(QJsonDocument::Compact);
    if (output.write(bytes) != bytes.size() || !output.flush()) return 1;
    return valid ? 0 : 1;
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
    if (args.size() == 2 && args[1] == "--check-start") {
        const auto runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
        const auto instance = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
        if (!runtime.startsWith('/') || !QRegularExpression("^[A-Za-z0-9_-]{1,128}$").match(instance).hasMatch())
            return result(false, QStringLiteral("No valid Hyprland session."));
        struct stat info{};
        const auto socket = QFile::encodeName(runtime + "/hypr/" + instance + "/.hyprpaper.sock");
        // Upstream removes this shared socket on startup. Never authorize that
        // removal, including a stale/foreign inode; manual resolution is explicit.
        if (lstat(socket.constData(), &info) == 0 || errno != ENOENT)
            return result(false, QStringLiteral("An existing hyprpaper socket blocks startup."));
        return result(true, {});
    }
    if (args.size() != 3 || args[1] != "--validate" || !args[2].startsWith('/') || !limits())
        return result(false, QStringLiteral("Wallpaper validation is unavailable."));
    const int descriptor = open(QFile::encodeName(args[2]).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0) return result(false, QStringLiteral("The image cannot be opened."));
    struct stat info{};
    if (fstat(descriptor, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0
        || info.st_size > 32 * 1024 * 1024) {
        close(descriptor);
        return result(false, QStringLiteral("Choose a regular image file no larger than 32 MiB."));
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
    const auto image = reader.read();
    if (image.isNull()) return result(false, QStringLiteral("The image is corrupt or exceeds decoding limits."));
    struct stat after{}, current{};
    if (fstat(descriptor, &after) != 0 || info.st_size != after.st_size
        || info.st_mtim.tv_sec != after.st_mtim.tv_sec || info.st_mtim.tv_nsec != after.st_mtim.tv_nsec
        || stat(QFile::encodeName(args[2]).constData(), &current) != 0
        || info.st_dev != current.st_dev || info.st_ino != current.st_ino
        || info.st_size != current.st_size || info.st_mtim.tv_sec != current.st_mtim.tv_sec
        || info.st_mtim.tv_nsec != current.st_mtim.tv_nsec)
        return result(false, QStringLiteral("The image changed during validation. Try again."));
    const auto thumbnail = image.scaled(QSize(512, 512), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray preview;
    QBuffer buffer(&preview);
    if (!buffer.open(QIODevice::WriteOnly) || !thumbnail.save(&buffer, "PNG") || preview.size() > 1400000)
        return result(false, QStringLiteral("A bounded image preview could not be created."));
    return result(true, QStringLiteral("Image validated."), image.size(), preview);
}
