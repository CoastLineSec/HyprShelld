#include "maps.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QUrl>

namespace HyprShelld {
namespace {

QUrl mapUrl(const QString &provider, const QString &destination, bool directions)
{
    if ((provider != u"apple" && provider != u"google") || destination.size() > 512
        || !destination.isValidUtf16())
        return {};

    // Meeting URLs, email addresses and invisible direction changes can all
    // occur in imported LOCATION text. Keep these out of map lookups.
    static const QRegularExpression unsafe(
        QStringLiteral(R"([@<>\\]|[\p{Cf}\p{Cc}]|//|\b[a-z][a-z0-9+.\-]*:(?=\S)|\bwww\.|)"
                       R"(\b[\w-]+\.(?:[a-z]{2,63})(?:/|\b))"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression hasText(QStringLiteral(R"([\p{L}\p{N}])"));
    const QString place = destination.simplified();
    if (!hasText.match(place).hasMatch() || unsafe.match(place).hasMatch())
        return {};

    static const QRegularExpression pair(
        QStringLiteral(R"(^([+-]?\d{1,3}(?:\.\d+)?) *, *([+-]?\d{1,3}(?:\.\d+)?)$)"));
    const auto match = pair.match(place);
    QString value = place;
    if (match.hasMatch()) {
        const auto latitude = match.captured(1);
        const auto longitude = match.captured(2);
        if (qAbs(latitude.toDouble()) > 90 || qAbs(longitude.toDouble()) > 180)
            return {};
        value = latitude + u',' + longitude;
    } else {
        static const QRegularExpression ambiguous(QStringLiteral(R"(^[-+\d.,; ]+$)"));
        if (ambiguous.match(place).hasMatch()
            && (place.contains(u',') || place.contains(u';') || place.contains(u'.')))
            return {};
    }

    // All syntax, including the provider host, comes from fixed templates.
    // Treat '%' and '+' in a destination as literal characters.
    QByteArray url;
    if (provider == u"apple") {
        if (directions)
            url = "https://maps.apple.com/directions?destination=";
        else if (match.hasMatch())
            url = "https://maps.apple.com/place?coordinate=";
        else
            url = "https://maps.apple.com/search?query=";
    } else {
        url = directions ? "https://www.google.com/maps/dir/?api=1&destination="
                         : "https://www.google.com/maps/search/?api=1&query=";
    }
    const auto encoded = QUrl::toPercentEncoding(value);
    // Reserve enough room for the longest provider prefix even when the
    // chooser has not been opened. Every offered action must fit in 2048 bytes.
    constexpr auto longestPrefix = QByteArrayView("https://www.google.com/maps/dir/?api=1&destination=");
    if (encoded.size() + longestPrefix.size() > 2048)
        return {};
    return QUrl::fromEncoded(url + encoded, QUrl::StrictMode);
}
} // namespace

bool Maps::canOpen(const QString &destination) const
{
    return mapUrl(QStringLiteral("google"), destination, true).isValid();
}

bool Maps::open(const QString &provider, const QString &destination, bool directions) const
{
    const QUrl url = mapUrl(provider, destination, directions);
    return url.isValid() && QDesktopServices::openUrl(url);
}

void Maps::copy(const QString &text) const
{
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}
} // namespace HyprShelld
