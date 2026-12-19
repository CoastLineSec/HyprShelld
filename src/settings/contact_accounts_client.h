#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QFutureWatcher>
#include <QUrl>
#include <QVariantMap>

namespace HyprShelld::Settings {

[[nodiscard]] bool validFastmailContactsUrl(const QUrl &url);

class ContactAccountsClient final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
public:
    explicit ContactAccountsClient(QDBusConnection bus);
    ~ContactAccountsClient() override;
    bool busy() const { return busy_; }
    Q_INVOKABLE bool request(const QVariantMap &operation);
    Q_INVOKABLE void cancelSignIn();

signals:
    void busyChanged();
    void finished(const QVariantMap &reply);
    void refreshNeeded();

private slots:
    void changed();
    void authorizationRequired(const QString &requestId, const QString &address, const QDBusMessage &message);

private:
    void dispatch();
    void complete(const QVariantMap &result);
    QDBusConnection bus_;
    QFutureWatcher<QString> watcher_;
    QByteArray payload_;
    QString requestId_;
    QString owner_;
    QString cancelled_;
    bool browserOpened_ = false;
    bool busy_ = false;
};

} // namespace HyprShelld::Settings
