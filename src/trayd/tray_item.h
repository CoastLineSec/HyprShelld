#pragma once

#include "tray_menu.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld {

class TrayItem final : public QObject {
    Q_OBJECT

public:
    TrayItem(const QDBusConnection &bus, QString service, QString path, QString owner,
             QObject *parent);
    void start();
    void reregister();
    [[nodiscard]] bool current() const;
    [[nodiscard]] bool usable() const { return validatedVersion_ == registrationVersion_ && current(); }
    [[nodiscard]] bool activate(int x, int y, bool context = false) const;
    [[nodiscard]] TrayMenu &menu() { return menu_; }

    const QString service;
    const QString path;
    const QString owner;
    const QString token;
    [[nodiscard]] QString registration() const { return service + path; }
    [[nodiscard]] bool ready() const { return !data_.isEmpty(); }
    [[nodiscard]] const QVariantMap &data() const { return data_; }

signals:
    void changed(bool first);
    void expired();

private slots:
    void invalidate();
    void invalidateMenu();
    void propertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);

private:
    void refresh();
    QDBusConnection bus_;
    QDBusServiceWatcher ownerWatch_;
    TrayMenu menu_;
    QTimer debounce_;
    QVariantMap data_;
    quint64 registrationVersion_ = 1;
    quint64 validatedVersion_ = 0;
    bool pending_ = false;
    bool dirty_ = false;
};

} // namespace HyprShelld
