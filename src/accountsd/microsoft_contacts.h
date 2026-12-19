#pragma once

#include <QUrl>
#include <QVariantMap>
#include <atomic>
#include <functional>

namespace HyprShelld::Accounts {

QVariantMap microsoftContacts(const QVariantMap &request,
                              const QString &identity,
                              const QByteArray &accessToken,
                              const std::atomic_bool &cancelled);

namespace MicrosoftContacts {
bool validFolder(const QString &id);
struct Reply {
  int status = 0;
  QByteArray body;
};
using Exchange = std::function<Reply(const QByteArray &, const QUrl &,
                                     const QByteArray &, const QByteArray &)>;
QVariantMap transfer(const QVariantMap &request, const QString &identity,
                     const std::atomic_bool &cancelled,
                     const Exchange &exchange);
} // namespace MicrosoftContacts
} // namespace HyprShelld::Accounts
