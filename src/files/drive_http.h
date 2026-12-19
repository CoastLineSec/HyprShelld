#pragma once

#include <QMap>
#include <QUrl>
#include <functional>

class QFile;
class QNetworkAccessManager;

namespace HyprShelld::Drives::Http {

struct Response {
    int status = 0;
    QString error;
    QByteArray body;
    QMap<QByteArray, QByteArray> headers;
};

// Only 200 responses are streamed to a download. Other responses are
// bounded in memory. Redirects are returned to the provider for validation.
Response send(QNetworkAccessManager &network, const std::function<bool()> &current, const QUrl &url,
              const QByteArray &method, const QMap<QByteArray, QByteArray> &headers = {},
              const QByteArray &body = {}, QFile *download = nullptr);

} // namespace HyprShelld::Drives::Http
