#pragma once

#include <QAbstractListModel>
#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QtQml/qqmlregistration.h>

class QDBusMessage;
class QDBusPendingCallWatcher;

namespace HyprShelld {

// The Applications view owns this model. Closing it drops the playback inventory.
class PlaybackClient : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString error READ error NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY statusChanged FINAL)

public:
    explicit PlaybackClient(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString error() const { return error_; }
    bool loading() const { return loading_; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setVolume(const QString &token, int percent);
    Q_INVOKABLE void setMuted(const QString &token, bool muted);

signals:
    void statusChanged();

private slots:
    void receiveChange(const QDBusMessage &message);

private:
    struct App {
        QString token;
        QString label;
        uint volume;
        bool muted;
        bool operator==(const App &) const = default;
    };
    enum Role { TokenRole = Qt::UserRole + 1, LabelRole, VolumeRole, MutedRole };
    void changeOwner(const QString &owner);
    void fetch();
    void reconcile(const QList<App> &latest);
    void write(const QString &token, const QString &method, const QVariant &value);
    void setStatus(bool loading, const QString &error = {});
    QDBusMessage request(const QString &method) const;

    QDBusConnection bus_ = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher_;
    QString owner_;
    quint64 generation_ = 0;
    QDBusPendingCallWatcher *read_ = nullptr;
    bool dirty_ = false;
    bool loading_ = true;
    QString error_;
    QString writeError_;
    QList<App> rows_;
};

} // namespace HyprShelld
