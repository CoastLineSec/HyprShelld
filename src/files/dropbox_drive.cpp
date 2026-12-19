#include "dropbox_drive.h"
#include "drive_http.h"
#include "drive_local.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSet>

namespace HyprShelld::Drives {
namespace {

using Http::Response;
using Headers = QMap<QByteArray, QByteArray>;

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
    case 403:
    case 422:
        return fail(QObject::tr("Dropbox access or the account root changed. Check Online Accounts."));
    case 409:
        return fail(QObject::tr("The item changed, the destination is taken or the cursor expired. Refresh Dropbox."));
    case 429:
        return fail(QObject::tr("Dropbox is busy. Check the destination before trying again."));
    case 507:
        return fail(QObject::tr("Dropbox has insufficient free space."));
    default:
        return fail(QObject::tr("Dropbox did not confirm this operation. Refresh before retrying."));
    }
}

bool validId(const QString &id)
{
    static const QRegularExpression valid(R"(\Aid:[a-zA-Z0-9_-]{1,1024}\z)");
    return valid.match(id).hasMatch();
}

bool validRevision(const QString &value)
{
    static const QRegularExpression valid(R"(\A[0-9a-f]{9,128}\z)");
    return valid.match(value).hasMatch();
}

QByteArray json(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

// Dropbox requires ASCII header values even for names with non-ASCII characters.
QByteArray argument(const QJsonObject &object)
{
    QByteArray result;
    for (const auto c : QString::fromUtf8(json(object))) {
        if (c.unicode() < 127)
            result.append(c.toLatin1());
        else
            result.append("\\u" + QByteArray::number(c.unicode(), 16).rightJustified(4, '0'));
    }
    return result;
}

QJsonObject metadata(const Response &response)
{
    if (!response.error.isEmpty() || response.status != 200)
        return {};
    const auto result = QJsonDocument::fromJson(response.body).object();
    return result.contains("metadata") ? result.value("metadata").toObject() : result;
}

bool consistent(const QJsonObject &item, const QString &path, bool folder)
{
    const auto id = item.value("id").toString();
    const auto type = item.value(".tag").toString();
    return validId(id) && item.value("path_display").toString() == path
        && item.value("name").toString() == QFileInfo(path).fileName()
        && (folder ? (type == "folder" || (type.isEmpty() && !item.contains("rev")))
                   : ((type == "file" || type.isEmpty()) && validRevision(item.value("rev").toString())));
}

struct Dropbox {
    QNetworkAccessManager &network;
    const Access &access;
    const std::function<bool()> &current;

    Headers headers() const
    {
        return {{"Authorization", "Bearer " + access.secret},
                {"Dropbox-API-Path-Root", json({{".tag", "root"}, {"root", access.resourceId}})}};
    }

    Response api(const QString &route, const QJsonObject &args) const
    {
        auto fields = headers();
        fields.insert("Content-Type", "application/json");
        return Http::send(network, current, QUrl("https://api.dropboxapi.com/2/files/" + route),
                          "POST", fields, json(args));
    }

    Response transfer(const QString &route, const QJsonObject &args,
                      const QByteArray &data = {}, QFile *output = nullptr) const
    {
        auto fields = headers();
        fields.insert("Dropbox-API-Arg", argument(args));
        fields.insert("Content-Type", "application/octet-stream");
        return Http::send(network, current, QUrl("https://content.dropboxapi.com/2/files/" + route),
                          "POST", fields, data, output);
    }

    QVariantMap list(const QString &folder, bool delta, QString cursor) const
    {
        QSet<QString> visited, seen;
        QVariantList items;
        const auto invalid = fail(QObject::tr("Dropbox returned an incomplete or invalid folder listing."));
        for (int page = 0; page < 100; ++page) {
            if (cursor.size() > 16384 || visited.contains(cursor))
                return invalid;
            visited.insert(cursor);
            const auto result = cursor.isEmpty()
                ? api("list_folder", {{"path", folder == "/" ? QString{} : folder},
                                      {"recursive", delta}, {"include_deleted", delta}, {"limit", 500}})
                : api("list_folder/continue", {{"cursor", cursor}});
            if (!result.error.isEmpty() || result.status != 200)
                return failure(result);
            const auto body = QJsonDocument::fromJson(result.body).object();
            cursor = body.value("cursor").toString();
            if (cursor.isEmpty() || cursor.size() > 16384 || !body.value("has_more").isBool()
                || !body.value("entries").isArray())
                return invalid;
            for (const auto &value : body.value("entries").toArray()) {
                const auto item = value.toObject();
                const auto path = item.value("path_display").toString();
                const auto kind = item.value(".tag").toString();
                const auto directory = QFileInfo(path).path();
                if (items.size() >= 10000 || !safePath(path) || path == "/"
                    || (!delta && (directory != folder || seen.contains(path.toCaseFolded()))))
                    return invalid;
                if (delta && kind == "deleted") {
                    items.append(QVariantMap{{"path", path}, {"deleted", true}});
                    continue;
                }
                const bool isFolder = kind == "folder";
                if ((!isFolder && kind != "file") || !consistent(item, path, isFolder))
                    return invalid;
                seen.insert(path.toCaseFolded());
                const auto id = item.value("id").toString();
                const bool downloadable = item.value("is_downloadable").toBool(true);
                items.append(QVariantMap{{"id", id}, {"name", item.value("name").toString()},
                    {"path", path}, {"folder", isFolder}, {"size", item.value("size").toInteger(-1)},
                    {"revision", isFolder ? id : item.value("rev").toString()},
                    {"modified", item.value("server_modified").toString()}, {"downloadable", downloadable}});
            }
            if (!body.value("has_more").toBool()) {
                QVariantMap result{{"ok", true}, {"error", QString{}}, {"items", items}};
                if (delta)
                    result.insert("cursor", cursor);
                return result;
            }
        }
        return invalid;
    }

    Response upload(QTemporaryFile &file, const QString &path, const QString &revision) const
    {
        QJsonObject commit{{"path", path}, {"autorename", false}, {"strict_conflict", true}, {"mode", "add"}};
        if (!revision.isEmpty())
            commit.insert("mode", QJsonObject{{".tag", "update"}, {"update", revision}});
        constexpr qint64 block = 8 * 1024 * 1024;
        if (file.size() <= block) {
            const auto data = file.readAll();
            return data.size() == file.size() ? transfer("upload", commit, data) : Response{};
        }
        auto result = transfer("upload_session/start", {{"close", false}});
        if (!result.error.isEmpty() || result.status != 200)
            return result;
        const auto session = metadata(result).value("session_id").toString();
        if (session.isEmpty() || session.size() > 2048)
            return {};
        QJsonObject cursor{{"session_id", session}, {"offset", 0}};
        for (qint64 offset = 0; offset < file.size();) {
            const auto size = qMin(block, file.size() - offset);
            const auto bytes = file.read(size);
            if (bytes.size() != size)
                return {};
            const QJsonObject part{{"cursor", cursor}, {"close", false}};
            result = transfer("upload_session/append_v2", part, bytes);
            if (!result.error.isEmpty() || result.status >= 500) {
                // Only repeat a chunk at its exact offset in the same session.
                // Publishing the completed upload is never retried here.
                if (!current())
                    return result;
                result = transfer("upload_session/append_v2", part, bytes);
            }
            if (result.status == 409 && result.error.isEmpty()) {
                const auto error = QJsonDocument::fromJson(result.body).object().value("error").toObject();
                const auto details = error.value("incorrect_offset").toObject(error);
                if (error.value(".tag").toString() != "incorrect_offset"
                    || details.value("correct_offset").toInteger(-1) != offset + size)
                    return result;
            } else if (result.status != 200 || !result.error.isEmpty()) {
                return result;
            }
            offset += size;
            cursor.insert("offset", offset);
        }
        return transfer("upload_session/finish", {{"cursor", cursor}, {"commit", commit}});
    }
};

} // namespace

