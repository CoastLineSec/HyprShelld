#include "presentation.h"
#include "component/strict_json.h"
#include "config/time_preferences.h"
#include "config/wallpaper_config.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace HyprShelld::LockLogin {
namespace {
constexpr qreal margin = 24;
constexpr qreal errorSpace = 72;

QRectF anchored(const LockLoginPosition &position, QSizeF size, QSizeF screen)
{
    const auto &anchor = position.anchor;
    qreal x = (screen.width() - size.width()) / 2;
    qreal y = (screen.height() - size.height()) / 2;
    if (anchor.endsWith(QStringLiteral("left"))) x = margin;
    if (anchor.endsWith(QStringLiteral("right"))) x = screen.width() - size.width() - margin;
    if (anchor.startsWith(QStringLiteral("top"))) y = margin;
    if (anchor.startsWith(QStringLiteral("bottom"))) y = screen.height() - size.height() - margin;
    return {{x + position.offsetX, y + position.offsetY}, size};
}

bool safe(const LayoutGeometry &g, QSizeF screen)
{
    const QRectF bounds(margin, margin, screen.width() - 2 * margin, screen.height() - 2 * margin);
    const auto separated = [](QRectF left, QRectF right) {
        return !left.adjusted(-8, -8, 8, 8).intersects(right);
    };
    return bounds.contains(g.clock) && bounds.contains(g.avatar)
        && bounds.contains(g.authenticationReserved)
        && bounds.contains(g.controls)
        && separated(g.clock, g.avatar) && separated(g.clock, g.authenticationReserved)
        && separated(g.avatar, g.authenticationReserved)
        && separated(g.controls, g.clock) && separated(g.controls, g.avatar)
        && separated(g.controls, g.authenticationReserved);
}

LayoutGeometry rawLayout(const LockLoginConfig &layout, QSizeF screen, qreal border)
{
    LayoutGeometry g;
    g.clock = anchored(layout.clock, {std::min(420.0, screen.width() - 2 * margin), 80}, screen);
    g.avatar = anchored(layout.avatar, {80, 80}, screen);
    g.authenticationBody = anchored(layout.authentication,
        {std::min(360.0, screen.width() - 2 * margin - 2 * border), 64}, screen);
    g.authentication = g.authenticationBody.adjusted(-border, -border, border, border);
    g.authenticationReserved = g.authentication.adjusted(0, 0, 0, errorSpace);
    const auto controlsWidth = std::min(384.0, screen.width() - 2 * margin);
    g.controls = anchored(layout.controls, {controlsWidth, controlsWidth < 384 ? 132.0 : 84.0}, screen);
    return g;
}

QRectF notificationArea(const LayoutGeometry &geometry, const QSizeF &screen, bool nativeControls)
{
    const QList<QRectF> occupied{geometry.clock, geometry.avatar, geometry.authenticationReserved,
                                 nativeControls ? geometry.controls : QRectF{}};
    const QRectF bounds = QRectF(QPointF{}, screen).adjusted(12, 12, -12, -12);
    QList<qreal> rows{bounds.top()};
    for (const auto &widget : occupied) {
        if (!widget.isEmpty())
            rows.append(widget.bottom() + 12);
    }
    std::sort(rows.begin(), rows.end());
    // Prefer a full preview below the clock. Narrow outputs may have room along a side.
    for (const int width : {480, 320, 220}) {
        const QSizeF size{std::min<qreal>(width, bounds.width()), 84};
        for (const auto x : {bounds.center().x() - size.width() / 2, bounds.right() - size.width(), bounds.left()}) {
            for (const auto y : rows) {
                const QRectF area(QPointF{x, y}, size);
                if (bounds.contains(area) && std::ranges::none_of(occupied, [&](const QRectF &widget) {
                        return !widget.isEmpty() && area.adjusted(-8, -8, 8, 8).intersects(widget);
                    }))
                    return area;
            }
        }
    }
    return {};
}

QString decimal(qreal value) { return QString::number(value, 'f', 2); }
QString nativeColor(const Colors::Rgba &value) { return Colors::hyprlandRgba(value); }
QString shellQuote(QString value) { return u'\'' + value.replace(u'\'', QStringLiteral("'\\''")) + u'\''; }

Colors::Rgba opaqueRole(const Presentation &p, const QString &role)
{
    const auto base = p.palette.value(QStringLiteral("canvas"), Colors::defaults().dark.value(QStringLiteral("canvas")));
    auto opaque = base;
    opaque.alpha = 1;
    return Colors::composite(p.palette.value(role, opaque), opaque);
}

QString position(const QRectF &rectangle, QSizeF screen)
{
    return decimal(rectangle.center().x() - screen.width() / 2) + u','
        + decimal(screen.height() / 2 - rectangle.center().y());
}
}

