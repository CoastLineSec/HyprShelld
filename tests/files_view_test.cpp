#include "files/document_opener.h"
#include "files/file_model.h"

#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace HyprShelld;

namespace {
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
    DocumentOpener opener;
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
        QVERIFY(QDir().mkpath(qEnvironmentVariable("XDG_CONFIG_HOME")));
        const auto mimeRoot = qEnvironmentVariable("XDG_DATA_DIRS");
        QVERIFY(QDir().mkpath(mimeRoot));
        QVERIFY(QFile::link("/usr/share/mime", mimeRoot + "/mime"));
        QVERIFY(write(data.filePath("applications/test.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Test Reader\nExec=/bin/true %f\nMimeType=text/plain;\n"));
        QVERIFY(write(qEnvironmentVariable("XDG_CONFIG_HOME") + "/mimeapps.list",
                      "[Default Applications]\ntext/plain=test.desktop;\n"));
        files.setEnabled(true);
        opener.setEnabled(true);
        engine.addImportPath(FILES_QML_PATH);
        engine.setInitialProperties({{"files", QVariant::fromValue(&files)}, {"opener", QVariant::fromValue(&opener)}});
        engine.load(QUrl::fromLocalFile(FILES_WINDOW_FIXTURE));
        QVERIFY(!engine.rootObjects().isEmpty());
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTRY_COMPARE(files.path(), home.path());
        QTRY_VERIFY(files.valid());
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

    void productionWindow()
    {
        window->hide();
        engine.load(QUrl::fromLocalFile(FILES_MAIN));
        QCOMPARE(engine.rootObjects().size(), 2);
        auto *app = qobject_cast<QQuickWindow *>(engine.rootObjects().last());
        QVERIFY(app);
        QVERIFY(QTest::qWaitForWindowExposed(app));
        QTRY_VERIFY(visibleItem(app->contentItem(), "fileItems"));
        QVERIFY(app->close());
    }
};

int main(int argc, char **argv)
{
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
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle("Basic");
    FilesViewTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "files_view_test.moc"
