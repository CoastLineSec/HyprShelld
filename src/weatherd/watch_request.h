#pragma once

#include "storage.h"

#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>

namespace HyprShelld::Weather {

inline QNetworkReply *requestWatch(QNetworkAccessManager &network, const QUrl &url,
                                   int maximum, const QByteArray &accept,
                                   const QByteArray &modified = {})
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "HyprShelld/0.1 (https://github.com/CoastLineSec/HyprShelld)");
    request.setRawHeader("Accept", accept);
    if (!modified.isEmpty()) request.setRawHeader("If-Modified-Since", modified);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(15000);
    auto *reply = network.get(request);
    reply->setReadBufferSize(maximum + 1);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, maximum] {
        if (reply->bytesAvailable() > maximum) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    QTimer::singleShot(25000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
    return reply;
}

// A server throttle applies to the whole service, including newly added places.
inline qint64 retryAfter(QNetworkReply *reply, qint64 now, qint64 next, qint64 notBefore)
{
    const auto retry = reply->rawHeader("Retry-After");
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 429 && retry.isEmpty())
        return notBefore;
    const auto until = qMax(now + retry.toInt(), httpDate(retry).toSecsSinceEpoch());
    return qBound(qMax(notBefore, next), until, now + 86400);
}

inline bool removeWatchFile(const QString &path)
{
    const QFileInfo file(path);
    return !QFileInfo(file.absolutePath()).isSymLink() && !file.isSymLink()
        && (!file.exists() || QFile::remove(path));
}

} // namespace HyprShelld::Weather
