#pragma once

#include <QUrl>
#include <QVariantMap>
#include <atomic>
#include <functional>

namespace HyprShelld::Accounts {

QVariantMap cardDav(const QVariantMap &request, const QString &login,
                    const QByteArray &password,
                    const std::atomic_bool &cancelled);

namespace CardDav {
bool validProvider(const QString &provider, const QString &server);
bool allowedBook(const QString &provider, const QString &server,
                 const QString &book);

struct Request {
  QByteArray method;
  QUrl url;
  int depth = 0;
  QByteArray body;
  QByteArray condition;
};
struct Reply {
  int status = 0;
  QByteArray body;
  QByteArray etag;
  QString location;
};

// All decision making about destinations, scope and retries precedes transport.
// The injected transport never receives account or credential data in a URL.
using Exchange = std::function<Reply(const Request &)>;
QVariantMap transfer(const QVariantMap &request,
                     const std::atomic_bool &cancelled,
                     const Exchange &exchange);
} // namespace CardDav
} // namespace HyprShelld::Accounts
