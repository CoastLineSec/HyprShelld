#include "google_drive.h"

#include "drive_http.h"
#include "drive_local.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>
#include <QUrlQuery>

namespace HyprShelld::Drives {
namespace {

const QString api = "https://www.googleapis.com/drive/v3/";
const QString folderType = "application/vnd.google-apps.folder";
const QString fields = "id,name,mimeType,version,size,modifiedTime,parents,trashed,driveId";
using Params = QList<QPair<QString, QString>>;
using Headers = QMap<QByteArray, QByteArray>;

bool validId(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A[A-Za-z0-9_-]{1,256}\z)"));
    return pattern.match(value).hasMatch();
}

bool validToken(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A[!-~]{1,4096}\z)"));
    return pattern.match(value).hasMatch();
}

bool revision(const QString &value)
{
    static const QRegularExpression pattern(QStringLiteral(R"(\A[0-9]{1,20}\z)"));
    return pattern.match(value).hasMatch();
}

bool pdf(const QString &type)
{
    static const QStringList supported{"application/vnd.google-apps.document", "application/vnd.google-apps.spreadsheet",
        "application/vnd.google-apps.presentation", "application/vnd.google-apps.drawing"};
    return supported.contains(type);
}

QUrl endpoint(const QString &path, const Params &params)
{
    QUrl url(api + path);
    QUrlQuery query;
    for (const auto &[key, value] : params)
        query.addQueryItem(key, QUrl::toPercentEncoding(value));
    url.setQuery(query);
    return url;
}

