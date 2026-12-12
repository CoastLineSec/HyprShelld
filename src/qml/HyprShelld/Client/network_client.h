#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QMap>
#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <optional>

class QDBusServiceWatcher;

namespace HyprShelld {

class IwdStations;
class NetworkdLinks;

class NetworkClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QString kind READ kind NOTIFY changed)
    Q_PROPERTY(QString connectionName READ connectionName NOTIFY changed)
    Q_PROPERTY(QString interfaceName READ interfaceName NOTIFY changed)
    Q_PROPERTY(int strength READ strength NOTIFY changed)

public:
    explicit NetworkClient(QObject *parent = nullptr) : QObject(parent) {}
    bool active() const { return bus_.has_value(); }
    void setActive(bool active);
    QString kind() const { return snapshot_.kind; }
    QString connectionName() const { return snapshot_.name; }
    QString interfaceName() const { return snapshot_.interfaceName; }
    QString portalEntry() const { return snapshot_.portalEntry; }
    QString portalContext() const { return snapshot_.context; }
    bool nativePortal() const { return snapshot_.nativePortal; }
    int strength() const { return snapshot_.strength; }

signals:
    void activeChanged();
    void changed();

private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &values,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    struct Snapshot {
        QString kind = QStringLiteral("unavailable");
        QString name;
        QString interfaceName;
        int strength = -1;
        QString portalEntry;
        QString context;
        bool nativePortal = false;
        bool operator==(const Snapshot &) const = default;
    };
    using Object = QPair<QString, QString>; // D-Bus path and interface
    struct Property {
        quint64 request = 0;
        QVariant value;
    };
    struct Observation {
        QString owner;
        QMap<QString, Property> fields;
        bool needed = false;
    };

    void setOwner(const QString &owner);
    void watchStandalone(bool enabled);
    void disconnectObject(const Object &object, const QString &owner);
    QVariant read(const QString &path, const QString &interface, const QString &name);
    QVariant readProperty(const QString &owner, const QString &path, const QString &interface, const QString &name);
    Snapshot fallbackConnection();
    QString connectionPath();
    Snapshot currentConnection();
    void refresh();

    std::optional<QDBusConnection> bus_;
    QDBusServiceWatcher *watcher_ = nullptr;
    IwdStations *stations_ = nullptr;
    NetworkdLinks *links_ = nullptr;
    QString owner_;
    QMap<Object, Observation> observations_;
    quint64 serial_ = 0;
    Snapshot snapshot_;
};

} // namespace HyprShelld
