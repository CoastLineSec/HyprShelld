#include "files/file_model.h"
#include "files_no_replace_fixture.h"
#include "files/file_preferences.h"
#include "files/drive_local.h"
#include "files/file_archive.h"
#include "files/file_library.h"
#include "files/file_recovery.h"
#include "files/file_session.h"
#include "files/folder_requests.h"
#include "files/media_preview.h"
#include "files/secret_paths.h"
#include "files/transfer_queue.h"
#include <QScopeGuard>

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>
#include <unistd.h>

using HyprShelld::FileModel;

namespace {

bool put(const QString &path, const QByteArray &data = "sample")
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

int row(const FileModel &model, const QString &name)
{
    for (int i = 0; i < model.count(); ++i)
        if (model.entry(i).value("fileName").toString() == name)
            return i;
    return -1;
}

} // namespace

namespace {
std::atomic_int renameError = 0;
}

extern "C" int unlinkat(int dir, const char *name, int flags) noexcept
{
    if (!strcmp(name, "before%2<b>")) {
        if (const int error = renameError.exchange(0)) {
            errno = error;
            return -1;
        }
    }
    return ::syscall(SYS_unlinkat, dir, name, flags);
}

class FileModelTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void historyAndSelection();
    void supersededAndDisabled();
    void sortAndVisibility();
    void preferencesAndFiltering();
    void openDocumentsAndLinks();
    void createAndRename();
    void renameWithoutFlags()
    {
        NoReplaceUnavailable fixture;
        createAndRename();
    }
    void failedRename()
    {
        for (int error : {EIO, EACCES}) {
            QTemporaryDir dir;
            const QString from = "before%2<b>", to = "after%1<b>";
            QVERIFY(put(dir.filePath(from)));
            FileModel model;
            QSignalSpy finished(&model, &FileModel::mutationFinished);
            model.setEnabled(true);
            model.navigate(dir.path());
            QTRY_VERIFY(!model.busy());
            NoReplaceUnavailable fixture;
            QVERIFY(model.beginEdit(row(model, from)));
            renameError = error;
            model.renameItem(from, to);
            QTRY_COMPARE(finished.size(), 1);
            QCOMPARE(renameError.load(), 0);
            const auto text = finished.first().first().toString();
            QVERIFY(QFile::exists(dir.filePath(from)));
            QCOMPARE(QFile::exists(dir.filePath(to)), error == EIO);
            if (error == EIO)
                QVERIFY(text.contains("before deleting either") && text.contains(from) && text.contains(to));
            else
                QVERIFY(text.contains("permission"));
        }
    }

    void renamedSinceConfirmation();
    void replacedParent();
    void watchAndRecover();
    void replacedSelection();
    void revealFilteredEdit();
    void missedRefreshAfterFailedNavigation();
    void permissionDenied();
    void privateMount();

private:
    QTemporaryDir home;
};

void FileModelTest::initTestCase()
{
    QVERIFY(home.isValid());
    qputenv("HOME", QFile::encodeName(home.path()));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(home.filePath(".config")));
    QCOMPARE(QDir::homePath(), home.path());
    QVERIFY(QDir(home.path()).mkpath("Documents/Studio"));
}

void FileModelTest::historyAndSelection()
{
    FileModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QSignalSpy selection(&model, &FileModel::selectRow);
    model.start();
    QVERIFY(!model.busy());
    QVERIFY(!model.valid());
    model.setEnabled(true);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.path());
    QCOMPARE(model.places().first().toMap().value("path").toString(), home.path());
    QCOMPARE(model.breadcrumbs().size(), 1);
    QVERIFY(!model.canBack());
    QVERIFY(!model.canForward());
    QVERIFY(model.canUp());
    const int documents = row(model, "Documents");
    QVERIFY(documents >= 0);
    model.activate(documents);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.filePath("Documents"));
    QCOMPARE(model.breadcrumbs().size(), 2);
    QCOMPARE(model.breadcrumbs().first().toMap().value("path").toString(), home.path());
    QCOMPARE(model.breadcrumbs().last().toMap().value("path").toString(), model.path());
    model.navigate("Studio");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.filePath("Documents/Studio"));
    model.up();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.filePath("Documents"));
    model.back();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.filePath("Documents/Studio"));
    QVERIFY(model.canForward());
    model.forward();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.filePath("Documents"));
    model.back();
    QTRY_VERIFY(!model.busy());
    model.back();
    QTRY_VERIFY(!model.busy());
    model.back();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.path());
    QCOMPARE(selection.last().first().toInt(), documents);
    model.navigate("~/Documents/Studio");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.filePath("Documents/Studio"));
    QVERIFY(!model.canForward());
    model.navigate("missing");
    QTRY_VERIFY(!model.busy());
    QVERIFY(!model.error().isEmpty());
    QCOMPARE(model.path(), home.filePath("Documents/Studio"));
    QVERIFY(model.valid());
    model.back();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), home.path());
    QVERIFY(model.error().isEmpty());
    model.navigate("https://example.org/files");
    QVERIFY(!model.error().isEmpty());
    model.clearError();
    QVERIFY(model.error().isEmpty());
}

