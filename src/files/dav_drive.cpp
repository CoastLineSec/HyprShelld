#include "dav_drive.h"
#include "drive_local.h"

#include <QDateTime>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QSslConfiguration>
#include <QTimer>
#include <QXmlStreamReader>

namespace HyprShelld::Drives {
namespace {

constexpr qint64 xmlLimit = 8 * 1024 * 1024;
constexpr qint64 itemLimit = 10000;

QVariantMap fail(const QString &error)
{
    return {{"ok", false}, {"error", error}};
}

bool https(const QUrl &url)
{
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty()
        || url.hasFragment() || url.hasQuery() || url.port(443) <= 0 || url.toEncoded().size() > 8192)
        return false;
    const auto path = url.path(QUrl::FullyEncoded).toLower();
    return !path.contains("%2f") && !path.contains("%5c");
}

QUrl endpoint(QUrl root, const QString &path, bool collection)
{
    QString joined = root.path(QUrl::FullyDecoded) + path.sliced(1);
    if (collection && !joined.endsWith('/'))
        joined += '/';
    root.setPath(joined);
    return root;
}

bool strongTag(const QString &tag)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A"[!#-~]{0,1022}"\z)"));
    return pattern.match(tag).hasMatch();
}

bool element(const QXmlStreamReader &xml, const char *name)
{
    return xml.namespaceUri() == QLatin1String("DAV:") && xml.name() == QLatin1String(name);
}

bool bounded(const QByteArray &bytes)
{
    QXmlStreamReader xml(bytes);
    int depth = 0, count = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (++count > 500000 || token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference)
            return false;
        if (token == QXmlStreamReader::StartElement && ++depth > 24)
            return false;
        if (token == QXmlStreamReader::EndElement)
            --depth;
    }
    return depth == 0 && !xml.hasError();
}

bool properties(QXmlStreamReader &xml, QVariantMap &row)
{
    QVariantMap values;
    static const QRegularExpression response(QStringLiteral(R"(\AHTTP/1\.[01] (200|404)(?: [^\r\n]*)?\z)"));
    QString status;
    bool prop = false;
    while (xml.readNextStartElement()) {
        if (element(xml, "status")) {
            if (!status.isEmpty())
                return false;
            const auto match = response.match(xml.readElementText().trimmed());
            if (!match.hasMatch())
                return false;
            status = match.captured(1);
        } else if (element(xml, "prop")) {
            if (prop)
                return false;
            prop = true;
            while (xml.readNextStartElement()) {
                if (element(xml, "resourcetype")) {
                    if (values.contains("folder")) return false;
                    bool folder = false;
                    while (xml.readNextStartElement()) {
                        if (element(xml, "collection"))
                            folder = true;
                        xml.skipCurrentElement();
                    }
                    values.insert("folder", folder);
                } else if (element(xml, "getcontentlength")) {
                    if (values.contains("size")) return false;
                    const auto value = xml.readElementText().trimmed();
                    bool ok = false;
                    const auto size = value.toLongLong(&ok);
                    if (!value.isEmpty() && (!ok || size < 0 || QString::number(size) != value))
                        return false;
                    values.insert("size", ok ? size : -1);
                } else if (element(xml, "getlastmodified")) {
                    if (values.contains("modified")) return false;
                    auto stamp = xml.readElementText().trimmed();
                    if (stamp.endsWith(" GMT"))
                        stamp.replace(stamp.size() - 3, 3, "+0000");
                    const auto date = QDateTime::fromString(stamp, Qt::RFC2822Date);
                    values.insert("modified", date.toUTC().toString(Qt::ISODate));
                } else if (element(xml, "getetag")) {
                    if (values.contains("revision")) return false;
                    const auto tag = xml.readElementText().trimmed();
                    values.insert("revision", strongTag(tag) ? tag : QString{});
                } else {
                    xml.skipCurrentElement();
                }
            }
        } else {
            xml.skipCurrentElement();
        }
    }
    if (!prop || status.isEmpty())
        return false;
    if (status == "200") {
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            if (row.contains(it.key())) return false;
            row.insert(it.key(), it.value());
        }
    }
    return !xml.hasError();
}

