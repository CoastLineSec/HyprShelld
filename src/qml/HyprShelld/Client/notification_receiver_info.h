#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

// Settings observes the session provider without acquiring the renderer role
// or starting a service just to inspect it.
class NotificationReceiverInfo : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Provider provider READ provider NOTIFY providerChanged)

public:
    enum Provider { Unavailable, Shell, Other };
    Q_ENUM(Provider)
    explicit NotificationReceiverInfo(QObject *parent = nullptr);
    Provider provider() const { return provider_; }

signals:
    void providerChanged();

private:
    void refresh();
    Provider provider_ = Unavailable;
};

} // namespace HyprShelld