void FileModelTest::supersededAndDisabled()
{
    FileModel model;
    model.setEnabled(true);
    QSignalSpy paths(&model, &FileModel::pathChanged);
    for (int i = 0; i < 30; ++i)
        model.navigate(i % 2 ? home.path() : home.filePath("missing"));
    model.navigate(home.filePath("Documents"));
    QTRY_VERIFY(!model.busy());
    QCOMPARE(paths.size(), 1);
    QVERIFY(model.error().isEmpty());
    QVERIFY(!model.canBack());
    QCOMPARE(model.path(), home.filePath("Documents"));
    QVERIFY(model.beginEdit(-1));
    model.setEnabled(false);
    model.createFolder("unauthorized");
    QVERIFY(!QFile::exists(home.filePath("Documents/unauthorized")));
    model.setEnabled(true);
    model.navigate(home.path());
    model.setEnabled(false);
    QTest::qWait(80);
    QCOMPARE(model.count(), 0);
    QVERIFY(model.path().isEmpty());
    QVERIFY(!model.valid());
    QVERIFY(!model.busy());
}

void FileModelTest::sortAndVisibility()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("Zeta"));
    QVERIFY(put(root.filePath(".hidden")));
    QVERIFY(put(root.filePath("a.txt"), "1"));
    QVERIFY(put(root.filePath("b.pdf"), "123456"));
    FileModel model;
    QSignalSpy selected(&model, &FileModel::selectRow);
    model.setEnabled(true);
    model.navigate(root.path());
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.entry(0).value("kind").toString(), "folder");
    QCOMPARE(model.entry(1).value("kind").toString(), "text");
    QCOMPARE(model.entry(2).value("kind").toString(), "pdf");
    QVERIFY(!model.entry(1).value("sizeText").toString().isEmpty());
    QVERIFY(model.entry(1).value("modified").toDateTime().isValid());
    QVERIFY(model.entry(-1).isEmpty());
    QVERIFY(model.entry(3).isEmpty());
    model.rememberSelection(1);
    model.sortBy("size");
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.descending());
    QCOMPARE(row(model, "Zeta"), 0);
    QCOMPARE(row(model, "b.pdf"), 1);
    QCOMPARE(selected.last().first().toInt(), 2);
    model.sortBy("size");
    QTRY_VERIFY(!model.busy());
    QVERIFY(!model.descending());
    QCOMPARE(row(model, "b.pdf"), 2);
    model.sortBy("modified");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.sortKey(), "modified");
    model.setShowHidden(true);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 4);
    QVERIFY(row(model, ".hidden") >= 0);
    model.setShowHidden(false);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 3);
}

