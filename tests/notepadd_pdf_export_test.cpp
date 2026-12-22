#include "notepadd/pdf_export.h"
#include "notepadd/draft_store.h"
#include "notepadd/note_library.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <future>
#include <sys/stat.h>
#include <unistd.h>

using namespace HyprShelld;

class NotepaddPdfExportTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home_;
    const QByteArray pdf_{"%PDF-1.6\n\0abc\n%%EOF\n", 20};

    static bool put(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
            && file.write(bytes) == bytes.size() && file.flush();
    }

    static QByteArray read(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    }

    static QStringList entries(const QTemporaryDir &dir)
    {
        return QDir(dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home_.isValid());
        QVERIFY(qputenv("XDG_DATA_HOME", QFile::encodeName(home_.filePath("data"))));
        QVERIFY(qputenv("XDG_STATE_HOME", QFile::encodeName(home_.filePath("state"))));
        QVERIFY(qputenv("XDG_RUNTIME_DIR", QFile::encodeName(home_.path())));
    }

    void privateCopyAndConfirmation()
    {
        QTemporaryDir dir;
        const auto stem = dir.filePath("Café #1 – 猫.txt");
        const auto path = stem + ".pdf";
        const auto url = QUrl::fromLocalFile(stem);
        QVERIFY(put(stem, "source"));
        QString error;
        auto target = PdfExport::inspect(url, {url}, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(!target.exists);
        QCOMPARE(target.url, QUrl::fromLocalFile(path));
        QVERIFY(!PdfExport::save(target, {}, false, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!QFile::exists(path));
        QVERIFY2(PdfExport::save(target, pdf_, false, error), qPrintable(error));
        QCOMPARE(read(path), pdf_);
        QCOMPARE(read(stem), "source");
        struct stat st{};
        QVERIFY(!::lstat(QFile::encodeName(path), &st));
        QCOMPARE(st.st_mode & 0777, 0600u);
        QVERIFY(!PdfExport::save(target, "%PDF-other", true, error));
        QCOMPARE(read(path), pdf_);

        target = PdfExport::inspect(url, {url}, error);
        QVERIFY(target.exists);
        QVERIFY(!PdfExport::save(target, "%PDF-other", false, error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(read(path), pdf_);
        QVERIFY2(PdfExport::save(target, "%PDF-other", true, error), qPrintable(error));
        QCOMPARE(read(path), "%PDF-other");
        QVERIFY(!PdfExport::save(target, pdf_, true, error));
        QCOMPARE(read(path), "%PDF-other");
        QCOMPARE(entries(dir).size(), 2);
    }

    void changesRequireNewConfirmation()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("report.PDF");
        const auto url = QUrl::fromLocalFile(path);
        QVERIFY(put(path, "old"));
        QString error;
        auto target = PdfExport::inspect(url, {}, error);
        QVERIFY(target.exists);
        QCOMPARE(target.url, url);
        QVERIFY(put(path, "edited elsewhere"));
        QVERIFY(!PdfExport::save(target, pdf_, true, error));
        QCOMPARE(read(path), "edited elsewhere");

        target = PdfExport::inspect(url, {}, error);
        QVERIFY(QFile::rename(path, path + ".old"));
        QVERIFY(put(path, "replacement file"));
        QVERIFY(!PdfExport::save(target, pdf_, true, error));
        QCOMPARE(read(path), "replacement file");
        QCOMPARE(read(path + ".old"), "edited elsewhere");

        target = PdfExport::inspect(url, {}, error);
        QVERIFY(QFile::remove(path));
        QVERIFY(!PdfExport::save(target, pdf_, true, error));
        QVERIFY(!QFile::exists(path));
        QCOMPARE(entries(dir).size(), 1);
    }

    void directoryChanged()
    {
        QTemporaryDir dir;
        const auto folder = dir.filePath("output");
        QVERIFY(QDir().mkdir(folder));
        QString error;
        const auto target = PdfExport::inspect(QUrl::fromLocalFile(folder + "/note.pdf"), {}, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(QDir().rename(folder, folder + "-moved"));
        QVERIFY(QDir().mkdir(folder));
        QVERIFY(!PdfExport::save(target, pdf_, false, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(QDir(folder).isEmpty());
        QVERIFY(QDir(folder + "-moved").isEmpty());
    }

    void concurrentExports_data()
    {
        QTest::addColumn<bool>("overwrite");
        QTest::newRow("new") << false;
        QTest::newRow("replace") << true;
    }

    void concurrentExports()
    {
        QFETCH(bool, overwrite);
        QTemporaryDir dir;
        const auto path = dir.filePath("result.pdf");
        if (overwrite)
            QVERIFY(put(path, "old"));
        QString error, other;
        const auto target = PdfExport::inspect(QUrl::fromLocalFile(path), {}, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        auto job = std::async(std::launch::async, [&] { return PdfExport::save(target, pdf_, overwrite, error); });
        const bool right = PdfExport::save(target, "%PDF-other", overwrite, other);
        const bool left = job.get();
        QVERIFY(left != right);
        QCOMPARE(left, error.isEmpty());
        QCOMPARE(right, other.isEmpty());
        QCOMPARE(read(path), left ? pdf_ : QByteArray("%PDF-other"));
        QCOMPARE(entries(dir), QStringList{"result.pdf"});
    }

    void refusesUnsafeTargetsAndOpenFiles()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("document.pdf");
        const auto url = QUrl::fromLocalFile(path);
        QString error;
        QVERIFY(PdfExport::inspect(QUrl::fromLocalFile(dir.filePath("document")), {url}, error).url.isEmpty());
        QVERIFY(put(path, "open document"));
        QVERIFY(PdfExport::inspect(url, {QUrl(), url}, error).url.isEmpty());
        QVERIFY(!::chmod(QFile::encodeName(path), 0400));
        QVERIFY(PdfExport::inspect(url, {}, error).url.isEmpty());
        QVERIFY(!::chmod(QFile::encodeName(path), 0600));
        const auto alias = dir.filePath("alias.pdf");
        const auto link = dir.filePath("alias-folder");
        const auto fifo = dir.filePath("pipe.pdf");
        QVERIFY(QFile::link(path, alias));
        QVERIFY(QFile::link(dir.path(), link));
        QVERIFY(!::mkfifo(QFile::encodeName(fifo), 0600));
        QVERIFY(!::link(QFile::encodeName(path), QFile::encodeName(dir.filePath("copy.pdf"))));
        QVERIFY(PdfExport::inspect(url, {}, error).url.isEmpty());
        for (const auto &name : {alias, link + "/x.pdf", fifo, dir.filePath(".pdf"), dir.path() + "/",
                                 dir.filePath("../x.pdf"), QString("relative.pdf")}) {
            QVERIFY(PdfExport::inspect(QUrl::fromLocalFile(name), {}, error).url.isEmpty());
            QVERIFY(!error.isEmpty());
        }
        for (const auto &invalid : {"https://example.test/x.pdf", "file://host/a.pdf", "file:///tmp/x.pdf?q",
                                    "file:///tmp/x.pdf#part", "file:///tmp/x%00.pdf"}) {
            QVERIFY(PdfExport::inspect(QUrl(invalid), {}, error).url.isEmpty());
            QVERIFY(!error.isEmpty());
        }
        QCOMPARE(read(path), "open document");
    }

    void protectedStorage()
    {
        const auto mount = home_.filePath("mounted");
        const auto marker = home_.filePath("hyprshelld-secret-mount");
        QVERIFY(QDir().mkpath(mount));
        QString error;
        const auto pending = PdfExport::inspect(QUrl::fromLocalFile(mount + "/x.pdf"), {}, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(put(marker, mount.toUtf8()));
        QVERIFY(!::chmod(QFile::encodeName(marker), 0600));
        QVERIFY(!PdfExport::save(pending, pdf_, false, error));
        QVERIFY(QDir(mount).isEmpty());
        for (const auto &root : {mount, home_.filePath("data/hyprshelld/secret-folder"),
                                 NoteLibrary::directoryPath(), DraftStore::directoryPath()}) {
            QVERIFY(root.startsWith(home_.path() + '/'));
            QVERIFY(QDir().mkpath(root));
            QVERIFY(PdfExport::inspect(QUrl::fromLocalFile(root + "/x.pdf"), {}, error).url.isEmpty());
            QVERIFY(!error.isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(NotepaddPdfExportTest)
#include "notepadd_pdf_export_test.moc"
