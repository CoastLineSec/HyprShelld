#include "document_scope_fixture.h"
#include "files/document_opener.h"
#include "files/file_model.h"
#include "files/file_preferences.h"
#include "files/file_session.h"
#include "files/share_pins.h"
#include "files/drive_client.h"
#include "files/file_library.h"
#include "files/media_preview.h"
#include "files/folder_requests.h"
#include "files/file_details.h"
#include "files/file_recovery.h"
#include "files/file_actions.h"
#include "files/transfer_engine.h"
#include "files/transfer_queue.h"
#include <QClipboard>
#include <QMimeData>

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

namespace {
class SlowViewer final : public QDBusVirtualObject {
public:
    QList<QDBusMessage> requests;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &) override
    {
        if (message.interface() != "org.freedesktop.Application" || message.member() != "Open")
            return false;
        message.setDelayedReply(true);
        requests.append(message);
        return true;
    }
};

QQuickItem *visibleItem(QQuickItem *parent, const QString &name)
{
    if (!parent || !parent->isVisible())
        return nullptr;
    if (parent->objectName() == name)
        return parent;
    for (auto *child : parent->childItems())
        if (auto *match = visibleItem(child, name))
            return match;
    return nullptr;
}

bool write(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}
}

class FilesViewTest : public QObject {
    Q_OBJECT
    FileModel files;
    FileActions actions;
    TransferQueue transfers;
    FileLibrary library;
    FileDetails details;
    FileRecovery recovery;
    const QString runner = qEnvironmentVariable("XDG_DATA_HOME") + "/scope";
    DocumentOpener opener{nullptr, {runner}};
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    const QDir home = QDir::home();

    QQuickItem *item(const QString &name) const { return visibleItem(window->contentItem(), name); }

    void click(const QString &name, Qt::MouseButton button = Qt::LeftButton)
    {
        QTRY_VERIFY2(item(name) && item(name)->isEnabled(), qPrintable(name));
        QTest::qWait(25);
        auto *target = item(name);
        QVERIFY(target);
        const auto center = target->mapToScene(target->boundingRect().center()).toPoint();
        QVERIFY2(QRect({}, window->size()).contains(center), qPrintable(name));
        QTest::mouseClick(window, button, {}, center);
    }

    void capture(const QString &suffix)
    {
        QTest::qWait(80);
        const auto shot = window->grabWindow();
        QVERIFY(!shot.isNull());
        const auto dir = qEnvironmentVariable("FILES_TEST_CAPTURES");
        if (!dir.isEmpty()) {
            const QString name = window->property("style").toString() + "-" + suffix + ".png";
            QVERIFY(shot.save(QDir(dir).filePath(name)));
        }
    }