LayoutGeometry resolveLayout(const LockLoginConfig &layout, const QSizeF &screen, qreal border)
{
    if (!std::isfinite(screen.width()) || !std::isfinite(screen.height())
        || screen.width() < 240 || screen.height() < 360 || screen.width() > 32768 || screen.height() > 32768)
        return {{}, {}, {}, {}, {}, {}, true};
    border = std::isfinite(border) ? std::clamp(border, 0.0, 20.0) : 0;
    auto g = rawLayout(layout, screen, border);
    if (safe(g, screen)) return g;
    // A small/hotplugged output must retain all essential interaction. Saved
    // intent remains untouched; only this output uses a compact vertical stack.
    const auto gap = screen.height() < 540 ? 8.0 : 16.0;
    auto clockHeight = screen.height() < 540 ? 56.0 : 80.0;
    auto avatarSize = screen.height() < 540 ? 56.0 : 80.0;
    const auto bodyWidth = std::min(360.0, screen.width() - 2 * margin - 2 * border);
    const auto controlsWidth = std::min(384.0, screen.width() - 2 * margin);
    const auto controlsHeight = controlsWidth < 384 ? 132.0 : 84.0;
    auto height = clockHeight + gap + avatarSize + gap + 64 + 2 * border + errorSpace + gap + controlsHeight;
    if (height > screen.height() - 24) {
        // On very small outputs, authentication and actionable controls take
        // precedence over the decorative avatar. Keep the saved intent intact.
        avatarSize = 0;
        clockHeight = 44;
        height = clockHeight + gap + 64 + 2 * border + errorSpace + gap + controlsHeight;
        if (height > screen.height() - 16) {
            clockHeight = 0;
            height = 64 + 2 * border + errorSpace + gap + controlsHeight;
        }
    }
    const auto top = std::max(8.0, (screen.height() - height) / 2);
    g.clock = {(screen.width() - std::min(420.0, screen.width() - 2 * margin)) / 2, top,
               std::min(420.0, screen.width() - 2 * margin), clockHeight};
    g.avatar = {(screen.width() - avatarSize) / 2, g.clock.bottom() + gap, avatarSize, avatarSize};
    g.authenticationBody = {(screen.width() - bodyWidth) / 2,
        (avatarSize > 0 ? g.avatar.bottom() + gap : clockHeight > 0 ? g.clock.bottom() + gap : top) + border, bodyWidth, 64};
    g.authentication = g.authenticationBody.adjusted(-border, -border, border, border);
    g.authenticationReserved = g.authentication.adjusted(0, 0, 0, errorSpace);
    g.controls = {(screen.width() - controlsWidth) / 2, g.authenticationReserved.bottom() + gap,
                  controlsWidth, controlsHeight};
    g.adjusted = true;
    return g;
}

LayoutGeometry previewLayout(const LockLoginConfig &layout, const QSizeF &screen, qreal border)
{
    if (!isValidLockLoginConfig(layout) || !std::isfinite(screen.width()) || !std::isfinite(screen.height())
        || screen.width() < 240 || screen.height() < 360 || screen.width() > 32768 || screen.height() > 32768
        || !std::isfinite(border) || border < 0 || border > 20) return {};
    return rawLayout(layout, screen, border);
}

