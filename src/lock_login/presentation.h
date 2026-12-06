#pragma once

#include "color/color_core.h"
#include "config/lock_login_config.h"
#include <QDateTime>
#include <QRectF>
#include <QSizeF>
#include <QVector>
#include <optional>

namespace HyprShelld::LockLogin {

struct TimeDisplay {
    QString hourCycle = QStringLiteral("24h");
    QString locale;
    bool leadingZero = false;
    bool showPeriod = true;
    bool showSeconds = false;
    friend bool operator==(const TimeDisplay &, const TimeDisplay &) = default;
};

struct LayoutGeometry {
    QRectF clock;
    QRectF avatar;
    QRectF authentication;
    QRectF authenticationBody;
    QRectF authenticationReserved;
    QRectF controls;
    bool adjusted = false;
};

// Coordinates are logical, top-down. The authentication body excludes its
// outer border; the reserved rectangle also leaves room for native prompts.
LayoutGeometry resolveLayout(const LockLoginConfig &, const QSizeF &, qreal borderWidth);
LayoutGeometry previewLayout(const LockLoginConfig &, const QSizeF &, qreal borderWidth);
QString layoutError(const LockLoginConfig &, qreal borderWidth = 0);

struct OutputPresentation {
    QString connector;
    QSizeF logicalSize = {960, 540};
    QString wallpaperPath;
    QString avatarPath;
    // Native stock widgets use buffer pixels; layout and hsd-controls are logical.
    qreal scale = 1;
};

struct Presentation {
    LockLoginConfig layout;
    TimeDisplay time;
    Colors::Palette palette = Colors::defaults().dark;
    QString fontFamily = QStringLiteral("Sans");
    bool borderEnabled = true;
    int borderWidth = 1;
    int cornerRadius = 15;
    bool nativeControls = false;
    // Set by managed lock preparation only after an explicit Config1 opt-in.
    QString notificationHelper;
    QVector<OutputPresentation> outputs;
};

enum class Target { Lock, Login };

// The helper path is package-owned. Only prepared, metadata-free asset paths
// enter native configuration; no source wallpaper or account data is emitted.
std::optional<QByteArray> renderNative(const Presentation &, Target,
                                      const QString &clockHelper, QString &error);
bool safeNativeValue(const QString &value, qsizetype maximum = 4096);
QString escapeMarkup(const QString &text);
QByteArray encodeTimeDisplay(const TimeDisplay &);
std::optional<TimeDisplay> decodeTimeDisplay(const QByteArray &);

} // namespace HyprShelld::LockLogin
