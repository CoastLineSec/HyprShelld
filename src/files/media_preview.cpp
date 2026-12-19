#include "media_preview.h"

#include <QCache>
#include <QDeadlineTimer>
#include <QFile>
#include <QImage>
#include <QMutex>
#include <QProcess>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QScopeGuard>
#include <QUrl>

#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr int thumbnailEdge = 176;
constexpr int previewEdge = 1200;
constexpr int textLimit = 32768;

// Only decode ordinary local files. A link anywhere in the path, a remote
// mount, an unknown filesystem or a hidden component keeps the default icon.
bool local(int fd)
{
    struct statfs fs{};
    if (::fstatfs(fd, &fs) != 0)
        return false;
    switch (fs.f_type) {
    case BTRFS_SUPER_MAGIC:
    case EXT4_SUPER_MAGIC:
    case EXFAT_SUPER_MAGIC:
    case F2FS_SUPER_MAGIC:
    case MSDOS_SUPER_MAGIC:
    case OVERLAYFS_SUPER_MAGIC:
    case TMPFS_MAGIC:
    case XFS_SUPER_MAGIC:
    case 0x5346544e: // NTFS
    case 0x2fc12fc1: // ZFS
        return true;
    default:
        return false;
    }
}

int openItem(const QString &path, struct stat &st)
{
    if (!path.startsWith('/') || path.size() > 4096 || path.contains("/.") || path.contains("//")
        || path.contains(QChar::Null) || path.startsWith("/run/user/"))
        return -1;
    const auto name = QFile::encodeName(path);
    if (QFile::decodeName(name) != path)
        return -1;
    struct open_how how{};
    how.flags = O_CLOEXEC | O_PATH;
    how.resolve = RESOLVE_NO_SYMLINKS | RESOLVE_NO_MAGICLINKS;
    const int pinned = ::syscall(SYS_openat2, AT_FDCWD, name.constData(), &how, sizeof how);
    if (pinned < 0)
        return -1;
    const auto close = qScopeGuard([&] { ::close(pinned); });
    if (::fstat(pinned, &st) || !S_ISREG(st.st_mode) || st.st_size <= 0 || !local(pinned))
        return -1;
    return ::open(("/proc/self/fd/" + QByteArray::number(pinned)).constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
}

bool sameRevision(int fd, const struct stat &before)
{
    struct stat after{};
    return !::fstat(fd, &after) && after.st_size == before.st_size
        && after.st_ctim.tv_sec == before.st_ctim.tv_sec && after.st_ctim.tv_nsec == before.st_ctim.tv_nsec;
}

// Accept only a single tightly packed RGB raster from the isolated decoder.
// Never feed the decoder's output through another image codec in the UI.
QImage raster(const QByteArray &data, int edge)
{
    if (!data.startsWith("P6\n"))
        return {};
    const auto end = data.indexOf("\n255\n", 3);
    if (end < 6 || end > 18)
        return {};
    const auto parts = data.sliced(3, end - 3).split(' ');
    if (parts.size() != 2)
        return {};
    const int w = parts.first().toInt(), h = parts.last().toInt();
    if (w <= 0 || h <= 0 || w > edge || h > edge || 3 * w * h != data.size() - end - 5)
        return {};
    QImage image(w, h, QImage::Format_RGB888);
    if (image.isNull())
        return {};
    for (int row = 0; row < h; ++row)
        memcpy(image.scanLine(row), data.constData() + end + 5 + row * w * 3, w * 3);
    return image;
}

QImage render(int fd, const QString &kind, bool small, int offset)
{
    const int edge = small ? thumbnailEdge : previewEdge;
    const auto size = QString::number(edge);
    QStringList args{"--unshare-all", "--die-with-parent", "--new-session", "--cap-drop", "ALL", "--clearenv",
        "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib", "/lib64",
        "--dev", "/dev", "--ro-bind-fd", QString::number(fd), "/item"};
    if (kind == "pdf") {
        const auto page = QString::number(offset + 1);
        args << "--ro-bind-try" << "/etc/fonts" << "/etc/fonts" << "--remount-ro" << "/" << "--"
             << "/usr/bin/pdftoppm" << "-q" << "-scale-to" << size << "-singlefile"
             << "-f" << page << "-l" << page << "/item";
    } else {
        args << "--remount-ro" << "/" << "--" << "/usr/bin/ffmpeg" << "-v" << "error" << "-nostdin"
             << "-max_alloc" << "134217728" << "-max_pixels" << "48000000"
             << "-threads" << "1" << "-filter_threads" << "1" << "-protocol_whitelist" << "file";
        if (offset)
            args << "-ss" << QString::number(offset);
        args << "-i" << "/item" << "-frames:v" << "1" << "-an" << "-sn" << "-dn"
             << "-vf" << QString("scale=%1:%1:force_original_aspect_ratio=decrease").arg(size)
             << "-threads" << "1" << "-c:v" << "ppm" << "-f" << "image2pipe" << "pipe:1";
    }
    QProcess process;
    process.setProgram("/usr/bin/bwrap");
    process.setArguments(args);
    process.setProcessEnvironment(QProcessEnvironment{});
    process.setWorkingDirectory("/");
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.setChildProcessModifier([fd, &process] {
        const struct rlimit memory{1536ULL << 20, 1536ULL << 20};
        const struct rlimit seconds{3, 3};
        const struct rlimit core{0, 0};
        if (::fcntl(fd, F_SETFD, 0) || ::setrlimit(RLIMIT_AS, &memory)
            || ::setrlimit(RLIMIT_CPU, &seconds) || ::setrlimit(RLIMIT_CORE, &core))
            process.failChildProcessModifier("preview limits", errno);
    });
    const QDeadlineTimer deadline(small ? 2500 : 4200);
    process.start();
    if (!process.waitForStarted(deadline.remainingTime()))
        return {};
    const int limit = 3 * edge * edge + 32;
    QByteArray bytes;
    while (process.state() != QProcess::NotRunning) {
        if (deadline.hasExpired() || bytes.size() > limit) {
            process.kill();
            process.waitForFinished(1000);
            return {};
        }
        process.waitForReadyRead(deadline.remainingTime());
        bytes += process.readAllStandardOutput();
    }
    bytes += process.readAllStandardOutput();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() || bytes.size() > limit)
        return {};
    return raster(bytes, edge);
}