void FileModelTest::preferencesAndFiltering()
{
    const auto path = home.filePath("Filter");
    QVERIFY(QDir(path).mkpath("Zoo"));
    QVERIFY(put(path + "/alpha.txt"));
    QVERIFY(put(path + "/bravo.jpg"));
    HyprShelld::FilePreferences settings;
    QVERIFY(settings.apply({{"owner", true}, {"foldersFirst", false}, {"remember", true}}));
    FileModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model.setPreferences(&settings);
    model.setEnabled(true);
    model.navigate(path);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(row(model, "Zoo"), 2);
    QVERIFY(!model.entry(0)["ownerName"].toString().isEmpty());
    QCOMPARE(model.entry(0)["permissions"].toString().size(), 4);
    QVERIFY(!model.entry(0)["typeName"].toString().isEmpty());
    const auto identity = model.folderIdentity();
    const auto saved = model.snapshot({1});
    model.setFilter("BRA");
    QCOMPARE(model.count(), 1);
    QVERIFY(!model.busy());
    QCOMPARE(model.reselect(saved), QVariantList{0});
    QCOMPARE(model.sources({0}).first().toMap()["path"], path + "/bravo.jpg");
    model.sortBy("size");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 1);
    QCOMPARE(settings.forFolder(path)["sort"], "size");
    QCOMPARE(settings.values().value("sort"), "name");
    model.setFilter("absent");
    QCOMPARE(model.count(), 0);
    model.setFilter("");
    QCOMPARE(model.count(), 3);
    model.setFilter("zoo");
    model.navigate("Zoo");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.filter(), QString());
    QVERIFY(model.folderIdentity() != identity);
    QCOMPARE(model.sortKey(), "name");
    model.back();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 3);
    QCOMPARE(model.sortKey(), "size");
    settings.resetFolder(path);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.sortKey(), "name");
    QVERIFY(QDir(path).mkpath(".private"));
    model.navigate(".private");
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.viewOptions()["temporary"].toBool());
    model.modifyView({{"zoom", 175}, {"sort", "size"}});
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.sortKey(), "size");
    QCOMPARE(model.viewOptions()["zoom"], 175);
    QCOMPARE(settings.folderCount(), 0);
    model.up();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.viewOptions()["zoom"], 100);
    QCOMPARE(model.sortKey(), "name");
    settings.reset();
}

void FileModelTest::openDocumentsAndLinks()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto path = root.filePath("notes & text.txt");
    QVERIFY(put(path));
    QVERIFY(QFile::link(path, root.filePath("link")));
    QVERIFY(QFile::link(home.path(), root.filePath("place")));
    QVERIFY(QFile::link(root.filePath("missing"), root.filePath("dangling")));
    QCOMPARE(::mkfifo(QFile::encodeName(root.filePath("pipe")).constData(), 0600), 0);
    FileModel model;
    QSignalSpy opened(&model, &FileModel::documentRequested);
    QSignalSpy chosen(&model, &FileModel::chooseApplication);
    model.setEnabled(true);
    model.navigate(root.path());
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 5);
    model.activate(row(model, "notes & text.txt"));
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.last().first().toString(), path);
    QVERIFY(model.entry(row(model, "link")).value("isLink").toBool());
    model.openWith(row(model, "link"));
    QCOMPARE(chosen.size(), 1);
    QCOMPARE(chosen.last().first().toString(), root.filePath("link"));
    model.activate(row(model, "pipe"));
    QVERIFY(!model.error().isEmpty());
    model.activate(row(model, "dangling"));
    QCOMPARE(opened.size(), 1);
    QVERIFY(QFile::rename(path, root.filePath("old")));
    QVERIFY(put(path, "replacement"));
    model.activate(row(model, "notes & text.txt"));
    QCOMPARE(opened.size(), 1);
    QVERIFY(!model.error().isEmpty());
    model.activate(row(model, "place"));
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), root.filePath("place"));
    QVERIFY(row(model, "Documents") >= 0);
}

