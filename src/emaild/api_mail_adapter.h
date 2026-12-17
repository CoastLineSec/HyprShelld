#pragma once

#include "camel_imap_adapter.h"

#include <QNetworkRequest>

#include <functional>

namespace HyprShelld::Emaild {

// A single manual operation on the worker thread. The injected transport is
// synchronous and, like the production transport, must never follow redirects.
class ApiMailAdapter final {
public:
  struct Response {
    int status = 0;
    QByteArray body;
  };
  using Transport = std::function<Response(const QNetworkRequest &,
                                           const QByteArray &postBody)>;

  ApiMailAdapter() = default;
  explicit ApiMailAdapter(Transport transport);

  [[nodiscard]] ImapSyncResult sync(const QString &adapterKind,
                                    const QByteArray &accessToken,
                                    const ImapPageRequest &request,
                                    GCancellable *cancel = nullptr,
                                    const QString &accountId = {}) const;

private:
  Transport transport_;
};

} // namespace HyprShelld::Emaild
