#include "notepadd/note_image_export.h"

#include "notepadd/draft_store.h"
#include "notepadd/note_image.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <future>
#include <sys/stat.h>

using namespace HyprShelld;
using NoteImageExport::saveAll;

namespace {

using Image = NoteLibrary::Image;

Image sample(Qt::GlobalColor color = Qt::cyan, bool jpeg = false)
{
    QImage pixels(10, 4, QImage::Format_RGB32);
    pixels.fill(color);
    pixels.setText("Description", "Metadata embedded in the original file");
    QBuffer output;
    if (!output.open(QIODevice::WriteOnly) || !pixels.save(&output, jpeg ? "JPEG" : "PNG"))
        return {};
    return {QUuid::createUuid().toString(QUuid::WithoutBraces), output.data(),
            jpeg ? "image/jpeg" : "image/png", "../../private note caption"};
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

bool put(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && file.write(bytes) == bytes.size() && file.flush();
}

QStringList entries(const QString &folder)
{
    return QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                                 QDir::Name);
}

bool rejected(const QUrl &parent, const QList<Image> &images)
{
    const auto result = saveAll(parent, images);
    return !result.error.isEmpty() && result.folderName.isEmpty();
}

} // namespace

class NotepaddImageExportTest final : public QObject {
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

    void privateOriginalsInDisplayOrder()
    {
        QTemporaryDir dir;
        const auto parent = dir.filePath("Pictures #1 – 猫");
        QVERIFY(QDir().mkdir(parent));
        const auto red = sample(Qt::red);
        const auto green = sample(Qt::green, true);
        const auto blue = sample(Qt::blue);
        const auto result = saveAll(QUrl::fromLocalFile(parent + '/'), {green, blue, red, blue});
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.folderName, "Note Images");
        QCOMPARE(entries(parent), QStringList{result.folderName});
        const QDir output(QDir(parent).filePath(result.folderName));
        const QStringList names{"image-01.jpg", "image-02.png", "image-03.png", "image-04.png"};
        QCOMPARE(entries(output.path()), names);
        struct stat st{};
        QVERIFY(!::lstat(QFile::encodeName(output.path()), &st));
        QVERIFY(S_ISDIR(st.st_mode));
        QCOMPARE(st.st_mode & 0777, 0700u);
        const QList<Image> originals{green, blue, red, blue};
        for (int i = 0; i < names.size(); ++i) {
            const auto path = output.filePath(names[i]);
            QVERIFY(!::lstat(QFile::encodeName(path), &st));
            QVERIFY(S_ISREG(st.st_mode));
            QCOMPARE(st.st_mode & 0777, 0600u);
            QCOMPARE(contents(path), originals[i].bytes);
        }
    }

    void existingFoldersFilesAndLinksAreUntouched()
    {
        QTemporaryDir dir;
        const auto destination = QUrl::fromLocalFile(dir.path());
        QVERIFY(QDir().mkdir(dir.filePath("Note Images")));
        const auto existing = dir.filePath("Note Images/image-01.png");
        const auto second = dir.filePath("Note Images (2)");
        const auto third = dir.filePath("Note Images (3)");
        QVERIFY(put(existing, "keep"));
        QVERIFY(put(second, "also keep"));
        QVERIFY(QFile::link(dir.filePath("Note Images"), third));
        const auto image = sample();
        const auto result = saveAll(destination, {image});
        QCOMPARE(result.folderName, "Note Images (4)");
        QCOMPARE(saveAll(destination, {image}).folderName, "Note Images (5)");
        QCOMPARE(contents(existing), "keep");
        QCOMPARE(contents(second), "also keep");
        QVERIFY(QFileInfo(third).isSymLink());
        QCOMPARE(contents(dir.filePath("Note Images (4)/image-01.png")), image.bytes);
        QCOMPARE(entries(dir.path()).size(), 5);
    }

    void concurrentExportsKeepBoth()
    {
        QTemporaryDir dir;
        const auto parent = QUrl::fromLocalFile(dir.path());
        const auto left = sample(Qt::green), right = sample(Qt::blue);
        auto job = std::async(std::launch::async, [parent, left] { return saveAll(parent, {left}); });
        const auto second = saveAll(parent, {right});
        const auto first = job.get();
        QVERIFY(first.error.isEmpty() && second.error.isEmpty());
        QVERIFY(first.folderName != second.folderName);
        QCOMPARE(contents(dir.filePath(first.folderName + "/image-01.png")), left.bytes);
        QCOMPARE(contents(dir.filePath(second.folderName + "/image-01.png")), right.bytes);
        QCOMPARE(entries(dir.path()).size(), 2);
    }

    void rejectsWholeInvalidBatch()
    {
        QTemporaryDir dir;
        const auto parent = QUrl::fromLocalFile(dir.path());
        const auto good = sample();
        QVERIFY(rejected(parent, {}));
        QVERIFY(rejected(parent, QList<Image>(NoteLibrary::maxImages + 1, good)));
        const Image empty{good.id, {}, "image/png"};
        const Image damaged{good.id, good.bytes.chopped(1), "image/png"};
        const Image mismatch{good.id, good.bytes, "image/jpeg"};
        const Image unsupported{good.id, "<svg/>", "image/svg+xml"};
        const Image large{good.id, QByteArray(NoteLibrary::maxImageBytes + 1, 'x'), "image/png"};
        for (const auto &bad : {empty, damaged, mismatch, unsupported, large})
            QVERIFY(rejected(parent, {good, bad}));
        // Legal JPEG APP3 segments exercise the aggregate cap with valid images.
        auto budget = sample(Qt::red, true);
        const auto segment = QByteArray::fromHex("ffe3ffff") + QByteArray(65533, 'x');
        budget.bytes.insert(2, segment.repeated(110));
        QVERIFY(!NoteImage::decode(budget.bytes, budget.mimeType).isNull());
        QVERIFY(budget.bytes.size() * 5 > NoteLibrary::maxTotalImageBytes);
        QVERIFY(rejected(parent, QList<Image>(5, budget)));
        QVERIFY(entries(dir.path()).isEmpty());

        const auto full = saveAll(parent, QList<Image>(NoteLibrary::maxImages, good));
        QVERIFY(full.error.isEmpty());
        QCOMPARE(contents(dir.filePath(full.folderName + "/image-16.png")), good.bytes);
    }

    void exhaustedNamesLeaveNoStagingFiles()
    {
        QTemporaryDir dir;
        QVERIFY(put(dir.filePath("Note Images"), "untouched"));
        for (int i = 2; i <= 1000; ++i)
            QVERIFY(put(dir.filePath(QStringLiteral("Note Images (%1)").arg(i)), {}));
        const auto original = entries(dir.path());
        QVERIFY(rejected(QUrl::fromLocalFile(dir.path()), {sample(), sample(Qt::yellow, true)}));
        QCOMPARE(entries(dir.path()), original);
        QCOMPARE(contents(dir.filePath("Note Images")), "untouched");
    }

    void rejectsAliasesAndNonlocalParents()
    {
        QTemporaryDir dir;
        const auto folder = dir.filePath("folder");
        QVERIFY(QDir().mkpath(folder + "/destination"));
        const auto alias = dir.filePath("link");
        QVERIFY(QFile::link(folder, alias));
        const auto parent = QUrl::fromLocalFile(folder);
        auto query = parent, fragment = parent, network = parent;
        query.setQuery("source=test");
        fragment.setFragment("target");
        network.setHost("example.invalid");
        const auto picture = sample();
        QVERIFY(put(dir.filePath("file"), "text"));
        for (const auto &url : {QUrl(), query, fragment, network, QUrl("https://example.invalid/"),
                                QUrl::fromLocalFile("relative"), QUrl::fromLocalFile(alias),
                                QUrl::fromLocalFile(alias + "/destination"),
                                QUrl::fromLocalFile(folder + "/./destination"),
                                QUrl::fromLocalFile(dir.filePath("missing")),
                                QUrl::fromLocalFile(dir.filePath("file"))})
            QVERIFY2(rejected(url, {picture}), qPrintable(url.toString()));
        QCOMPARE(entries(folder), QStringList{"destination"});
        QVERIFY(entries(folder + "/destination").isEmpty());
    }

    void blocksPrivateFolders()
    {
        const auto mount = home_.filePath("private");
        const auto record = home_.filePath("hyprshelld-secret-mount");
        QVERIFY(put(record, mount.toUtf8()));
        QVERIFY(!::chmod(QFile::encodeName(record), 0600));
        for (const auto &path : {mount, home_.filePath("data/hyprshelld/secret-folder"),
                                 NoteLibrary::directoryPath(), DraftStore::directoryPath()}) {
            QVERIFY(path.startsWith(home_.path() + '/'));
            QVERIFY(QDir().mkpath(path + "/child"));
            QVERIFY(rejected(QUrl::fromLocalFile(path), {sample()}));
            QVERIFY(rejected(QUrl::fromLocalFile(path + "/child"), {sample()}));
            QCOMPARE(entries(path), QStringList{"child"});
            QVERIFY(entries(path + "/child").isEmpty());
        }
    }

    void webpNeedsAValidatedDecoder()
    {
        QTemporaryDir dir;
        const auto parent = QUrl::fromLocalFile(dir.path());
        const auto bytes = QByteArray::fromHex(
            "524946461a000000574542505650384c0e0000002f01000000071011fd0f4444ff03");
        const Image webp{sample().id, bytes, "image/webp"};
        if (QImageReader::supportedImageFormats().contains("webp")) {
            const auto result = saveAll(parent, {webp});
            QVERIFY(result.error.isEmpty());
            QCOMPARE(contents(dir.filePath(result.folderName + "/image-01.webp")), bytes);
        } else {
            QVERIFY(rejected(parent, {webp}));
            QVERIFY(entries(dir.path()).isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(NotepaddImageExportTest)
#include "notepadd_image_export_test.moc"