std::optional<QVariantList> children(const QUrl &folder, const QString &path, const QByteArray &reply)
{
    if (!bounded(reply))
        return {};
    QXmlStreamReader xml(reply);
    if (!xml.readNextStartElement() || !element(xml, "multistatus"))
        return {};
    const auto prefix = folder.path(QUrl::FullyDecoded);
    QVariantList result;
    QSet<QString> seen;
    bool self = false;
    while (xml.readNextStartElement()) {
        if (!element(xml, "response")) {
            xml.skipCurrentElement();
            continue;
        }
        QString href;
        QVariantMap row;
        while (xml.readNextStartElement()) {
            if (element(xml, "href")) {
                if (!href.isEmpty()) return {};
                href = xml.readElementText();
                if (href.isEmpty()) return {};
            } else if (element(xml, "propstat")) {
                if (!properties(xml, row)) return {};
            } else if (element(xml, "status")) {
                return {};
            } else {
                xml.skipCurrentElement();
            }
        }
        if (href.isEmpty() || !row.contains("folder"))
            return {};
        QUrl url(href, QUrl::StrictMode);
        if (href.startsWith('/') && !href.startsWith("//") && url.isRelative()) {
            url.setScheme(folder.scheme());
            url.setHost(folder.host());
            url.setPort(folder.port());
        }
        if (!https(url) || url.host() != folder.host() || url.port(443) != folder.port(443))
            return {};
        auto item = url.path(QUrl::FullyDecoded);
        if (item == prefix || item + "/" == prefix) {
            if (self || !row.value("folder").toBool())
                return {};
            self = true;
            continue;
        }
        if (!item.startsWith(prefix) || result.size() >= itemLimit)
            return {};
        if (item.endsWith('/')) {
            if (!row.value("folder").toBool())
                return {};
            item.chop(1);
        }
        const auto name = item.sliced(prefix.size());
        const auto child = (path == "/" ? path : path + "/") + name;
        if (name.isEmpty() || name.contains('/') || !safePath(child) || seen.contains(name))
            return {};
        seen.insert(name);
        row.insert("name", name);
        row.insert("path", child);
        if (!row.contains("modified")) row.insert("modified", QString{});
        if (!row.contains("size")) row.insert("size", qint64(-1));
        if (!row.contains("revision")) row.insert("revision", QString{});
        result.append(row);
    }
    if (!self || xml.hasError())
        return {};
    return result;
}

} // namespace

QVariantMap dav(const Access &access, const QVariantMap &request, const std::function<bool()> &current)
{
    QNetworkAccessManager network;
    return dav(network, access, request, current);
}

