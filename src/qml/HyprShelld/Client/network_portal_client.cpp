#include "network_portal_client.h"
#include <QDesktopServices>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QNetworkReply>

namespace HyprShelld {

NetworkPortalClient::NetworkPortalClient(QObject *parent) : QObject(parent)
{
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, &NetworkPortalClient::refresh);
    connect(&watcher_, &QFileSystemWatcher::fileChanged, this, &NetworkPortalClient::refresh);
}

void NetworkPortalClient::setConnection(NetworkClient *connection)
{
    if (connection == connection_) return;
    if (connection_) disconnect(connection_, nullptr, this, nullptr);
    connection_ = connection;
    if (connection) {
        connect(connection, &NetworkClient::changed, this, &NetworkPortalClient::refresh);
        connect(connection, &QObject::destroyed, this, [this] { connection_.clear(); refresh(); emit connectionChanged(); });
    }
    refresh();
    emit connectionChanged();
}

QUrl NetworkPortalClient::portalUrl(const QString &input, bool allowHttp)
{
    if (input.isEmpty() || input.size() > 4096) return {};
    const QUrl url(input, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || url.authority().contains(u'@')
        || (url.scheme() != u"https" && !(allowHttp && url.scheme() == u"http"))) return {};
    return url;
}

QUrl NetworkPortalClient::userPortal(const QByteArray &body, bool *online)
{
    const auto data = QJsonDocument::fromJson(body).object();
    const auto captive = data.value("captive");
    *online = captive.isBool() && !captive.toBool();
    if (!captive.isBool() || !captive.toBool()) return {};
    return portalUrl(data.value("user-portal-url").toString(), false);
}

void NetworkPortalClient::refresh()
{
    QString directory, stateFile;
    QUrl entry;
    const bool native = connection_ && connection_->nativePortal();
    QString context;
    if (connection_) {
        context = connection_->portalContext();
        if (native) {
            const auto index = QNetworkInterface::interfaceIndexFromName(connection_->interfaceName());
            if (index) {
                directory = QStringLiteral("/run/systemd/netif/links");
                stateFile = directory + u'/' + QString::number(index);
                QFile file(stateFile);
                if (file.open(QIODevice::ReadOnly)) {
                    const auto fields = file.read(1024 * 1024).split('\n');
                    for (const auto &line : fields) {
                        if (line.startsWith("CAPTIVE_PORTAL=")) {
                            entry = portalUrl(QString::fromUtf8(line.sliced(15)), false);
                            break;
                        }
                    }
                }
            }
        } else {
            entry = portalUrl(connection_->portalEntry(), true);
        }
    }
    for (const auto &path : watcher_.files()) if (path != stateFile) watcher_.removePath(path);
    for (const auto &path : watcher_.directories()) if (path != directory) watcher_.removePath(path);
    if (!directory.isEmpty() && !watcher_.directories().contains(directory)) watcher_.addPath(directory);
    if (!stateFile.isEmpty() && !watcher_.files().contains(stateFile)) watcher_.addPath(stateFile);
    if (context == context_ && entry == entry_ && native == native_) return;
    context_ = context;
    entry_ = entry;
    native_ = native;
    cancel();
    message_.clear();
    emit changed();
}

void NetworkPortalClient::cancel()
{
    if (!reply_) return;
    auto *pending = reply_.data();
    reply_.clear();
    pending->abort();
    emit changed();
}

void NetworkPortalClient::openBrowser(const QUrl &url)
{
    message_ = QDesktopServices::openUrl(url) ? tr("Sign-in opened in your browser.") : tr("The browser could not open the sign-in page.");
    emit changed();
}

void NetworkPortalClient::openSignIn()
{
    refresh();
    if (entry_.isEmpty() || busy()) return;
    if (!native_) { openBrowser(entry_); return; }
    QNetworkRequest request(entry_);
    request.setRawHeader("Accept", "application/captive+json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(8000);
    auto *pending = http_.get(request);
    reply_ = pending;
    pending->setReadBufferSize(65537);
    connect(pending, &QIODevice::readyRead, pending, [pending] {
        if (pending->bytesAvailable() > 65536) pending->abort();
    });
    connect(pending, &QNetworkReply::finished, this, [this, pending] {
        pending->deleteLater();
        refresh();
        if (reply_ != pending) return;
        reply_.clear();
        bool online = false;
        QUrl login;
        const auto type = pending->header(QNetworkRequest::ContentTypeHeader).toString().section(u';', 0, 0).trimmed();
        if (pending->error() == QNetworkReply::NoError && pending->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200
            && type.compare(u"application/captive+json", Qt::CaseInsensitive) == 0 && pending->bytesAvailable() <= 65536)
            login = userPortal(pending->readAll(), &online);
        if (!login.isEmpty()) { openBrowser(login); return; }
        message_ = online ? tr("This network already has Internet access.") : tr("The network did not supply a verified sign-in page.");
        emit changed();
    });
    message_.clear();
    emit changed();
}

}
