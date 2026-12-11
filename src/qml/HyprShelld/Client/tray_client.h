#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class TrayClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(QVariantList items READ items NOTIFY itemsChanged)
    Q_PROPERTY(QString menuToken READ menuToken NOTIFY menuChanged)
    Q_PROPERTY(QVariantList menuEntries READ menuEntries NOTIFY menuChanged)
    Q_PROPERTY(bool menuBusy READ menuBusy NOTIFY menuChanged)
    Q_PROPERTY(QString menuError READ menuError NOTIFY menuChanged)
    Q_PROPERTY(bool menuCanGoBack READ menuCanGoBack NOTIFY menuChanged)

public:
    explicit TrayClient(QObject *parent = nullptr);
    ~TrayClient() override;

    bool enabled() const { return enabled_; }
    void setEnabled(bool enabled);
    bool available() const { return available_; }
    QVariantList items() const { return items_; }
    QString menuToken() const { return menuToken_; }
    QVariantList menuEntries() const { return entries_; }
    bool menuBusy() const { return menuBusy_; }
    QString menuError() const { return menuError_; }
    bool menuCanGoBack() const { return parents_.size() > 1; }

    Q_INVOKABLE bool activate(const QString &token, int x, int y);
    Q_INVOKABLE bool contextMenu(const QString &token, int x, int y);
    Q_INVOKABLE bool openMenu(const QString &token);
    Q_INVOKABLE bool enterSubmenu(int id);
    Q_INVOKABLE bool back();
    Q_INVOKABLE void closeMenu();
    Q_INVOKABLE bool trigger(int id);

signals:
    void enabledChanged();
    void availableChanged();
    void itemsChanged();
    void menuChanged();

private slots:
    void synchronize();
    void receiveItemsChanged(const QDBusMessage &signal);
    void receiveMenuChanged(const QString &token, const QDBusMessage &signal);

private:
    void release();
    void changeOwner(const QString &owner);
    void fetchItems();
    void updateItems(QVariantList items, bool available);
    QVariantMap item(const QString &token) const;
    QVariantMap entry(int id) const;
    void fetchMenu();
    bool send(const QString &method, const QVariantList &args);

    QDBusConnection bus_{QString()};
    QDBusServiceWatcher names_;
    QTimer retry_;
    QString owner_;
    bool enabled_ = false;
    bool available_ = false;
    quint64 session_ = 0;
    bool reading_ = false;
    bool dirty_ = false;
    QVariantList items_;

    QTimer refreshMenu_;
    QString menuToken_;
    QString revision_;
    QList<int> parents_;
    QVariantList entries_;
    bool menuBusy_ = false;
    QString menuError_;
    quint64 menuRequest_ = 0;
};

} // namespace HyprShelld
