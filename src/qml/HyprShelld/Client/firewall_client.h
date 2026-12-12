#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class FirewallClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(QString state READ state NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed FINAL)
    Q_PROPERTY(QString defaultZone READ defaultZone NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList zones READ zones NOTIFY changed FINAL)
    Q_PROPERTY(QString selectedZone READ selectedZone WRITE setSelectedZone NOTIFY changed FINAL)
    Q_PROPERTY(QStringList availableServices READ availableServices NOTIFY changed FINAL)
    Q_PROPERTY(QStringList runtimeServices READ runtimeServices NOTIFY changed FINAL)
    Q_PROPERTY(bool runtimeKnown READ runtimeKnown NOTIFY changed FINAL)
    Q_PROPERTY(QStringList permanentServices READ permanentServices NOTIFY changed FINAL)

public:
    explicit FirewallClient(QObject *parent = nullptr);
    explicit FirewallClient(const QDBusConnection &bus, QObject *parent = nullptr);

    bool active() const { return active_; }
    void setActive(bool value);
    QString state() const { return snapshot_.state; }
    bool busy() const { return busy_; }
    QString errorMessage() const { return snapshot_.error.isEmpty() ? error_ : snapshot_.error; }
    QString defaultZone() const { return snapshot_.defaultZone; }
    QVariantList zones() const { return snapshot_.zones; }
    QString selectedZone() const { return snapshot_.zone; }
    void setSelectedZone(const QString &zone);
    QStringList availableServices() const { return snapshot_.catalog; }
    QStringList runtimeServices() const { return snapshot_.runtime; }
    bool runtimeKnown() const { return snapshot_.runtimeKnown; }
    QStringList permanentServices() const { return snapshot_.permanent; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void unlock();
    Q_INVOKABLE void setServiceAllowed(const QString &zone, const QString &service, bool allowed);
    Q_INVOKABLE void setDefaultZone(const QString &zone);

signals:
    void changed();
    void activeChanged();

private slots:
    void scheduleRefresh();

private:
    enum class Action { Read, Unlock, ChangeService, ChangeDefault };
    struct Snapshot {
        QString state = QStringLiteral("inactive");
        QString error;
        QString owner;
        QString defaultZone;
        QString zone;
        QString configPath;
        QStringList zoneNames;
        QVariantList zones;
        QStringList catalog;
        QStringList runtime;
        QStringList permanent;
        bool runtimeKnown = false;
    };
    struct Request {
        Action action = Action::Read;
        QString zone{};
        QString service{};
        bool allowed = false;
        QString expectedOwner{};
        QString previousDefault{};
    };

    void start(Request request);
    static Snapshot run(const QDBusConnection &bus, const Request &request);
    static Snapshot read(const QDBusConnection &bus, const QString &owner, const QString &zone);

    QDBusConnection bus_;
    QTimer debounce_{this};
    Snapshot snapshot_;
    QString error_;
    bool active_ = false;
    bool busy_ = false;
    bool refreshPending_ = false;
    quint64 generation_ = 0;
};

} // namespace HyprShelld
