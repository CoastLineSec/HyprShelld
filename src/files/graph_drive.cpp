#include "graph_drive.h"
#include "drive_http.h"
#include "drive_local.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>
#include <QThread>

namespace HyprShelld::Drives {
namespace {

using Headers = QMap<QByteArray, QByteArray>;
using Http::Response;

QVariantMap fail(const QString &message)
{
    return {{"ok", false}, {"error", message}};
}

QVariantMap failure(const Response &response)
{
    if (!response.error.isEmpty())
        return fail(response.error);
    switch (response.status) {
    case 401:
    case 403: return fail(QObject::tr("OneDrive denied access. Check Online Accounts and the drive permissions."));
    case 409:
    case 412: return fail(QObject::tr("This item changed or the destination already exists. Refresh OneDrive."));
    case 429: return fail(QObject::tr("OneDrive is busy. Wait before trying again."));
    case 507: return fail(QObject::tr("There is not enough free space on OneDrive."));
    default: return fail(QObject::tr("OneDrive did not confirm the operation. Refresh before retrying."));
    }
}

bool validId(const QString &value)
{
    static const QRegularExpression valid(R"(\A[A-Za-z0-9_!-]{1,1024}\z)");
    return valid.match(value).hasMatch();
}

bool validRevision(const QString &value)
{
    static const QRegularExpression valid(R"(\A"[!#-~]{1,1022}"\z)");
    return valid.match(value).hasMatch();
}

bool allowedPath(const QString &path)
{
    static const QRegularExpression reserved(R"([:*?"<>|])");
    return safePath(path) && !path.contains(reserved);
}

// Preauthenticated URLs are capabilities. Only Microsoft transfer hosts
// receive these requests, and they never receive the Graph bearer token.
bool transferHost(const QUrl &url)
{
    const auto host = url.host();
    return host.endsWith(".1drv.com") || host.endsWith(".sharepoint.com")
        || host.endsWith(".onedrive.com") || host.endsWith(".storage.live.com")
        || host.endsWith(".microsoftpersonalcontent.com") || host == "onedrive.live.com";
}

QString childPath(const QString &parent, const QString &name)
{
    return parent == "/" ? parent + name : parent + '/' + name;
}

struct Drive {
    QNetworkAccessManager &network;
    const Access &access;
    const std::function<bool()> &current;

    QUrl url(const QString &endpoint) const
    {
        QUrl result(access.root);
        result.setPath("/v1.0/drives/" + access.resourceId + '/' + endpoint);
        return result;
    }

    Response call(const QString &endpoint, const QByteArray &method = "GET", const QJsonObject &body = {},
                  Headers headers = {}) const
    {
        headers.insert("Authorization", "Bearer " + access.secret);
        if (!body.isEmpty())
            headers.insert("Content-Type", "application/json");
        return Http::send(network, current, url(endpoint), method, headers,
                          body.isEmpty() ? QByteArray{} : QJsonDocument(body).toJson(QJsonDocument::Compact));
    }

    bool belongs(const QJsonObject &item) const
    {
        const auto parent = item.value("parentReference").toObject();
        return !item.contains("remoteItem") && validId(item.value("id").toString())
            && (!parent.contains("driveId") || parent.value("driveId").toString() == access.resourceId);
    }

    QJsonObject resolve(const QString &path) const
    {
        const auto response = call(path == "/" ? "root" : "root:" + path);
        const auto item = QJsonDocument::fromJson(response.body).object();
        if (!response.error.isEmpty() || response.status != 200 || !belongs(item)
            || (path != "/" && item.value("name").toString() != QFileInfo(path).fileName()))
            return {};
        return item;
    }

    QVariantMap list(const QString &path, const QString &id, bool delta, const QString &cursor) const
    {
        const QString endpoint = delta ? "root/delta"
            : !id.isEmpty() ? "items/" + id + "/children"
            : path == "/" ? "root/children" : "root:" + path + ":/children";
        const auto start = url(endpoint);
        QUrl page = delta && !cursor.isEmpty() ? QUrl(cursor, QUrl::StrictMode) : start;
        auto allowed = [&](const QUrl &next) {
            return next.host() == start.host() && next.path(QUrl::FullyDecoded) == start.path(QUrl::FullyDecoded)
                && !next.path(QUrl::FullyEncoded).contains("%2F");
        };
        const auto invalid = fail(QObject::tr("OneDrive returned an incomplete or invalid listing."));
        QSet<QUrl> seen;
        QSet<QString> ids, names;
        QVariantList rows;
        for (int count = 0; count < 100; ++count) {
            if (!allowed(page) || seen.contains(page))
                return invalid;
            seen.insert(page);
            const auto response = Http::send(network, current, page, "GET", {{"Authorization", "Bearer " + access.secret}});
            if (!response.error.isEmpty() || response.status != 200)
                return failure(response);
            const auto data = QJsonDocument::fromJson(response.body).object();
            if (!data.value("value").isArray())
                return invalid;
            for (const auto &element : data.value("value").toArray()) {
                const auto item = element.toObject();
                const auto key = item.value("id").toString();
                const auto name = item.value("name").toString();
                const auto parent = item.value("parentReference").toObject();
                const auto parentId = parent.value("id").toString();
                const bool folder = item.value("folder").isObject();
                // A shared shortcut is not a child of this drive. Leave its target
                // alone without making the other entries inaccessible.
                if (!delta && item.value("remoteItem").isObject() && validId(key)
                    && (!parent.contains("driveId") || parent.value("driveId").toString() == access.resourceId))
                    continue;
                if (!belongs(item) || rows.size() >= 10000)
                    return invalid;
                if (delta && item.contains("deleted")) {
                    rows.append(QVariantMap{{"id", key}, {"deleted", true}});
                    continue;
                }
                if (delta && item.contains("root"))
                    continue;
                const auto child = childPath(path, name);
                if (name.isEmpty() || name.contains('/') || !allowedPath(child)
                    || (!parentId.isEmpty() && !validId(parentId))
                    || (!delta && (ids.contains(key) || names.contains(name)
                        || (!id.isEmpty() && parentId != id))))
                    return invalid;
                ids.insert(key);
                names.insert(name);
                const auto revision = item.value("eTag").toString();
                QVariantMap entry{{"name", name}, {"id", key}, {"parentId", parentId},
                    {"folder", folder}, {"size", item.value("size").toInteger(-1)},
                    {"modified", item.value("lastModifiedDateTime").toString()},
                    {"revision", validRevision(revision) ? revision : QString{}}};
                if (!delta)
                    entry.insert("path", child);
                rows.append(entry);
            }
            if (!data.contains("@odata.nextLink")) {
                QVariantMap result{{"ok", true}, {"error", QString{}}, {"items", rows}};
                if (delta) {
                    const auto token = data.value("@odata.deltaLink").toString();
                    if (token.size() > 16384 || !allowed(QUrl(token, QUrl::StrictMode)))
                        return invalid;
                    result.insert("cursor", token);
                }
                return result;
            }
            page = QUrl(data.value("@odata.nextLink").toString(), QUrl::StrictMode);
        }
        return invalid;
    }

    bool matches(const QString &id, const QString &revision, qint64 expectedSize = -1) const
    {
        const auto response = call("items/" + id);
        const auto item = QJsonDocument::fromJson(response.body).object();
        return response.error.isEmpty() && response.status == 200 && belongs(item)
            && item.value("id").toString() == id && item.value("eTag").toString() == revision
            && (expectedSize < 0 || item.value("size").toInteger(-1) == expectedSize);
    }

    QVariantMap download(const QString &id, const QString &revision, LocalTransfer &local) const
    {
        auto response = Http::send(network, current, url("items/" + id + "/content"), "GET",
            {{"Authorization", "Bearer " + access.secret}, {"If-Match", revision.toLatin1()}}, {}, &local.file);
        if (response.error.isEmpty() && response.status == 302) {
            const auto redirect = QUrl::fromEncoded(response.headers.value("location"), QUrl::StrictMode);
            if (!transferHost(redirect))
                return fail(QObject::tr("OneDrive returned an unexpected download location."));
            response = Http::send(network, current, redirect, "GET", {}, {}, &local.file);
        }
        if (!response.error.isEmpty() || response.status != 200)
            return failure(response);
        if (!local.file.flush() || !matches(id, revision, local.file.size()) || !current() || !local.publish())
            return fail(QObject::tr("The file or destination changed. Refresh before saving a new copy."));
        return {{"ok", true}, {"error", QString{}}, {"revision", revision}};
    }

    QVariantMap copyStatus(const Response &accepted) const
    {
        const auto location = QUrl::fromEncoded(accepted.headers.value("location"), QUrl::StrictMode);
        if (!transferHost(location))
            return failure(accepted);
        for (int attempt = 0; attempt < 6; ++attempt) {
            if (attempt)
                QThread::msleep(1000);
            const auto status = Http::send(network, current, location, "GET");
            if (!status.error.isEmpty() || (status.status != 200 && status.status != 202))
                return failure(status);
            const auto result = QJsonDocument::fromJson(status.body).object();
            const auto state = result.value("status").toString();
            if (state == "completed" && validId(result.value("resourceId").toString()))
                return {{"ok", true}, {"error", QString{}}, {"id", result.value("resourceId").toString()}};
            if (state != "inProgress" && state != "notStarted")
                return failure(status);
        }
        return fail(QObject::tr("OneDrive is still copying this item. Refresh later before trying again."));
    }

    Response upload(const QString &id, const QString &path, const QString &parentId,
                    const QString &revision, QTemporaryFile &file) const
    {
        const bool replacing = !revision.isEmpty();
        const auto name = QFileInfo(path).fileName();
        const auto base = replacing ? "items/" + id : "items/" + parentId + ":/" + name + ":";
        const auto behavior = replacing ? "replace" : "fail";
        Headers conditions;
        if (replacing)
            conditions.insert("If-Match", revision.toLatin1());
        else
            conditions.insert("If-None-Match", "*");
        if (file.size() == 0) {
            auto target = url(base + "/content");
            target.setQuery(QStringLiteral("@microsoft.graph.conflictBehavior=") + behavior);
            conditions.insert("Authorization", "Bearer " + access.secret);
            conditions.insert("Content-Type", "application/octet-stream");
            return Http::send(network, current, target, "PUT", conditions);
        }
        const QJsonObject item{{"name", name}, {"@microsoft.graph.conflictBehavior", behavior}};
        auto reply = call(base + "/createUploadSession", "POST", {{"item", item}}, conditions);
        if (!reply.error.isEmpty() || reply.status != 200)
            return reply;
        const auto session = QUrl(QJsonDocument::fromJson(reply.body).object().value("uploadUrl").toString(),
                                  QUrl::StrictMode);
        if (!transferHost(session))
            return {};
        int recoveries = 0;
        for (qint64 offset = 0; offset < file.size();) {
            const auto amount = qMin<qint64>(10 * 320 * 1024, file.size() - offset);
            if (!file.seek(offset))
                return {};
            const auto bytes = file.read(amount);
            const auto next = offset + amount;
            if (bytes.size() != amount || (next == file.size() && replacing && !matches(id, revision)))
                return {};
            const auto range = "bytes " + QByteArray::number(offset) + '-' + QByteArray::number(next - 1)
                + '/' + QByteArray::number(file.size());
            reply = Http::send(network, current, session, "PUT",
                {{"Content-Range", range}, {"Content-Type", "application/octet-stream"}}, bytes);
            if (reply.error.isEmpty() && (reply.status == 200 || reply.status == 201))
                return next == file.size() ? reply : Response{};
            const bool uncertain = !reply.error.isEmpty() || reply.status == 416 || reply.status >= 500;
            if (uncertain && ++recoveries <= 2 && current()) {
                // Query the existing session rather than replaying an ambiguous write.
                reply = Http::send(network, current, session, "GET");
                if (!reply.error.isEmpty() || reply.status != 200)
                    return reply;
            } else if (reply.status != 202 || !reply.error.isEmpty()) {
                return reply;
            }
            const auto ranges = QJsonDocument::fromJson(reply.body).object().value("nextExpectedRanges").toArray();
            if (ranges.size() != 1)
                return {};
            const auto rangeStart = ranges.first().toString();
            if (rangeStart == QString::number(next) + '-')
                offset = next;
            else if (!uncertain || rangeStart != QString::number(offset) + '-')
                return {};
        }
        return {};
    }
};

} // namespace

QVariantMap graph(const Access &access, const QVariantMap &request, const std::function<bool()> &current)
{
    QNetworkAccessManager network;
    return graph(network, access, request, current);
}

QVariantMap graph(QNetworkAccessManager &network, const Access &access, const QVariantMap &request,
                  const std::function<bool()> &current)
{
    const auto invalid = fail(QObject::tr("Refresh OneDrive and select a supported file or folder."));
    const auto op = request.value("operation").toString();
    const auto path = request.value("path").toString();
    const auto target = request.value("target").toString();
    const auto revision = request.value("revision").toString();
    auto id = request.value("id").toString();
    const bool move = op == "move" || op == "rename";
    const bool copy = op == "copy";
    const bool upload = op == "upload";
    const bool download = op == "download";
    const bool creating = op == "mkdir" || (upload && revision.isEmpty());
    if (!current || !current() || !validId(access.resourceId) || access.secret.isEmpty()
        || (access.root != QUrl("https://graph.microsoft.com/") && access.root != QUrl("https://graph.microsoft.com"))
        || !allowedPath(path) || (!id.isEmpty() && !validId(id)))
        return invalid;
    Drive drive{network, access, current};
    if (op == "list" || (op == "delta" && path == "/"))
        return drive.list(path, id, op == "delta", request.value("cursor").toString());
    if (path == "/" || (!creating && !validRevision(revision))
        || ((!creating && !upload && !download && !move && !copy && op != "delete"))
        || ((upload || download) && request.value("folder").toBool())
        || ((move || copy) && (!allowedPath(target) || target == "/" || path == target
                               || target.startsWith(path + '/'))))
        return invalid;
    LocalTransfer local;
    QTemporaryFile source;
    if ((upload || download) && !local.open(request.value("local").toString(), download))
        return fail(QObject::tr("Choose a file up to 256 MiB or an unused download name."));
    if (upload && !snapshot(local.file, source, request.value("localIdentity").toString()))
        return fail(QObject::tr("The local file changed or could not be staged."));
    if (!creating && id.isEmpty()) {
        const auto original = drive.resolve(path);
        id = original.value("id").toString();
        if (id.isEmpty() || original.value("eTag").toString() != revision)
            return invalid;
    }
    QString parentId;
    const auto destination = (copy || move) ? target : path;
    const auto filename = QFileInfo(destination).fileName();
    const bool newParent = QFileInfo(path).path() != QFileInfo(destination).path();
    if (creating || copy || newParent) {
        parentId = request.value(creating ? "parentId" : "targetParentId").toString();
        if (parentId.isEmpty()) {
            const auto parent = drive.resolve(QFileInfo(destination).path());
            if (!parent.value("folder").isObject())
                return invalid;
            parentId = parent.value("id").toString();
        }
        if (!validId(parentId))
            return invalid;
    }

    if (download)
        return drive.download(id, revision, local);
    Response response;
    if (upload) {
        response = drive.upload(id, path, parentId, revision, source);
    } else if (op == "mkdir") {
        response = drive.call("items/" + parentId + "/children", "POST",
            {{"name", filename}, {"folder", QJsonObject{}}, {"@microsoft.graph.conflictBehavior", "fail"}});
    } else if (move || copy) {
        QJsonObject item{{"name", filename}};
        if (newParent || copy)
            item.insert("parentReference", QJsonObject{{"driveId", access.resourceId}, {"id", parentId}});
        if (copy && !drive.matches(id, revision))
            return invalid;
        response = drive.call("items/" + id + (copy ? "/copy" : ""), copy ? "POST" : "PATCH",
                              item, {{"If-Match", revision.toLatin1()}});
        if (copy && response.status == 202 && response.error.isEmpty())
            return drive.copyStatus(response);
    } else {
        response = drive.call("items/" + id, "DELETE", {}, {{"If-Match", revision.toLatin1()}});
        if (response.status == 204 && response.error.isEmpty())
            return {{"ok", true}, {"error", QString{}}};
        return failure(response);
    }
    const auto item = QJsonDocument::fromJson(response.body).object();
    if (!response.error.isEmpty() || (response.status != 200 && response.status != 201)
        || !drive.belongs(item) || item.value("name").toString() != filename
        || (!creating && !copy && item.value("id").toString() != id)
        || (copy && item.value("id").toString() == id)
        || (upload && item.value("size").toInteger(-1) != source.size()))
        return failure(response);
    const auto tag = item.value("eTag").toString();
    return {{"ok", true}, {"error", QString{}}, {"id", item.value("id").toString()},
            {"revision", validRevision(tag) ? tag : QString{}}};
}

} // namespace HyprShelld::Drives
