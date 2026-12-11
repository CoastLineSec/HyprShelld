#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class AudioSettingsClient : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    Q_PROPERTY(bool pending READ pending NOTIFY changed FINAL)
    Q_PROPERTY(QString error READ error NOTIFY changed FINAL)
    Q_PROPERTY(QString serverName READ serverName NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList outputs READ outputs NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList inputs READ inputs NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList cards READ cards NOTIFY changed FINAL)
    Q_PROPERTY(bool showVirtualDevices READ showVirtualDevices NOTIFY changed FINAL)
    Q_PROPERTY(bool monoAvailable READ monoAvailable NOTIFY changed FINAL)
    Q_PROPERTY(bool monoEnabled READ monoEnabled NOTIFY changed FINAL)

public:
    explicit AudioSettingsClient(QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    bool available() const { return available_; }
    bool pending() const { return writing_; }
    QString error() const { return error_; }
    QString serverName() const { return snapshot_.serverName; }
    QVariantList outputs() const { return snapshot_.outputs; }
    QVariantList inputs() const { return snapshot_.inputs; }
    QVariantList cards() const { return snapshot_.cards; }
    bool showVirtualDevices() const { return snapshot_.showVirtualDevices; }
    bool monoAvailable() const { return snapshot_.monoAvailable; }
    bool monoEnabled() const { return snapshot_.monoEnabled; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool setDeviceAlias(bool input, const QString &token, const QString &alias);
    Q_INVOKABLE bool setDeviceHidden(bool input, const QString &token, bool hidden);
    Q_INVOKABLE bool setOutputMaximum(const QString &token, int maximum);
    Q_INVOKABLE bool setShowVirtualDevices(bool show);
    Q_INVOKABLE bool setCardEnabled(const QString &token, bool enabled);
    Q_INVOKABLE bool setMonoEnabled(bool enabled);

signals:
    void changed();
    void activeChanged();

private slots:
    void invalidate(const QDBusMessage &signal);

private:
    struct Snapshot {
        QVariantList outputs, inputs, cards;
        QString serverName;
        bool showVirtualDevices = true;
        bool monoAvailable = false;
        bool monoEnabled = false;
        bool operator==(const Snapshot &) const = default;
    };
    enum class Read { Outputs, Inputs, Cards, Virtual, Mono, Server };
    void reset();
    void schedule();
    void readSnapshot();
    void receive(Read field, const QDBusMessage &reply);
    QDBusMessage request(bool input, const QString &method, const QVariantList &args = {}) const;
    bool write(bool input, const QString &method, const QVariantList &args);
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher_;
    QTimer timer_;
    QString owner_, error_;
    Snapshot snapshot_, candidate_;
    quint64 generation_ = 0;
    bool ownerObserved_ = false;
    int reads_ = 0;
    bool dirty_ = false, failed_ = false;
    bool active_ = false, available_ = false, writing_ = false;
};

} // namespace HyprShelld