QVariantMap dropbox(const Access &access, const QVariantMap &request, const std::function<bool()> &current)
{
    QNetworkAccessManager network;
    return dropbox(network, access, request, current);
}

QVariantMap dropbox(QNetworkAccessManager &network, const Access &access, const QVariantMap &request,
                    const std::function<bool()> &current)
{
    static const QRegularExpression root(R"(\A[0-9]{1,64}\z)");
    const auto invalid = fail(QObject::tr("Refresh Dropbox and select a supported item."));
    const auto op = request.value("operation").toString();
    const auto path = request.value("path").toString();
    const auto target = request.value("target").toString();
    const auto revision = request.value("revision").toString();
    const auto id = request.value("id").toString();
    const bool folder = op == "mkdir" || request.value("folder").toBool();
    const bool upload = op == "upload", download = op == "download";
    const bool move = op == "move" || op == "rename";
    const bool copy = op == "copy";
    if (!current || !current() || !root.match(access.resourceId).hasMatch() || access.secret.isEmpty()
        || (access.root != QUrl("https://api.dropboxapi.com/") && access.root != QUrl("https://api.dropboxapi.com"))
        || !safePath(path) || (!id.isEmpty() && !validId(id)))
        return invalid;

    Dropbox drive{network, access, current};
    if (op == "list" || (op == "delta" && path == "/"))
        return drive.list(path, op == "delta", op == "delta" ? request.value("cursor").toString() : QString{});
    if (path == "/" || ((upload || download) && folder)
        || (op != "mkdir" && !(upload && revision.isEmpty())
            && (folder ? !validId(revision) : !validRevision(revision)))
        || ((move || copy) && (!safePath(target) || target == "/" || path == target
                                || target.startsWith(path + '/', Qt::CaseInsensitive))))
        return invalid;
    LocalTransfer local;
    QTemporaryFile source;
    if ((upload || download) && !local.open(request.value("local").toString(), download))
        return fail(QObject::tr("Choose a file up to 256 MiB or an unused download name."));

    Response result;
    if (download) {
        result = drive.transfer("download", {{"path", "rev:" + revision}}, {}, &local.file);
        auto downloaded = QJsonDocument::fromJson(result.headers.value("dropbox-api-result")).object();
        if (!result.error.isEmpty() || result.status != 200 || !consistent(downloaded, path, false)
            || downloaded.value("rev").toString() != revision
            || (!id.isEmpty() && downloaded.value("id").toString() != id)
            || downloaded.value("size").toInteger(-1) != local.file.size())
            return failure(result);
        if (!current() || !local.publish())
            return fail(QObject::tr("The destination changed. Check the folder and choose an unused name."));
        return {{"ok", true}, {"error", QString{}}, {"revision", revision}};
    } else if (upload) {
        if (!snapshot(local.file, source, request.value("localIdentity").toString()))
            return fail(QObject::tr("The local file changed or could not be staged."));
        result = drive.upload(source, path, revision);
    } else if (op == "mkdir") {
        result = drive.api("create_folder_v2", {{"path", path}, {"autorename", false}});
    } else if (op == "delete") {
        if (folder)
            return fail(QObject::tr("Dropbox cannot verify a folder revision before deletion. Manage this folder in Dropbox."));
        result = drive.api("delete_v2", {{"path", id.isEmpty() ? path : id}, {"parent_rev", revision}});
        if (metadata(result).value("rev").toString() == revision)
            return {{"ok", true}, {"error", QString{}}};
        return failure(result);
    } else if (move || copy) {
        // The relocation API has no If-Match. Resolve the displayed revision,
        // then operate only on that item ID and refuse destination conflicts.
        const auto observed = drive.api("get_metadata", {{"path", path}});
        const auto original = metadata(observed);
        const auto key = original.value("id").toString();
        if (!consistent(original, path, folder) || (!id.isEmpty() && key != id)
            || (folder ? key : original.value("rev").toString()) != revision)
            return failure(observed);
        result = drive.api(move ? "move_v2" : "copy_v2",
                           {{"from_path", key}, {"to_path", target}, {"autorename", false}});
    } else {
        return invalid;
    }
    const auto item = metadata(result);
    const auto key = item.value("id").toString();
    if (!consistent(item, (move || copy) ? target : path, folder)
        || (!id.isEmpty() && ((move && key != id) || (copy && key == id)))
        || (upload && item.value("size").toInteger(-1) != source.size()))
        return failure(result);
    return {{"ok", true}, {"error", QString{}}, {"id", key},
            {"revision", folder ? key : item.value("rev").toString()}};
}

} // namespace HyprShelld::Drives
