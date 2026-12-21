#include "note_backup_archive.h"

#include "note_storage.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QtEndian>

#include <memory>
#include <sys/stat.h>
#include <zip.h>

namespace HyprShelld::NoteBackupArchive {
namespace {
using Archive = std::unique_ptr<zip_t, decltype(&zip_discard)>;
using Source = std::unique_ptr<zip_source_t, decltype(&zip_source_free)>;
constexpr auto manifest = "manifest.json";
constexpr auto checksum = "manifest.sha256";
constexpr int maxEntries = 2 + 2 * maxNotes + maxPictures;
constexpr int maxPath = 16; // All names are fixed or generated from bounded numeric indices.

QByteArray digest(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

QByteArray basePath(qsizetype index)
{
    return "notes/" + QByteArray::number(index);
}

// Version 1 uses ordinary stored ZIP members without comments or extra
// fields. Include both file headers and both copies of each path in the cap.
qsizetype memberSize(QByteArrayView path, qsizetype bytes)
{
    return 30 + 46 + 2 * path.size() + bytes;
}

QByteArray pack(const QMap<QByteArray, QByteArray> &parts, qsizetype size)
{
    Source source(zip_source_buffer_create(nullptr, 0, 0, nullptr), zip_source_free);
    if (!source)
        return {};
    Archive zip(zip_open_from_source(source.get(), ZIP_CREATE | ZIP_TRUNCATE, nullptr), zip_discard);
    if (!zip)
        return {};
    zip_source_keep(source.get()); // Read the committed buffer after zip_close.
    for (const auto &[name, bytes] : parts.asKeyValueRange()) {
        Source data(zip_source_buffer(zip.get(), bytes.constData(), bytes.size(), 0), zip_source_free);
        if (!data)
            return {};
        const auto i = zip_file_add(zip.get(), name.constData(), data.get(), ZIP_FL_ENC_UTF_8);
        if (i < 0)
            return {};
        data.release();
        if (zip_set_file_compression(zip.get(), i, ZIP_CM_STORE, 0)
            || zip_file_set_external_attributes(zip.get(), i, 0, ZIP_OPSYS_UNIX, (S_IFREG | 0600u) << 16))
            return {};
    }
    if (zip_close(zip.get()))
        return {};
    zip.release();
    zip_stat_t stat{};
    if (zip_source_stat(source.get(), &stat) || !(stat.valid & ZIP_STAT_SIZE)
        || stat.size != static_cast<zip_uint64_t>(size) || zip_source_open(source.get()))
        return {};
    QByteArray result(size, Qt::Uninitialized);
    const auto count = zip_source_read(source.get(), result.data(), size);
    if (zip_source_close(source.get()) || count != size)
        return {};
    return result;
}

struct Member {
    zip_uint64_t index = 0;
    qsizetype size = -1;
    QByteArray hash;
};

// Bound directory allocation before libzip opens the archive. ZIP64 and
// split archives are unnecessary within the backup limits.
int entryCount(const QByteArray &bytes)
{
    if (bytes.size() < 22 || bytes.size() > maxArchiveBytes || !bytes.startsWith("PK\003\004"))
        return 0;
    const auto *end = bytes.constData() + bytes.size() - 22;
    const auto count = qFromLittleEndian<quint16>(end + 10);
    const auto span = qFromLittleEndian<quint32>(end + 12);
    const auto offset = qFromLittleEndian<quint32>(end + 16);
    if (QByteArrayView(end, 4) != "PK\005\006" || qFromLittleEndian<quint32>(end + 4)
        || qFromLittleEndian<quint16>(end + 20) || count != qFromLittleEndian<quint16>(end + 8)
        || count < 2 || count > maxEntries || span > count * (46u + maxPath) || qint64(offset) + span != bytes.size() - 22)
        return 0;
    return count;
}

bool indexMembers(zip_t *zip, int count, qsizetype size, QHash<QByteArray, Member> &members)
{
    if (zip_get_num_entries(zip, 0) != count)
        return false;
    constexpr auto fields = ZIP_STAT_NAME | ZIP_STAT_SIZE | ZIP_STAT_COMP_SIZE | ZIP_STAT_COMP_METHOD
        | ZIP_STAT_ENCRYPTION_METHOD;
    qsizetype expected = 22;
    for (int i = 0; i < count; ++i) {
        zip_stat_t stat{};
        zip_uint32_t attributes{};
        if (zip_stat_index(zip, i, ZIP_FL_ENC_RAW, &stat) || (stat.valid & fields) != fields || !stat.name
            || stat.encryption_method != ZIP_EM_NONE || stat.comp_method != ZIP_CM_STORE
            || stat.comp_size != stat.size || zip_file_get_external_attributes(zip, i, 0, nullptr, &attributes))
            return false;
        const auto type = (attributes >> 16) & S_IFMT;
        const QByteArray name(stat.name);
        if ((type && type != S_IFREG) || (attributes & 0x10) || name.size() > maxPath || members.contains(name)
            || stat.size > static_cast<zip_uint64_t>(name == manifest ? maxManifestBytes : NoteStorage::maxOriginalBytes))
            return false;
        expected += memberSize(name, stat.size);
        if (expected > size)
            return false;
        members.insert(name, {static_cast<zip_uint64_t>(i), static_cast<qsizetype>(stat.size), {}});
    }
    return expected == size;
}

bool read(zip_t *zip, const Member &entry, QByteArray &bytes)
{
    if (entry.size < 0)
        return false;
    auto *file = zip_fopen_index(zip, entry.index, 0);
    if (!file)
        return false;
    bytes.resizeForOverwrite(entry.size);
    char extra;
    const bool ok = zip_fread(file, bytes.data(), entry.size) == entry.size && zip_fread(file, &extra, 1) == 0;
    return zip_fclose(file) == 0 && ok && (entry.hash.isEmpty() || digest(bytes) == entry.hash);
}

bool strings(const QJsonValue &value, int max, QStringList &out)
{
    if (!value.isArray() || value.toArray().size() > max)
        return false;
    for (const auto &item : value.toArray()) {
        if (!item.isString() || !item.toString().isValidUtf16())
            return false;
        out.append(item.toString());
    }
    return true;
}

bool parse(const QByteArray &json, QHash<QByteArray, Member> &members, Backup &backup, QList<Member> &payloads)
{
    const auto document = QJsonDocument::fromJson(json);
    const auto root = document.object();
    // Only the compact representation is written. A duplicate property
    // would otherwise disappear when the JSON object is parsed.
    if (root.size() != 4 || root["format"] != "notepadd" || root["version"].toInt() != 1
        || !root["notes"].isArray() || root["notes"].toArray().size() > maxNotes
        || !strings(root["folders"], maxFolders, backup.folders) || document.toJson(QJsonDocument::Compact) != json)
        return false;
    const auto expect = [&](const QByteArray &path, const QJsonValue &hash, qsizetype limit, bool empty = false) {
        auto entry = members.take(path);
        if (entry.size < (empty ? 0 : 1) || entry.size > limit || hash.toString().size() != 64)
            return false;
        entry.hash = hash.toString().toLatin1();
        payloads.append(std::move(entry));
        return true;
    };
    QSet<QString> ids;
    int pictures = 0;
    for (const auto &value : root["notes"].toArray()) {
        const auto row = value.toObject();
        const auto base = basePath(backup.notes.size());
        Record note;
        note.updated = row["updated"].toInteger(-1);
        if (row.size() != 9 || !row["id"].isString() || !row["title"].isString() || !row["folder"].isString()
            || note.updated < 0 || !row["pinned"].isBool() || !strings(row["tags"], 16, note.tags)
            || !row["images"].isArray() || row["images"].toArray().size() > NoteLibrary::maxImages
            || !expect(base + ".txt", row["text"], NoteStorage::maxBytes, true))
            return false;
        note.id = row["id"].toString();
        note.title = row["title"].toString();
        note.folder = row["folder"].toString();
        note.pinned = row["pinned"].toBool();
        if (ids.contains(note.id) || !note.id.isValidUtf16() || !note.title.isValidUtf16() || !note.folder.isValidUtf16())
            return false;
        ids.insert(note.id);
        qsizetype total = 0;
        for (const auto &item : row["images"].toArray()) {
            const auto image = item.toObject();
            if (image.size() != 3 || !image["caption"].isString() || !image["mimeType"].isString()
                || !image["caption"].toString().isValidUtf16() || !image["mimeType"].toString().isValidUtf16()
                || ++pictures > maxPictures || !expect(base + '/' + QByteArray::number(note.images.size()),
                                                       image["sha256"], NoteLibrary::maxImageBytes))
                return false;
            total += payloads.last().size;
            if (total > NoteLibrary::maxTotalImageBytes)
                return false;
            note.images.append({{}, {}, image["mimeType"].toString().toUtf8(), image["caption"].toString()});
        }
        if (!row["original"].isNull()) {
            const auto original = row["original"].toObject();
            note.originalImages = original["images"].toInt(-1);
            if (original.size() != 2 || note.originalImages < 0 || note.originalImages > maxPictures - pictures
                || !expect(base + ".eml", original["sha256"], NoteStorage::maxOriginalBytes))
                return false;
            pictures += note.originalImages;
        }
        backup.notes.append(std::move(note));
    }
    return members.isEmpty() && (!backup.notes.isEmpty() || !backup.folders.isEmpty());
}
} // namespace

QByteArray encode(const Backup &backup, QString &error)
{
    error = NoteLibrary::tr("The notes are invalid or exceed the backup limits.");
    if ((backup.notes.isEmpty() && backup.folders.isEmpty()) || backup.notes.size() > maxNotes
        || backup.folders.size() > maxFolders)
        return {};
    QMap<QByteArray, QByteArray> parts;
    qsizetype size = 22;
    const auto add = [&](const QByteArray &path, const QByteArray &bytes) {
        size += memberSize(path, bytes.size());
        if (size <= maxArchiveBytes)
            parts.insert(path, bytes);
    };
    QJsonArray rows;
    QSet<QString> ids;
    int pictures = 0;
    for (const auto &note : backup.notes) {
        if (ids.contains(note.id) || note.updated < 0 || note.tags.size() > 16 || note.text.size() > NoteStorage::maxBytes
            || !note.text.isValidUtf16() || note.images.size() > NoteLibrary::maxImages || note.originalImages < -1
            || (note.originalImages < 0) != note.original.isEmpty() || note.original.size() > NoteStorage::maxOriginalBytes
            || note.images.size() + qMax(0, note.originalImages) > maxPictures - pictures)
            return {};
        ids.insert(note.id);
        pictures += note.images.size() + qMax(0, note.originalImages);
        const auto base = basePath(rows.size());
        const auto text = note.text.toUtf8();
        if (text.size() > NoteStorage::maxBytes)
            return {};
        add(base + ".txt", text);
        QJsonArray images;
        qsizetype total = 0;
        for (const auto &image : note.images) {
            total += image.bytes.size();
            if (image.bytes.isEmpty() || image.bytes.size() > NoteLibrary::maxImageBytes
                || total > NoteLibrary::maxTotalImageBytes)
                return {};
            add(base + '/' + QByteArray::number(images.size()), image.bytes);
            images.append(QJsonObject{{"mimeType", QString::fromUtf8(image.mimeType)}, {"caption", image.caption},
                                      {"sha256", QString::fromLatin1(digest(image.bytes))}});
        }
        QJsonValue original(QJsonValue::Null);
        if (!note.original.isEmpty()) {
            add(base + ".eml", note.original);
            original = QJsonObject{{"images", note.originalImages}, {"sha256", QString::fromLatin1(digest(note.original))}};
        }
        if (size > maxArchiveBytes)
            return {};
        rows.append(QJsonObject{{"id", note.id}, {"title", note.title}, {"folder", note.folder},
                                {"tags", QJsonArray::fromStringList(note.tags)}, {"updated", note.updated},
                                {"pinned", note.pinned}, {"text", QString::fromLatin1(digest(text))},
                                {"images", images}, {"original", original}});
    }
    const QJsonObject root{{"format", "notepadd"}, {"version", 1},
                           {"folders", QJsonArray::fromStringList(backup.folders)}, {"notes", rows}};
    const auto json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    add(manifest, json);
    add(checksum, digest(json));
    if (json.size() > maxManifestBytes || size > maxArchiveBytes)
        return {};
    auto bytes = pack(parts, size);
    if (bytes.isEmpty())
        error = NoteLibrary::tr("Could not create the notes backup.");
    else
        error.clear();
    return bytes;
}

std::optional<Backup> decode(const QByteArray &bytes, QString &error)
{
    error = NoteLibrary::tr("This notes backup is damaged, unsupported or exceeds the backup limits.");
    const int count = entryCount(bytes);
    if (!count)
        return {};
    Source source(zip_source_buffer_create(bytes.constData(), bytes.size(), 0, nullptr), zip_source_free);
    if (!source)
        return {};
    Archive zip(zip_open_from_source(source.get(), ZIP_RDONLY | ZIP_CHECKCONS, nullptr), zip_discard);
    if (!zip)
        return {};
    source.release();
    QHash<QByteArray, Member> members;
    if (!indexMembers(zip.get(), count, bytes.size(), members))
        return {};
    const auto hash = members.take(checksum);
    QByteArray json, sum;
    if (hash.size != 64 || !read(zip.get(), hash, sum) || !read(zip.get(), members.take(manifest), json)
        || digest(json) != sum)
        return {};
    // Claim every entry by its generated path and check aggregate limits
    // before allocating any note text, original messages or pictures.
    Backup backup;
    QList<Member> payloads;
    if (!parse(json, members, backup, payloads))
        return {};
    qsizetype i = 0;
    for (auto &note : backup.notes) {
        QByteArray text;
        if (!read(zip.get(), payloads[i++], text))
            return {};
        QStringDecoder decoder(QStringDecoder::Utf8,
            QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
        note.text = decoder.decode(text);
        if (decoder.hasError())
            return {};
        for (auto &image : note.images) {
            if (!read(zip.get(), payloads[i++], image.bytes))
                return {};
        }
        if (note.originalImages >= 0 && !read(zip.get(), payloads[i++], note.original))
            return {};
    }
    error.clear();
    return backup;
}
} // namespace HyprShelld::NoteBackupArchive
