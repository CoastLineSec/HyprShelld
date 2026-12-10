#pragma once

#include "time_zone_catalog.h"

#include <QDBusConnection>
#include <QFileSystemWatcher>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class SystemTimeZone : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(QString localeName READ localeName WRITE setLocaleName NOTIFY changed FINAL)
    Q_PROPERTY(QString currentZone READ currentZone NOTIFY changed FINAL)
    Q_PROPERTY(bool systemAvailable READ systemAvailable NOTIFY changed FINAL)
    Q_PROPERTY(bool automaticAvailable READ automaticAvailable NOTIFY changed FINAL)
    Q_PROPERTY(bool automatic READ automatic NOTIFY changed FINAL)
    Q_PROPERTY(QString automaticStatus READ automaticStatus NOTIFY changed FINAL)
    Q_PROPERTY(QString proposedZone READ proposedZone NOTIFY changed FINAL)
    Q_PROPERTY(bool hasLocation READ hasLocation NOTIFY changed FINAL)
    Q_PROPERTY(double latitude READ latitude NOTIFY changed FINAL)
    Q_PROPERTY(double longitude READ longitude NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)
    Q_PROPERTY(int revision READ revision NOTIFY catalogChanged FINAL)

public:
    explicit SystemTimeZone(QObject *parent = nullptr);
    SystemTimeZone(QDBusConnection system, QDBusConnection session, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    QString localeName() const { return localeName_; }
    void setLocaleName(const QString &localeName);
    QString currentZone() const { return currentZone_; }
    bool systemAvailable() const { return timeAvailable_ && listAvailable_ && !catalog_.isEmpty(); }
    bool automaticAvailable() const { return !policy_.isEmpty(); }
    bool automatic() const { return policy_.value("enabled").toBool(); }
    QString automaticStatus() const { return policy_.value("status", QStringLiteral("unavailable")).toString(); }
    QString proposedZone() const { return policy_.value("zone").toString(); }
    bool hasLocation() const { return policy_.value("hasLocation").toBool(); }
    double latitude() const { return policy_.value("latitude").toDouble(); }
    double longitude() const { return policy_.value("longitude").toDouble(); }
    bool busy() const { return busy_; }
    QString errorText() const { return errorText_; }
    int revision() const { return revision_; }

    Q_INVOKABLE QVariantList search(const QString &text) const;
    Q_INVOKABLE QVariantMap preview(const QString &id) const;
    Q_INVOKABLE QVariantMap zoneAt(double latitude, double longitude) const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setAutomatic(bool enabled);
    Q_INVOKABLE void retryLocation();
    Q_INVOKABLE void applyZone(const QString &id);
    Q_INVOKABLE void confirmDetectedZone();

signals:
    void changed();
    void catalogChanged();
    void applied(const QString &zoneId);

private slots:
    void policyChanged();
    void timeChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);

private:
    enum class Action { Browse, Enable, Disable, Retry, Manual, Confirm };
    void loadCatalog();
    void rebuildCatalog();
    void invalidateTime();
    void readTime(bool verifyWrite = false);
    void readPolicy();
    void begin(Action action, const QString &id = {});
    void changePolicy(bool enabled);
    void writeTimeZone();
    void finish(const QString &error = {});

    QDBusConnection system_;
    QDBusConnection session_;
    QFileSystemWatcher files_;
    TimeZoneCatalog catalog_;
    QStringList zoneIds_;
    QString localeName_;
    QString currentZone_;
    QString requestedZone_;
    QString previousZone_;
    QString errorText_;
    QVariantMap policy_;
    quint64 catalogGeneration_ = 0;
    quint64 listGeneration_ = 0;
    quint64 timeGeneration_ = 0;
    quint64 policyGeneration_ = 0;
    quint64 requestGeneration_ = 0;
    int revision_ = 0;
    Action action_ = Action::Browse;
    bool active_ = false;
    bool busy_ = false;
    bool timeAvailable_ = false;
    bool listAvailable_ = false;
    bool policyWritten_ = false;
    bool writingZone_ = false;
    bool timeInvalidated_ = false;
    bool policyInvalidated_ = false;
    bool automaticAtRequest_ = false;
};

} // namespace HyprShelld
