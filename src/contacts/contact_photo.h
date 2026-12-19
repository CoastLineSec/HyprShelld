#pragma once

#include <QImage>
#include <QObject>
#include <QUrl>

namespace HyprShelld::Contacts {

class ContactsPhoto final : public QObject {
  Q_OBJECT
public:
  explicit ContactsPhoto(QObject *parent = nullptr) : QObject(parent) {}

  Q_INVOKABLE QString load(const QUrl &url);
  Q_INVOKABLE QString crop(double zoom, double horizontal,
                           double vertical) const;
  Q_INVOKABLE void clear() { image_ = {}; }

private:
  QImage image_;
};

} // namespace HyprShelld::Contacts