void FileModelTest::createAndRename()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(put(root.filePath("existing")));
    QVERIFY(QFile::link(root.filePath("missing"), root.filePath("link")));
    FileModel model;
    QSignalSpy finished(&model, &FileModel::mutationFinished);
    QSignalSpy selected(&model, &FileModel::selectRow);
    model.setEnabled(true);
    model.navigate(root.path());
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.beginEdit(-1));
    for (const auto &invalid : QStringList{"", " ", ".", "..", "a/b", "../bad", QString::fromUtf8("x\0y", 3)}) {
        model.createFolder(invalid);
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.takeLast().first().toString().isEmpty());
    }
    model.createFolder("existing");
    QTRY_VERIFY(!model.busy());
    QVERIFY(!finished.takeLast().first().toString().isEmpty());
    model.createFolder("Photos 📷");
    QVERIFY(model.mutating());
    QTRY_VERIFY(!model.busy());
    QVERIFY(finished.takeLast().first().toString().isEmpty());
    QVERIFY(QDir(root.filePath("Photos 📷")).exists());
    QCOMPARE(selected.last().first().toInt(), row(model, "Photos 📷"));
    QVERIFY(put(root.filePath("Photos 📷/photo")));
    model.refresh();
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.beginEdit(row(model, "Photos 📷")));
    model.renameItem("Photos 📷", "existing");
    QTRY_VERIFY(!model.busy());
    QVERIFY(!finished.takeLast().first().toString().isEmpty());
    QVERIFY(QFile::exists(root.filePath("Photos 📷/photo")));
    QVERIFY(QFileInfo(root.filePath("existing")).isFile());
    model.renameItem("Photos 📷", "Vacation");
    QTRY_VERIFY(!model.busy());
    QVERIFY(finished.takeLast().first().toString().isEmpty());
    QVERIFY(QFile::exists(root.filePath("Vacation/photo")));
    QCOMPARE(selected.last().first().toInt(), row(model, "Vacation"));
    QVERIFY(model.beginEdit(row(model, "existing")));
    model.renameItem("existing", "link");
    QTRY_VERIFY(!model.busy());
    QVERIFY(!finished.takeLast().first().toString().isEmpty());
    QVERIFY(QFileInfo(root.filePath("link")).isSymLink());
    model.renameItem("existing", ".hidden");
    QTRY_VERIFY(!model.busy());
    QVERIFY(finished.takeLast().first().toString().isEmpty());
    QVERIFY(model.showHidden());
    QCOMPARE(selected.last().first().toInt(), row(model, ".hidden"));
    QVERIFY(QFile::exists(root.filePath(".hidden")));
}

void FileModelTest::renamedSinceConfirmation()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto file = root.filePath("file");
    QVERIFY(put(file));
    FileModel model;
    QSignalSpy finished(&model, &FileModel::mutationFinished);
    model.setEnabled(true);
    model.navigate(root.path());
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.beginEdit(row(model, "file")));
    QVERIFY(QFile::rename(file, root.filePath("moved")));
    QVERIFY(put(file));
    model.renameItem("file", "renamed");
    QTRY_VERIFY(!model.busy());
    QVERIFY(!finished.last().first().toString().isEmpty());
    QVERIFY(QFile::exists(file));
    QVERIFY(!QFile::exists(root.filePath("renamed")));
    model.cancelEdit();
    QTRY_COMPARE(model.count(), 2);
}

void FileModelTest::replacedParent()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir dir(root.path());
    QVERIFY(dir.mkdir("original"));
    FileModel model;
    QSignalSpy finished(&model, &FileModel::mutationFinished);
    model.setEnabled(true);
    model.navigate(root.filePath("original"));
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.beginEdit(-1));
    QVERIFY(dir.rename("original", "moved"));
    QVERIFY(dir.mkdir("original"));
    model.createFolder("folder");
    QTRY_VERIFY(!model.busy());
    QVERIFY(!finished.last().first().toString().isEmpty());
    QVERIFY(!dir.exists("moved/folder"));
    QVERIFY(!dir.exists("original/folder"));
}

void FileModelTest::watchAndRecover()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QDir dir(root.path());
    QVERIFY(dir.mkdir("child"));
    FileModel model;
    model.setEnabled(true);
    model.navigate(root.path());
    QTRY_VERIFY(!model.busy());
    QVERIFY(dir.mkdir("added"));
    QTRY_COMPARE(model.count(), 2);
    QVERIFY(put(root.filePath("child/new")));
    model.activate(row(model, "child"));
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), root.filePath("child"));
    QCOMPARE(model.count(), 1);
    QVERIFY(dir.remove("child/new"));
    QTRY_COMPARE(model.count(), 0);
    QVERIFY(dir.rmdir("child"));
    QTRY_VERIFY(!model.valid() && !model.busy());
    QVERIFY(!model.error().isEmpty());
    QVERIFY(!model.beginEdit(-1));
    QVERIFY(model.canUp());
    model.up();
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.valid());
    QVERIFY(model.error().isEmpty());
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.path(), root.path());
    model.back();
    QTRY_VERIFY(!model.busy());
    QVERIFY(!model.error().isEmpty());
    QCOMPARE(model.path(), root.path());
}

