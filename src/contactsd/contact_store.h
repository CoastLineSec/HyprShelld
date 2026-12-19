#pragma once

#include <QVariantMap>

struct sqlite3;

namespace HyprShelld::Contacts {

// All requests are serialized on the owning engine thread.
class ContactStore final {
public:
  explicit ContactStore(QString dataDir);
  ~ContactStore();
  ContactStore(const ContactStore &) = delete;
  ContactStore &operator=(const ContactStore &) = delete;

  [[nodiscard]] QVariantMap emailSuggestions(const QString &profile,
                                             bool revoke);
  [[nodiscard]] QVariantMap request(const QVariantMap &request);

private:
  struct Preview {
    QString token;
    QByteArray digest;
    qint64 changes = 0;
    int dataVersion = 0;
    QVariantList duplicates;
  };
  Preview preview_;
  QVariantMap transfer(const QJsonObject &request);
  QString dataDir_;
  sqlite3 *db_ = nullptr;
};
} // namespace HyprShelld::Contacts
