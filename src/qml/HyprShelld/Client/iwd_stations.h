#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QMap>
#include <QObject>
#include <QStringList>

namespace HyprShelld {

class IwdStations final : public QObject {
    Q_OBJECT
public:
    explicit IwdStations(const QDBusConnection &bus, QObject *parent = nullptr);

    const QString &owner() const { return owner_; }
    const QStringList &paths() const { return paths_; }
    bool available() const { return available_; }

signals:
    void changed();

private slots:
    void added(const QDBusMessage &message);
    void removed(const QDBusMessage &message);

private:
    void setOwner(const QString &owner);
    void updateStation(const QString &path, bool present);

    QDBusConnection bus_;
    QString owner_;
    QStringList paths_;
    QMap<QString, bool> duringDiscovery_;
    quint64 generation_ = 0;
    bool discovering_ = false;
    bool available_ = false;
};

} // namespace HyprShelld