void FileModelTest::replacedSelection()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const auto original = tmp.filePath("report.txt");
    QVERIFY(put(original, "first"));
    FileModel model;
    QSignalSpy selection(&model, &FileModel::selectRow);
    model.setEnabled(true);
    model.navigate(tmp.path());
    QTRY_VERIFY(!model.busy());
    model.rememberSelection(0);
    QVERIFY(QFile::rename(original, tmp.filePath("previous.txt")));
    QVERIFY(put(original, "replacement"));
    model.refresh();
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 2);
    QCOMPARE(selection.last().first().toInt(), -1);
}

void FileModelTest::revealFilteredEdit()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    FileModel model;
    QSignalSpy selection(&model, &FileModel::selectRow);
    model.setEnabled(true);
    model.navigate(tmp.path());
    QTRY_VERIFY(!model.busy());
    model.setFilter("notes");
    QVERIFY(model.beginEdit(-1));
    model.createFolder("Drafts");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.filter(), QString());
    QCOMPARE(model.count(), 1);
    QCOMPARE(selection.last().first().toInt(), 0);
    model.setFilter("draft");
    QVERIFY(model.beginEdit(0));
    model.renameItem("Drafts", "Drafts 2");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.filter(), "draft");
    QVERIFY(model.beginEdit(0));
    model.renameItem("Drafts 2", "Archive");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.filter(), QString());
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.entry(0)["fileName"], "Archive");
    QCOMPARE(selection.last().first().toInt(), 0);
}

void FileModelTest::missedRefreshAfterFailedNavigation()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    FileModel model;
    model.setEnabled(true);
    model.navigate(tmp.path());
    QTRY_VERIFY(!model.busy());
    QVERIFY(put(tmp.filePath("new.txt")));
    // Let the directory notification arrive, then navigate before the debounce.
    QTest::qWait(45);
    model.navigate(tmp.filePath("missing"));
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), tmp.path());
    QTRY_COMPARE_WITH_TIMEOUT(model.count(), 1, 1000);
    QCOMPARE(model.entry(0)["fileName"], "new.txt");
}

void FileModelTest::permissionDenied()
{
    if (::geteuid() == 0)
        QSKIP("Permission checks require an unprivileged user.");
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir(root.path()).mkdir("private"));
    const auto path = root.filePath("private");
    FileModel model;
    QSignalSpy finished(&model, &FileModel::mutationFinished);
    model.setEnabled(true);
    model.navigate(root.path());
    QTRY_VERIFY(!model.busy());
    QCOMPARE(::chmod(QFile::encodeName(path).constData(), 0000), 0);
    model.navigate(path);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(::chmod(QFile::encodeName(path).constData(), 0500), 0);
    QVERIFY(!model.error().isEmpty());
    QCOMPARE(model.path(), root.path());
    QVERIFY(!model.canBack());
    model.navigate(path);
    QTRY_VERIFY(!model.busy());
    QVERIFY(model.error().isEmpty());
    QVERIFY(model.beginEdit(-1));
    model.createFolder("denied");
    QTRY_VERIFY(!model.busy());
    QCOMPARE(::chmod(QFile::encodeName(path).constData(), 0700), 0);
    QVERIFY(!finished.last().first().toString().isEmpty());
    QVERIFY(!QFile::exists(root.filePath("private/denied")));
    model.createFolder("allowed");
    QTRY_VERIFY(!model.busy());
    QVERIFY(finished.last().first().toString().isEmpty());
    QVERIFY(QDir(root.filePath("private/allowed")).exists());
}

