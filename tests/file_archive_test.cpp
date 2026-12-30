#include "files/file_archive.h"
#include "files_no_replace_fixture.h"
#include "files/transfer_engine.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <sys/inotify.h>
#include <zip.h>

namespace {
std::atomic_int archiveError = 0;
std::atomic_bool refuseLinks{false};
}

extern "C" int renameat(int src, const char *from, int dst, const char *to) noexcept
{
    if (!strcmp(from, "item") && !strcmp(to, "delayed")) {
        if (const int error = archiveError.exchange(0)) {
            if (error == EIO && ::syscall(SYS_renameat, src, from, dst, to))
                ::abort();
            errno = error;
            return -1;
        }
    }
    return ::syscall(SYS_renameat, src, from, dst, to);
}

extern "C" int linkat(int src, const char *from, int dst, const char *to, int flags) noexcept
{
    if (refuseLinks) {
        errno = EOPNOTSUPP;
        return -1;
    }
    return ::syscall(SYS_linkat, src, from, dst, to, flags);
}

using namespace HyprShelld;

class FileArchiveTest : public QObject {
    Q_OBJECT
    QTemporaryDir location;
    FileArchive archive;

    QString path(const QString &name = {}) const { return name.isEmpty() ? location.path() : location.filePath(name); }
    QVariantMap source(const QString &name = {}) const { return Transfers::describe(path(name)); }
    bool write(const QString &name, const QByteArray &data)
    {
        QFile file(path(name));
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
    bool zip(const QString &file, const QStringList &names, bool link = false)
    {
        zip_t *handle = zip_open(QFile::encodeName(path(file)).constData(), ZIP_CREATE | ZIP_EXCL, nullptr);
        if (!handle)
            return false;
        for (const auto &name : names) {
            auto *data = zip_source_buffer(handle, "content", 7, 0);
            if (!data || zip_file_add(handle, name.toUtf8().constData(), data, ZIP_FL_ENC_UTF_8) < 0)
                return false;
        }
        if (link && zip_file_set_external_attributes(handle, 0, 0, ZIP_OPSYS_UNIX, (S_IFLNK | 0777u) << 16) < 0)
            return false;
        return zip_close(handle) == 0;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(location.isValid());
        archive.setEnabled(true);
    }
    void roundTrip()
    {
        QVERIFY(QDir().mkpath(path("Tree/Empty")));
        QVERIFY(write("Tree/Notes ü.txt", "source"));
        QVERIFY(write("First", "first"));
        QVERIFY(write("Blank", ""));
        QSignalSpy saved(&archive, &FileArchive::saved);
        archive.create({source("Tree"), source("First"), source("Blank")}, source(), "Files");
        QTRY_VERIFY(!archive.busy());
        QVERIFY2(archive.error().isEmpty(), qPrintable(archive.error()));
        QCOMPARE(saved.size(), 1);
        const auto item = source("Files.zip");
        archive.browse(item);
        QTRY_VERIFY(!archive.busy());
        QVERIFY2(archive.error().isEmpty(), qPrintable(archive.error()));
        QCOMPARE(archive.items().size(), 5);
        archive.extract(item, source(), "Extracted");
        QTRY_VERIFY(!archive.busy());
        QVERIFY2(archive.error().isEmpty(), qPrintable(archive.error()));
        QCOMPARE(saved.size(), 2);
        QVERIFY(QDir(path("Extracted/Tree/Empty")).exists());
        QFile file(path("Extracted/Tree/Notes ü.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "source");
        archive.extract(item, source(), "Extracted");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        archive.create({source("Tree")}, source(), "Files.zip");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QCOMPARE(source("Files.zip"), item);
    }

    void delayedExtraction()
    {
        QVERIFY(zip("delayed.zip", {"child"}));
        NoReplaceUnavailable fixture;
        archiveError = ETIMEDOUT;
        QTemporaryDir output;
        archive.extract(source("delayed.zip"), Transfers::describe(output.path()), "delayed");
        QTRY_VERIFY(!archive.busy());
        QCOMPARE(archiveError.load(), 0);
        const auto left = QDir(output.path()).entryList({".hyprshelld-archive-*"}, QDir::Dirs | QDir::Hidden);
        QCOMPARE(left.size(), 1);
        const auto folder = output.filePath(left.first());
        QVERIFY(archive.error().contains("before deleting either"));
        QVERIFY(archive.error().contains(path("delayed.zip")));
        QVERIFY(archive.error().contains(folder) && archive.error().contains(output.filePath("delayed")));
        QVERIFY(QFile::exists(folder + "/item/child"));
        QVERIFY(QDir(output.filePath("delayed")).exists());
    }

    void lostExtractionReply()
    {
        QVERIFY(zip("finished.zip", {"child"}));
        NoReplaceUnavailable fixture;
        archiveError = EIO;
        QTemporaryDir output;
        archive.extract(source("finished.zip"), Transfers::describe(output.path()), "delayed");
        QTRY_VERIFY(!archive.busy());
        QCOMPARE(archiveError.load(), 0);
        QVERIFY(QFile::exists(output.filePath("delayed/child")));
        QVERIFY(QDir(output.path()).entryList({".hyprshelld-archive-*"}, QDir::Dirs | QDir::Hidden).isEmpty());
        QVERIFY(archive.error().startsWith("Move could not be confirmed"));
        QVERIFY(!archive.error().contains(".hyprshelld-archive-"));
        QVERIFY(archive.error().contains(path("finished.zip")) && archive.error().contains(output.filePath("delayed")));
    }

    void zipWithoutFlags()
    {
        NoReplaceUnavailable fixture;
        QVERIFY(write("Card", "contents"));
        archive.create({source("Card")}, source(), "New");
        QTRY_VERIFY(!archive.busy());
        QVERIFY2(archive.error().isEmpty(), qPrintable(archive.error()));
        archive.extract(source("New.zip"), source(), "Unpacked");
        QTRY_VERIFY(!archive.busy());
        QVERIFY2(archive.error().isEmpty(), qPrintable(archive.error()));
        QFile file(path("Unpacked/Card"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "contents");
    }

    void noPublicationSupportBeforeReadingZipSources()
    {
        const auto name = QStringLiteral("Zip source");
        QVERIFY(write(name, QByteArray(300000, 'x')));
        const int watch = ::inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
        QVERIFY(watch >= 0);
        const auto close = qScopeGuard([&] { ::close(watch); });
        QVERIFY(::inotify_add_watch(watch, QFile::encodeName(path(name)), IN_ACCESS) >= 0);
        NoReplaceUnavailable fixture;
        refuseLinks = true;
        const auto reset = qScopeGuard([] { refuseLinks = false; });
        archive.create({source(name)}, source(), "Unsupported");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(archive.error().contains("support"));
        QVERIFY(!QFile::exists(path("Unsupported.zip")));
        char events[512];
        QCOMPARE(::read(watch, events, sizeof(events)), -1);
        QCOMPARE(errno, EAGAIN);
    }

    void rejected_data()
    {
        QTest::addColumn<QStringList>("names");
        QTest::addColumn<bool>("link");
        QTest::newRow("traversal") << QStringList{"ok", "a/../../escape"} << false;
        QTest::newRow("absolute") << QStringList{"/escape"} << false;
        QTest::newRow("backslash") << QStringList{"..\\escape"} << false;
        QTest::newRow("case") << QStringList{"OK", "ok"} << false;
        QTest::newRow("collision") << QStringList{"ok", "ok/nested"} << false;
        QTest::newRow("nested") << QStringList{QString("a/").repeated(40) + "item"} << false;
        QTest::newRow("link") << QStringList{"symbolic"} << true;
    }

    void rejected()
    {
        QFETCH(QStringList, names);
        QFETCH(bool, link);
        const auto name = QString(QTest::currentDataTag()) + ".zip";
        QVERIFY(zip(name, names, link));
        archive.browse(source(name));
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QVERIFY(archive.items().isEmpty());
        archive.extract(source(name), source(), "Denied");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QVERIFY(!QFile::exists(path("Denied")));
        QVERIFY(!QFile::exists(path("escape")));
    }

    void unsafeSources()
    {
        QVERIFY(QDir().mkpath(path("links")));
        QVERIFY(write("original", "original"));
        QVERIFY(QFile::link(path("original"), path("links/reference")));
        archive.create({source("links")}, source(), "unsafe");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QVERIFY(!QFile::exists(path("unsafe.zip")));
        const auto before = source("original");
        QVERIFY(write("original", "changed contents"));
        archive.create({before}, source(), "changed");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QVERIFY(!QFile::exists(path("changed.zip")));
        QVERIFY(write("huge", ""));
        QVERIFY(QFile::resize(path("huge"), 150LL << 20));
        archive.create({source("huge")}, source(), "large");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QVERIFY(!QFile::exists(path("large.zip")));
    }

    void changedFolder()
    {
        QVERIFY(QDir().mkpath(path("Selected")));
        QVERIFY(write("Selected/First.txt", "included"));
        const auto before = source("Selected");
        QTest::qWait(20);
        QVERIFY(write("Selected/Later.txt", "not selected"));
        QVERIFY(before.value("modified") != source("Selected").value("modified"));
        archive.create({before}, source(), "Unexpected");
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QVERIFY(!QFile::exists(path("Unexpected.zip")));
    }

    void cancellation()
    {
        QVERIFY(write("large-input", QByteArray(12 << 20, 'q')));
        archive.create({source("large-input")}, source(), "cancelled");
        archive.cancel();
        QTRY_VERIFY(!archive.busy());
        QVERIFY(!archive.error().isEmpty());
        QVERIFY(!QFile::exists(path("cancelled.zip")));
        QVERIFY(QDir(path()).entryList({".hyprshelld-archive-*"}, QDir::Dirs | QDir::Hidden).isEmpty());
        archive.setEnabled(false);
        archive.create({source("large-input")}, source(), "disabled");
        QVERIFY(!archive.busy());
        QVERIFY(!QFile::exists(path("disabled.zip")));
        archive.setEnabled(true);
    }
};

QTEST_GUILESS_MAIN(FileArchiveTest)
#include "file_archive_test.moc"