QVariantMap dav(QNetworkAccessManager &network, const Access &access, const QVariantMap &request,
                const std::function<bool()> &current)
{
    const auto operation = request.value("operation").toString();
    const auto path = request.value("path").toString();
    const auto target = request.value("target").toString();
    const auto revision = request.value("revision").toString();
    const bool list = operation == "list", upload = operation == "upload", download = operation == "download";
    const bool move = operation == "move" || operation == "rename";
    const bool destination = move || operation == "copy";
    const bool mkdir = operation == "mkdir";
    const bool mutation = !list && !download;
    const bool folder = list || mkdir || request.value("folder").toBool();
    const auto root = access.root.path(QUrl::FullyDecoded);
    if (!current || !https(access.root) || !root.endsWith('/') || (root != "/" && !safePath(root.chopped(1)))
        || access.login.isEmpty() || access.login.contains(':') || access.secret.isEmpty()
        || !safePath(path) || (!list && path == "/") || (folder && (upload || download))
        || (destination && (!safePath(target) || target == "/" || target == path || target.startsWith(path + "/")))
        || (!list && !upload && !download && !destination && !mkdir && operation != "delete"))
        return fail(QObject::tr("This drive path or operation is unavailable."));
    const bool matching = destination || operation == "delete" || ((upload || download) && !revision.isEmpty());
    if (matching && !strongTag(revision))
        return fail(QObject::tr("The server did not provide a reliable revision. Refresh before changing this item."));
    const auto url = endpoint(access.root, path, folder);
    const auto to = destination ? endpoint(access.root, target, folder) : QUrl{};
    if (!https(url) || (destination && !https(to)))
        return fail(QObject::tr("This drive path is invalid."));

    LocalTransfer local;
    QTemporaryFile source;
    if ((upload || download) && !local.open(request.value("local").toString(), download))
        return fail(QObject::tr("Choose a regular file up to 256 MiB or an unused download name in a writable folder."));
    if (upload && !snapshot(local.file, source, request.value("localIdentity").toString()))
        return fail(QObject::tr("The local file changed or there is not enough space to stage the upload."));

    QNetworkRequest message(url);
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setProtocol(QSsl::TlsV1_2OrLater);
    message.setSslConfiguration(tls);
    message.setTransferTimeout(30000);
    message.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    message.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    message.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    message.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    message.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    message.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    message.setRawHeader("Accept-Encoding", "identity");
    message.setRawHeader("Cache-Control", "no-store");
    auto credentials = access.login.toUtf8() + ':' + access.secret;
    message.setRawHeader("Authorization", "Basic " + credentials.toBase64());
    credentials.fill('\0');
    if (matching)
        message.setRawHeader("If-Match", revision.toLatin1());
    else if (upload || mkdir)
        message.setRawHeader("If-None-Match", "*");
    if (destination) {
        message.setRawHeader("Destination", to.toEncoded());
        message.setRawHeader("Overwrite", "F");
    }
    if (!current())
        return fail(QObject::tr("Access to this drive changed."));

    QNetworkReply *reply = nullptr;
    if (list) {
        message.setRawHeader("Depth", "1");
        message.setRawHeader("Content-Type", "application/xml; charset=utf-8");
        reply = network.sendCustomRequest(message, "PROPFIND",
            "<d:propfind xmlns:d=\"DAV:\"><d:prop><d:resourcetype/><d:getcontentlength/>"
            "<d:getlastmodified/><d:getetag/></d:prop></d:propfind>");
    } else if (upload) {
        message.setHeader(QNetworkRequest::ContentLengthHeader, source.size());
        message.setRawHeader("Content-Type", "application/octet-stream");
        reply = network.put(message, &source);
    } else if (download) {
        reply = network.get(message);
    } else {
        reply = network.sendCustomRequest(message, mkdir ? "MKCOL" : move ? "MOVE" : destination ? "COPY" : "DELETE");
    }
    if (!reply)
        return fail(QObject::tr("Cannot connect to this drive."));
    const auto cleanup = qScopeGuard([&] { reply->deleteLater(); });

    QEventLoop loop;
    QTimer deadline, monitor;
    QString problem;
    auto abort = [&](const QString &reason) {
        problem = reason;
        if (!reply->isFinished()) reply->abort();
        loop.quit();
    };
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
        abort(QObject::tr("The server timed out. Refresh before retrying."));
    });
    QObject::connect(&monitor, &QTimer::timeout, &loop, [&] {
        if (!current()) abort(QObject::tr("Drive access changed. Check the destination before retrying."));
    });
    QObject::connect(reply, &QNetworkReply::sslErrors, &loop, [&] {
        abort(QObject::tr("The server certificate could not be verified."));
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    const qint64 limit = download ? fileLimit : list ? xmlLimit : 128 * 1024;
    QByteArray body;
    qint64 received = 0;
    auto read = [&] {
        while (problem.isEmpty() && reply->bytesAvailable()) {
            const auto bytes = reply->read(128 * 1024);
            if (bytes.isEmpty() || (received += bytes.size()) > limit)
                return abort(QObject::tr("The server response is incomplete or too large."));
            if (download) {
                if (local.file.write(bytes) != bytes.size())
                    return abort(QObject::tr("Could not write the download. Check permissions and free space."));
            } else {
                body += bytes;
            }
        }
    };
    reply->setReadBufferSize(256 * 1024);
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, read);
    deadline.start(5 * 60 * 1000);
    monitor.start(2000);
    if (!reply->isFinished())
        loop.exec();
    if (problem.isEmpty())
        read();
    if (!problem.isEmpty())
        return fail(problem);
    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->url() != url || reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid()
        || (status >= 300 && status < 400))
        return fail(QObject::tr("This drive redirected the request. Check the collection in Online Accounts."));
    if (status == 401 || status == 403)
        return fail(QObject::tr("Access denied. Check the account and server permissions."));
    if (status == 409 || status == 412 || status == 428)
        return fail(QObject::tr("The item changed or the destination already exists. Refresh and choose another name."));
    if (status == 423)
        return fail(QObject::tr("This item is locked on the server."));
    if (status == 507)
        return fail(QObject::tr("The drive has insufficient free space."));
    if (reply->error() != QNetworkReply::NoError || !current())
        return fail(mutation ? QObject::tr("The change could not be confirmed. Check the drive before retrying.")
                             : QObject::tr("The transfer stopped. Check drive access and connectivity."));
    if (list || download) {
        const auto encoding = reply->rawHeader("Content-Encoding").toLower();
        const auto length = reply->header(QNetworkRequest::ContentLengthHeader);
        if ((length.isValid() && length.toLongLong() != received) || (!encoding.isEmpty() && encoding != "identity"))
            return fail(QObject::tr("The server response is incomplete or has an unsupported encoding."));
    }
    if (list) {
        const auto items = status == 207 ? children(url, path, body) : std::nullopt;
        if (!items)
            return fail(QObject::tr("The drive returned an incomplete or invalid folder listing."));
        return {{"ok", true}, {"error", QString{}}, {"items", *items}};
    }
    auto tag = QString::fromLatin1(reply->rawHeader("ETag"));
    if (download) {
        if (status != 200 || (matching && !tag.isEmpty() && revision != tag))
            return fail(QObject::tr("The downloaded file is incomplete or changed."));
        if (!local.publish())
            return fail(QObject::tr("Cannot save the download. Check the destination and choose an unused name."));
    } else if (operation == "delete" ? status != 204 && status != 200
                                   : status != 201 && !(upload && matching && (status == 200 || status == 204))) {
        return fail(QObject::tr("The server did not confirm this change. Refresh before retrying."));
    }
    return {{"ok", true}, {"error", QString{}}, {"revision", strongTag(tag) ? tag : QString{}}};
}

} // namespace HyprShelld::Drives
