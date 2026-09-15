#pragma once

#include <QBuffer>
#include <QColorSpace>
#include <QImage>
#include <QPainter>
#include <cmath>

namespace HyprShelld::Login {
inline constexpr qsizetype maximumSanitizedBytes = 8 * 1024 * 1024;
inline constexpr qint64 maximumSanitizedPixels = 4 * 1024 * 1024;

// Called only in bounded, unprivileged image workers. Painting into a new
// opaque image drops text, EXIF, ICC, file names and all source metadata.
inline QByteArray sanitizeImage(QImage image)
{
    if (image.isNull()) return {};
    if (image.colorSpace().isValid()) {
        image = image.convertedToColorSpace(QColorSpace::SRgb);
        if (image.isNull()) return {};
    }
    auto size = image.size();
    size.scale(2560, 2560, Qt::KeepAspectRatio);
    if (qint64(size.width()) * size.height() > maximumSanitizedPixels) {
        const auto ratio = std::sqrt(double(maximumSanitizedPixels) / (double(size.width()) * size.height()));
        size = QSize(int(size.width() * ratio), int(size.height() * ratio));
    }
    if (image.width() <= size.width() && image.height() <= size.height()) size = image.size();
    QImage clean(size, QImage::Format_RGB32);
    if (clean.isNull()) return {};
    clean.fill(Qt::black);
    {
        QPainter painter(&clean);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(clean.rect(), image);
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !clean.save(&buffer, "PNG") || bytes.size() > maximumSanitizedBytes) return {};
    return bytes;
}
}
