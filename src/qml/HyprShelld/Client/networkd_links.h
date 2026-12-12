#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QSocketNotifier>
#include <QTimer>
#include <memory>

namespace HyprShelld {

class NetworkdLinks final : public QObject {
    Q_OBJECT
public:
    explicit NetworkdLinks(const QDBusConnection &bus, QObject *parent = nullptr,
                           QString sysfs = QStringLiteral("/sys/class/net"));
    ~NetworkdLinks() override;

    QString kind() const { return kind_; }
    QString interfaceName() const { return name_; }

signals:
    void changed();

private slots:
    void propertiesChanged(const QString &interface, const QVariantMap &properties,
                           const QStringList &invalidated, const QDBusMessage &message);

private:
    void setOwner(const QString &owner);
    void schedule();
    void refresh();
    void watchLinkEvents();
    void publish(const QString &kind, const QString &name = {});
    QString deviceKind(int index, const QString &name) const;

    QDBusConnection bus_;
    QString sysfs_;
    QString owner_;
    QTimer timer_;
    int linkSocket_ = -1;
    std::unique_ptr<QSocketNotifier> linkEvents_;
    quint64 generation_ = 0;
    QString kind_ = QStringLiteral("unavailable");
    QString name_;
};

} // namespace HyprShelld
