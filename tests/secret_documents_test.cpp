#include "files/secret_documents.h"
#include "files/secret_paths.h"

#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <csignal>
#include <future>
#include <sys/resource.h>

using namespace HyprShelld;

namespace {
bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(data) == data.size() && file.flush();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

struct Fixture {
    QTemporaryDir home;
    const QString mount = home.filePath("mounted");
    const QString storage = home.filePath("data/hyprshelld/secret-folder");
    const QString original = home.filePath("notes.txt");
    const QString document = mount + "/notes.txt";
    const QString copy = home.filePath("export.txt");

    bool init()
    {
        return home.isValid() && qputenv("XDG_DATA_HOME", QFile::encodeName(home.filePath("data")))
            && qputenv("XDG_RUNTIME_DIR", QFile::encodeName(home.path()))
            && QDir().mkpath(mount) && QDir().mkpath(storage)
            && ::chmod(QFile::encodeName(mount).constData(), 0700) == 0
            && ::chmod(QFile::encodeName(storage).constData(), 0700) == 0
            && writeFile(SecretPaths::mountRecord(), mount.toUtf8());
    }
};
} // namespace

class SecretDocumentsTest final : public QObject {
    Q_OBJECT
private slots:
    void roundTrip()
    {
        Fixture f;
        QVERIFY(f.init());
        const auto lost = QFile::encodeName(f.mount + "/lost+found");
        QVERIFY(::mkdir(lost.constData(), 0000) == 0);
        const auto restore = qScopeGuard([&] { ::chmod(lost.constData(), 0700); });
        const QByteArray data(533111, 'x');
        QVERIFY(writeFile(f.original, data));
        QVERIFY(SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(f.original)).isEmpty());
        QVERIFY(!SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(f.original)).isEmpty());
        QCOMPARE(readFile(f.original), data);
        QCOMPARE(readFile(f.document), data);
        const auto result = SecretDocuments::list(f.mount);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(result.items.size(), 1);
        const QVariantMap expected{{"name", "notes.txt"}, {"size", qint64(data.size())}};
        auto entry = result.items.first().toMap();
        const auto version = entry.take("version").toString();
        QVERIFY(!version.isEmpty());
        QCOMPARE(entry, expected);

        QVERIFY(SecretDocuments::exportFile(f.mount, "notes.txt", QUrl::fromLocalFile(f.copy)).isEmpty());
        QCOMPARE(readFile(f.copy), data);
        for (const auto &file : {f.copy, f.document}) {
            struct stat st{};
            QVERIFY(!::stat(QFile::encodeName(file).constData(), &st));
            QCOMPARE(st.st_mode & 0777, 0600u);
            QCOMPARE(st.st_nlink, 1u);
        }
        QVERIFY(QFile::remove(f.document));
        QVERIFY(writeFile(f.document, "edited"));
        QVERIFY(!SecretDocuments::remove(f.mount, "notes.txt", version).isEmpty());
        QCOMPARE(readFile(f.document), "edited");
        const auto current = SecretDocuments::list(f.mount).items.first().toMap()["version"].toString();
        QVERIFY(SecretDocuments::remove(f.mount, "notes.txt", current).isEmpty());
        QVERIFY(SecretDocuments::list(f.mount).items.isEmpty());
        QCOMPARE(readFile(f.original), data);
        QCOMPARE(readFile(f.copy), data);
        const auto unicode = f.home.filePath("東京 été.txt");
        QVERIFY(writeFile(unicode, {}));
        QVERIFY(SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(unicode)).isEmpty());
        QCOMPARE(SecretDocuments::list(f.mount).items.first().toMap()["name"], "東京 été.txt");
    }

    void refuseLinksAndNonFiles()
    {
        Fixture f;
        QVERIFY(f.init());
        QVERIFY(writeFile(f.original, "original"));
        QVERIFY(QFile::link(f.original, f.document));
        QVERIFY(QFile::link(f.mount, f.home.filePath("alias")));
        QVERIFY(QFile::link(f.home.path(), f.home.filePath("external")));
        QVERIFY(::mkfifo(QFile::encodeName(f.mount + "/pipe").constData(), 0600) == 0);
        QVERIFY(QDir().mkpath(f.mount + "/subfolder"));
        QVERIFY(!SecretDocuments::list(f.home.filePath("alias")).error.isEmpty());
        QVERIFY(SecretDocuments::list(f.mount).items.isEmpty());
        for (const auto &name : {"notes.txt", "pipe", ".", "..", "subfolder", "../notes.txt", "/notes.txt"}) {
            QVERIFY(!SecretDocuments::canOpen(f.mount, name));
            QVERIFY(!SecretDocuments::remove(f.mount, name, {}).isEmpty());
            QVERIFY(!SecretDocuments::exportFile(f.mount, name, QUrl::fromLocalFile(f.copy)).isEmpty());
            QVERIFY(!QFileInfo::exists(f.copy));
        }
        QVERIFY(QFile::remove(f.document));
        QVERIFY(!SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(f.home.filePath("external/notes.txt"))).isEmpty());
        QVERIFY(!::link(QFile::encodeName(f.original).constData(), QFile::encodeName(f.document).constData()));
        QVERIFY(!SecretDocuments::canOpen(f.mount, "notes.txt"));
        QVERIFY(!SecretDocuments::remove(f.mount, "notes.txt", {}).isEmpty());
        QVERIFY(SecretDocuments::list(f.mount).items.isEmpty());
        QCOMPARE(readFile(f.original), "original");
    }

    void protectBoundaries()
    {
        Fixture f;
        QVERIFY(f.init());
        QVERIFY(writeFile(f.document, "private"));
        QVERIFY(writeFile(f.copy, "existing"));
        const auto secret = f.storage + "/reserved";
        QVERIFY(writeFile(secret, "image"));
        QVERIFY(!SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(secret)).isEmpty());
        QVERIFY(!SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(f.document)).isEmpty());
        QVERIFY(QFile::link(f.home.path(), f.home.filePath("directory-link")));
        for (const auto &target : {QUrl::fromLocalFile(f.copy), QUrl::fromLocalFile(f.storage + "/leak"),
                QUrl::fromLocalFile(f.mount + "/leak"), QUrl::fromLocalFile(f.home.filePath("directory-link/leak")),
                QUrl::fromLocalFile(f.home.filePath("data/../leak")), QUrl("file://remote/path"),
                QUrl("smb://share/document"), QUrl("file:///tmp/example?query"), QUrl()}) {
            const auto message = SecretDocuments::exportFile(f.mount, "notes.txt", target);
            QVERIFY(!message.isEmpty() && !message.contains("notes.txt") && !message.contains(f.home.path()));
        }
        QVERIFY(!QFileInfo::exists(f.home.filePath("leak")));
        QVERIFY(!QFileInfo::exists(f.storage + "/leak"));
        QVERIFY(!QFileInfo::exists(f.mount + "/leak"));
        QCOMPARE(readFile(f.copy), "existing");
        QCOMPARE(readFile(f.document), "private");
        QVERIFY(!::chmod(QFile::encodeName(f.mount).constData(), 0755));
        QVERIFY(!SecretDocuments::list(f.mount).error.isEmpty());
        QVERIFY(!SecretDocuments::remove(f.mount, "notes.txt", {}).isEmpty());
    }

    void viewer()
    {
        Fixture f;
        QVERIFY(f.init());
        QVERIFY(writeFile(f.document, "private notes"));
        QVERIFY(SecretDocuments::canOpen(f.mount, "notes.txt"));
        QVERIFY(writeFile(f.mount + "/ticket.PDF", "%PDF-1.7\n"));
        QVERIFY(SecretDocuments::canOpen(f.mount, "ticket.PDF"));
        QVERIFY(!::chmod(QFile::encodeName(f.document).constData(), 0700));
        QVERIFY(!SecretDocuments::canOpen(f.mount, "notes.txt"));
        const QMap<QString, QByteArray> unsupported{
            {"program.desktop", "[Desktop Entry]\n"}, {"shortcut.txt", "[Desktop Entry]\n"},
            {"script.txt", "#!/bin/sh\n"}, {"other.pdf", "not a PDF"},
            {"source.py", "text"}, {"binary.txt", "\x7f" "ELF"}, {"unsafe.svg", "<svg/>"}};
        for (auto it = unsupported.cbegin(); it != unsupported.cend(); ++it) {
            QVERIFY(writeFile(f.mount + '/' + it.key(), it.value()));
            QVERIFY2(!SecretDocuments::canOpen(f.mount, it.key()), qPrintable(it.key()));
        }
    }

    void failedExportLeavesNoPartialFile()
    {
        Fixture f;
        QVERIFY(f.init());
        QVERIFY(writeFile(f.document, QByteArray(512 * 1024, 'a')));
        const auto before = QDir(f.home.path()).entryList(QDir::AllEntries | QDir::Hidden);
        struct rlimit limit{};
        QVERIFY(!::getrlimit(RLIMIT_FSIZE, &limit));
        {
            const auto handler = std::signal(SIGXFSZ, SIG_IGN);
            QVERIFY(handler != SIG_ERR);
            const auto reset = qScopeGuard([&] {
                ::setrlimit(RLIMIT_FSIZE, &limit);
                std::signal(SIGXFSZ, handler);
            });
            const struct rlimit reduced{1024, limit.rlim_max};
            QVERIFY(!::setrlimit(RLIMIT_FSIZE, &reduced));
            QVERIFY(!SecretDocuments::exportFile(f.mount, "notes.txt", QUrl::fromLocalFile(f.copy)).isEmpty());
        }
        QCOMPARE(QDir(f.home.path()).entryList(QDir::AllEntries | QDir::Hidden), before);
        const auto publish = [&] { return SecretDocuments::exportFile(f.mount, "notes.txt", QUrl::fromLocalFile(f.copy)); };
        auto other = std::async(std::launch::async, publish);
        const auto first = publish();
        QVERIFY(first.isEmpty() != other.get().isEmpty());
        QCOMPARE(readFile(f.copy), readFile(f.document));
    }

    void documentLimit()
    {
        Fixture f;
        QVERIFY(f.init());
        QVERIFY(writeFile(f.original, "preserved"));
        for (int i = 0; i < 4096; ++i)
            QVERIFY(writeFile(f.mount + '/' + QString::number(i), {}));
        const auto entries = SecretDocuments::list(f.mount);
        QVERIFY(entries.error.isEmpty());
        QCOMPARE(entries.items.size(), 4096);
        QVERIFY(!SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(f.original)).isEmpty());
        QVERIFY(!QFileInfo::exists(f.document));
        QCOMPARE(readFile(f.original), "preserved");
        QVERIFY(SecretDocuments::remove(f.mount, "0", entries.items.first().toMap()["version"].toString()).isEmpty());
        QVERIFY(SecretDocuments::importFile(f.mount, QUrl::fromLocalFile(f.original)).isEmpty());
        QCOMPARE(readFile(f.document), "preserved");
    }

    void encryptedBackups()
    {
        Fixture f;
        QVERIFY(f.init());
        const auto image = f.storage + "/documents.luks";
        const auto restored = f.storage + "/restore.luks";
        QFile data(image);
        QVERIFY(data.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QVERIFY(data.write("LUKS\xba\xbe\0\2", 8) == 8);
        data.close();
        const auto saved = QUrl::fromLocalFile(f.copy);
        QVERIFY(!SecretDocuments::backup(image, saved).isEmpty());
        QVERIFY(QFile::resize(image, 64LL << 20));
        QVERIFY(SecretDocuments::backup(image, saved).isEmpty());
        QVERIFY(!SecretDocuments::backup(image, saved).isEmpty());
        QVERIFY(!SecretDocuments::stageBackup(saved, f.storage + "/setup.luks").isEmpty());
        QVERIFY(!SecretDocuments::stageBackup(saved, image).isEmpty());
        QVERIFY(!SecretDocuments::stageBackup(QUrl::fromLocalFile(image), restored).isEmpty());
        QVERIFY(SecretDocuments::stageBackup(saved, restored).isEmpty());
        QVERIFY(!SecretDocuments::stageBackup(saved, restored).isEmpty());
        QFile file(restored);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.size(), 64LL << 20);
        QVERIFY(file.read(8) == QByteArray("LUKS\xba\xbe\0\2", 8));
        file.close();
        QVERIFY(QFile::remove(restored));
        QVERIFY(writeFile(f.original, "invalid"));
        QVERIFY(QFile::resize(f.original, 64LL << 20));
        QVERIFY(!SecretDocuments::stageBackup(QUrl::fromLocalFile(f.original), restored).isEmpty());
        QVERIFY(!QFileInfo::exists(restored));
    }
};

QTEST_GUILESS_MAIN(SecretDocumentsTest)
#include "secret_documents_test.moc"
