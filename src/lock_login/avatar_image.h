#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>
#include <QPainter>

namespace HyprShelld::LockLogin {

// Both the non-authenticating Settings preview and the native asset preparer
// draw this same neutral account symbol. The caller owns icon-theme selection.
inline QImage renderAvatar(const QColor &foreground, const QColor &background, bool useThemeIcon = true)
{
    QImage image(160, 160, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(background);
    painter.drawEllipse(image.rect());
    const auto icon = useThemeIcon ? QIcon::fromTheme(QStringLiteral("avatar-default-symbolic")) : QIcon{};
    if (!icon.isNull()) {
        auto mask = icon.pixmap(96, 96).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QPainter tint(&mask);
        tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
        tint.fillRect(mask.rect(), foreground);
        tint.end();
        painter.drawImage(QRect(32, 32, 96, 96), mask);
    } else {
        painter.setBrush(foreground);
        painter.drawEllipse(QRectF(58, 32, 44, 44));
        painter.drawRoundedRect(QRectF(39, 88, 82, 44), 22, 22);
    }
    return image;
}

} // namespace HyprShelld::LockLogin
