#include "media_cover.h"

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QUrl>
#include <QtConcurrentRun>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
constexpr int maxBytes = 8 * 1024 * 1024;
constexpr int maxPixels = 16 * 1024 * 1024;

// MPRIS metadata is supplied by other applications. Never send its URLs to
// a network loader or let Qt resolve them against a shell image provider.
QByteArray coverBytes(const QString &source)
{
    if (source.startsWith(u"data:image/")) {
        const auto comma = source.indexOf(u',');
        const auto type = source.first(comma < 0 ? 0 : comma);
        if (type != u"data:image/png;base64" && type != u"data:image/jpeg;base64"
            && type != u"data:image/webp;base64")
            return {};
        return QByteArray::fromBase64(source.sliced(comma + 1).toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    }
    if (source.size() > 16384) return {};
    const QUrl url(source, QUrl::StrictMode);
    const auto path = url.toLocalFile();
    if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty()
        || !path.startsWith(u'/') || path.contains(QChar::Null))
        return {};
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return {};
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    struct stat status {};
    if (::fstat(fd, &status) || !S_ISREG(status.st_mode) || status.st_size <= 0 || status.st_size > maxBytes)
        return {};
    return file.read(maxBytes + 1);
}

QImage readCover(const QString &source)
{
    auto bytes = coverBytes(source);
    if (bytes.isEmpty() || bytes.size() > maxBytes) return {};
    QByteArray format;
    if (bytes.startsWith("\x89PNG\r\n\x1a\n")) format = "png";
    else if (bytes.startsWith("\xff\xd8\xff")) format = "jpeg";
    else if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") format = "webp";
    else return {};
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    const auto size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > maxPixels) return {};
    if (size.width() > 320 || size.height() > 320)
        reader.setScaledSize(size.scaled(320, 320, Qt::KeepAspectRatio).expandedTo({1, 1}));
    reader.setAutoTransform(true);
    return reader.read();
}
} // namespace

MediaCover::MediaCover(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    connect(&pending_, &QFutureWatcher<QImage>::finished, this, [this] {
        loading_ = false;
        if (changed_) {
            load();
            return;
        }
        image_ = pending_.result();
        if (ready()) {
            update();
            emit readyChanged();
        }
    });
}

void MediaCover::setSource(const QString &source)
{
    const auto next = source.size() > (maxBytes + 2) / 3 * 4 + 64 ? QString{} : source;
    if (next == source_) return;
    source_ = next;
    if (ready()) {
        image_ = {};
        update();
        emit readyChanged();
    }
    emit sourceChanged();
    // Coalesce track changes while the worker is decoding the last cover.
    if (loading_) changed_ = true;
    else load();
}

void MediaCover::load()
{
    changed_ = false;
    if (source_.isEmpty()) return;
    loading_ = true;
    pending_.setFuture(QtConcurrent::run(readCover, source_));
}

void MediaCover::paint(QPainter *painter)
{
    if (!ready()) return;
    QPainterPath clip;
    const auto radius = qMin(12.0, width() * 0.22);
    clip.addRoundedRect(boundingRect(), radius, radius);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->setClipPath(clip);
    const auto side = qMin(image_.width(), image_.height());
    painter->drawImage(boundingRect(), image_, QRectF((image_.width() - side) / 2.0,
                                                     (image_.height() - side) / 2.0, side, side));
}

} // namespace HyprShelld
