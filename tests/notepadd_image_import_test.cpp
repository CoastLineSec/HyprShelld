#include "notepadd/note_image_import.h"

#include "notepadd/draft_store.h"
#include "notepadd/note_image.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QMimeData>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <sys/stat.h>

using namespace HyprShelld;
namespace Import = HyprShelld::NoteImageImport;

namespace {

QByteArray encode(const QImage &image, const char *format = "PNG")
{
    QByteArray bytes;
    QBuffer output(&bytes);
    if (!output.open(QIODevice::WriteOnly) || !image.save(&output, format))
        return {};
    return bytes;
}

QByteArray sample(const char *format = "PNG")
{
    QImage image(5, 2, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    image.setText("Description", "Original caption");
    return encode(image, format);
}

QUrl file(const QString &path, const QByteArray &bytes)
{
    QFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.flush())
        return {};
    return QUrl::fromLocalFile(path);
}

Import::Source files(const QList<QUrl> &urls)
{
    Import::Source source;
    source.urls = urls;
    return source;
}

bool rejected(const Import::Source &source)
{
    const auto result = Import::read(source);
    return result.images.isEmpty() && !result.error.isEmpty();
}

class Clipboard final : public QMimeData {
public:
    mutable QStringList requested;

protected:
    QVariant retrieveData(const QString &mime, QMetaType type) const override
    {
        requested.append(mime);
        return QMimeData::retrieveData(mime, type);
    }
};
} // namespace

class NotepaddImageImportTest final : public QObject {
    Q_OBJECT

    QTemporaryDir home_;

private slots:
    void initTestCase()
    {
        QVERIFY(home_.isValid());
        QVERIFY(qputenv("XDG_DATA_HOME", QFile::encodeName(home_.filePath("data"))));
        QVERIFY(qputenv("XDG_STATE_HOME", QFile::encodeName(home_.filePath("state"))));
        QVERIFY(qputenv("XDG_RUNTIME_DIR", QFile::encodeName(home_.path())));
    }

    void plainPasteNeverFetchesMarkupOrPictures()
    {
        Clipboard text;
        text.setText("https://example.invalid/a.png");
        text.setHtml("<img src=\"https://example.invalid/b.png\">");
        QVERIFY(!Import::fromMime(text));
        QVERIFY(text.requested.isEmpty());

        Clipboard link;
        link.setUrls({QUrl("https://example.invalid/c.png")});
        QVERIFY(!Import::fromMime(link));
        QCOMPARE(link.requested, QStringList{"text/uri-list"});

        Clipboard vector;
        vector.setData("image/svg+xml", "<svg/>");
        vector.setImageData(QImage(1, 1, QImage::Format_RGB32));
        QVERIFY(!Import::fromMime(vector));
        QVERIFY(vector.requested.isEmpty());
    }