    void dropAt(const QPoint &pos, const QList<QUrl> &urls)
    {
        QMimeData mime;
        mime.setUrls(urls);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        QDragEnterEvent enter(QPointF(pos), Qt::CopyAction, &mime, Qt::LeftButton, {});
#else
        QDragEnterEvent enter(pos, Qt::CopyAction, &mime, Qt::LeftButton, {});
#endif
        QCoreApplication::sendEvent(window, &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(pos, Qt::CopyAction, &mime, Qt::LeftButton, {});
        QCoreApplication::sendEvent(window, &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(drop.dropAction(), Qt::CopyAction);
    }

public slots:
    // The offscreen platform has no native drag service. Route the actual
    // outgoing payload back to the window while the drag is in progress.
    void relayDrag()
    {
        const auto payload = sender()->property("mimeData").toMap().value("text/uri-list").toList();
        QCOMPARE(payload.size(), 1);
        const auto url = payload.first().toUrl();
        QCOMPARE(url.toLocalFile(), home.filePath("Desktop/Transfer/Local.txt"));
        auto *target = item("file-0");
        QVERIFY(target);
        dropAt(target->mapToScene(target->boundingRect().center()).toPoint(), {url});
    }

private slots:
    void initTestCase()
    {
        for (const auto *folder : {"Desktop", "Downloads", "Pictures", "Documents/Harbor study/Field notes",
                                   "Documents/Harbor study/Print proofs", "Music", "Videos"})
            QVERIFY(home.mkpath(folder));
        const auto project = home.filePath("Documents/Harbor study/");
        for (const auto *name : {"Breakwater.svg", "Color study.pdf", "Project brief.txt",
                                 "Site photos.zip", "Tide log.txt", "Waves.ogg", ".draft"})
            QVERIFY(write(project + name, QByteArray(1200 + qstrlen(name) * 2721, 'a')));
        const QDir data(qEnvironmentVariable("XDG_DATA_HOME"));
        QVERIFY(data.mkpath("applications"));
        QVERIFY(writeScopeRunner(runner));
        QVERIFY(QDir().mkpath(qEnvironmentVariable("XDG_CONFIG_HOME")));
        const auto mimeRoot = qEnvironmentVariable("XDG_DATA_DIRS");
        QVERIFY(QDir().mkpath(mimeRoot));
        QVERIFY(QFile::link("/usr/share/mime", mimeRoot + "/mime"));
        QVERIFY(write(data.filePath("applications/test.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Test Reader\nExec=/bin/true %f\nMimeType=text/plain;\n"));
        QVERIFY(write(data.filePath("applications/org.example.Slow.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Slow\nDBusActivatable=true\nExec=/bin/true %f\n"));
        QVERIFY(write(qEnvironmentVariable("XDG_CONFIG_HOME") + "/mimeapps.list",
                      "[Default Applications]\ntext/plain=test.desktop;\nimage/png=org.example.Slow.desktop;\n"));
        files.setEnabled(true);
        actions.setEnabled(true);
        details.observe(&files, &recovery, &transfers);
        library.setEnabled(true);
        details.setEnabled(true);
        recovery.setEnabled(true);
        transfers.setLauncher([] {
            return QProcess::startDetached(QCoreApplication::applicationFilePath(), {"--run-worker"});
        });
        transfers.setEnabled(true);
        opener.setEnabled(true);
        MediaPreview::install(&engine);
        engine.addImportPath(FILES_QML_PATH);
        engine.setInitialProperties({{"files", QVariant::fromValue(&files)}, {"opener", QVariant::fromValue(&opener)},
                                     {"actions", QVariant::fromValue(&actions)},
                                     {"details", QVariant::fromValue(&details)},
                                     {"library", QVariant::fromValue(&library)},
                                     {"recovery", QVariant::fromValue(&recovery)}, {"transfers", QVariant::fromValue(&transfers)}});
        engine.load(QUrl::fromLocalFile(FILES_WINDOW_FIXTURE));
        QVERIFY(!engine.rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(files.path(), home.path());
        QTRY_VERIFY(files.valid());
    }

    void secretFolder()
    {
        auto *dialog = window->findChild<QObject *>("secretFolderDialog");
        auto *vault = window->findChild<QObject *>("testVault");
        QVERIFY(dialog && vault);
        QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
        QTRY_VERIFY(item("secretHardware"));
        QVERIFY(item("secretGrowth"));
        QVERIFY(!item("secretCapacity"));
        QVERIFY(!item("secretHardware")->property("checked").toBool());
        capture("secret-setup");
        click("secretSubmit");
        QTRY_VERIFY(item("secretRecovery"));
        auto *label = item("secretRecovery");
        QVERIFY(!label->property("text").toString().isEmpty());
        click("secretSubmit");
        QTRY_VERIFY(item("secretRepeat"));
        QVERIFY(label->property("text").toString().isEmpty());
        QVERIFY(!item("secretSubmit")->isEnabled());
        click("closeSecret");
        vault->setProperty("state", "locked");
        QTRY_VERIFY(item("secretUseRecovery"));
        capture("secret-locked");
        click("secretChange");
        QTRY_VERIFY(item("secretNewPassword"));
        click("closeSecret");
        vault->setProperty("state", "open");
        QTRY_VERIFY(item("secretDocuments"));
        capture("secret-open");
        click("secretLock");
        QTRY_VERIFY(!item("secretDocuments"));
        QCOMPARE(item("secretStatus")->property("text").toString(), "Lock pending");
        capture("secret-pending");
        click("closeSecret");
        QTRY_VERIFY(!item("secretStatus"));
    }

    void navigation()
    {
        click("place-documents");
        QTRY_COMPARE(files.path(), home.filePath("Documents"));
        click("file-0");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study"));
        QTRY_COMPARE(files.count(), 8);
        click("action-up");
        QTRY_COMPARE(files.path(), home.filePath("Documents"));
        click("action-back");
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study"));
        click("action-forward");
        QTRY_COMPARE(files.path(), home.filePath("Documents"));
        QTest::keyClick(window, Qt::Key_Left, Qt::AltModifier);
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study"));
        click("crumb-0");
        QTRY_COMPARE(files.path(), home.path());
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        QTRY_VERIFY(item("location"));
        item("location")->setProperty("text", "~/Documents/Harbor study");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study"));
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTRY_COMPARE(files.count(), 9);
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QTRY_COMPARE(files.count(), 8);
    }

    void keyboardBrowsing()
    {
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        QTRY_VERIFY(item("location"));
        item("location")->setProperty("text", "~/Documents");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(files.path(), home.filePath("Documents"));
        QTest::keyClick(window, Qt::Key_Home);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study"));
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study/Field notes"));
        QTest::keyClick(window, Qt::Key_Backspace);
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study"));
        QTRY_COMPARE(item("fileItems")->property("currentIndex").toInt(), -1);
        QTest::keyClick(window, Qt::Key_2, Qt::ControlModifier);
        QTRY_VERIFY(!item("sort-name"));
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTRY_VERIFY(item("sort-name"));
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(item("entryName"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("entryName") && !files.busy());
    }

    void appearance()
    {
        files.navigate(home.filePath("Documents/Harbor study"));
        QTRY_VERIFY(!files.busy());
        click("file-2");
        QTRY_VERIFY(item("openWith"));
        for (const auto *style : {"fluid", "structured", "precise", "simple"}) {
            window->setProperty("style", style);
            window->setProperty("mode", "light");
            click("action-list");
            QTRY_VERIFY(item("sort-name"));
            QTRY_COMPARE(item("fileItems")->property("currentIndex").toInt(), 2);
            capture("list");
            window->setProperty("mode", "dark");
            click("action-grid");
            QTRY_VERIFY(!item("sort-name"));
            QTRY_COMPARE(item("fileItems")->property("currentIndex").toInt(), 2);
            capture("grid");
            window->resize(360, 420);
            QTRY_VERIFY(item("action-sidebar"));
            QVERIFY(!item("place-home"));
            capture("narrow");
            click("action-list");
            QTRY_VERIFY(item("sort-name"));
            QVERIFY(!item("sort-modified"));
            capture("narrow-list");
            click("action-sidebar");
            QTRY_VERIFY(item("place-home"));
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_VERIFY(!item("place-home"));
            window->resize(1040, 598);
            QTRY_VERIFY(item("place-home"));
        }
        window->setProperty("style", "fluid");
        window->setProperty("mode", "light");
        click("action-list");
    }

    void edit()
    {
        const auto project = home.filePath("Documents/Harbor study");
        files.navigate(project);
        QTRY_VERIFY(!files.busy());
        click("action-new");
        QTRY_VERIFY(item("entryName"));
        item("entryName")->setProperty("text", "Field notes");
        click("confirmName");
        QTRY_VERIFY(item("nameError"));
        QCOMPARE(item("entryName")->property("text").toString(), "Field notes");
        capture("conflict");
        item("entryName")->setProperty("text", "Watercolors");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!item("entryName") && !files.busy());
        QVERIFY(QDir(project + "/Watercolors").exists());
        QTRY_VERIFY(item("rename"));
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(item("entryName"));
        QCOMPARE(item("entryName")->property("text").toString(), "Watercolors");
        item("entryName")->setProperty("text", "Sketches");
        click("confirmName");
        QTRY_VERIFY(!files.busy() && !item("entryName"));
        QVERIFY(QDir(project + "/Sketches").exists());
        QVERIFY(!QDir(project + "/Watercolors").exists());
        click("rename");
        QTRY_VERIFY(item("entryName"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("entryName") && !files.busy());
        QVERIFY(QDir(project + "/Sketches").exists());
    }

    void chooseApplication()
    {
        files.navigate(home.filePath("Documents/Harbor study"));
        QTRY_VERIFY(!files.busy());
        int row = 0;
        while (row < files.count() && files.entry(row).value("fileName") != "Project brief.txt")
            ++row;
        QVERIFY(row < files.count());
        click("file-" + QString::number(row));
        click("openWith");
        QTRY_VERIFY(item("handler-0"));
        QCOMPARE(opener.applications().first().toMap().value("name"), "Test Reader");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("handler-0") && opener.applications().isEmpty());
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        click("openWith");
        QTRY_VERIFY(item("handler-0"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(launched.count(), 1);
        QVERIFY(launched.first().first().toBool());
        QVERIFY(!item("handler-0"));
    }

    void fileActions()
    {
        files.navigate(home.filePath("Documents/Harbor study"));
        QTRY_VERIFY(!files.busy());
        click("sort-size");
        QTRY_VERIFY(!files.busy() && files.sortKey() == "size");
        click("sort-name");
        QTRY_VERIFY(!files.busy() && files.sortKey() == "name");
        click("file-0", Qt::RightButton);
        QTRY_VERIFY(item("menuRename"));
        click("menuRename");
        QTRY_VERIFY(item("entryName"));
        QCOMPARE(item("entryName")->property("text"), "Field notes");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!item("entryName") && !files.busy());
        const auto point = item("file-0")->mapToScene(item("file-0")->boundingRect().center());
        QTest::mouseDClick(window, Qt::LeftButton, {}, point.toPoint());
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study/Field notes"));
        QTest::keyClick(window, Qt::Key_L, Qt::ControlModifier);
        QTRY_VERIFY(item("location"));
        item("location")->setProperty("text", "no-such-folder");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(item("fileError"));
        QCOMPARE(files.path(), home.filePath("Documents/Harbor study/Field notes"));
        click("action-up");
        QTRY_COMPARE(files.path(), home.filePath("Documents/Harbor study"));
        QVERIFY(!item("fileError"));
    }

    void clipboardAndTransfers()
    {
        const auto path = home.filePath("Downloads");
        QVERIFY(write(path + "/a.txt", "First"));
        QVERIFY(write(path + "/b.txt", "Second"));
        files.navigate(path);
        QTRY_VERIFY(!files.busy() && files.count() == 2);
        click("file-0");
        QTest::keyClick(window, Qt::Key_Down, Qt::ShiftModifier);
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), path + "/a.txt\n" + path + "/b.txt");
        QTest::keyClick(window, Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->mimeData()->urls().size(), 2);
        click("place-pictures");
        QTRY_COMPARE(files.path(), home.filePath("Pictures"));
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY(!transfers.jobs().isEmpty());
        QTRY_VERIFY(!transfers.busy() && files.count() == 2 && !files.busy());
        QVERIFY(home.exists("Pictures/a.txt") && home.exists("Pictures/b.txt"));
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY(transfers.jobs().size() == 2);
        QTRY_COMPARE(transfers.jobs().first().toMap().value("status").toString(), "conflict");
        if (!item("closeTransfers"))
            QTest::keyClick(window, Qt::Key_J, Qt::ControlModifier);
        QTRY_VERIFY(item("closeTransfers"));
        capture("transfer-conflict");
        click("jobKeep-0");
        QTRY_COMPARE(transfers.jobs().first().toMap().value("source").toString(), path + "/b.txt");
        QTRY_COMPARE(transfers.jobs().first().toMap().value("status").toString(), "conflict");
        click("jobSkip-0");
        QTRY_VERIFY(!transfers.busy() && files.count() == 3 && !files.busy());
        click("closeTransfers");
        click("place-downloads");
        QTRY_COMPARE(files.path(), path);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(item("batchPrefix"));
        item("batchPrefix")->setProperty("text", "Notes");
        QTRY_VERIFY(item("renamed-1"));
        QTRY_COMPARE(item("renamed-1")->property("text").toString(), "Notes 02.txt");
        capture("batch-rename");
        click("confirmBatch");
        QTRY_VERIFY(!transfers.busy() && !files.busy() && home.exists("Downloads/Notes 02.txt"));
        QVERIFY(home.exists("Downloads/Notes 01.txt"));
        QVERIFY(!home.exists("Downloads/a.txt"));
        click("file-0");
        QTest::keyClick(window, Qt::Key_X, Qt::ControlModifier);
        QVERIFY(actions.cut());
        click("place-music");
        QTRY_COMPARE(files.path(), home.filePath("Music"));
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY(!transfers.busy() && files.count() == 1 && !files.busy());
        QVERIFY(home.exists("Music/Notes 01.txt"));
        QVERIFY(!home.exists("Downloads/Notes 01.txt"));
        QVERIFY(!actions.cut());
        click("file-0", Qt::RightButton);
        QTRY_VERIFY(item("menuPath"));
        capture("actions");
        click("menuPath");
        QCOMPARE(QGuiApplication::clipboard()->text(), home.filePath("Music/Notes 01.txt"));
    }

    void dragAndDrop()
    {
        const auto from = home.filePath("Desktop/Pier.txt");
        QVERIFY(write(from, "Pier"));
        const auto to = home.filePath("Videos");
        QVERIFY(home.mkpath("Videos/Project"));
        files.navigate(to);
        QTRY_VERIFY(!files.busy() && files.path() == to);
        QTRY_VERIFY(item("file-0"));
        QTest::qWait(40);
        auto *target = item("file-0");
        QVERIFY(target);
        const auto pos = target->mapToScene(target->boundingRect().center()).toPoint();
        dropAt(pos, {QUrl::fromLocalFile(from)});
        QTRY_VERIFY(item("dropCopy"));
        QVERIFY(!item("dropMove"));
        QVERIFY(!home.exists("Videos/Project/Pier.txt"));
        capture("drop");
        click("dropCopy");
        QTRY_VERIFY(!transfers.busy() && home.exists("Videos/Project/Pier.txt"));
        QVERIFY(QFile::exists(from));
        files.navigate(to + "/Project");
        QTRY_VERIFY(!files.busy() && files.count() == 1);
        click("file-0");
        QTest::keyClick(window, Qt::Key_D, Qt::ControlModifier);
        QTRY_VERIFY(!transfers.busy() && !files.busy() && files.count() == 2);
        click("file-0", Qt::RightButton);
        click("menuLink");
        QTRY_VERIFY(!transfers.busy() && !files.busy() && files.count() == 3);
        QVERIFY(files.entry(0)["isLink"].toBool() || files.entry(1)["isLink"].toBool()
                || files.entry(2)["isLink"].toBool());
    }

    void localDrag()
    {
        const auto folder = home.filePath("Desktop/Transfer");
        QVERIFY(QDir().mkpath(folder + "/Archive"));
        QVERIFY(write(folder + "/Local.txt", "Local"));
        files.navigate(folder);
        QTRY_VERIFY(!files.busy() && files.path() == folder && files.count() == 2);
        QTRY_VERIFY(item("file-0") && item("file-1"));
        QTest::qWait(60);
        auto *source = item("file-1");
        auto *origin = item("dragSource");
        QVERIFY(source && origin);
        QQmlExpression attachment(qmlContext(origin), origin, "Drag");
        auto *drag = attachment.evaluate().value<QObject *>();
        QVERIFY(drag);
        const auto connection = connect(drag, SIGNAL(dragStarted()), this, SLOT(relayDrag()));
        QVERIFY(connection);
        const auto start = source->mapToScene(source->boundingRect().center()).toPoint();
        QTest::mousePress(window, Qt::LeftButton, {}, start);
        QTest::mouseMove(window, start + QPoint(24, 0));
        QTest::mouseRelease(window, Qt::LeftButton, {}, start + QPoint(24, 0));
        disconnect(connection);
        QTRY_VERIFY_WITH_TIMEOUT(!drag->property("active").toBool(), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(item("dropMove"), 1500);
        capture("local-drop");
        click("dropMove");
        QTRY_VERIFY(!transfers.busy() && home.exists("Desktop/Transfer/Archive/Local.txt"));
        QVERIFY(!QFile::exists(folder + "/Local.txt"));
    }

    void recoveryAndProperties()
    {
        const auto folder = home.filePath("Desktop/Recovery");
        QVERIFY(home.mkpath(folder));
        const auto path = folder + "/Proposal.txt";
        QVERIFY(write(path, "Retain this document"));
        files.navigate(folder);
        QTRY_VERIFY(files.valid() && !files.busy() && files.path() == folder && files.count() == 1);
        click("file-0");
        QTest::keyClick(window, Qt::Key_Return, Qt::AltModifier);
        QTRY_VERIFY(item("closeProperties"));
        capture("properties");
        click("mode-8");
        click("saveProperties");
        QTRY_VERIFY(!item("saveProperties") && !files.busy());
        QTRY_VERIFY(QFileInfo(path).permission(QFileDevice::ExeOther));
        click("file-0");
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(!recovery.busy() && !files.busy() && !home.exists(path) && recovery.canUndo());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!recovery.busy() && !files.busy() && home.exists(path) && files.count() == 1);
        click("file-0");
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(!recovery.busy() && !home.exists(path));
        click("place-trash");
        QTRY_VERIFY(!recovery.busy() && item("trashItem-0"));
        click("emptyTrash");
        QTRY_VERIFY(item("confirmErase") && item("confirmErase")->isEnabled());
        const auto later = folder + "/Later.txt";
        QVERIFY(write(later, "Trashed in another window"));
        recovery.trash({Transfers::describe(later)});
        QTRY_VERIFY(!recovery.busy() && !home.exists(later));
        QTRY_VERIFY(!item("confirmErase")->isEnabled());
        capture("trash-review");
        click("cancelErase");
        recovery.undo();
        QTRY_VERIFY(!recovery.busy() && home.exists(later));
        QVERIFY(QFile::remove(later));
        QTRY_VERIFY(item("trashItem-0"));
        click("trashItem-0");
        capture("trash");
        click("restoreTrash");
        QTRY_VERIFY(!recovery.busy() && home.exists(path));

        const auto source = home.filePath("Desktop/Retired");
        const auto to = home.filePath("Desktop/Restored");
        QVERIFY(home.mkpath(source) && home.mkpath(to));
        QVERIFY(write(source + "/One.txt", "first"));
        QVERIFY(write(source + "/Two.txt", "second"));
        QVERIFY(write(to + "/One.txt", "existing"));
        recovery.trash({Transfers::describe(source + "/One.txt"), Transfers::describe(source + "/Two.txt")});
        QTRY_VERIFY(!recovery.busy() && item("trashItem-1"));
        QVERIFY(home.rmdir(source));
        click("trashItem-0");
        QTest::keyClick(window, Qt::Key_Down, Qt::ShiftModifier);
        QTRY_VERIFY(!item("purgeTrash")->isEnabled() && item("restoreToTrash")->isEnabled());
        click("restoreTrash");
        QTRY_VERIFY(!recovery.busy() && !recovery.error().isEmpty());
        QCOMPARE(recovery.items().size(), 2);
        click("trashItem-0");
        click("selectTrashed-1");
        QTRY_VERIFY(!item("purgeTrash")->isEnabled() && item("restoreToTrash")->isEnabled());
        auto *row = item("trashItem-1");
        QVERIFY(row);
        QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier,
                          row->mapToScene(row->boundingRect().center()).toPoint());
        QTRY_VERIFY(item("purgeTrash")->isEnabled());
        click("restoreToTrash");
        QTRY_VERIFY(item("restoreFolder") && item("restoreFolder")->hasActiveFocus());
        click("cancelRestoreTo");
        QCOMPARE(recovery.items().size(), 2);
        click("trashItem-0");
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QTRY_VERIFY(!item("purgeTrash")->isEnabled() && item("restoreToTrash")->isEnabled());
        capture("trash-selected");
        const auto size = window->size();
        window->resize(360, 360);
        capture("trash-small");
        click("restoreToTrash");
        QTRY_VERIFY(item("restoreFolder"));
        QVERIFY(item("restoreFolder")->setProperty("text", to));
        click("restoreKeepBoth");
        capture("trash-compact");
        for (const auto *control : {"restoreFolder", "browseRestore", "restoreKeepBoth", "confirmRestoreTo"}) {
            auto *button = item(control);
            QVERIFY(button);
            const QRectF geometry(0, 0, button->width(), button->height());
            QVERIFY2(QRectF(QPointF(), window->size()).contains(button->mapRectToScene(geometry)), control);
        }
        window->resize(size);
        capture("trash-destination");
        click("confirmRestoreTo");
        QTRY_VERIFY(!recovery.busy() && recovery.items().isEmpty());
        QVERIFY(home.exists(to + "/One.txt") && home.exists(to + "/One (2).txt") && home.exists(to + "/Two.txt"));
        click("closeTrash");
        QTRY_VERIFY(!files.busy() && files.count() == 1);
        click("file-0");
        QTest::keyClick(window, Qt::Key_Delete, Qt::ShiftModifier);
        QTRY_VERIFY(item("cancelErase"));
        capture("delete");
        click("cancelErase");
        QVERIFY(home.exists(path));
        click("file-0");
        QTest::keyClick(window, Qt::Key_Delete, Qt::ShiftModifier);
        click("confirmErase");
        QTRY_VERIFY(!recovery.busy() && !home.exists(path));
    }

    void undoDuplicate()
    {
        const auto folder = home.filePath("Desktop/Undo");
        QVERIFY(home.mkpath(folder));
        const auto path = folder + "/Report.txt";
        QVERIFY(write(path, "Test"));
        files.navigate(folder);
        QTRY_VERIFY(files.valid() && !files.busy() && files.path() == folder && files.count() == 1);
        click("file-0");
        QTest::keyClick(window, Qt::Key_D, Qt::ControlModifier);
        QTRY_VERIFY(!transfers.busy() && !files.busy() && files.count() == 2 && details.canUndo());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(!recovery.busy() && !files.busy() && files.count() == 1);
        QVERIFY(home.exists(path));
    }

    void serviceInterface()
    {
        const auto binary = qEnvironmentVariable("FILES_TEST_SERVICE");
        if (binary.isEmpty())
            QSKIP("Requires the isolated CTest session bus");
        const auto bus = QDBusConnection::sessionBus();
        const auto service = QStringLiteral("org.hyprshelld.FilesApp1");
        QVERIFY(bus.isConnected() && !bus.interface()->isServiceRegistered(service).value());
        QProcess process;
        process.start(binary, {"--run-service"});
        QVERIFY(process.waitForStarted());
        QTRY_VERIFY(bus.interface()->isServiceRegistered(service).value());
        const auto result = bus.call(QDBusMessage::createMethodCall(service,
            "/org/hyprshelld/FilesApp1", service, "PrepareDisable"));
        process.terminate();
        QVERIFY(process.waitForFinished());
        // Only Config1 may initiate a disable, but the method must be reachable.
        QDBusReply<bool> reply(result);
        QVERIFY2(reply.isValid(), qPrintable(reply.error().message()));
        QVERIFY(!reply.value());
    }

    void mediaViews()
    {
        const auto folder = home.filePath("Pictures/Portfolio");
        QVERIFY(home.mkpath(folder));
        QImage photo(320, 200, QImage::Format_RGB32);
        for (int y = 0; y < photo.height(); ++y)
            for (int x = 0; x < photo.width(); ++x)
                photo.setPixelColor(x, y, QColor(28 + x / 4, 80 + y / 2, 176 + x / 5));
        QVERIFY(photo.save(folder + "/Ocean.png"));
        QVERIFY(write(folder + "/Readme.txt", "Photo notes"));
        files.navigate(folder);
        QTRY_VERIFY(!files.busy() && files.path() == folder && files.count() == 2);
        click("file-0");
        QTest::keyClick(window, Qt::Key_4, Qt::ControlModifier);
        QTRY_VERIFY(item("galleryPanel"));
        QTest::qWait(650);
        capture("gallery");
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier);
        QTRY_VERIFY(item("inspectorPanel"));
        click("file-1");
        QCOMPARE(files.previewText(1), "Photo notes");
        capture("inspector");
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(item("closePreview"));
        capture("preview");
        click("closePreview");
        QTRY_VERIFY(!item("closePreview"));
        QTest::keyClick(window, Qt::Key_3, Qt::ControlModifier);
        QTest::qWait(150);
        capture("columns");
        QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_I, Qt::ControlModifier);
    }

    void libraryViews()
    {
        const auto folder = home.filePath("Documents/Harbor study");
        files.navigate(folder);
        QTRY_VERIFY(files.valid() && !files.busy() && files.path() == folder);
        click("file-0");
        QTest::keyClick(window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(item("libraryQuery"));
        QTest::keyClick(window, Qt::Key_T);
        QTest::keyClick(window, Qt::Key_I);
        QTest::keyClick(window, Qt::Key_D);
        QTRY_VERIFY(library.results().size() == 1 && item("result-0"));
        capture("library");
        click("result-0");
        QTRY_VERIFY(!item("closeLibrary") && !files.busy());
        QCOMPARE(files.path(), folder);
    }

    void zipWorkflow()
    {
        const auto folder = home.filePath("Desktop/Archive");
        QVERIFY(home.mkpath(folder));
        QVERIFY(write(folder + "/Notes.txt", "Notes"));
        files.navigate(folder);
        QTRY_VERIFY(files.valid() && !files.busy() && files.path() == folder && files.count() == 1);
        click("file-0");
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        click("archiveCommit");
        QTRY_VERIFY(!files.busy() && files.count() == 2 && !item("archiveCancel"));
        const int row = files.entry(0).value("fileName").toString().endsWith(".zip") ? 0 : 1;
        click(QString("file-%1").arg(row), Qt::RightButton);
        click("menuBrowseZip");
        QTRY_VERIFY(item("archiveEntry-0"));
        capture("archive");
        click("archiveCancel");
    }

    void cancelDriveStartup()
    {
        std::atomic_bool dispatched = false;
        DriveClient client(this, [&](const QString &, const QVariantMap &, const QVariantMap &, const std::atomic_bool &stop) {
            for (int n = 0; n < 100 && !stop; ++n)
                QThread::msleep(2);
            if (!stop)
                dispatched = true;
            return QVariantMap{{"ok", true}};
        });
        client.setEnabled(true);
        client.refresh();
        QVERIFY(client.busy());
        client.cancel();
        QTRY_VERIFY(!client.busy());
        QVERIFY(!dispatched);
        QVERIFY(!client.error().isEmpty());
    }

    void onlineDrive()
    {
        auto *dialog = window->findChild<QObject *>("driveDialog");
        QVERIFY(dialog);
        const auto original = dialog->property("client");
        DriveClient client(this, [](const QString &, const QVariantMap &, const QVariantMap &request, const std::atomic_bool &) {
            const auto op = request.value("operation").toString();
            QVariantList entries;
            if (op == "authorized")
                entries.append(QVariantMap{{"name", "Studio"}, {"provider", "nextcloud"}, {"adapter", "webdav"}});
            else if (op == "list" && request.value("path") == "/Photos")
                return QVariantMap{{"ok", false}, {"error", "Folder removed"}};
            else if (op == "list")
                entries = {QVariantMap{{"name", "Photos"}, {"folder", true}, {"path", "/Photos"}},
                           QVariantMap{{"name", "Itinerary.pdf"}, {"folder", false}, {"path", "/Itinerary.pdf"}, {"size", 242721}}};
            return QVariantMap{{"ok", true}, {"items", entries}};
        });
        client.setEnabled(true);
        QVERIFY(dialog->setProperty("client", QVariant::fromValue(&client)));
        QTest::keyClick(window, Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier);
        click("driveEntry-0");
        QTRY_VERIFY(!client.busy() && item("driveEntry-1"));
        click("driveEntry-1");
        capture("online");
        QVERIFY(item("driveCreate"));
        QCOMPARE(dialog->property("title").toString(), QStringLiteral("Studio  ·  Nextcloud"));
        const auto *folder = item("driveEntry-0");
        QVERIFY(folder);
        const auto center = folder->mapToScene(folder->boundingRect().center()).toPoint();
        QTest::mouseDClick(window, Qt::LeftButton, {}, center);
        QTRY_COMPARE(client.error(), QStringLiteral("Folder removed"));
        QVERIFY(!item("driveCreate"));
        click("driveRefresh");
        QTRY_VERIFY(!client.busy() && item("driveEntry-1") && item("driveCreate"));
        click("driveEntry-1");
        click("driveOpen");
        QTRY_VERIFY(item("driveName"));
        QCOMPARE(item("driveName")->property("text").toString(), "Itinerary.pdf");
        click("driveClose");
        client.setEnabled(false);
        QTRY_VERIFY(!item("driveEntry-0"));
        click("driveClose");
        QVERIFY(dialog->setProperty("client", original));
    }

    void offlineConflicts()
    {
        auto *dialog = window->findChild<QObject *>("driveDialog");
        QVERIFY(dialog);
        const auto original = dialog->property("client");
        struct State {
            std::atomic_int reviews{0}, submitted{0};
            std::atomic_bool waiting{false};
        };
        const auto state = std::make_shared<State>();
        DriveClient client(this, [state](const QString &, const QVariantMap &, const QVariantMap &request,
                                         const std::atomic_bool &stop) -> QVariantMap {
            const auto op = request.value("operation").toString();
            const auto answer = [](const QVariantMap &entry) {
                return QVariantMap{{"ok", true}, {"items", QVariantList{entry}}};
            };
            if (op == "authorized")
                return answer({{"name", "Studio"}, {"provider", "nextcloud"}, {"adapter", "webdav"}});
            if (op == "list")
                return answer({{"path", "/Photos"}, {"name", "Photos"}, {"folder", true}});
            const QVariantMap pin{{"path", "/Photos"}, {"local", "/Pictures/Photos"}, {"folder", true},
                                  {"status", "conflict"}};
            if (op == "offline")
                return answer(pin);
            if (request.value("path") != "/Photos")
                return {{"ok", false}, {"error", "Wrong selection"}};
            if (op == "review") {
                const auto n = ++state->reviews;
                QVariantList conflicts{QVariantMap{{"path", "/Photos/Map.png"}, {"kind", "missingServer"},
                                                    {"localSize", 512}}};
                if (n < 4)
                    conflicts.append(QVariantMap{{"path", "/Photos/Pier.jpg"}, {"kind", "edited"},
                        {"localModified", "2026-10-05T15:23:35Z"}, {"serverModified", "2026-10-06T11:47:22Z"},
                        {"localSize", 16384}, {"serverSize", 18852}, {"token", QString::number(n)}});
                auto result = answer(pin);
                result["conflicts"] = conflicts;
                return result;
            }
            if (op == "resolve") {
                const auto n = ++state->submitted;
                const QStringList choices{"local", "server", "both"};
                if (request.value("entry") != "/Photos/Pier.jpg" || request.value("token") != QString::number(n)
                    || request.value("choice") != choices.value(n - 1))
                    return {{"ok", false}, {"error", "Wrong decision"}};
                if (n == 1)
                    return {{"ok", false}, {"error", "The file changed."}};
                if (n == 2) {
                    state->waiting = true;
                    for (int i = 0; !stop && i < 300; ++i)
                        QThread::msleep(10);
                }
                return answer(pin);
            }
            return {{"ok", false}, {"error", "Unexpected request"}};
        });
        client.setEnabled(true);
        QVERIFY(dialog->setProperty("client", QVariant::fromValue(&client)));
        QTest::keyClick(window, Qt::Key_D, Qt::ControlModifier | Qt::ShiftModifier);
        click("driveEntry-0");
        click("driveOffline");
        click("offlineReview");
        QTRY_VERIFY(item("offlineMissing"));
        QVERIFY(!item("offlineChoose-both"));
        QCOMPARE(item("offlineServerVersion")->property("text").toString(), "Missing");
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_VERIFY(item("offlineChoose-both"));
        QCOMPARE(item("offlineConflictPath")->property("text").toString(), "/Photos/Pier.jpg");
        capture("offline-conflicts");
        auto *list = item("offlineConflictList");
        QVERIFY(list);
        click("offlineChoose-local");
        QTRY_VERIFY(item("offlineResolution"));
        QVERIFY(!item("offlineConflictList"));
        click("offlineClose");
        QTRY_VERIFY(!item("offlineConfirm"));
        QCOMPARE(state->submitted.load(), 0);
        click("offlineChoose-local");
        QTRY_VERIFY(item("offlineResolution"));
        QVERIFY(list->setProperty("currentIndex", 0));
        QCOMPARE(item("offlineConflictPath")->property("text").toString(), "/Photos/Pier.jpg");
        click("offlineConfirm");
        QTRY_COMPARE(client.error(), "The file changed.");
        QVERIFY(!item("offlineChoose-local"));
        click("offlineReview");
        click("offlineConflict-1");
        click("offlineChoose-server");
        click("offlineConfirm");
        QTRY_VERIFY(state->waiting);
        click("offlineClose");
        QTRY_VERIFY(!client.busy() && !client.error().isEmpty());
        QVERIFY(!item("offlineConfirm"));
        click("offlineReview");
        click("offlineConflict-1");
        click("offlineChoose-both");
        click("offlineConfirm");
        QTRY_VERIFY(!client.busy() && item("offlineMissing"));
        QCOMPARE(state->reviews.load(), 4);
        QCOMPARE(state->submitted.load(), 3);
        QVERIFY(!item("offlineConflict-1"));
        click("offlineClose");
        click("offlineClose");
        click("driveClose");
        QVERIFY(dialog->setProperty("client", original));
    }

    void folderRouting()
    {
        FolderRequests service;
        QSignalSpy requested(&service, &FolderRequests::requested);
        const QStringList documents{"file:///tmp/Notes%20for%20today", "file:///tmp/Project"};
        service.ShowItems(documents, {});
        QCOMPARE(requested.size(), 0);
        service.setEnabled(true);
        service.ShowItems(documents, {});
        QCOMPARE(requested.size(), 1);
        QCOMPARE(requested[0][0].toString(), "/tmp");
        QCOMPARE(requested[0][1].toStringList(), QStringList({"Notes for today", "Project"}));
        service.ShowFolders({"file://foreign/tmp"}, {});
        service.ShowItemProperties({"https://example.org"}, {});
        service.ShowItems({"file:///tmp/a%00z"}, {});
        QCOMPARE(requested.size(), 1);
    }

    void productionWindow()
    {
        window->hide();
        engine.load(QUrl::fromLocalFile(FILES_MAIN));
        QCOMPARE(engine.rootObjects().size(), 2);
        auto *app = qobject_cast<QQuickWindow *>(engine.rootObjects().last());
        QVERIFY(app);
        QVERIFY(QTest::qWaitForWindowExposed(app));
        QTRY_VERIFY(visibleItem(app->contentItem(), "fileItems"));
        auto *workspace = visibleItem(app->contentItem(), "workspace");
        QVERIFY(workspace);
        auto *primary = visibleItem(app->contentItem(), "leftPane");
        QVERIFY(primary);
        auto *first = qobject_cast<FileModel *>(primary->property("files").value<QObject *>());
        QVERIFY(first);
        QTRY_VERIFY(!first->busy() && first->valid());
        QTRY_VERIFY(workspace->property("keys").toBool());
        app->requestActivate();
        QTest::keyClick(app, Qt::Key_T, Qt::ControlModifier);
        QTRY_COMPARE(workspace->property("count").toInt(), 2);
        QTRY_COMPARE(workspace->property("current").toInt(), 1);
        QTest::keyClick(app, Qt::Key_F3);
        QTRY_VERIFY(visibleItem(app->contentItem(), "rightPane"));
        auto *secondary = visibleItem(app->contentItem(), "rightPane");
        auto *second = qobject_cast<FileModel *>(secondary->property("files").value<QObject *>());
        QVERIFY(second && second != first);
        second->navigate(home.filePath("Documents/Harbor study"));
        QTRY_COMPARE(second->path(), home.filePath("Documents/Harbor study"));
        QCOMPARE(first->path(), home.path());
        const auto brief = second->rowsNamed({"Project brief.txt"});
        QCOMPARE(brief.size(), 1);
        QVERIFY(secondary->property("activePane").toBool());
        second->openWith(brief.first().toInt());
        QTRY_VERIFY_WITH_TIMEOUT(visibleItem(app->contentItem(), "handler-0"), 1500);
        QVERIFY(!visibleItem(window->contentItem(), "handler-0"));
        if (const auto dir = qEnvironmentVariable("FILES_TEST_CAPTURES"); !dir.isEmpty()) {
            QTest::qWait(200);
            QVERIFY(app->grabWindow().save(QDir(dir).filePath("open-with-split.png")));
        }
        QTest::keyClick(app, Qt::Key_Escape);
        QTRY_VERIFY(!visibleItem(app->contentItem(), "handler-0"));
        QTest::qWait(90);
        if (const auto dir = qEnvironmentVariable("FILES_TEST_CAPTURES"); !dir.isEmpty())
            QVERIFY(app->grabWindow().save(QDir(dir).filePath("fluid-workspace.png")));
        QTest::keyClick(app, Qt::Key_F3);
        QTRY_VERIFY(!visibleItem(app->contentItem(), "rightPane"));
        QTest::keyClick(app, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(workspace->property("count").toInt(), 1);
        QVERIFY(app->close());
    }

    void delayedViewerDoesNotBlockFiles()
    {
        auto viewer = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "viewer");
        const auto closeBus = qScopeGuard([] { QDBusConnection::disconnectFromBus("viewer"); });
        SlowViewer receiver;
        QVERIFY(viewer.registerVirtualObject("/org/example/Slow", &receiver));
        QVERIFY(viewer.registerService("org.example.Slow"));
        const auto folder = home.filePath("Delayed");
        QVERIFY(QDir().mkpath(folder));
        for (const auto *name : {"A #1.png", "B.png", "C.png"})
            QVERIFY(write(folder + "/" + name, "\x89PNG\r\n\x1a\n"));

        window->hide();
        const auto before = engine.rootObjects().size();
        const auto checkReleased = qScopeGuard([&] { QCOMPARE(engine.rootObjects().size(), before); });
        engine.load(QUrl::fromLocalFile(FILES_MAIN));
        QCOMPARE(engine.rootObjects().size(), before + 1);
        auto *app = qobject_cast<QQuickWindow *>(engine.rootObjects().last());
        const auto releaseWindow = qScopeGuard([app] { delete app; });
        QVERIFY(app && QTest::qWaitForWindowExposed(app));
        auto *pane = visibleItem(app->contentItem(), "leftPane");
        QVERIFY(pane);
        auto *model = qobject_cast<FileModel *>(pane->property("files").value<QObject *>());
        auto *handler = qobject_cast<DocumentOpener *>(pane->property("opener").value<QObject *>());
        QVERIFY(model && handler);
        QTRY_VERIFY(model->valid() && !model->busy());
        model->navigate(folder);
        QTRY_VERIFY(model->path() == folder && !model->busy());
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        QSignalSpy finished(handler, &DocumentOpener::launchFinished);
        int count = 0;
        for (const auto *name : {"A #1.png", "B.png", "C.png"}) {
            const auto rows = model->rowsNamed({name});
            QCOMPARE(rows.size(), 1);
            model->activate(rows.constFirst().toInt());
            ++count;
            QTRY_COMPARE_WITH_TIMEOUT(receiver.requests.size(), count, 2000);
            const auto urls = receiver.requests.last().arguments().constFirst().toStringList();
            QCOMPARE(urls.size(), 1);
            QCOMPARE(QUrl(urls.constFirst()).toLocalFile(), folder + "/" + name);
            QTRY_VERIFY_WITH_TIMEOUT(pane->property("ready").toBool() && !opener.busy(), 1000);
        }
        QCOMPARE(finished.size(), 0);
        // A slow viewer must not delay closing the real main window. Finish
        // out of order and never retry a call whose answer was lost.
        QVERIFY(app->close());
        QVERIFY(!app->isVisible());
        QVERIFY(viewer.send(receiver.requests[1].createReply()));
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(opened.first().first().toString(), folder + "/B.png");
        QVERIFY(viewer.send(receiver.requests[0].createErrorReply(QDBusError::TimedOut, "Late response")));
        QTRY_COMPARE(finished.size(), 2);
        QVERIFY(finished.last().first().toBool());
        QVERIFY(handler->error().isEmpty());
        QVERIFY(viewer.send(receiver.requests[2].createErrorReply(QDBusError::Failed, "Rejected")));
        QTRY_COMPARE(finished.size(), 3);
        QVERIFY(!finished.last().first().toBool());
        QVERIFY(handler->error().contains("C.png"));
        QVERIFY(!handler->error().contains(folder));
        QCOMPARE(receiver.requests.size(), 3);
        QCOMPARE(opened.size(), 1);
    }

    void splitWorkspace()
    {
        window->hide();
        const auto from = home.filePath("Workspace/From");
        const auto to = home.filePath("Workspace/To");
        QVERIFY(home.mkpath(from));
        QVERIFY(home.mkpath(to));
        QVERIFY(write(from + "/Copy.txt", "Copy"));
        QVERIFY(write(from + "/Move.txt", "Move"));

        FilePreferences preferences, settings;
        files.setPreferences(&preferences);
        SharePins pins;
        FileSession session;
        QVERIFY(preferences.apply({{"startup", "folder"}, {"startupFolder", from},
                                   {"split", true}, {"splitOrientation", "horizontal"}}));
        QQmlApplicationEngine windows;
        MediaPreview::install(&windows);
        windows.addImportPath(FILES_QML_PATH);
        auto open = [&](const QString &initial = {}) -> QQuickWindow * {
            const int before = windows.rootObjects().size();
            windows.setInitialProperties({{"files", QVariant::fromValue(&files)}, {"opener", QVariant::fromValue(&opener)},
                {"actions", QVariant::fromValue(&actions)}, {"details", QVariant::fromValue(&details)},
                {"library", QVariant::fromValue(&library)}, {"recovery", QVariant::fromValue(&recovery)},
                {"transfers", QVariant::fromValue(&transfers)}, {"preferences", QVariant::fromValue(&preferences)},
                {"session", QVariant::fromValue(&session)}, {"pins", QVariant::fromValue(&pins)}, {"initialFolder", initial}});
            windows.load(QUrl::fromLocalFile(FILES_MAIN));
            return before < windows.rootObjects().size() ? qobject_cast<QQuickWindow *>(windows.rootObjects().last()) : nullptr;
        };
        auto *app = open();
        QVERIFY(app && QTest::qWaitForWindowExposed(app));
        app->requestActivate();
        auto pane = [&](const QString &name) { return visibleItem(app->contentItem(), name); };
        auto model = [&](const QString &name) -> FileModel * {
            auto *page = pane(name);
            return page ? qobject_cast<FileModel *>(page->property("files").value<QObject *>()) : nullptr;
        };
        auto *space = pane("workspace");
        QVERIFY(space);
        QTRY_VERIFY(model("leftPane") && model("rightPane"));
        auto *left = model("leftPane");
        auto *right = model("rightPane");
        QTRY_VERIFY(left->path() == from && right->path() == from && !left->busy() && !right->busy());
        QTRY_VERIFY(pane("leftPane")->property("activePane").toBool());
        QTest::keyClick(app, Qt::Key_Slash);
        QTRY_VERIFY(pane("folderFilter") && pane("folderFilter")->hasActiveFocus());
        QTest::keyClick(app, Qt::Key_M);
        QTRY_COMPARE(left->count(), 1);
        QCOMPARE(left->entry(0)["fileName"], "Move.txt");
        QCOMPARE(right->count(), 2);
        QTest::keyClick(app, Qt::Key_Return);
        QTRY_VERIFY(!pane("folderFilter")->hasActiveFocus());
        QVERIFY(!pane("leftPane")->property("canTransfer").toBool());
        QTest::keyClick(app, Qt::Key_Escape);
        QTRY_COMPARE(left->count(), 2);
        QTRY_VERIFY(!pane("folderFilter"));
        QTest::keyClick(app, Qt::Key_F3, Qt::ControlModifier);
        QTRY_VERIFY(pane("rightPane")->property("activePane").toBool());
        right->navigate(to);
        QTRY_VERIFY(right->path() == to && !right->busy());
        QTest::keyClick(app, Qt::Key_F3, Qt::ControlModifier);
        QTRY_VERIFY(pane("leftPane")->property("activePane").toBool());

        auto select = [&](const QString &name) {
            QTRY_VERIFY(visibleItem(pane("leftPane"), name));
            auto *row = visibleItem(pane("leftPane"), name);
            QTest::mouseClick(app, Qt::LeftButton, {}, row->mapToScene(row->boundingRect().center()).toPoint());
            QTRY_VERIFY(pane("leftPane")->property("canTransfer").toBool());
        };
        select("file-0");
        QTest::keyClick(app, Qt::Key_F5, Qt::ShiftModifier);
        QTRY_VERIFY(home.exists(to + "/Copy.txt") && !transfers.busy() && !left->busy() && !right->busy());
        QVERIFY(home.exists(from + "/Copy.txt"));
        select("file-1");
        QTest::keyClick(app, Qt::Key_F6, Qt::ShiftModifier);
        QTRY_VERIFY(home.exists(to + "/Move.txt") && !transfers.busy() && !left->busy() && !right->busy());
        QVERIFY(!home.exists(from + "/Move.txt"));

        QTest::keyClick(app, Qt::Key_T, Qt::ControlModifier);
        QTRY_COMPARE(space->property("count").toInt(), 2);
        QTRY_VERIFY(model("rightPane") && model("rightPane") != right);
        QTest::keyClick(app, Qt::Key_F3, Qt::ControlModifier);
        QTRY_VERIFY(pane("rightPane")->property("activePane").toBool());
        model("rightPane")->navigate(home.path());
        QTRY_COMPARE(model("rightPane")->path(), home.path());
        QTest::keyClick(app, Qt::Key_W, Qt::ControlModifier);
        QTRY_COMPARE(space->property("count").toInt(), 1);
        QTRY_COMPARE(model("rightPane"), right);
        QTest::keyClick(app, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_COMPARE(space->property("count").toInt(), 2);
        QTRY_VERIFY(model("rightPane") && model("rightPane")->path() == home.path());
        QTRY_VERIFY(pane("rightPane")->property("activePane").toBool());

        QVERIFY(preferences.apply({{"startup", "restore"}, {"split", false}}));
        QVERIFY(app->close());
        QCOMPARE(session.startup(preferences.values()).value("tabs").toList().size(), 2);
        app = open();
        QVERIFY(app && QTest::qWaitForWindowExposed(app));
        QTRY_VERIFY(pane("workspace") && pane("workspace")->property("current").toInt() == 1);
        QTRY_VERIFY(model("rightPane") && model("rightPane")->path() == home.path());
        QTRY_VERIFY(pane("rightPane")->property("activePane").toBool());
        QVERIFY(app->close());

        QVariantList full;
        for (int n = 0; n < 48; ++n)
            full.append(QVariantMap{{"location", from}, {"other", to}, {"secondary", n % 2 != 0}});
        QVERIFY(session.save(preferences.values(), full, 47));
        app = open();
        QVERIFY(app && QTest::qWaitForWindowExposed(app));
        QTRY_VERIFY(pane("workspace") && pane("workspace")->property("current").toInt() == 47);
        QTRY_VERIFY(model("rightPane") && model("rightPane")->path() == to);
        QTRY_VERIFY(pane("rightPane")->property("activePane").toBool());
        QVariant accepted;
        QVERIFY(QMetaObject::invokeMethod(app, "reveal", Q_RETURN_ARG(QVariant, accepted),
            Q_ARG(QVariant, home.path()), Q_ARG(QVariant, QStringList{}), Q_ARG(QVariant, false)));
        QVERIFY(!accepted.toBool());
        QCOMPARE(pane("workspace")->property("count").toInt(), 48);
        QVERIFY(app->close());
        const auto restored = session.startup(preferences.values());
        QCOMPARE(restored["tabs"].toList(), full);
        QCOMPARE(restored["current"].toInt(), 47);

        app = open(to);
        QVERIFY(app && QTest::qWaitForWindowExposed(app));
        QTRY_VERIFY(model("leftPane") && model("leftPane")->path() == to);
        QCOMPARE(pane("workspace")->property("count").toInt(), 1);
        QVERIFY(!model("rightPane"));
        app->requestActivate();
        app->resize(1240, 760);
        QVERIFY(settings.apply({{"view", "list"}, {"remember", true}, {"type", true},
                                {"permissions", true}, {"owner", true}, {"images", false}}));
        QVERIFY(pins.pin("smb://harbor.local/photos", "Studio photos"));
        QTRY_VERIFY(pane("pin-smb://harbor.local/photos"));
        QTRY_VERIFY(!model("leftPane")->busy() && pane("browser")->property("showOwner").toBool()
                    && pane("browser")->property("showPermissions").toBool());
        QTRY_VERIFY(!model("leftPane")->entry(0)["ownerName"].toString().isEmpty());
        QTest::keyClick(app, Qt::Key_Equal, Qt::ControlModifier);
        QTRY_COMPARE(preferences.forFolder(to)["zoom"], 125);
        QCOMPARE(preferences.values()["zoom"], 100);
        QTest::keyClick(app, Qt::Key_2, Qt::ControlModifier);
        QTRY_COMPARE(preferences.forFolder(to)["view"], "grid");
        QTest::keyClick(app, Qt::Key_1, Qt::ControlModifier);
        QTRY_COMPARE(preferences.forFolder(to)["view"], "list");
        const auto captureApp = [&](const QString &name) {
            QTest::qWait(150);
            if (const auto dir = qEnvironmentVariable("FILES_TEST_CAPTURES"); !dir.isEmpty())
                QVERIFY(app->grabWindow().save(QDir(dir).filePath(name + ".png")));
        };
        model("leftPane")->navigate(home.filePath("Documents/Harbor study"));
        QTRY_COMPARE(model("leftPane")->path(), home.filePath("Documents/Harbor study"));
        QTRY_COMPARE(pane("leftPane")->property("zoom").toInt(), 100);
        QTest::keyClick(app, Qt::Key_Slash);
        QTRY_VERIFY(pane("folderFilter") && pane("folderFilter")->hasActiveFocus());
        QTest::keyClick(app, Qt::Key_T);
        captureApp("files-filter");
        QTest::keyClick(app, Qt::Key_Escape);
        QTRY_VERIFY(!pane("folderFilter"));
        auto *button = pane("viewOptionsButton");
        QVERIFY(button);
        QTest::mouseClick(app, Qt::LeftButton, {}, button->mapToScene(button->boundingRect().center()).toPoint());
        QTRY_VERIFY(pane("resetThisFolder"));
        captureApp("files-options");
        QTest::keyClick(app, Qt::Key_Escape);
        QTRY_VERIFY(!pane("resetThisFolder"));
        QVERIFY(settings.apply({{"splitOrientation", "vertical"}}));
        QTest::keyClick(app, Qt::Key_F3);
        QTRY_VERIFY(model("rightPane") && model("rightPane")->valid());
        QTRY_VERIFY(pane("rightPane")->mapToScene(QPointF()).y() > 200);
        model("rightPane")->navigate(home.path());
        QTRY_COMPARE(model("rightPane")->path(), home.path());
        captureApp("files-stacked");
        preferences.clearFolders();
        preferences.reset();
        QVERIFY(app->close());
        files.setPreferences(nullptr);
        QVERIFY(session.startup({{"startup", "restore"}}).isEmpty());
    }
};

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArrayView(argv[1]) == "--run-worker") {
        QCoreApplication worker(argc, argv);
        return runTransferWorker();
    }
    QTemporaryDir temp;
    if (!temp.isValid() || !QDir(temp.path()).mkdir("home"))
        return 1;
    const auto path = temp.path().toUtf8();
    qputenv("HOME", path + "/home");
    qputenv("XDG_DATA_HOME", path + "/data");
    qputenv("XDG_DATA_DIRS", path + "/system");
    qputenv("XDG_CONFIG_HOME", path + "/config");
    qputenv("XDG_CONFIG_DIRS", path + "/config");
    qputenv("XDG_CACHE_HOME", path + "/cache");
    qputenv("XDG_STATE_HOME", path + "/state");
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    FilesViewTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "files_view_test.moc"
