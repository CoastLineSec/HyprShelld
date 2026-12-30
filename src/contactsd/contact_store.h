#pragma once

#include <QVariantMap>
#include <functional>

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
  using Transfer = std::function<QVariantMap(const QVariantMap &)>;
  [[nodiscard]] QVariantMap online(const QVariantMap &request,
                                   const Transfer &transfer);
  static bool validOnlinePart(const QVariantMap &input);
  static QVariantMap onlineFields(const QVariantMap &input,
                                  QString *search = nullptr);
  static QString searchKey(const QString &input);
  void setOnlineReady(bool value) { onlineReady_ = value; }
  [[nodiscard]] QVariantMap request(const QVariantMap &request);

private:
  bool ensureOpen();
  QVariantMap copyLocalCard(const QVariantMap &input);
  bool onlineReady_ = false;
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
