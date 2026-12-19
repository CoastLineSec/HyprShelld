#pragma once

#include <QDBusConnection>
#include <QFutureWatcher>
#include <QVariantMap>

namespace HyprShelld::Contacts {
QVariantMap invokeContacts(const QDBusConnection &bus, const QByteArray &operation);

class ContactsClient final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
public:
    explicit ContactsClient(QDBusConnection connection);
    bool busy() const { return busy_; }
    Q_INVOKABLE bool request(const QVariantMap &operation);

signals:
    void finished(const QVariantMap &reply);
    void busyChanged();
    void booksChanged();

private slots:
    void notifyBooksChanged() { emit booksChanged(); }

private:
    QDBusConnection bus_;
    QFutureWatcher<QVariantMap> watcher_;
    bool busy_ = false;
};
} // namespace HyprShelld::Contacts