QString layoutError(const LockLoginConfig &layout, qreal border)
{
    if (!isValidLockLoginConfig(layout)) return QStringLiteral("Choose valid anchors, offsets and background settings.");
    if (!std::isfinite(border) || border < 0 || border > 20)
        return QStringLiteral("The shell border width is unavailable.");
    if (!safe(rawLayout(layout, {960, 540}, border), {960, 540}))
        return QStringLiteral("Keep the clock, avatar, authentication area and controls separated and inside the preview. Leave space below authentication for messages.");
    return {};
}

bool safeNativeValue(const QString &value, qsizetype maximum)
{
    if (value.toUtf8().size() > maximum || value.trimmed() != value
        || QString::fromUtf8(value.toUtf8()) != value) return false;
    for (const auto c : value)
        if (c.isNull() || c.category() == QChar::Other_Control || c.category() == QChar::Other_Format
            || QStringLiteral("#$\\{}\n\r").contains(c)) return false;
    return true;
}

QString escapeMarkup(const QString &text)
{
    QString result = text.toHtmlEscaped();
    result.replace(u'\'', QStringLiteral("&apos;"));
    return result;
}

QByteArray encodeTimeDisplay(const TimeDisplay &time)
{
    if (!TimePreferences::isValidHourCycle(time.hourCycle) || !TimePreferences::isValidLocale(time.locale)) return {};
    return QJsonDocument(QJsonObject{{"hourCycle", time.hourCycle}, {"locale", time.locale},
        {"leadingZero", time.leadingZero}, {"showPeriod", time.showPeriod}, {"showSeconds", time.showSeconds}})
        .toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

std::optional<TimeDisplay> decodeTimeDisplay(const QByteArray &encoded)
{
    if (encoded.size() > 1024 || encoded.isEmpty()) return std::nullopt;
    const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) return std::nullopt;
    const auto result = Components::parseStrictJsonObject(decoded.decoded, {.maximumBytes = 768, .maximumDepth = 2});
    if (!result) return std::nullopt;
    const auto &o = *result.value;
    if (o.size() != 5 || !o.value("hourCycle").isString() || !o.value("locale").isString()
        || !o.value("leadingZero").isBool() || !o.value("showPeriod").isBool() || !o.value("showSeconds").isBool()) return std::nullopt;
    TimeDisplay time{o.value("hourCycle").toString(), o.value("locale").toString(),
        o.value("leadingZero").toBool(), o.value("showPeriod").toBool(), o.value("showSeconds").toBool()};
    if (encodeTimeDisplay(time) != encoded) return std::nullopt;
    return time;
}