class Provider final : public QQuickImageProvider {
public:
    Provider() : QQuickImageProvider(Image, ForceAsynchronousImageLoading) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QMutexLocker lock(&mutex);
        QImage image = load(id);
        if (image.isNull()) {
            // A missing decoder or unsupported file falls back without logging a path.
            image = QImage(1, 1, QImage::Format_ARGB32);
            image.fill(Qt::transparent);
        }
        if (size)
            *size = image.size();
        return image;
    }

private:
    QImage load(const QString &id)
    {
        if (id.size() > 20000)
            return {};
        const auto parts = id.split('/');
        if (parts.size() != 5 || (parts[0] != "thumb" && parts[0] != "preview"))
            return {};
        const bool small = parts[0] == "thumb";
        const auto &kind = parts[1];
        if (kind != "image" && kind != "video" && (kind != "pdf" || small))
            return {};
        bool valid = false;
        const int offset = parts[2].toInt(&valid);
        if (!valid || offset < 0 || offset > 86400 || ((small || kind == "image") && offset))
            return {};
        const auto path = QUrl::fromPercentEncoding(parts.last().toLatin1().replace('_', '%'));
        struct stat st{};
        const int fd = openItem(path, st);
        if (fd < 0)
            return {};
        const auto close = qScopeGuard([&] { ::close(fd); });
        if (st.st_size > (kind == "video" ? 64LL << 30 : 96LL << 20))
            return {};
        const auto key = QString("%1:%2:%3:%4:%5:%6:%7:%8").arg(st.st_dev).arg(st.st_ino)
            .arg(st.st_ctim.tv_sec).arg(st.st_ctim.tv_nsec).arg(st.st_size).arg(kind).arg(small).arg(offset);
        if (const auto *stored = cache.object(key))
            return *stored;
        const auto image = render(fd, kind, small, offset);
        if (!sameRevision(fd, st))
            return {};
        cache.insert(key, new QImage(image), qMax<qsizetype>(32768, image.sizeInBytes()));
        return image;
    }

    QMutex mutex;
    QCache<QString, QImage> cache{24 * 1024 * 1024};
};
}

void MediaPreview::install(QQmlEngine *engine)
{
    engine->addImageProvider("filesmedia", new Provider);
}

QString MediaPreview::text(const QString &path)
{
    struct stat st{};
    const int fd = openItem(path, st);
    if (fd < 0)
        return {};
    const auto close = qScopeGuard([&] { ::close(fd); });
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(textLimit);
    if (!sameRevision(fd, st) || bytes.contains('\0'))
        return {};
    if (st.st_size > textLimit) {
        for (int i = 0; i < 3 && !bytes.isValidUtf8(); ++i)
            bytes.chop(1);
    }
    if (!bytes.isValidUtf8())
        return {};
    return QString::fromUtf8(bytes) + (st.st_size > textLimit ? QStringLiteral("\n…") : QString());
}

} // namespace HyprShelld
