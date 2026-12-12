#include "component_folder_inbox.h"
#include "component-inspector/package_inspector.h"

#include <QDir>
#include <QTemporaryDir>
#include <QTest>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
using namespace HyprShelld;
using namespace HyprShelld::Components;

const QString token = QStringLiteral("00112233445566778899aabbccddeeff");

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

const auto manifest = QByteArrayLiteral(R"({
    "manifestVersion":1,"id":"org.example.inbox","version":"1.0.0","type":"bar-widget",
    "name":"Inbox widget","description":"Test widget","authors":[{"name":"Example"}],
    "license":"MIT","componentApiVersion":"1.0",
    "runtime":{"kind":"declarative-v1","entrypoint":"payload/widget.json"},
    "requestedCapabilities":[]
})");
const auto widget = QByteArrayLiteral(R"({"documentVersion":1,"type":"text-pill","text":{"literal":"Local"}})");

class ComponentFolderInboxTest : public QObject {
    Q_OBJECT
private slots:
    void exactReviewedBytes()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto inbox = tmp.filePath("hyprshelld/plugins");
        QString error;
        QVERIFY(listComponentFolders(inbox, error).isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto folder = inbox + "/sample";
        QVERIFY(QDir().mkpath(folder + "/payload"));
        QVERIFY(writeFile(folder + "/manifest.json", manifest));
        QVERIFY(writeFile(folder + "/payload/widget.json", widget));
        QCOMPARE(listComponentFolders(inbox, error), QStringList{"sample"});
        QString digest;
        auto first = snapshotComponentFolder(inbox, "sample", digest, error);
        QVERIFY2(first, qPrintable(error));
        QCOMPARE(::fcntl(first->handle(), F_GETFL) & O_ACCMODE, O_RDONLY);
        const auto report = inspectComponentPackage(first->handle(), token, digest);
        QVERIFY2(report.ok(), report.errors.isEmpty() ? "" : qPrintable(report.errors.first().message));
        QVERIFY(!report.report->declarativeRuntime.isEmpty());
        QVERIFY(!QFile::exists(folder + "/integrity.json"));

        QString secondDigest;
        auto second = snapshotComponentFolder(inbox, "sample", secondDigest, error);
        QVERIFY2(second, qPrintable(error));
        QCOMPARE(secondDigest, digest);
        QVERIFY(writeFile(folder + "/payload/widget.json", QByteArray(widget).replace("Local", "Changed")));
        auto changed = snapshotComponentFolder(inbox, "sample", secondDigest, error);
        QVERIFY2(changed, qPrintable(error));
        QVERIFY(secondDigest != digest);
        QCOMPARE(::lseek(first->handle(), 0, SEEK_SET), 0);
        QVERIFY(inspectComponentPackage(first->handle(), token, digest).ok());

        QVERIFY(writeFile(folder + "/integrity.json", "{}"));
        auto bad = snapshotComponentFolder(inbox, "sample", secondDigest, error);
        QVERIFY2(bad, qPrintable(error));
        QVERIFY(!inspectComponentPackage(bad->handle(), token, secondDigest).ok());
    }

    void rejectsUnsafeEntries_data()
    {
        QTest::addColumn<QString>("kind");
        for (const auto *kind : {"symlink", "directory-symlink", "hard-link",
                                 "fifo", "root-symlink", "unknown", "too-large"}) {
            QTest::newRow(kind) << QString::fromLatin1(kind);
        }
    }

    void rejectsUnsafeEntries()
    {
        QFETCH(QString, kind);
        QTemporaryDir tmp;
        const auto inbox = tmp.filePath("hyprshelld/plugins");
        const auto folder = inbox + "/sample";
        QVERIFY(QDir().mkpath(folder + "/payload"));
        QVERIFY(writeFile(folder + "/manifest.json", manifest));
        const auto outside = tmp.filePath("unrelated");
        QVERIFY(writeFile(outside, "unchanged"));
        const auto entry = folder + "/payload/item";
        if (kind == "symlink") {
            QVERIFY(QFile::link(outside, entry));
        } else if (kind == "directory-symlink") {
            QVERIFY(QFile::link(tmp.path(), entry));
        } else if (kind == "hard-link") {
            QCOMPARE(::link(QFile::encodeName(outside), QFile::encodeName(entry)), 0);
        } else if (kind == "fifo") {
            QCOMPARE(::mkfifo(QFile::encodeName(entry), 0600), 0);
        } else if (kind == "root-symlink") {
            QVERIFY(QDir().rename(folder, tmp.filePath("moved")));
            QVERIFY(QFile::link(tmp.filePath("moved"), folder));
        } else if (kind == "unknown") {
            QVERIFY(writeFile(folder + "/executable", "ignored"));
        } else {
            QFile large(entry);
            QVERIFY(large.open(QIODevice::WriteOnly));
            QVERIFY(large.resize(maximumComponentFileBytes + 1));
        }
        QString digest;
        QString error;
        QVERIFY(!snapshotComponentFolder(inbox, "sample", digest, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(digest.isEmpty());
        QVERIFY(!snapshotComponentFolder(inbox, "../unrelated", digest, error));
        QFile unchanged(outside);
        QVERIFY(unchanged.open(QIODevice::ReadOnly));
        QCOMPARE(unchanged.readAll(), QByteArray("unchanged"));
    }

    void boundsRefreshWork()
    {
        QTemporaryDir tmp;
        const auto inbox = tmp.filePath("hyprshelld/plugins");
        QVERIFY(QDir().mkpath(inbox + "/one"));
        QVERIFY(writeFile(inbox + "/one/manifest.json", manifest));
        qint64 remaining = 3;
        QString digest;
        QString error;
        QVERIFY(!snapshotComponentFolder(inbox, "one", digest, error, &remaining));
        QCOMPARE(remaining, 0);
        QVERIFY(!error.isEmpty());
        for (int i = 0; i < 64; ++i) {
            QVERIFY(QDir(inbox).mkdir(QString::number(i)));
        }
        QVERIFY(listComponentFolders(inbox, error).isEmpty());
        QVERIFY(!error.isEmpty());
    }
};
} // namespace

QTEST_GUILESS_MAIN(ComponentFolderInboxTest)
#include "component_folder_inbox_test.moc"