void FileModelTest::privateMount()
{
    using namespace HyprShelld;
    QTemporaryDir env;
    QVERIFY(env.isValid());
    const auto runtime = qgetenv("XDG_RUNTIME_DIR");
    const auto data = qgetenv("XDG_DATA_HOME");
    const auto state = qgetenv("XDG_STATE_HOME");
    const auto reset = qScopeGuard([&] {
        const auto restore = [](const char *name, const QByteArray &value) {
            if (value.isNull())
                qunsetenv(name);
            else
                qputenv(name, value);
        };
        restore("XDG_RUNTIME_DIR", runtime);
        restore("XDG_DATA_HOME", data);
        restore("XDG_STATE_HOME", state);
    });
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(env.path()));
    qputenv("XDG_DATA_HOME", QFile::encodeName(env.filePath("data")));
    qputenv("XDG_STATE_HOME", QFile::encodeName(env.filePath("state")));
    const auto folder = home.filePath("Personal");
    const auto mount = folder + "/Visible";
    const auto item = mount + "/Receipt.txt";
    const auto outside = folder + "/Visible-copy";
    const auto alias = folder + "/Shortcut";
    const auto store = env.filePath("data/hyprshelld/secret-folder");
    QVERIFY(QDir().mkpath(mount) && QDir().mkpath(outside) && QDir().mkpath(store));
    QVERIFY(put(item) && put(outside + "/Receipt.txt"));
    QVERIFY(QFile::link(mount, alias));
    QVERIFY(QFile::link(item, folder + "/Document"));
    const auto description = Transfers::describe(item);
    const auto destination = Transfers::describe(outside);
    QVERIFY(!description.isEmpty() && !destination.isEmpty());
    QVERIFY(put(SecretPaths::mountRecord(), mount.toUtf8()));
    QVERIFY(SecretPaths::protectedPath(item));
    QVERIFY(SecretPaths::protectedPath(store + "/disk"));
    QVERIFY(SecretPaths::protectedPath("/run/media/test/HyprSecret1/Receipt.txt"));
    QVERIFY(SecretPaths::protectedPath("/media/test/HyprSecret/Receipt.txt"));
    QVERIFY(SecretPaths::protectedPath(alias + "/future"));
    QVERIFY(!SecretPaths::protectedPath(outside));
    QVERIFY(!SecretPaths::protectedPath(folder));
    QVERIFY(SecretPaths::protectedTree(folder));
    QVERIFY(!FileSession::localFolder(mount));
    QVERIFY(FolderRequests::locations({QUrl::fromLocalFile(item).toString()}, true).isEmpty());

    FileModel model;
    model.setEnabled(true);
    model.setShowHidden(true);
    model.navigate(folder);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.count(), 1);
    QCOMPARE(model.entry(0)["fileName"], "Visible-copy");
    model.navigate(alias);
    QTRY_VERIFY(!model.busy());
    QCOMPARE(model.path(), folder);
    QVERIFY(!model.error().isEmpty());

    FileLibrary library;
    library.setEnabled(true);
    library.history(true, false);
    library.opened(item);
    library.find("recent", {}, {});
    QVERIFY(library.results().isEmpty());
    QVERIFY(!library.save("favorite", alias));
    library.find("search", folder, "Receipt");
    QTRY_VERIFY(!library.busy());
    QCOMPARE(library.results().size(), 1);
    QCOMPARE(library.results().first().toMap()["path"], outside + "/Receipt.txt");
    QVERIFY(MediaPreview::text(item).isEmpty());

    TransferQueue queue;
    queue.setEnabled(true);
    QVERIFY(Transfers::describe(item).isEmpty());
    QVERIFY(!queue.enqueue("copy", {description}, destination));
    QVERIFY(!queue.enqueue("copy", {Transfers::describe(folder)}, destination));
    QVERIFY(queue.jobs().isEmpty());
    Drives::LocalTransfer transfer;
    QVERIFY(!transfer.open(item, false));
    QVERIFY(!transfer.open(mount + "/download", true));
    FileRecovery recovery;
    recovery.setEnabled(true);
    recovery.trash({description});
    QTRY_VERIFY(!recovery.busy());
    QVERIFY(!recovery.error().isEmpty());
    QVERIFY(QFileInfo::exists(item));

    FileArchive archive;
    archive.setEnabled(true);
    archive.create({Transfers::describe(folder)}, Transfers::describe(home.path()), "Unwanted");
    QTRY_VERIFY(!archive.busy());
    QVERIFY(!archive.error().isEmpty());
    QVERIFY(!QFileInfo::exists(home.filePath("Unwanted.zip")));
}

QTEST_GUILESS_MAIN(FileModelTest)
#include "file_model_test.moc"
