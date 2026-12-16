#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class AuthenticationReadiness : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(bool checking READ checking NOTIFY changed FINAL)
    Q_PROPERTY(QString authority READ authority NOTIFY changed FINAL)
    Q_PROPERTY(QString agent READ agent NOTIFY changed FINAL)
    Q_PROPERTY(QString helper READ helper NOTIFY changed FINAL)

public:
    explicit AuthenticationReadiness(QObject *parent = nullptr);
    AuthenticationReadiness(QDBusConnection system, QString statusProgram, QString socketPath,
                            QString helperPath, QObject *parent = nullptr);

    bool active() const { return active_; }
    void setActive(bool active);
    bool checking() const { return checking_; }
    QString authority() const { return authority_; }
    QString agent() const { return agent_; }
    QString helper() const { return helper_; }
    Q_INVOKABLE void refresh();

signals:
    void changed();

private:
    const QDBusConnection system_;
    const QString statusProgram_, socketPath_, helperPath_;
    QString authority_, agent_, helper_;
    quint64 generation_ = 0;
    bool active_ = false;
    bool checking_ = false;
};

} // namespace HyprShelld
