#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class UnitConverterClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(int resultMilli READ resultMilli NOTIFY changed)

public:
    explicit UnitConverterClient(QObject *parent = nullptr);
    ~UnitConverterClient() override;

    bool active() const { return active_; }
    QString status() const { return status_; }
    int resultMilli() const { return resultMilli_; }

    void setActive(bool active);
    Q_INVOKABLE void convert(const QString &instance, const QString &planDigest,
                             const QString &direction, int milliValue);
    Q_INVOKABLE void clear();

signals:
    void activeChanged();
    void changed();

private:
    void closeRequest();
    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QString owner_;
    QString requestId_;
    QString status_ = QStringLiteral("idle");
    int resultMilli_ = 0;
    bool active_ = false;
};

} // namespace HyprShelld
