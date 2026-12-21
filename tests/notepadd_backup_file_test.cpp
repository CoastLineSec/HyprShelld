#include "notepadd/note_backup_file.h"

#include "notepadd/draft_store.h"
#include "notepadd/note_backup_archive.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <future>
#include <sys/stat.h>

using namespace HyprShelld;

class NotepaddBackupFileTest final : public QObject {
    Q_OBJECT
    QTemporaryDir home_;

    static bool put(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
            && file.write(bytes) == bytes.size() && file.flush();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(home_.isValid());
        QVERIFY(qputenv("XDG_DATA_HOME", QFile::encodeName(home_.filePath("data"))));
        QVERIFY(qputenv("XDG_STATE_HOME", QFile::encodeName(home_.filePath("state"))));
        QVERIFY(qputenv("XDG_RUNTIME_DIR", QFile::encodeName(home_.path())));
    }

    void concurrentBackupsStayPrivateAndSeparate()
    {
        QTemporaryDir dir;
        const QDir output(dir.filePath("Backups #1 – 猫"));
        QVERIFY(QDir().mkdir(output.path()));
        const auto folder = QUrl::fromLocalFile(output.path() + '/');
        const QByteArray first("PK\0A", 4), second("PK\0B", 4);
        QString error, other;
        auto job = std::async(std::launch::async, [&] { return NoteBackupFile::save(folder, first, error); });
        const auto right = NoteBackupFile::save(folder, second, other);
        const auto left = job.get();
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY2(other.isEmpty(), qPrintable(other));
        QVERIFY(left != right);
        for (const auto &name : {left, right}) {
            QVERIFY(name.startsWith("Notepadd-") && name.endsWith(".notepadd.zip"));
            const auto path = output.filePath(name);
            struct stat st{};
            QVERIFY(!::lstat(QFile::encodeName(path), &st) && S_ISREG(st.st_mode));
            QCOMPARE(st.st_mode & 0777, 0600u);
            QCOMPARE(NoteBackupFile::read(QUrl::fromLocalFile(path), error), name == left ? first : second);
            QVERIFY(error.isEmpty());
        }
        QCOMPARE(output.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(), 2);
    }

    void rejectsUnsafeSourcesAndDestinations()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("test.notepadd.zip");
        const auto link = home_.filePath("alias");
        const auto fifo = dir.filePath("pipe.notepadd.zip");
        const auto alias = dir.filePath("link.notepadd.zip");
        QVERIFY(put(path, "data"));
        QVERIFY(QFile::link(dir.path(), link));
        QVERIFY(QFile::link(path, alias));
        QVERIFY(!::mkfifo(QFile::encodeName(fifo), 0600));
        const auto mount = home_.filePath("mounted");
        const auto marker = home_.filePath("hyprshelld-secret-mount");
        QVERIFY(put(marker, mount.toUtf8()));
        QVERIFY(!::chmod(QFile::encodeName(marker), 0600));
        const auto hidden = home_.filePath("data/hyprshelld/secret-folder");
        for (const auto &root : {mount, hidden, NoteLibrary::directoryPath(), DraftStore::directoryPath()}) {
            QVERIFY(root.startsWith(home_.path() + '/'));
            QVERIFY(QDir().mkpath(root));
            QVERIFY(put(root + "/test.notepadd.zip", "data"));
        }
        QString error;
        for (const auto &root : {mount, hidden, NoteLibrary::directoryPath(), DraftStore::directoryPath(),
                                 link, dir.path() + "/.", QString("relative")}) {
            QVERIFY(NoteBackupFile::save(QUrl::fromLocalFile(root), "bytes", error).isEmpty());
            QVERIFY(!error.isEmpty());
            QVERIFY(NoteBackupFile::read(QUrl::fromLocalFile(root + "/test.notepadd.zip"), error).isEmpty());
            QVERIFY(!error.isEmpty());
        }
        const auto wrong = dir.filePath("other.zip");
        QVERIFY(put(wrong, "data"));
        for (const auto &url : {QUrl::fromLocalFile(fifo), QUrl::fromLocalFile(alias), QUrl::fromLocalFile(wrong),
                                QUrl("https://example.invalid/test.notepadd.zip")}) {
            QVERIFY(NoteBackupFile::read(url, error).isEmpty());
            QVERIFY(!error.isEmpty());
        }
    }

    void rejectsEmptyAndOversizedFiles()
    {
        QTemporaryDir dir;
        QString error;
        QVERIFY(NoteBackupFile::save(QUrl::fromLocalFile(dir.path()), {}, error).isEmpty());
        QVERIFY(!error.isEmpty());
        const auto file = dir.filePath("large.notepadd.zip");
        QVERIFY(put(file, {}));
        QVERIFY(NoteBackupFile::read(QUrl::fromLocalFile(file), error).isEmpty());
        QVERIFY(!error.isEmpty());
        QVERIFY(QFile::resize(file, NoteBackupArchive::maxArchiveBytes + 1));
        QVERIFY(NoteBackupFile::read(QUrl::fromLocalFile(file), error).isEmpty());
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(NotepaddBackupFileTest)
#include "notepadd_backup_file_test.moc"
