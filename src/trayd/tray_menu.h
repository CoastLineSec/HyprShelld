#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QSet>
#include <QVariantMap>

#include <functional>

class QDBusPendingCallWatcher;

namespace HyprShelld {
class TrayItem;

class TrayMenu final : public QObject {
    Q_OBJECT
public:
    TrayMenu(TrayItem &item, const QDBusConnection &bus);
    ~TrayMenu() override;

    void setPath(const QString &path);
    [[nodiscard]] bool available() const { return !path_.isEmpty(); }
    void open(int parent, std::function<void(QVariantMap)> reply);
    bool activate(const QString &revision, int id);

signals:
    void changed();

private slots:
    void invalidate(const QDBusMessage &signal);

private:
    void clearPage();
    void getLayout(bool retry);
    void finish(QVariantMap page = {});
    QDBusMessage call(const QString &method) const;

    TrayItem &item_;
    QDBusConnection bus_;
    QString path_;
    QString revision_;
    QSet<int> actions_;
    QSet<int> submenus_;
    QList<int> parents_;
    QDBusPendingCallWatcher *pending_ = nullptr;
    std::function<void(QVariantMap)> reply_;
    bool dirty_ = false;
};
} // namespace HyprShelld
