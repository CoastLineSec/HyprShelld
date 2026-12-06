#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class NotificationBannerClient final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(quint32 notificationId READ notificationId NOTIFY changed)
    Q_PROPERTY(QString appName READ appName NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString body READ body NOTIFY changed)

public:
    explicit NotificationBannerClient(QObject *parent = nullptr);
    ~NotificationBannerClient() override;

    bool enabled() const { return enabled_; }
    void setEnabled(bool enabled);
    quint32 notificationId() const { return id_; }
    QString appName() const { return app_; }
    QString summary() const { return summary_; }
    QString body() const { return body_; }

signals:
    void enabledChanged();
    void changed();

private slots:
    void receive(quint32 id, const QString &app, const QString &summary, const QString &body,
                 const QDBusMessage &message);
    void clear();

private:
    void update(quint32 id, const QString &app, const QString &summary, const QString &body);
    QDBusConnection bus_{QString()};
    QString owner_;
    bool enabled_ = false;
    bool subscribed_ = false;
    bool ownsRenderer_ = false;
    quint32 id_ = 0;
    QString app_;
    QString summary_;
    QString body_;
};

} // namespace HyprShelld
