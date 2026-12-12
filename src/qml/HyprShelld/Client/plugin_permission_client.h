#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class PluginAreaRequest : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString componentId READ componentId NOTIFY changed)
    Q_PROPERTY(QString componentName READ componentName NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    Q_PROPERTY(QString area READ area NOTIFY changed)

public:
    explicit PluginAreaRequest(QObject *parent = nullptr);
    ~PluginAreaRequest() override;

    bool active() const { return active_; }
    void setActive(bool active);
    QString status() const { return status_; }
    QString componentId() const { return componentId_; }
    QString componentName() const { return componentName_; }
    QString version() const { return version_; }
    QString area() const { return area_; }

    Q_INVOKABLE void begin(const QString &instanceId, const QString &planDigest);
    Q_INVOKABLE void respond(const QString &choice);
    Q_INVOKABLE void close();

signals:
    void activeChanged();
    void changed();

private slots:
    void decisionChanged(const QString &componentId, const QString &packageDigest);
    void requestExpired(const QString &token);

private:
    void send(const QString &method, const QVariantList &arguments);
    void accept(const QVariantMap &result, const QString &method);
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QString token_;
    QString status_ = QStringLiteral("idle");
    QString componentId_;
    QString componentName_;
    QString packageDigest_;
    QString version_;
    QString area_;
    quint64 generation_ = 0;
    bool active_ = false;
};

class PluginManualArea : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString city READ city NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)

public:
    explicit PluginManualArea(QObject *parent = nullptr);
    QString city() const { return city_; }
    bool busy() const { return busy_; }
    bool failed() const { return failed_; }
    Q_INVOKABLE void open(const QString &instanceId, const QString &planDigest);
    Q_INVOKABLE void close();
    Q_INVOKABLE void save(const QString &label);

signals:
    void changed();
    void saved();

private:
    void refresh();
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QString instanceId_;
    QString planDigest_;
    QString city_;
    quint64 generation_ = 0;
    bool busy_ = false;
    bool failed_ = false;
};

class PluginPermissionPreference : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString componentId READ componentId WRITE setComponentId NOTIFY identityChanged)
    Q_PROPERTY(QString packageDigest READ packageDigest WRITE setPackageDigest NOTIFY identityChanged)
    Q_PROPERTY(QString decision READ decision NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool failed READ failed NOTIFY changed)

public:
    explicit PluginPermissionPreference(QObject *parent = nullptr);
    QString componentId() const { return componentId_; }
    QString packageDigest() const { return packageDigest_; }
    QString decision() const { return decision_; }
    bool busy() const { return busy_; }
    bool failed() const { return failed_; }
    void setComponentId(const QString &id);
    void setPackageDigest(const QString &digest);
    Q_INVOKABLE void reset();
    Q_INVOKABLE void refresh();

signals:
    void identityChanged();
    void changed();

private slots:
    void decisionChanged(const QString &id, const QString &digest);

private:
    void invalidate();
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QString componentId_;
    QString packageDigest_;
    QString decision_;
    quint64 generation_ = 0;
    bool busy_ = false;
    bool failed_ = false;
};

}
