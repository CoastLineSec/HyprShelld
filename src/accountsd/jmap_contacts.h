#pragma once

#include <QUrl>
#include <QVariantMap>
#include <atomic>
#include <functional>

namespace HyprShelld::Accounts {

QVariantMap jmapContacts(const QVariantMap &request, const QString &identity,
                         const QByteArray &accessToken,
                         const std::atomic_bool &cancelled);

namespace JmapContacts {
struct Reply {
  int status = 0;
  QByteArray body;
};
using Exchange = std::function<Reply(const QUrl &, const QByteArray &)>;
QVariantMap transfer(const QVariantMap &request, const QString &identity,
                     const std::atomic_bool &cancelled,
                     const Exchange &exchange);
} // namespace JmapContacts
} // namespace HyprShelld::Accounts