    void snapshotsOriginalBeforeRaster()
    {
        Clipboard mime;
        const auto expected = sample("JPEG");
        QVERIFY(!expected.isEmpty());
        auto memory = expected;
        memory.detach();
        mime.setData("image/jpeg", QByteArray::fromRawData(memory.constData(), memory.size()));
        mime.setImageData(QImage(1, 1, QImage::Format_RGB32));
        const auto snapshot = Import::fromMime(mime);
        QVERIFY(snapshot);
        QCOMPARE(mime.requested, QStringList{"image/jpeg"});
        mime.clear();
        memory.fill('\0');

        const auto result = Import::read(*snapshot);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.images.size(), 1);
        QCOMPARE(result.images.first().mimeType, "image/jpeg");
        QCOMPARE(result.images.first().bytes, expected);
        QVERIFY(snapshot->pixels.isNull());
    }

    void rawPixelsBecomeLosslessPng()
    {
        QImage memory(11, 5, QImage::Format_RGBA64);
        const auto color = QColor::fromRgba64(0x5678, 0xabcd, 0x0044, 0x1374);
        memory.fill(color);
        QImage raw(memory.bits(), memory.width(), memory.height(), memory.bytesPerLine(), memory.format());
        raw.setText("Comment", "private clipboard label");
        Clipboard mime;
        mime.setImageData(raw);
        const auto snapshot = Import::fromMime(mime);
        QVERIFY(snapshot);
        mime.clear();
        memory.fill(Qt::red);
        const auto result = Import::read(*snapshot);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.images.size(), 1);
        const auto &image = result.images.first();
        QCOMPARE(image.mimeType, "image/png");
        QVERIFY(!image.bytes.contains("private clipboard label"));
        const auto pixels = NoteImage::decodeFull(image.bytes, image.mimeType);
        QCOMPARE(pixels.size(), raw.size());
        QCOMPARE(pixels.pixelColor(4, 2), color);
    }

    void noFallbackForMalformedOriginal()
    {
        Clipboard mime;
        mime.setData("image/png", sample("JPEG"));
        mime.setImageData(QImage(2, 2, QImage::Format_RGB32));
        const auto source = Import::fromMime(mime);
        QVERIFY(source);
        QVERIFY(rejected(*source));
        QCOMPARE(mime.requested, QStringList{"image/png"});
        Import::Source mixed = *source;
        mixed.pixels = QImage(1, 1, QImage::Format_RGB32);
        QVERIFY(rejected(mixed));
        QVERIFY(rejected({}));
    }

    void preservesOriginalBytesAndOrder()
    {
        QTemporaryDir dir;
        const auto png = sample();
        const auto jpeg = sample("JPEG");
        const auto one = file(dir.filePath("one #1 – 猫.Png"), png);
        const auto two = file(dir.filePath("second.JPEG"), jpeg);
        Clipboard mime;
        mime.setUrls({two, one, two});
        const auto source = Import::fromMime(mime);
        QVERIFY(source);
        mime.clear();
        const auto result = Import::read(*source);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.images.size(), 3);
        QCOMPARE(result.images.at(0).bytes, jpeg);
        QCOMPARE(result.images.at(0).mimeType, "image/jpeg");
        QCOMPARE(result.images.at(1).bytes, png);
        QCOMPARE(result.images.at(1).mimeType, "image/png");
        QCOMPARE(result.images.at(2).bytes, jpeg);
        QSet<QString> ids;
        for (const auto &image : result.images) {
            const QUuid id(image.id);
            QVERIFY(!id.isNull());
            QCOMPARE(id.toString(QUuid::WithoutBraces), image.id);
            ids.insert(image.id);
        }
        QCOMPARE(ids.size(), result.images.size());
    }

    void rejectsWholeBatchForUnsafeFile()
    {
        QTemporaryDir dir;
        const auto bytes = sample();
        const auto good = file(dir.filePath("good.png"), bytes);
        QVERIFY(good.isValid());
        const auto pipe = dir.filePath("pipe.png");
        QVERIFY(!::mkfifo(QFile::encodeName(pipe), 0600));
        QVERIFY(QFile::link(good.toLocalFile(), dir.filePath("alias.png")));
        QVERIFY(QFile::link(dir.path(), dir.filePath("linked")));
        auto query = good;
        query.setQuery("download=true");
        auto fragment = good;
        fragment.setFragment("target");
        auto remote = good;
        remote.setHost("example.invalid");
        for (const auto &bad : {QUrl("https://example.invalid/remote.png"), remote, query, fragment,
                                QUrl::fromLocalFile("relative.png"), QUrl::fromLocalFile(pipe),
                                QUrl::fromLocalFile(dir.filePath("alias.png")),
                                QUrl::fromLocalFile(dir.filePath("linked/good.png")),
                                QUrl::fromLocalFile(dir.filePath("removed.png")),
                                QUrl::fromLocalFile(dir.filePath("./good.png")),
                                file(dir.filePath("empty.png"), {}), file(dir.filePath("fake.jpg"), bytes),
                                file(dir.filePath("vector.svg"), "<svg/>")})
            QVERIFY2(rejected(files({good, bad})), qPrintable(bad.toString()));
    }

    void privateFolders()
    {
        const auto mount = home_.filePath("private");
        const auto record = home_.filePath("hyprshelld-secret-mount");
        QVERIFY(file(record, mount.toUtf8()).isValid());
        QVERIFY(!::chmod(QFile::encodeName(record), 0600));
        for (const auto &folder : {mount, home_.filePath("data/hyprshelld/secret-folder"),
                                   DraftStore::directoryPath(), NoteLibrary::directoryPath()}) {
            QVERIFY(folder.startsWith(home_.path() + '/'));
            QVERIFY(QDir().mkpath(folder));
            const auto url = file(folder + "/image.png", sample());
            QVERIFY(url.isValid());
            QVERIFY(rejected(files({url})));
        }
    }

    void countAndByteLimits()
    {
        QTemporaryDir dir;
        const auto small = file(dir.filePath("tiny.png"), sample());
        const auto batch = files(QList<QUrl>(NoteLibrary::maxImages, small));
        QCOMPARE(Import::read(batch).images.size(), NoteLibrary::maxImages);
        QVERIFY(rejected(files(QList<QUrl>(NoteLibrary::maxImages + 1, small))));
        Import::Source pixels;
        pixels.pixels = QImage(8193, 1, QImage::Format_RGB32);
        QVERIFY(rejected(pixels));

        QImage noise(2000, 1000, QImage::Format_RGBA8888);
        QRandomGenerator generator(42);
        generator.fillRange(reinterpret_cast<quint32 *>(noise.bits()), noise.sizeInBytes() / 4);
        const auto bytes = encode(noise);
        QVERIFY(bytes.size() <= NoteLibrary::maxImageBytes);
        QVERIFY(5 * bytes.size() > NoteLibrary::maxTotalImageBytes);
        const auto large = file(dir.filePath("noisy.png"), bytes);
        QVERIFY(large.isValid());
        QVERIFY(rejected(files(QList<QUrl>(5, large))));
        const auto oversized = file(dir.filePath("large.png"), QByteArray(NoteLibrary::maxImageBytes + 1, 'x'));
        QVERIFY(rejected(files({small, oversized})));

        pixels.pixels = QImage(2200, 1000, QImage::Format_RGBA8888);
        generator.fillRange(reinterpret_cast<quint32 *>(pixels.pixels.bits()), pixels.pixels.sizeInBytes() / 4);
        QVERIFY(rejected(pixels));
    }
};

QTEST_GUILESS_MAIN(NotepaddImageImportTest)
#include "notepadd_image_import_test.moc"
