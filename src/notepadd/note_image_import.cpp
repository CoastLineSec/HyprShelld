#include "note_image_import.h"

#include "draft_store.h"
#include "files/local_filesystem.h"
#include "files/secret_paths.h"
#include "note_image.h"

#include <QBuffer>
#include <QFile>
#include <QMimeData>
#include <QPixmap>
#include <QScopeGuard>
#include <QUuid>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace HyprShelld::NoteImageImport {
namespace {

QString invalidImage()
{
    return NoteLibrary::tr("Choose a readable, static PNG, JPEG or supported WebP image up to 16 megapixels and 8192 pixels per side.");
}

QString tooLarge()
{
    return NoteLibrary::tr("Each picture must be at most 8 MiB, with up to 32 MiB of pictures per note.");
}

QByteArray fileType(const QUrl &url)
{
    const auto name = url.fileName();
    if (name.endsWith(".png", Qt::CaseInsensitive))
        return "image/png";
    if (name.endsWith(".jpg", Qt::CaseInsensitive) || name.endsWith(".jpeg", Qt::CaseInsensitive))
        return "image/jpeg";
    if (name.endsWith(".webp", Qt::CaseInsensitive))
        return "image/webp";
    return {};
}

bool allowedPath(const QUrl &url)
{
    if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() || url.hasQuery() || url.hasFragment())
        return false;
    const auto path = url.toLocalFile();
    if (!path.startsWith('/') || path.contains(QChar::Null) || path != QDir::cleanPath(path)
        || QUrl::fromLocalFile(path) != url || QFile::decodeName(QFile::encodeName(path)) != path
        || SecretPaths::Snapshot{}.excludes(path))
        return false;
    for (const auto &folder : {DraftStore::directoryPath(), NoteLibrary::directoryPath()})
        if (!folder.isEmpty() && (path == folder || path.startsWith(folder + '/')))
            return false;
    return true;
}

int pin(const QByteArray &path)
{
    open_how how{};
    how.flags = O_CLOEXEC | O_PATH;
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
    return ::syscall(SYS_openat2, AT_FDCWD, path.constData(), &how, sizeof how);
}

bool unchanged(int fd, const struct stat &before)
{
    struct stat after{};
    return fd >= 0 && !::fstat(fd, &after) && before.st_dev == after.st_dev && before.st_ino == after.st_ino
        && before.st_size == after.st_size && before.st_mtim.tv_sec == after.st_mtim.tv_sec
        && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec && before.st_ctim.tv_sec == after.st_ctim.tv_sec
        && before.st_ctim.tv_nsec == after.st_ctim.tv_nsec;
}

QString readFile(const QUrl &url, qsizetype remaining, NoteLibrary::Image &image)
{
    const auto unsupported = NoteLibrary::tr("Choose a local picture outside the Secret Folder and Notepadd storage, without symbolic links.");
    if (!allowedPath(url))
        return unsupported;
    image.mimeType = fileType(url);
    if (image.mimeType.isEmpty())
        return invalidImage();

    // Pin first so a replacement cannot cause a device, pipe or different file to be opened.
    const auto path = QFile::encodeName(url.toLocalFile());
    const int pinned = pin(path);
    if (pinned < 0)
        return unsupported;
    const auto close = qScopeGuard([&] { ::close(pinned); });
    struct stat before{};
    if (::fstat(pinned, &before) || !S_ISREG(before.st_mode) || !localFilesystem(pinned))
        return unsupported;
    if (before.st_size <= 0)
        return invalidImage();
    if (before.st_size > NoteLibrary::maxImageBytes || before.st_size > remaining)
        return tooLarge();

    const auto handle = "/proc/self/fd/" + QByteArray::number(pinned);
    const int fd = ::open(handle.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return NoteLibrary::tr("Could not read the selected picture. Check its permissions.");
    const auto release = qScopeGuard([&] { ::close(fd); });
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly))
        return unsupported;
    image.bytes = file.read(before.st_size + 1);
    const int current = pin(path);
    const auto releaseCurrent = qScopeGuard([&] { if (current >= 0) ::close(current); });
    if (file.error() != QFileDevice::NoError || image.bytes.size() != before.st_size
        || !unchanged(fd, before) || !unchanged(current, before) || !allowedPath(url))
        return NoteLibrary::tr("The picture changed while opening. Select it again.");
    return {};
}