QByteArray encode(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QVariantMap failure(const QString &error)
{
    return {{"ok", false}, {"error", error}};
}

QString issue(const Http::Response &reply)
{
    if (!reply.error.isEmpty()) return reply.error;
    if (reply.status == 401 || reply.status == 403)
        return QObject::tr("Google Drive denied access. Check the account and item permissions.");
    if (reply.status == 404 || reply.status == 409 || reply.status == 412)
        return QObject::tr("The Drive item changed or is unavailable. Refresh and check the destination.");
    if (reply.status == 429)
        return QObject::tr("Google Drive is busy. Check the destination before trying again.");
    return QObject::tr("Google Drive could not confirm the operation. Refresh before trying again.");
}

QString parentId(const QJsonObject &item)
{
    const auto parents = item.value("parents").toArray();
    return parents.size() == 1 ? parents.first().toString() : QString{};
}

bool ownedItem(const QJsonObject &item)
{
    return validId(item.value("id").toString()) && !item.contains("driveId")
        && item.value("trashed") == false && revision(item.value("version").toString())
        && !item.value("mimeType").toString().isEmpty();
}

bool childOf(const QJsonObject &item, const QString &parent)
{
    const auto name = item.value("name").toString();
    return ownedItem(item) && !name.isEmpty() && !name.contains('/') && safePath("/" + name)
        && parentId(item) == parent && item.value("id") != parent;
}

class GoogleDrive {
public:
    GoogleDrive(QNetworkAccessManager &network, const Access &access, const std::function<bool()> &current)
        : network_(network), current_(current), bearer_("Bearer " + access.secret) {}

    QVariantMap run(const QVariantMap &request);

private:
    Http::Response send(const QUrl &url, const QByteArray &method = "GET", Headers headers = {},
                        const QByteArray &body = {}, QFile *download = nullptr)
    {
        headers.insert("Authorization", bearer_);
        if (!body.isEmpty() && !headers.contains("Content-Type"))
            headers.insert("Content-Type", "application/json");
        return Http::send(network_, current_, url, method, headers, body, download);
    }

    QJsonObject metadata(const QString &id, QByteArray *etag = nullptr);
    QString cursor(QString previous);
    bool children(const QString &id, QList<QJsonObject> &items);
    QString directory(const QString &path, const QString &hint);
    QVariantMap download(const QJsonObject &item, const QString &local);
    QVariantMap upload(const QString &local, QJsonObject object, const QString &identity);
    QVariantMap result(const Http::Response &response, const QJsonObject &expected);

    QNetworkAccessManager &network_;
    const std::function<bool()> &current_;
    const QByteArray bearer_;
    QString root_;
    QString problem_ = QObject::tr("Google Drive returned incomplete or changed information. Refresh and try again.");
};

QJsonObject GoogleDrive::metadata(const QString &id, QByteArray *etag)
{
    if (!validId(id))
        return {};
    const auto reply = send(endpoint("files/" + id, {{"fields", fields}}));
    if (!reply.error.isEmpty() || reply.status != 200) {
        problem_ = issue(reply);
        return {};
    }
    const auto item = QJsonDocument::fromJson(reply.body).object();
    if (!ownedItem(item) || (id != "root" && item.value("id") != id))
        return {};
    if (etag)
        *etag = reply.headers.value("etag");
    return item;
}

QString GoogleDrive::cursor(QString previous)
{
    // Capture a starting point before the full folder read. Never return a
    // cursor until the caller has a complete, validated replacement listing.
    if (previous.isEmpty()) {
        const auto response = send(endpoint("changes/startPageToken", {{"fields", "startPageToken"}}));
        const auto value = QJsonDocument::fromJson(response.body).object().value("startPageToken").toString();
        if (response.error.isEmpty() && response.status == 200 && validToken(value))
            return value;
        problem_ = issue(response);
        return {};
    }
    QSet<QString> seen;
    while (validToken(previous) && !seen.contains(previous) && seen.size() < 32) {
        seen.insert(previous);
        const auto response = send(endpoint("changes", {{"pageToken", previous}, {"pageSize", "1000"},
            {"fields", "newStartPageToken,nextPageToken,changes(fileId,removed)"}, {"spaces", "drive"}}));
        if (!response.error.isEmpty() || response.status != 200) {
            if (response.error.isEmpty() && response.status == 410)
                return cursor({});
            problem_ = issue(response);
            return {};
        }
        const auto object = QJsonDocument::fromJson(response.body).object();
        if (!object.value("changes").isArray())
            return {};
        const auto next = object.value("nextPageToken").toString();
        const auto start = object.value("newStartPageToken").toString();
        if (next.isEmpty() && validToken(start))
            return start;
        if (!start.isEmpty())
            return {};
        previous = next;
    }
    return {};
}

bool GoogleDrive::children(const QString &id, QList<QJsonObject> &items)
{
    QString page;
    QSet<QString> seen, ids;
    do {
        Params params{{"q", "'" + id + "' in parents and trashed = false"}, {"pageSize", "1000"},
                      {"spaces", "drive"}, {"fields", "nextPageToken,incompleteSearch,files(" + fields + ")"}};
        if (!page.isEmpty())
            params.append({"pageToken", page});
        const auto reply = send(endpoint("files", params));
        if (!reply.error.isEmpty() || reply.status != 200) {
            problem_ = issue(reply);
            return false;
        }
        const auto data = QJsonDocument::fromJson(reply.body).object();
        if (!data.value("files").isArray() || data.value("incompleteSearch").toBool(true))
            return false;
        for (const auto &entry : data.value("files").toArray()) {
            const auto row = entry.toObject();
            const auto key = row.value("id").toString();
            if (items.size() >= 10000 || !childOf(row, id) || ids.contains(key))
                return false;
            ids.insert(key);
            items.append(row);
        }
        if (!data.contains("nextPageToken"))
            return true;
        page = data.value("nextPageToken").toString();
        if (!validToken(page) || seen.contains(page))
            return false;
        seen.insert(page);
    } while (seen.size() < 32);
    return false;
}

QString GoogleDrive::directory(const QString &path, const QString &hint)
{
    if (path == "/")
        return hint.isEmpty() || hint == "root" || hint == root_ ? root_ : QString{};
    auto parts = path.sliced(1).split('/');
    if (parts.size() > 32)
        return {};
    if (!hint.isEmpty()) {
        auto id = hint;
        while (!parts.isEmpty()) {
            if (!validId(id) || id == root_) return {};
            const auto row = metadata(id);
            if (row.value("mimeType") != folderType || row.value("name") != parts.takeLast())
                return {};
            id = parentId(row);
        }
        return id == root_ ? hint : QString{};
    }

    // Drive allows duplicate names. Never infer a destination from a name
    // shared by multiple folders.
    auto id = root_;
    for (const auto &part : parts) {
        QList<QJsonObject> items;
        if (!children(id, items)) return {};
        QString child;
        for (const auto &item : items) {
            if (item.value("name") != part || item.value("mimeType") != folderType) continue;
            if (!child.isEmpty()) {
                problem_ = QObject::tr("Several folders have this name. Open the intended folder first.");
                return {};
            }
            child = item.value("id").toString();
        }
        if (child.isEmpty()) return {};
        id = child;
    }
    return id;
}

QVariantMap GoogleDrive::download(const QJsonObject &item, const QString &local)
{
    const auto type = item.value("mimeType").toString();
    const bool asPdf = pdf(type);
    if (asPdf && !local.endsWith(".pdf", Qt::CaseInsensitive))
        return failure(QObject::tr("Choose a .pdf name for this Google Workspace export."));
    if (!asPdf && type.startsWith("application/vnd.google-apps."))
        return failure(QObject::tr("This Google Drive item cannot be downloaded. Open it with Google Workspace."));
    LocalTransfer output;
    if (!output.open(local, true))
        return failure(QObject::tr("Choose an unused download name in a writable folder."));
    const auto id = item.value("id").toString();
    const auto url = asPdf ? endpoint("files/" + id + "/export", {{"mimeType", "application/pdf"}})
                           : endpoint("files/" + id, {{"alt", "media"}});
    const auto reply = send(url, "GET", {}, {}, &output.file);
    if (!reply.error.isEmpty() || reply.status != 200)
        return failure(issue(reply));
    const auto size = output.file.size();
    if (asPdf) {
        if (size <= 0 || size > 10 * 1024 * 1024
            || reply.headers.value("content-type").split(';').first().toLower() != "application/pdf")
            return failure(QObject::tr("Google Workspace could not return a PDF within the export limit."));
    } else if (item.contains("size") && QString::number(size) != item.value("size").toString()) {
        return failure(problem_);
    }
    const auto checked = metadata(id);
    if (checked.value("version") != item.value("version") || !current_() || !output.publish())
        return failure(problem_);
    return {{"ok", true}, {"error", QString{}}, {"revision", item.value("version").toString()}, {"id", id}};
}

QVariantMap GoogleDrive::result(const Http::Response &reply, const QJsonObject &expected)
{
    if (!reply.error.isEmpty() || (reply.status != 200 && reply.status != 201))
        return failure(issue(reply));
    const auto item = QJsonDocument::fromJson(reply.body).object();
    if (!validId(item.value("id").toString()) || !revision(item.value("version").toString()))
        return failure(problem_);
    for (auto i = expected.constBegin(); i != expected.constEnd(); ++i)
        if (i.value() != item.value(i.key()))
            return failure(QObject::tr("The destination changed. Refresh Google Drive before retrying."));
    return {{"ok", true}, {"error", QString{}}, {"id", item.value("id").toString()},
            {"revision", item.value("version").toString()}};
}

QVariantMap GoogleDrive::upload(const QString &local, QJsonObject object, const QString &identity)
{
    LocalTransfer input;
    QTemporaryFile staged;
    if (!input.open(local, false) || !snapshot(input.file, staged, identity))
        return failure(QObject::tr("Choose a regular file up to 256 MiB and check temporary storage."));
    const auto size = staged.size();
    const QUrl start("https://www.googleapis.com/upload/drive/v3/files?uploadType=resumable&fields=id,name,parents,version,size");
    const auto reply = send(start, "POST", {{"X-Upload-Content-Type", "application/octet-stream"},
        {"X-Upload-Content-Length", QByteArray::number(size)}}, encode(object));
    if (!reply.error.isEmpty() || reply.status != 200)
        return failure(issue(reply));
    const auto session = QUrl::fromEncoded(reply.headers.value("location"), QUrl::StrictMode);
    if (!session.isValid() || session.scheme() != "https" || session.authority() != "www.googleapis.com"
        || session.path(QUrl::FullyEncoded) != start.path() || session.hasFragment()
        || !validToken(QUrlQuery(session).queryItemValue("upload_id", QUrl::FullyEncoded)))
        return failure(QObject::tr("The upload session did not point to Google Drive."));

    object.insert("size", QString::number(size));
    constexpr qint64 chunk = 8 * 1024 * 1024;
    const auto total = QByteArray::number(size);
    qint64 offset = 0;
    bool probed = false;
    for (int attempt = 0; attempt < 64; ++attempt) {
        if (!staged.seek(offset))
            return failure(problem_);
        const auto bytes = staged.read(qMin(chunk, size - offset));
        if (bytes.size() != qMin(chunk, size - offset))
            return failure(problem_);
        const auto end = offset + bytes.size();
        Headers headers{{"Content-Type", "application/octet-stream"}};
        if (size)
            headers.insert("Content-Range", "bytes " + QByteArray::number(offset)
                + "-" + QByteArray::number(end - 1) + "/" + total);
        auto response = send(session, "PUT", headers, bytes);
        if ((!response.error.isEmpty() || response.status >= 500) && !probed && current_()) {
            // A lost response can mean the chunk was committed. Ask the
            // original session and never create a second file as a retry.
            probed = true;
            response = send(session, "PUT", {{"Content-Range", "bytes */" + total}});
        }
        if (!response.error.isEmpty() || response.status != 308)
            return result(response, object);
        static const QRegularExpression range(QStringLiteral(R"(\Abytes=0-([0-9]{1,10})\z)"));
        const auto match = range.match(QString::fromLatin1(response.headers.value("range")));
        const qint64 next = match.hasMatch() ? match.captured(1).toLongLong() + 1 : -1;
        if (next <= offset || next > end || next >= size)
            break;
        offset = next;
    }
    return failure(QObject::tr("The upload could not be confirmed. Check the destination before retrying."));
}

QVariantMap GoogleDrive::run(const QVariantMap &request)
{
    const auto action = request.value("operation").toString();
    const auto path = request.value("path").toString();
    const auto target = request.value("target").toString();
    const auto id = request.value("id").toString();
    const auto version = request.value("revision").toString();
    const auto local = request.value("local").toString();
    const bool list = action == "list", create = action == "upload" || action == "mkdir";
    const bool destination = action == "copy" || action == "move" || action == "rename";
    if (!safePath(path) || (path == "/" && !list) || (!create && !destination && !list
        && action != "delete" && action != "download") || (destination && (!safePath(target)
        || target == "/" || target == path || target.startsWith(path + "/"))))
        return failure(QObject::tr("This Google Drive path or command is invalid."));
    if (create && !version.isEmpty())
        return failure(QObject::tr("Choose another name to save a separate copy on Google Drive."));
    if (!create && !list && (!validId(id) || !revision(version)))
        return failure(QObject::tr("Open the folder again and select the exact Google Drive item."));

    const auto root = metadata("root");
    root_ = root.value("id").toString();
    if (root_.isEmpty() || root.value("mimeType") != folderType || !parentId(root).isEmpty()
        || (request.contains("rootId") && !request.value("rootId").toString().isEmpty()
            && request.value("rootId").toString() != root_))
        return failure(problem_);

    const auto parent = request.value("parentId").toString();
    if (list) {
        const auto folder = directory(path, id.isEmpty() ? parent : id);
        if (folder.isEmpty())
            return failure(problem_);
        const auto next = cursor(request.value("cursor").toString());
        QList<QJsonObject> entries;
        if (next.isEmpty() || !children(folder, entries))
            return failure(problem_);
        QVariantList rows;
        QHash<QString, int> nameCounts;
        for (const auto &entry : entries)
            ++nameCounts[entry.value("name").toString()];
        for (const auto &entry : entries) {
            const auto name = entry.value("name").toString();
            const auto child = (path == "/" ? path : path + "/") + name;
            const auto mime = entry.value("mimeType").toString();
            const auto length = entry.value("size").toString();
            bool ok = false;
            const auto size = length.toLongLong(&ok);
            if (!safePath(child) || (entry.contains("size") && (!ok || size < 0)))
                return failure(problem_);
            rows.append(QVariantMap{{"name", name}, {"path", child}, {"folder", mime == folderType},
                {"size", ok ? size : qint64(-1)}, {"modified", entry.value("modifiedTime").toString()},
                {"revision", entry.value("version").toString()}, {"id", entry.value("id").toString()},
                {"duplicateName", nameCounts.value(name) > 1},
                {"downloadable", mime == folderType || pdf(mime) || !mime.startsWith("application/vnd.google-apps.")},
                {"parentId", folder}, {"mimeType", mime}, {"exportExtension", pdf(mime) ? "pdf" : ""}});
        }
        return {{"ok", true}, {"error", QString{}}, {"items", rows}, {"cursor", next},
                {"id", folder}, {"rootId", root_}};
    }

    const auto folder = directory(QFileInfo(path).path(), parent);
    if (folder.isEmpty())
        return failure(problem_);
    QByteArray etag;
    QJsonObject source;
    if (!create) {
        source = metadata(id, &etag);
        if (!childOf(source, folder) || source.value("name") != QFileInfo(path).fileName()
            || source.value("version") != version || id == root_)
            return failure(problem_);
        if (action == "download")
            return download(source, local);
        if (action == "copy" && source.value("mimeType") == folderType)
            return failure(QObject::tr("Google Drive only supports copying individual files here."));
    }
    const auto nextPath = destination ? target : path;
    const auto nextName = QFileInfo(nextPath).fileName();
    auto nextFolder = folder;
    if (destination) {
        const auto hint = request.value("targetParentId").toString();
        if (!hint.isEmpty() || QFileInfo(path).path() != QFileInfo(target).path())
            nextFolder = directory(QFileInfo(target).path(), hint);
        if (nextFolder.isEmpty() || nextFolder == id || (action == "rename" && nextFolder != folder))
            return failure(problem_);
    }
    if (action != "delete") {
        QList<QJsonObject> entries;
        if (!children(nextFolder, entries))
            return failure(problem_);
        for (const auto &entry : entries)
            if (entry.value("name") == nextName)
                return failure(QObject::tr("An item with this name already exists. Choose another name."));
    }
    QJsonObject desired{{"name", nextName}, {"parents", QJsonArray{nextFolder}}};
    if (create) {
        const auto generated = send(endpoint("files/generateIds", {{"count", "1"}, {"space", "drive"}}));
        const auto ids = QJsonDocument::fromJson(generated.body).object().value("ids").toArray();
        if (!generated.error.isEmpty() || generated.status != 200 || ids.size() != 1
            || !validId(ids.first().toString()))
            return failure(issue(generated));
        desired.insert("id", ids.first());
        if (action == "upload")
            return upload(local, desired, request.value("localIdentity").toString());
        desired.insert("mimeType", folderType);
        return result(send(endpoint("files", {{"fields", fields}}), "POST", {}, encode(desired)), desired);
    }

    const auto resource = "files/" + id;
    if (action == "copy") {
        const auto response = send(endpoint(resource + "/copy", {{"fields", fields}}), "POST", {}, encode(desired));
        return result(response, desired);
    }
    // A version is useful for checking the selected listing, but must never
    // be fabricated into a conditional HTTP header.
    static const QRegularExpression strong(QStringLiteral(R"(\A"[!#-~]{0,1022}"\z)"));
    if (!strong.match(QString::fromLatin1(etag)).hasMatch())
        return failure(QObject::tr("Google Drive did not return a revision suitable for a conditional change."));
    Params query{{"fields", fields}};
    const bool trash = action == "delete";
    if (nextFolder != folder) {
        query.append({"removeParents", folder});
        query.append({"addParents", nextFolder});
    }
    QJsonObject update = trash ? QJsonObject{{"trashed", true}} : QJsonObject{{"name", nextName}};
    if (trash)
        desired = update;
    desired.insert("id", id);
    return result(send(endpoint(resource, query), "PATCH", {{"If-Match", etag}}, encode(update)), desired);
}

} // namespace

QVariantMap googleDrive(const Access &access, const QVariantMap &request, const std::function<bool()> &current)
{
    QNetworkAccessManager network;
    return googleDrive(network, access, request, current);
}

QVariantMap googleDrive(QNetworkAccessManager &network, const Access &access, const QVariantMap &request,
                        const std::function<bool()> &current)
{
    if (access.root != QUrl("https://www.googleapis.com/") || access.resourceId.isEmpty()
        || access.secret.isEmpty() || !current || !current())
        return failure(QObject::tr("Reconnect Google Drive in Online Accounts."));
    return GoogleDrive(network, access, current).run(request);
}

} // namespace HyprShelld::Drives
