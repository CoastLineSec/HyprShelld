#pragma once

#include <QDesktopServices>
#include <QUrl>
#include <QVariantList>

namespace HyprShelld {

[[nodiscard]] inline bool openReviewedLink(const QVariantList &links, int index, const QString &expectedUrl)
{
    using namespace Qt::StringLiterals;
    // Launch only the previously validated destination. Never accept a URL
    // supplied by the renderer or reuse the index after a message change.
    const auto row = links.value(index).toMap();
    const auto destination = row.value(u"url"_s).toString();
    if (!row.value(u"canOpen"_s).toBool() || expectedUrl != destination)
        return false;
    const auto url = QUrl::fromEncoded(destination.toLatin1(), QUrl::StrictMode);
    return url.isValid() && url.scheme() == u"https" && !url.host().isEmpty()
        && QDesktopServices::openUrl(url);
}

} // namespace HyprShelld