bool validPixels(const QImage &pixels)
{
    return !pixels.isNull() && pixels.width() <= 8192 && pixels.height() <= 8192
        && qint64(pixels.width()) * pixels.height() <= 16'000'000;
}

class PngBuffer final : public QBuffer {
    qint64 writeData(const char *data, qint64 length) override
    {
        if (length > NoteLibrary::maxImageBytes - pos())
            return -1;
        return QBuffer::writeData(data, length);
    }
};

QByteArray encodePng(const QImage &pixels)
{
    // A clipboard raster has no original file. Encode just pixels and palette.
    QImage raster(pixels.constBits(), pixels.width(), pixels.height(), pixels.bytesPerLine(), pixels.format());
    if (pixels.colorCount())
        raster.setColorTable(pixels.colorTable());
    PngBuffer output;
    if (!output.open(QIODevice::WriteOnly) || !raster.save(&output, "PNG"))
        return {};
    return output.data();
}

} // namespace

std::optional<Source> fromMime(const QMimeData &data)
{
    Source source;
    bool unsupportedImage = false;
    for (const auto &format : data.formats()) {
        if (!format.startsWith("image/", Qt::CaseInsensitive))
            continue;
        const auto type = format.toLower().toLatin1();
        if (type != "image/png" && type != "image/jpeg" && type != "image/webp") {
            unsupportedImage = true;
            continue;
        }
        // Keep the advertised bytes, even when Qt also offers a rendered raster.
        // Never reinterpret a failed original as a different image.
        const auto bytes = data.data(format);
        source.mimeType = type;
        source.bytes = QByteArray(bytes.constData(), qMin<qsizetype>(bytes.size(), NoteLibrary::maxImageBytes + 1));
        return source;
    }

    if (data.hasUrls()) {
        const auto urls = data.urls();
        for (const auto &url : urls) {
            if (url.isLocalFile() && !fileType(url).isEmpty()) {
                source.urls = urls;
                return source;
            }
        }
    }

    // Some clipboard backends advertise conversions for SVG or animated data.
    // Only request pixels if there was no untrusted encoded image to decode.
    if (unsupportedImage || !data.hasImage())
        return std::nullopt;
    const auto value = data.imageData();
    if (value.metaType() == QMetaType::fromType<QImage>())
        source.pixels = value.value<QImage>();
    else if (value.metaType() == QMetaType::fromType<QPixmap>())
        source.pixels = value.value<QPixmap>().toImage();
    if (!validPixels(source.pixels))
        return Source{};
    source.pixels = source.pixels.copy();
    return source;
}

Result read(const Source &source)
{
    const bool encoded = !source.bytes.isEmpty() || !source.mimeType.isEmpty();
    if (int(!source.urls.isEmpty()) + int(encoded) + int(!source.pixels.isNull()) != 1)
        return {{}, invalidImage()};
    if (source.urls.size() > NoteLibrary::maxImages)
        return {{}, NoteLibrary::tr("Select up to 16 pictures per note.")};

    Result result;
    qsizetype remaining = NoteLibrary::maxTotalImageBytes;
    const auto count = source.urls.isEmpty() ? 1 : source.urls.size();
    for (qsizetype index = 0; index < count; ++index) {
        NoteLibrary::Image image;
        if (!source.urls.isEmpty()) {
            const auto error = readFile(source.urls.at(index), remaining, image);
            if (!error.isEmpty())
                return {{}, error};
        } else if (encoded) {
            image.mimeType = source.mimeType.toLower();
            image.bytes = source.bytes;
        } else {
            if (!validPixels(source.pixels))
                return {{}, invalidImage()};
            image.mimeType = "image/png";
            image.bytes = encodePng(source.pixels);
            if (image.bytes.isEmpty())
                return {{}, tooLarge()};
        }
        if (image.bytes.size() > NoteLibrary::maxImageBytes || image.bytes.size() > remaining)
            return {{}, tooLarge()};
        if (NoteImage::decode(image.bytes, image.mimeType).isNull())
            return {{}, invalidImage()};
        image.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        remaining -= image.bytes.size();
        result.images.append(std::move(image));
    }
    return result;
}

} // namespace HyprShelld::NoteImageImport
