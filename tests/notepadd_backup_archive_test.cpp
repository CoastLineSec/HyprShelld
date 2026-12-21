#include "notepadd/note_backup_archive.h"
#include "notepadd/note_storage.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <zip.h>

using namespace HyprShelld;
using namespace HyprShelld::NoteBackupArchive;

namespace {
using Members = QMap<QByteArray, QByteArray>;

QByteArray checksum(const QByteArray &bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

// Build a small independent v1 fixture. Recompute the manifest checksum so
// schema errors reach the parser even when all ZIP members are intact.
QJsonObject record(const QByteArray &body)
{
    return {{"id", NoteStorage::newId()}, {"title", "Example"}, {"text", QString::fromLatin1(checksum(body))},
            {"folder", ""}, {"tags", QJsonArray{}}, {"updated", 1'760'000'000'123LL}, {"pinned", false},
            {"images", QJsonArray{}}, {"original", QJsonValue::Null}};
}

QJsonObject manifest(const QJsonObject &note)
{
    return {{"format", "notepadd"}, {"version", 1}, {"folders", QJsonArray{}}, {"notes", QJsonArray{note}}};
}

Members members(const QJsonObject &root, const QByteArray &body)
{
    const auto json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    return {{"manifest.json", json}, {"manifest.sha256", checksum(json)}, {"notes/0.txt", body}};
}

enum class Entry { Regular, Compressed, Link };

QByteArray archive(const Members &files, Entry kind = Entry::Regular)
{
    QTemporaryDir directory;
    if (!directory.isValid())
        return {};
    QFile file(directory.filePath("sample.zip"));
    auto *zip = zip_open(QFile::encodeName(file.fileName()), ZIP_CREATE | ZIP_EXCL, nullptr);
    if (!zip)
        return {};
    auto discard = qScopeGuard([&] { zip_discard(zip); });
    for (const auto &[name, data] : files.asKeyValueRange()) {
        auto *source = zip_source_buffer(zip, data.constData(), data.size(), 0);
        if (!source)
            return {};
        const auto index = zip_file_add(zip, name.constData(), source, ZIP_FL_ENC_UTF_8);
        if (index < 0) {
            zip_source_free(source);
            return {};
        }
        const bool text = name == "notes/0.txt";
        const auto method = text && kind == Entry::Compressed ? ZIP_CM_DEFLATE : ZIP_CM_STORE;
        const auto mode = text && kind == Entry::Link ? S_IFLNK : S_IFREG;
        if (zip_set_file_compression(zip, index, method, 0) < 0
            || zip_file_set_external_attributes(zip, index, 0, ZIP_OPSYS_UNIX, (mode | 0600u) << 16) < 0)
            return {};
    }
    if (zip_close(zip) < 0)
        return {};
    discard.dismiss();
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

bool rejected(const QByteArray &bytes)
{
    QString error;
    return !bytes.isEmpty() && !decode(bytes, error) && !error.isEmpty();
}
} // namespace

class NotepaddBackupArchiveTest final : public QObject {
    Q_OBJECT

private slots:
    void roundTrip()
    {
        Record note;
        note.id = NoteStorage::newId();
        note.title = "Tour de Montréal";
        note.text = QStringLiteral("\ufeffDay 1\n  📷\tSunrise\n");
        note.folder = "Trips";
        note.tags = {"été", "Travel"};
        note.pinned = true;
        note.updated = 1'760'000'000'123LL;
        note.images = {{NoteStorage::newId(), QByteArray("a\0b", 3), "image/png", "Café"},
                       {NoteStorage::newId(), "second", "image/jpeg", {}}};
        note.original = "Subject: Original\r\nContent-Type: text/html\r\n\r\n<b>Original</b>\r\n";
        note.originalImages = 1;
        Record empty;
        empty.id = NoteStorage::newId();
        empty.title = "Empty";
        empty.updated = note.updated - 100;
        const Backup backup{{"Trips", "Unused"}, {note, empty}};
        QString error;
        const auto bytes = encode(backup, error);
        QVERIFY2(!bytes.isEmpty(), qPrintable(error));
        const auto restored = decode(bytes, error);
        QVERIFY2(restored, qPrintable(error));
        QCOMPARE(restored->folders, backup.folders);
        QCOMPARE(restored->notes.size(), 2);
        const auto &result = restored->notes.first();
        QCOMPARE(result.id, note.id);
        QCOMPARE(result.title, note.title);
        QCOMPARE(result.text, note.text);
        QCOMPARE(result.folder, note.folder);
        QCOMPARE(result.tags, note.tags);
        QCOMPARE(result.updated, note.updated);
        QVERIFY(result.pinned);
        QCOMPARE(result.original, note.original);
        QCOMPARE(result.originalImages, note.originalImages);
        QCOMPARE(result.images.size(), note.images.size());
        for (int i = 0; i < result.images.size(); ++i) {
            QVERIFY(result.images[i].id.isEmpty());
            QCOMPARE(result.images[i].bytes, note.images[i].bytes);
            QCOMPARE(result.images[i].mimeType, note.images[i].mimeType);
            QCOMPARE(result.images[i].caption, note.images[i].caption);
        }
        const auto &blank = restored->notes.last();
        QCOMPARE(blank.id, empty.id);
        QVERIFY(blank.text.isEmpty() && blank.images.isEmpty() && blank.original.isEmpty());
        QCOMPARE(blank.originalImages, -1);
        QVERIFY(!blank.pinned);
        const auto folders = decode(encode({{"Unused"}, {}}, error), error);
        QVERIFY2(folders, qPrintable(error));
        QCOMPARE(folders->folders, QStringList{"Unused"});
        QVERIFY(folders->notes.isEmpty());
    }

    void envelopeAndIntegrity()
    {
        const QByteArray body(512, 'a');
        const QByteArray image("a\0b", 3);
        const QByteArray original = "Subject: Original\r\n\r\nMessage\r\n";
        auto note = record(body);
        note["images"] = QJsonArray{QJsonObject{{"mimeType", "image/png"}, {"caption", "Hill"},
                                               {"sha256", QString::fromLatin1(checksum(image))}}};
        note["original"] = QJsonObject{{"images", 0}, {"sha256", QString::fromLatin1(checksum(original))}};
        auto valid = members(manifest(note), body);
        valid.insert("notes/0/0", image);
        valid.insert("notes/0.eml", original);
        const auto bytes = archive(valid);
        QString error;
        const auto decoded = decode(bytes, error);
        QVERIFY2(decoded, qPrintable(error));
        QCOMPARE(decoded->notes.size(), 1);
        QCOMPARE(decoded->notes.first().text.toUtf8(), body);
        QVERIFY(rejected("not a backup"));
        QVERIFY(rejected(bytes.chopped(12)));
        QVERIFY(rejected(archive(valid, Entry::Compressed)));
        QVERIFY(rejected(archive(valid, Entry::Link)));
        for (const auto &name : valid.keys()) {
            auto changed = valid;
            changed.remove(name);
            QVERIFY2(rejected(archive(changed)), name.constData());
            // Repack using the same lengths and valid ZIP CRCs.
            auto data = valid.value(name);
            if (name == "manifest.json")
                data.replace("Example", "Changed");
            else
                data[0] = data.at(0) == '0' ? '1' : '0';
            changed.insert(name, data);
            QVERIFY2(rejected(archive(changed)), name.constData());
        }
        for (const auto *name : {"unexpected", "../outside", "/absolute", "notes\\0.txt", "notes/0/1"}) {
            auto extra = valid;
            extra.insert(name, "extra");
            QVERIFY2(rejected(archive(extra)), name);
        }
        auto duplicate = valid;
        duplicate.insert("notes/1.txt", body);
        // libzip prevents creating duplicate names directly.
        auto repeated = archive(duplicate);
        QCOMPARE(repeated.count("notes/1.txt"), 2);
        QVERIFY(rejected(repeated.replace("notes/1.txt", "notes/0.txt")));
    }

    void metadata()
    {
        const QByteArray text = "body";
        const auto note = record(text);
        const QByteArray malformed("broken\xff");
        QVERIFY(rejected(archive(members(manifest(record(malformed)), malformed))));
        auto root = manifest(note);
        root["version"] = 2;
        QVERIFY(rejected(archive(members(root, text))));
        root = manifest(note);
        root["extra"] = true;
        QVERIFY(rejected(archive(members(root, text))));
        const QJsonObject invalid{{"pinned", "true"}, {"tags", QJsonArray{false}}, {"updated", 1.5},
                                  {"images", "file"}, {"original", QJsonObject{}}, {"extra", "unknown"}};
        for (auto it = invalid.begin(); it != invalid.end(); ++it) {
            auto bad = note;
            bad[it.key()] = it.value();
            QVERIFY2(rejected(archive(members(manifest(bad), text))), qPrintable(it.key()));
        }
        root = manifest(note);
        root["notes"] = QJsonArray{note, note};
        auto duplicate = members(root, text);
        duplicate.insert("notes/1.txt", text);
        QVERIFY(rejected(archive(duplicate)));
    }

    void limits()
    {
        const QByteArray large(NoteStorage::maxBytes + 1, 'x');
        QVERIFY(rejected(archive(members(manifest(record(large)), large))));
        QString error;
        Record note;
        note.id = NoteStorage::newId();
        note.title = "Album";
        note.updated = 1'760'000'000'123LL;
        const NoteLibrary::Image photo{{}, "pixels", "image/png", {}};
        note.images = QList<NoteLibrary::Image>(NoteLibrary::maxImages, photo);
        const auto bytes = encode({{}, {note}}, error);
        QVERIFY2(!bytes.isEmpty(), qPrintable(error));
        QVERIFY(decode(bytes, error));
        note.images.append(photo);
        QVERIFY(encode({{}, {note}}, error).isEmpty());
        QVERIFY(!error.isEmpty());
        note.images.resize(1);
        note.original = "Subject: Original\r\n\r\nMessage\r\n";
        note.originalImages = maxPictures;
        QVERIFY(encode({{}, {note}}, error).isEmpty());
        QVERIFY(!error.isEmpty());
        note.original = QByteArray(NoteStorage::maxOriginalBytes + 1, 'x');
        note.originalImages = 0;
        QVERIFY(encode({{}, {note}}, error).isEmpty());
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(NotepaddBackupArchiveTest)
#include "notepadd_backup_archive_test.moc"
