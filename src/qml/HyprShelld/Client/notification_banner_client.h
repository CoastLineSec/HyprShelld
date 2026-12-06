#pragma once

#include <QAbstractListModel>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

class NotificationBannerClient final : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY activeCountChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(quint32 notificationId READ notificationId NOTIFY changed)
    Q_PROPERTY(QString appName READ appName NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString body READ body NOTIFY changed)

public:
    explicit NotificationBannerClient(QObject *parent = nullptr);
    ~NotificationBannerClient() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int activeCount() const { return static_cast<int>(entries_.size()); }
    bool available() const { return available_; }
    Q_INVOKABLE void dismissNotification(const QString &entryKey);

    bool enabled() const { return enabled_; }
    void setEnabled(bool enabled);
    quint32 notificationId() const { return id_; }
    QString appName() const { return app_; }
    QString summary() const { return summary_; }
    QString body() const { return body_; }

signals:
    void enabledChanged();
    void changed();
    void activeCountChanged();
    void availableChanged();

private slots:
    void receive(quint32 id, const QString &app, const QString &summary, const QString &body,
                 const QDBusMessage &message);
    void receiveItem(quint32 id, const QString &app, const QString &summary, const QString &body,
                     const QDBusMessage &message);
    void removeItem(quint32 id, const QDBusMessage &message);
    void startSnapshot(const QDBusMessage &message);
    void finishSnapshot(const QDBusMessage &message);
    void clear();

private:
    struct Entry {
        quint32 id;
        QString app;
        QString summary;
        QString body;
    };
    enum Role { EntryId = Qt::UserRole + 1, EntryKey, EntryAppName, EntrySummary, EntryBody };

    bool accepts(const QDBusMessage &message) const;
    int rowForId(quint32 id) const;
    QString keyForId(quint32 id) const;
    void clearEntries();
    void update(quint32 id, const QString &app, const QString &summary, const QString &body);
    QDBusConnection bus_{QString()};
    QString owner_;
    QList<Entry> entries_;
    bool available_ = false;
    bool enabled_ = false;
    bool subscribed_ = false;
    bool ownsRenderer_ = false;
    quint32 id_ = 0;
    QString app_;
    QString summary_;
    QString body_;
};

} // namespace HyprShelld
