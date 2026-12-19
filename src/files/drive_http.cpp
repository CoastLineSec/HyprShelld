#include "drive_http.h"
#include "drive_local.h"

#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QScopeGuard>
#include <QSslConfiguration>
#include <QTimer>

namespace HyprShelld::Drives::Http {

Response send(QNetworkAccessManager &network, const std::function<bool()> &current, const QUrl &url,
              const QByteArray &method, const QMap<QByteArray, QByteArray> &headers,
              const QByteArray &body, QFile *download)
{
    Response response;
    response.error = QObject::tr("This drive request is invalid.");
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty()
        || url.authority().contains('@') || url.hasFragment() || url.port(443) != 443
        || url.toEncoded().size() > 16384 || body.size() > 16 * 1024 * 1024)
        return response;
    QNetworkRequest request(url);
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setProtocol(QSsl::TlsV1_2OrLater);
    request.setSslConfiguration(tls);
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setRawHeader("Accept-Encoding", "identity");
    request.setRawHeader("Cache-Control", "no-store");
    for (auto it = headers.cbegin(); it != headers.cend(); ++it) {
        if (it.value().contains('\r') || it.value().contains('\n') || it.value().contains('\0')
            || it.value().size() > 65536)
            return response;
        request.setRawHeader(it.key(), it.value());
    }

    const auto revoked = QObject::tr("Drive access changed. Check the destination before retrying.");
    if (!current || !current()) {
        response.error = revoked;
        return response;
    }
    QNetworkReply *reply = nullptr;
    if (method == "GET")
        reply = network.get(request);
    else if (method == "PUT")
        reply = network.put(request, body);
    else if (method == "POST")
        reply = network.post(request, body);
    else
        reply = network.sendCustomRequest(request, method, body);
    if (!reply)
        return response;
    const auto cleanup = qScopeGuard([&] { reply->deleteLater(); });
    response.error.clear();
    QEventLoop loop;
    QTimer deadline, monitor;
    const auto abort = [&](const QString &reason) {
        response.error = reason;
        if (!reply->isFinished())
            reply->abort();
        loop.quit();
    };
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
        abort(QObject::tr("The drive timed out. Check the destination before retrying."));
    });
    QObject::connect(&monitor, &QTimer::timeout, &loop, [&] {
        if (!current())
            abort(revoked);
    });
    QObject::connect(reply, &QNetworkReply::sslErrors, &loop, [&] {
        abort(QObject::tr("The drive certificate could not be verified."));
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    const auto incomplete = QObject::tr("The drive response is incomplete or too large.");
    qint64 received = 0;
    const auto read = [&] {
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool stream = download && status == 200;
        while (response.error.isEmpty() && reply->bytesAvailable()) {
            auto bytes = reply->read(128 * 1024);
            if (bytes.isEmpty() || (received += bytes.size()) > (stream ? fileLimit : 8 * 1024 * 1024))
                return abort(incomplete);
            if (stream) {
                if (download->write(bytes) != bytes.size())
                    return abort(QObject::tr("Could not save this file. Check free space and permissions."));
            } else {
                response.body.append(bytes);
            }
        }
    };
    reply->setReadBufferSize(256 * 1024);
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, read);
    deadline.start(5 * 60 * 1000);
    monitor.start(2000);
    if (!reply->isFinished())
        loop.exec();
    if (response.error.isEmpty())
        read();
    if (!response.error.isEmpty())
        return response;
    response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto encoding = reply->rawHeader("Content-Encoding").toLower();
    const auto length = reply->header(QNetworkRequest::ContentLengthHeader);
    if (reply->url() != url || !current())
        response.error = revoked;
    else if (response.status < 100 || (response.status < 400 && reply->error() != QNetworkReply::NoError))
        response.error = QObject::tr("The drive connection stopped. Check the destination before retrying.");
    else if ((length.isValid() && length.toLongLong() != received) || (!encoding.isEmpty() && encoding != "identity"))
        response.error = incomplete;
    for (const auto &pair : reply->rawHeaderPairs())
        response.headers.insert(pair.first.toLower(), pair.second);
    return response;
}

} // namespace HyprShelld::Drives::Http
