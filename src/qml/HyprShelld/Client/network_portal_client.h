#pragma once

#include "network_client.h"
#include <QFileSystemWatcher>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QUrl>

class QNetworkReply;

namespace HyprShelld {

class NetworkPortalClient : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(HyprShelld::NetworkClient *connection READ connection WRITE setConnection NOTIFY connectionChanged)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
public:
    explicit NetworkPortalClient(QObject *parent = nullptr);
    NetworkClient *connection() const { return connection_; }
    void setConnection(NetworkClient *connection);
    bool available() const { return !entry_.isEmpty(); }
    bool busy() const { return !reply_.isNull(); }
    QString message() const { return message_; }
    Q_INVOKABLE void openSignIn();
    Q_INVOKABLE void cancel();
    static QUrl portalUrl(const QString &input, bool allowHttp);
    static QUrl userPortal(const QByteArray &body, bool *online);
signals:
    void connectionChanged();
    void changed();
private:
    void refresh();
    void openBrowser(const QUrl &url);
    QPointer<NetworkClient> connection_;
    QFileSystemWatcher watcher_;
    QNetworkAccessManager http_;
    QPointer<QNetworkReply> reply_;
    QString context_;
    QUrl entry_;
    QString message_;
    bool native_ = false;
};
}
