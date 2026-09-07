#include <QCoreApplication>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <cerrno>
#include <csignal>
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr qsizetype maximumFolderResponseBytes = 2 * 1024 * 1024;
constexpr qsizetype maximumFolderCandidates = 4096;
constexpr qsizetype maximumDirectoryEntries = 20000;

bool validLocalPath(const QString &path) {
    if (!path.startsWith('/') || path.toUtf8().size() > 4096 || QDir::cleanPath(path) != path
        || QString::fromUtf8(path.toUtf8()) != path) return false;
    for (const auto character : path)
        if (character.isNull() || character.category() == QChar::Other_Control) return false;
    return true;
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
    if (args.size() == 3 && args[1] == "--list-folder") {
        if (!limits()) return folderResult({}, QStringLiteral("Folder browsing is unavailable."));
        return listFolder(args[2]);
    }
    const bool libraryEntry = args.size() == 4 && args[1] == "--validate-entry";
    if ((!libraryEntry && (args.size() != 3 || args[1] != "--validate")) || !args[2].startsWith('/') || !limits())
        return result(false, QStringLiteral("Wallpaper validation is unavailable."));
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
    const auto image = reader.read();
    if (image.isNull()) return result(false, QStringLiteral("The image is corrupt or exceeds decoding limits."));
    struct stat after{}, current{};
    if (fstat(descriptor, &after) != 0 || info.st_size != after.st_size
        || info.st_mtim.tv_sec != after.st_mtim.tv_sec || info.st_mtim.tv_nsec != after.st_mtim.tv_nsec
        || (libraryEntry ? fstatat(directoryDescriptor, leaf.constData(), &current, AT_SYMLINK_NOFOLLOW)
                         : stat(QFile::encodeName(args[2]).constData(), &current)) != 0
        || !S_ISREG(current.st_mode)
        || info.st_dev != current.st_dev || info.st_ino != current.st_ino
        || info.st_size != current.st_size || info.st_mtim.tv_sec != current.st_mtim.tv_sec
        || info.st_mtim.tv_nsec != current.st_mtim.tv_nsec)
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
    const auto thumbnail = image.scaled(QSize(512, 512), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray preview;
    QBuffer buffer(&preview);
    if (!buffer.open(QIODevice::WriteOnly) || !thumbnail.save(&buffer, "PNG") || preview.size() > 1400000)
        return result(false, QStringLiteral("A bounded image preview could not be created."));
    return result(true, QStringLiteral("Image validated."), image.size(), preview);
}