std::optional<QByteArray> renderNative(const Presentation &p, Target target,
                                     const QString &clockHelper, QString &error)
{
    error = QStringLiteral("The lock presentation could not be rendered safely.");
    const auto clockData = encodeTimeDisplay(p.time);
    if (!isValidLockLoginConfig(p.layout) || clockData.isEmpty() || p.borderWidth < 0 || p.borderWidth > 20
        || p.cornerRadius < 0 || p.cornerRadius > 100 || !safeNativeValue(p.fontFamily, 256)
        || (!p.notificationHelper.isEmpty() && (!safeNativeValue(p.notificationHelper) || !QDir::isAbsolutePath(p.notificationHelper)))
        || p.fontFamily.isEmpty() || !safeNativeValue(clockHelper) || !QDir::isAbsolutePath(clockHelper)
        || p.outputs.size() > 32) return std::nullopt;
    for (auto it = p.palette.cbegin(); it != p.palette.cend(); ++it)
        if (!Colors::isRole(it.key()) || !Colors::isValid(it.value())) return std::nullopt;

    QString text = QStringLiteral("# Generated by HyprShelld. Changes apply to the next instance.\ngeneral {\n    hide_cursor = false\n    ignore_empty_input = false\n    immediate_render = true\n}\n");
    if (target == Target::Lock)
        text += QStringLiteral("auth {\n    pam {\n        enabled = true\n        module = hyprlock\n    }\n    fingerprint {\n        enabled = false\n    }\n}\n");
    const auto border = p.borderEnabled ? p.borderWidth : 0;
    const auto canvas = opaqueRole(p, QStringLiteral("canvas"));
    const auto card = opaqueRole(p, QStringLiteral("card"));
    auto foreground = p.palette.value(QStringLiteral("onSurface"), Colors::contrastForeground(card));
    if (Colors::contrastRatio(foreground, card) < 4.5) foreground = Colors::contrastForeground(card);
    const auto outline = p.palette.value(QStringLiteral("outline"), foreground);
    const auto primary = p.palette.value(QStringLiteral("primary"), foreground);
    const auto readable = [&](const QString &role) {
        const auto color = Colors::composite(p.palette.value(role, foreground), card);
        return Colors::contrastRatio(color, card) >= 4.5 ? color : foreground;
    };
    const auto checking = readable(QStringLiteral("primary"));
    const auto failure = readable(QStringLiteral("error"));
    const auto warning = readable(QStringLiteral("warning"));
    const auto nativeStatus = QStringLiteral("\n    swap_font_color = true\n    capslock_color = ")
        + nativeColor(warning) + QStringLiteral("\n    numlock_color = ") + nativeColor(foreground)
        + QStringLiteral("\n    bothlock_color = ") + nativeColor(warning);
    // Wildcard emergency interaction covers outputs attached after preparation.
    // Prepared output backgrounds hide it on known ports; an unseen port still
    // has an opaque, usable native field even if all original outputs vanished.
    text += QStringLiteral("background {\n    monitor = \n    path = \n    color = ")
        + nativeColor(canvas) + QStringLiteral("\n    blur_passes = 0\n    zindex = -4\n}\n");
    text += QStringLiteral("input-field {\n    monitor = \n    size = 70%,64\n    outline_thickness = ")
        + QString::number(border) + QStringLiteral("\n    inner_color = ") + nativeColor(card)
        + QStringLiteral("\n    outer_color = ") + nativeColor(outline)
        + QStringLiteral("\n    font_color = ") + nativeColor(foreground)
        + QStringLiteral("\n    check_color = ") + nativeColor(checking)
        + QStringLiteral("\n    fail_color = ") + nativeColor(failure)
        + QStringLiteral("\n    font_family = ") + p.fontFamily
        + QStringLiteral("\n    rounding = ") + QString::number(p.cornerRadius) + nativeStatus
        + QStringLiteral("\n    fade_on_empty = false\n    dots_center = true\n    fail_text = Authentication failed\n    check_text = Authenticating…\n    placeholder_text = ")
        + (target == Target::Lock ? QStringLiteral("$PAMPROMPT") : QStringLiteral("$GREETD_PROMPT"))
        + QStringLiteral("\n    position = 0,0\n    halign = center\n    valign = center\n    zindex = -3\n");
    if (target == Target::Login) text += QStringLiteral("    placeholder_text_username = Username\n");
    text += QStringLiteral("}\n");
    const auto values = p.outputs.isEmpty() ? QVector<OutputPresentation>{{}} : p.outputs;
    QSet<QString> seen;
    for (const auto &output : values) {
        if ((!output.connector.isEmpty() && !WallpaperSettings::isValidConnector(output.connector))
            || seen.contains(output.connector) || !safeNativeValue(output.wallpaperPath)
            || (!output.wallpaperPath.isEmpty() && !QDir::isAbsolutePath(output.wallpaperPath))
            || !safeNativeValue(output.avatarPath)
            || (!output.avatarPath.isEmpty() && !QDir::isAbsolutePath(output.avatarPath))) return std::nullopt;
        seen.insert(output.connector);
        const auto physical = output.logicalSize * output.scale;
        if (!std::isfinite(output.scale) || output.scale <= 0
            || !std::isfinite(physical.width()) || !std::isfinite(physical.height())
            || physical.width() <= 0 || physical.height() <= 0
            || physical.width() > 32768 || physical.height() > 32768) return std::nullopt;
        const auto geometry = resolveLayout(p.layout, output.logicalSize, border);
        if (geometry.authenticationBody.isEmpty()) return std::nullopt;
        // Stock native widgets consume buffer pixels; hsd-controls converts
        // its logical configuration itself. Apply each output's scale once.
        const auto pixels = [&](qreal value) { return decimal(value * output.scale); };
        const auto integerPixels = [&](int value) { return QString::number(qRound(value * output.scale)); };
        const auto start = [&](const QString &kind) { return kind + QStringLiteral(" {\n    monitor = ") + output.connector + u'\n'; };
        const auto place = [&](const QRectF &rect, bool logical = false) {
            const auto factor = logical ? 1.0 : output.scale;
            const QRectF native(rect.topLeft() * factor, rect.size() * factor);
            return QStringLiteral("    halign = center\n    valign = center\n    position = ")
                + position(native, output.logicalSize * factor) + u'\n';
        };
        text += start(QStringLiteral("background")) + QStringLiteral("    path = ") + output.wallpaperPath
            + QStringLiteral("\n    color = ") + nativeColor(canvas) + QStringLiteral("\n    blur_size = 8\n    blur_passes = ")
            + QString::number(p.layout.backgroundBlur) + QStringLiteral("\n    brightness = 1")
            + QStringLiteral("\n    contrast = 1\n    noise = 0\n    vibrancy = 0\n}\n");
        text += start(QStringLiteral("shape")) + QStringLiteral("    size = 100%,100%\n    color = ")
            + nativeColor({0, 0, 0, p.layout.backgroundDim})
            + QStringLiteral("\n    rounding = 0\n    border_size = 0\n    position = 0,0\n    halign = center\n    valign = center\n    zindex = 0\n}\n");
        // Opaque local text surfaces retain contrast even with a bright image.
        const auto shape = [&](QRectF rect, int radius) {
            return start(QStringLiteral("shape")) + QStringLiteral("    size = ") + pixels(rect.width()) + u',' + pixels(rect.height())
                + QStringLiteral("\n    color = ") + nativeColor(card) + QStringLiteral("\n    rounding = ") + integerPixels(radius)
                + QStringLiteral("\n    border_size = 0\n    zindex = 1\n") + place(rect) + QStringLiteral("}\n");
        };
        if (!geometry.clock.isEmpty()) {
        text += shape(geometry.clock, p.cornerRadius);
        // Native periodic commands are relative to label creation, not the
        // minute boundary. A minute interval would leave minute-only clocks
        // stale for up to 59 seconds after each actual change.
        text += start(QStringLiteral("label")) + QStringLiteral("    text = cmd[update:1000] ") + shellQuote(clockHelper)
            + QStringLiteral(" --data ") + QString::fromLatin1(clockData) + QStringLiteral("\n    color = ") + nativeColor(foreground)
            + QStringLiteral("\n    font_family = ") + p.fontFamily + QStringLiteral("\n    font_size = ")
            + integerPixels(geometry.clock.height() < 80 ? 28 : 40) + QStringLiteral("\n    zindex = 2\n") + place(geometry.clock) + QStringLiteral("}\n");
        }
        if (target == Target::Lock && !p.notificationHelper.isEmpty()) {
            const auto area = notificationArea(geometry, output.logicalSize, p.nativeControls);
            if (!area.isEmpty()) {
                const auto fontSize = QString::number(std::max(1, qRound(12 * output.scale)));
                text += start(QStringLiteral("label")) + QStringLiteral("    text = cmd[update:1000] ")
                    + shellQuote(p.notificationHelper) + u' ' + QString::number(std::max(1, qFloor((area.width() - 12) * output.scale)))
                    + u' ' + fontSize + u' ' + shellQuote(p.fontFamily) + u' ' + Colors::hex(card).sliced(1)
                    + QStringLiteral("\n    font_family = ") + p.fontFamily + QStringLiteral("\n    font_size = ") + fontSize
                    + QStringLiteral("\n    color = ") + nativeColor(foreground)
                    + QStringLiteral("\n    text_align = center\n    zindex = 2\n") + place(area) + QStringLiteral("}\n");
            }
        }
        if (!geometry.avatar.isEmpty() && !output.avatarPath.isEmpty()) {
            text += start(QStringLiteral("image")) + QStringLiteral("    path = ") + output.avatarPath
                + QStringLiteral("\n    size = ") + QString::number(qRound(geometry.avatar.width() * output.scale))
                + QStringLiteral("\n    rounding = -1\n    border_size = 0\n    zindex = 2\n") + place(geometry.avatar) + QStringLiteral("}\n");
        } else if (!geometry.avatar.isEmpty()) {
            text += shape(geometry.avatar, qRound(geometry.avatar.width() / 2));
            text += start(QStringLiteral("label")) + QStringLiteral("    text = ●\n    font_family = ") + p.fontFamily
                + QStringLiteral("\n    font_size = ") + integerPixels(24) + QStringLiteral("\n    zindex = 2\n    color = ") + nativeColor(primary) + u'\n' + place(geometry.avatar) + QStringLiteral("}\n");
        }
        text += start(QStringLiteral("input-field")) + QStringLiteral("    size = ") + pixels(geometry.authenticationBody.width()) + u',' + pixels(geometry.authenticationBody.height())
            + QStringLiteral("\n    outline_thickness = ") + integerPixels(border)
            + QStringLiteral("\n    inner_color = ") + nativeColor(card) + QStringLiteral("\n    outer_color = ") + nativeColor(outline)
            + QStringLiteral("\n    font_color = ") + nativeColor(foreground) + QStringLiteral("\n    check_color = ") + nativeColor(checking)
            + QStringLiteral("\n    fail_color = ") + nativeColor(failure) + QStringLiteral("\n    font_family = ") + p.fontFamily
            + QStringLiteral("\n    rounding = ") + integerPixels(p.cornerRadius) + nativeStatus
            + QStringLiteral("\n    fade_on_empty = false\n    dots_center = true\n    dots_size = 0.22\n    fail_text = Authentication failed\n    check_text = Authenticating…\n    placeholder_text = ")
            + (target == Target::Lock ? QStringLiteral("$PAMPROMPT") : QStringLiteral("$GREETD_PROMPT")) + QStringLiteral("\n    zindex = 2\n");
        if (target == Target::Login) text += QStringLiteral("    placeholder_text_username = Username\n");
        text += place(geometry.authenticationBody) + QStringLiteral("}\n");
        if (target == Target::Login) {
            const QRectF session(geometry.authentication.left(), geometry.authentication.bottom() + 8,
                                 geometry.authentication.width(), 24);
            const QRectF notice(session.translated(0, 30));
            text += shape(QRectF(session.topLeft(), QSizeF(session.width(), 54)), p.cornerRadius);
            for (const auto &label : {std::pair{session, QStringLiteral("$GREETD_SESSION")},
                                      std::pair{notice, QStringLiteral("$HSD_STARTUP_NOTICE")}})
                text += start(QStringLiteral("label")) + QStringLiteral("    text = ") + label.second
                    + QStringLiteral("\n    font_size = ") + integerPixels(12) + QStringLiteral("\n    font_family = ") + p.fontFamily
                    + QStringLiteral("\n    color = ") + nativeColor(foreground)
                    + QStringLiteral("\n    zindex = 2\n    hide_when_empty = true\n") + place(label.first) + QStringLiteral("}\n");
        }
        if (p.nativeControls) {
            text += start(QStringLiteral("hsd-controls")) + QStringLiteral("    size = ")
                + decimal(geometry.controls.width()) + u',' + decimal(geometry.controls.height())
                + QStringLiteral("\n    font_family = ") + p.fontFamily
                + QStringLiteral("\n    font_size = 11\n    foreground = ") + nativeColor(foreground)
                + QStringLiteral("\n    background = ") + nativeColor(card)
                + QStringLiteral("\n    primary = ") + nativeColor(checking) + u'\n'
                + place(geometry.controls, true) + QStringLiteral("}\n");
        }
    }
    if (text.toUtf8().size() > 64 * 1024) return std::nullopt;
    error.clear();
    return text.toUtf8();
}
} // namespace HyprShelld::LockLogin
