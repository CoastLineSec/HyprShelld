#pragma once

#include <QFileSystemWatcher>
#include <QUrl>
#include <QVariantMap>

namespace HyprShelld {

namespace Shares {
QUrl smbAddress(QString text);
}

class SharePins final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit SharePins(QObject *parent = nullptr, bool enabled = true);
    void setEnabled(bool enabled);
    QVariantList items() const { return items_; }
    QString error() const { return error_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantMap candidate(const QString &address) const;
    Q_INVOKABLE bool pin(const QString &address, const QString &label);
    Q_INVOKABLE bool rename(const QString &address, const QString &label);
    Q_INVOKABLE bool remove(const QString &address);

signals:
    void itemsChanged();
    void errorChanged();

private:
    enum class Action { Add, Rename, Remove };
    bool update(Action action, const QString &address, const QString &label = {});
    bool prepare();
    bool fail(const QString &message);
    void publish(const QVariantList &items, const QString &error = {});
    void reload(bool explicitRefresh);

    QFileSystemWatcher watcher_;
    QString directory_;
    QVariantList items_;
    QString error_;
    bool enabled_ = false;
};

} // namespace HyprShelld
