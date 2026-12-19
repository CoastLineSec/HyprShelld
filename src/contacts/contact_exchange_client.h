#pragma once

#include <QFutureWatcher>
#include <QUrl>
#include <QVariantMap>
#include <functional>

namespace HyprShelld::Contacts {
class ContactExchangeClient final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
public:
    using Transport = std::function<QVariantMap(const QVariantMap &)>;
    explicit ContactExchangeClient(Transport send);
    bool busy() const { return busy_; }
    Q_INVOKABLE void previewMail(const QByteArray &bytes);
    Q_INVOKABLE void sendCard(const QVariantMap &card, int version);
    Q_INVOKABLE void previewImport(const QUrl &url);
    Q_INVOKABLE void previewRestore(const QUrl &url);
    Q_INVOKABLE void applyImport(bool skipDuplicates);
    Q_INVOKABLE void applyRestore();
    Q_INVOKABLE void backup(const QUrl &url, bool replace);
    Q_INVOKABLE QVariantMap saveCard(const QUrl &url, const QVariantMap &card, int version, bool replace);
    Q_INVOKABLE void cancel();

signals:
    void finished(const QString &action, const QVariantMap &reply);
    void busyChanged();

private:
    void start(const QString &action, std::function<QVariantMap()> task);
    void preview(const QUrl &url, bool restore, const QByteArray &attachment = {});
    void apply(bool restore, bool skip);
    Transport send_;
    QFutureWatcher<QVariantMap> watcher_;
    QString action_;
    QVariantMap reviewed_;
    QByteArray conflict_;
    bool busy_ = false;
};
} // namespace HyprShelld::Contacts
