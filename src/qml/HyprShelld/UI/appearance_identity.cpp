#include "appearance_identity.h"
#include "lock_login/avatar_image.h"
#include <QBuffer>

#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QVariantMap>
#include <fontconfig/fontconfig.h>

#include <algorithm>

namespace HyprShelld {
QUrl AppearanceIdentity::neutralAvatarSource(const QColor &foreground, const QColor &background) const
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly)
        || !LockLogin::renderAvatar(foreground, background, false).save(&buffer, "PNG")) return {};
    return QUrl(QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64()));
}
QUrl AppearanceIdentity::avatarSource(const QColor &foreground, const QColor &background) const
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly)
        || !LockLogin::renderAvatar(foreground, background).save(&buffer, "PNG")) return {};
    return QUrl(QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64()));
}
namespace {

QStringList systemFonts()
{
    QStringList result;
    auto *pattern = FcPatternCreate();
    auto *objects = FcObjectSetBuild(FC_FAMILY, FC_FILE, nullptr);
    auto *fonts = pattern && objects ? FcFontList(nullptr, pattern, objects) : nullptr;
    if (fonts) {
        for (int index = 0; index < fonts->nfont; ++index) {
            FcChar8 *file = nullptr;
            if (FcPatternGetString(fonts->fonts[index], FC_FILE, 0, &file) != FcResultMatch)
                continue;
            const auto canonical = QFileInfo(QString::fromUtf8(reinterpret_cast<const char *>(file))).canonicalFilePath();
            if (!canonical.startsWith(QStringLiteral("/usr/share/fonts/"))
                && !canonical.startsWith(QStringLiteral("/usr/local/share/fonts/")))
                continue;
            FcChar8 *family = nullptr;
            for (int name = 0; FcPatternGetString(fonts->fonts[index], FC_FAMILY, name, &family)
                 == FcResultMatch; ++name) {
                const auto value = QString::fromUtf8(reinterpret_cast<const char *>(family));
                if (!value.isEmpty() && value.size() <= 128)
                    result.append(value);
            }
        }
        FcFontSetDestroy(fonts);
    }
    if (objects) FcObjectSetDestroy(objects);
    if (pattern) FcPatternDestroy(pattern);
    result.removeDuplicates();
    result.sort(Qt::CaseInsensitive);
    return result;
}

QStringList systemIcons()
{
    QStringList result;
    for (const auto &base : {QStringLiteral("/usr/share/icons"),
                             QStringLiteral("/usr/local/share/icons")}) {
        const QDir directory(base);
        for (const auto &entry : directory.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const auto canonical = entry.canonicalFilePath();
            if (!canonical.startsWith(base + QLatin1Char('/'))
                || !QFileInfo::exists(canonical + QStringLiteral("/index.theme")))
                continue;
            if (entry.fileName().size() <= 128)
                result.append(entry.fileName());
        }
    }
    result.removeDuplicates();
    result.sort(Qt::CaseInsensitive);
    return result;
}

QVariantList choices(const QStringList &values)
{
    QVariantList result{QVariantMap{{QStringLiteral("value"), QString()},
                                  {QStringLiteral("label"), AppearanceIdentity::tr("Desktop default")}}};
    for (const auto &value : values)
        result.append(QVariantMap{{QStringLiteral("value"), value},
                                  {QStringLiteral("label"), value}});
    return result;
}

} // namespace

AppearanceIdentity::AppearanceIdentity(QObject *parent)
    : QObject(parent), defaultFont_(QGuiApplication::font()),
      defaultIconTheme_(QIcon::themeName()), systemFonts_(systemFonts()),
      systemIcons_(systemIcons())
{
}

QString AppearanceIdentity::effectiveFontFamily() const
{
    return !fontFamily_.isEmpty() && fontAvailable() ? fontFamily_ : defaultFont_.family();
}
QString AppearanceIdentity::effectiveIconTheme() const
{
    return !iconTheme_.isEmpty() && iconsAvailable() ? iconTheme_ : defaultIconTheme_;
}
QVariantList AppearanceIdentity::fontChoices() const { return choices(systemFonts_); }
QVariantList AppearanceIdentity::iconChoices() const { return choices(systemIcons_); }
bool AppearanceIdentity::fontAvailable() const
{
    return fontFamily_.isEmpty() || systemFonts_.contains(fontFamily_);
}
bool AppearanceIdentity::iconsAvailable() const
{
    return iconTheme_.isEmpty() || systemIcons_.contains(iconTheme_);
}
void AppearanceIdentity::setFontFamily(const QString &value)
{
    if (fontFamily_ == value) return;
    fontFamily_ = value;
    auto font = defaultFont_;
    font.setFamily(effectiveFontFamily());
    QGuiApplication::setFont(font);
    emit changed();
}
void AppearanceIdentity::setIconTheme(const QString &value)
{
    if (iconTheme_ == value) return;
    iconTheme_ = value;
    QIcon::setThemeName(effectiveIconTheme());
    // Data-URL icon projections also need to discard their old theme cache.
    QEvent event(QEvent::ThemeChange);
    QCoreApplication::sendEvent(QCoreApplication::instance(), &event);
    emit changed();
}

} // namespace HyprShelld
