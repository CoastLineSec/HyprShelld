#include "note_image.h"

#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QtEndian>

namespace HyprShelld::NoteImage {
namespace {

constexpr qsizetype maxBytes = 8 * 1024 * 1024;
constexpr QSize bounds(1600, 1200);

bool allowed(QSize size)
{
    return !size.isEmpty() && size.width() <= 8192 && size.height() <= 8192
        && qint64(size.width()) * size.height() <= 16'000'000;
}

QByteArray staticPng(QByteArrayView bytes)
{
    if (!bytes.startsWith("\x89PNG\r\n\x1a\n"))
        return {};
    QByteArray input = bytes.first(8).toByteArray();
    bytes = bytes.sliced(8);
    while (bytes.size() >= 12) {
        const qsizetype length = qFromBigEndian<quint32>(bytes.data());
        const auto type = bytes.sliced(4, 4);
        // A PNG reader can silently show the first frame of an APNG.
        if (length > bytes.size() - 12 || type == "acTL" || type == "fcTL" || type == "fdAT")
            return {};
        // Do not inflate embedded profiles or text just to display a note.
        if (type != "iCCP" && type != "iTXt" && type != "tEXt" && type != "zTXt")
            input.append(bytes.data(), length + 12);
        bytes = bytes.sliced(length + 12);
        if (type == "IEND")
            return length == 0 && bytes.isEmpty() ? input : QByteArray{};
    }
    return {};
}

bool simpleWebp(QByteArrayView bytes)
{
    // One static VP8 or VP8L payload only. No animation or extended container.
    if (bytes.size() < 20 || !bytes.startsWith("RIFF") || bytes.sliced(8, 4) != "WEBP"
        || qFromLittleEndian<quint32>(bytes.data() + 4) != bytes.size() - 8)
        return false;
    const auto type = bytes.sliced(12, 4);
    const qsizetype size = qFromLittleEndian<quint32>(bytes.data() + 16);
    return (type == "VP8 " || type == "VP8L") && size > 0 && size + (size & 1) == bytes.size() - 20;
}

QImage readRaster(const QByteArray &bytes, const QByteArray &mimeType, QSize limit)
{
    if (bytes.isEmpty() || bytes.size() > maxBytes || mimeType.size() > 10)
        return {};
    const auto type = mimeType.toLower();
    QByteArray data = bytes;
    QByteArray format;
    if (type == "image/png") {
        data = staticPng(bytes);
        if (data.isEmpty())
            return {};
        format = "png";
    } else if (type == "image/jpeg" && bytes.startsWith("\xff\xd8\xff") && bytes.endsWith("\xff\xd9")) {
        format = "jpeg";
    } else if (type == "image/webp" && simpleWebp(bytes)) {
        format = "webp";
    } else {
        return {};
    }

    QBuffer input(&data);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input, format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (!allowed(size) || reader.imageCount() != 1)
        return {};
    const bool rotated = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
    if (rotated)
        limit.transpose();
    if (!limit.isEmpty() && (size.width() > limit.width() || size.height() > limit.height()))
        reader.setScaledSize(size.scaled(limit, Qt::KeepAspectRatio).expandedTo({1, 1}));
    const auto image = reader.read();
    if (limit.isEmpty() && image.size() != (rotated ? size.transposed() : size))
        return {};
    return image;
}

} // namespace

QImage decode(const QByteArray &bytes, const QByteArray &mimeType)
{
    const auto image = readRaster(bytes, mimeType, bounds);
    if (image.isNull() || image.width() > bounds.width() || image.height() > bounds.height())
        return {};

    // Only the rendered pixels enter the document, never embedded metadata.
    QImage preview(image.size(), QImage::Format_ARGB32_Premultiplied);
    if (preview.isNull())
        return {};
    preview.fill(Qt::transparent);
    QPainter painter(&preview);
    painter.drawImage(preview.rect(), image);
    painter.end();
    return preview;
}

QImage decodeFull(const QByteArray &bytes, const QByteArray &mimeType)
{
    const auto image = readRaster(bytes, mimeType, {});
    if (image.isNull())
        return {};

    // Copy only the raster and its palette. Painting into the 8-bit preview
    // format would round low-alpha colors and discard 16-bit channel precision.
    const QImage raster(image.constBits(), image.width(), image.height(), image.bytesPerLine(), image.format());
    auto pixels = raster.copy();
    if (!pixels.isNull() && image.colorCount())
        pixels.setColorTable(image.colorTable());
    return pixels;
}

} // namespace HyprShelld::NoteImage
