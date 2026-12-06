#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QVariantMap>

namespace HyprShelld {

class HistoryPreference final : public QObject {
    Q_OBJECT
public:
    explicit HistoryPreference(const QDBusConnection &bus) : bus_(bus) {}
    void watch();

signals:
    void enabledChanged(bool enabled);

private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &changed,
                           const QStringList &invalidated, const QDBusMessage &message);
    void disconnected();

private:
    void setOwner(const QString &owner);
    void readProperty();
    QDBusConnection bus_;
    QString owner_;
    quint64 generation_ = 0;
};

} // namespace HyprShelld
