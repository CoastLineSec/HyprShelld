#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class ClockSync : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(bool automatic READ automatic NOTIFY changed FINAL)
    Q_PROPERTY(bool canChange READ canChange NOTIFY changed FINAL)
    Q_PROPERTY(bool manualAllowed READ manualAllowed NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)
    Q_PROPERTY(QString restrictionText READ restrictionText NOTIFY changed FINAL)

public:
    explicit ClockSync(QObject *parent = nullptr);
    ClockSync(QDBusConnection system, QStringList providerDirectories, QObject *parent = nullptr);

    bool active() const { return active_; }
    void setActive(bool active);
    bool automatic() const { return automatic_; }
    bool canChange() const;
    bool manualAllowed() const { return active_ && !busy() && confirmedOff_; }
    bool busy() const { return action_ != Action::Observe; }
    QString status() const { return status_; }
    QString errorText() const { return error_; }
    QString restrictionText() const { return restriction_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setAutomatic(bool enabled);

signals:
    void activeChanged();
    void changed();

private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &properties,
                           const QStringList &invalidated);

private:
    enum class Action { Observe, Refresh, Preflight, Write, Verify };
    void invalidate();
    void read();
    void checkOverrides(int index);
    void write();
    void finish();

    QDBusConnection system_;
    const QStringList providerDirectories_;
    QTimer poll_{this};
    QString status_ = QStringLiteral("loading");
    QString error_;
    QString restriction_;
    QString provider_;
    Action action_ = Action::Observe;
    quint64 generation_ = 0;
    bool active_ = false;
    bool automatic_ = false;
    bool confirmedOff_ = false;
    bool requested_ = false;
    bool reading_ = false;
    bool invalidated_ = false;
    bool providerBlocked_ = false;
};

} // namespace HyprShelld
