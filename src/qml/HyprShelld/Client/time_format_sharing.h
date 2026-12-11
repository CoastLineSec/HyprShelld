#pragma once

#include <QDBusConnection>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class TimeFormatSharing : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(QString errorText READ errorText NOTIFY changed FINAL)

public:
    explicit TimeFormatSharing(QObject *parent = nullptr);
    explicit TimeFormatSharing(QDBusConnection bus, QObject *parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool active);
    bool enabled() const { return enabled_; }
    bool busy() const { return busy_; }
    QString status() const { return status_; }
    QString errorText() const { return error_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setEnabled(bool enabled);
    Q_INVOKABLE void retry();

signals:
    void changed();

private slots:
    void invalidate();

private:
    void reset();
    void read();
    void request(const QString &method, const QVariantList &arguments);

    QDBusConnection bus_;
    quint64 generation_ = 0;
    bool active_ = false;
    bool enabled_ = false;
    bool busy_ = false;
    bool invalidated_ = false;
    QString status_ = QStringLiteral("loading");
    QString error_;
};

} // namespace HyprShelld
