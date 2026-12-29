#include "document_scope_fixture.h"
#include "files/document_opener.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/stat.h>

using HyprShelld::DocumentOpener;
namespace {
constexpr auto first = "org.example.Reader.desktop";
constexpr auto second = "org.example.Editor.desktop";
constexpr auto defaults = "[Default Applications]\ntext/plain=org.example.Reader.desktop;\n"
                          "image/png=org.example.Cold.desktop;\napplication/pdf=org.example.Missing.desktop;\n"
                          "image/gif=viewer.desktop;\n";

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(data) == data.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
} // namespace

class DocumentOpenerTest : public QObject {
    Q_OBJECT
    QProcess bus;
    const QString data = qEnvironmentVariable("XDG_DATA_HOME");
    const QString settings = qEnvironmentVariable("XDG_CONFIG_HOME") + "/mimeapps.list";
    const QString runner = data + "/scope";
    const QString marker = data + "/opened";
    const QString path = data + "/Notes 'é' \"draft\" $HOME #1 %; &.txt";

private slots:
    void initTestCase()
    {
        // Share only the MIME database. Every discoverable app is a private test fixture.
        const auto system = qEnvironmentVariable("XDG_DATA_DIRS");
        QVERIFY(QDir().mkpath(system));
        QVERIFY(QFile::link("/usr/share/mime", system + "/mime"));
        const auto dir = data + "/applications/";
        QVERIFY(QDir().mkpath(dir));
        QVERIFY(QDir().mkpath(qEnvironmentVariable("XDG_CONFIG_HOME")));
        QVERIFY(writeFile(settings, defaults));
        const auto services = data + "/services";
        QVERIFY(QDir().mkpath(services));
        QVERIFY(writeFile(services + "/org.example.Cold.service",
            "[D-BUS Service]\nName=org.example.Cold\nExec=/usr/bin/python3 "
            + data.toUtf8() + "/viewer.py\n"));
        QVERIFY(writeFile(data + "/viewer.py", R"PY(
from gi.repository import Gio
from pathlib import Path
import os, time
time.sleep(0.25)
app = Gio.Application(application_id="org.example.Cold", flags=Gio.ApplicationFlags.HANDLES_OPEN)
def opened(app, files, count, hint):
    if files[0].get_basename() == "exit.png":
        os._exit(1)
    if files[0].get_basename() == "timeout.png":
        time.sleep(32)
        return
    if files[0].get_basename() == "gone.png":
        time.sleep(0.35)
        Path(os.environ["XDG_DATA_HOME"], "exiting").touch()
        os._exit(1)
    if files[0].get_basename() == "closed.png":
        time.sleep(0.35)
        return
    with Path(os.environ["XDG_DATA_HOME"], "received").open("a") as record:
        record.write(files[0].get_path())
app.connect("open", opened)
app.run(["viewer", "--gapplication-service"])
)PY"));
        const auto config = data + "/bus.conf";
        QVERIFY(writeFile(config,
            "<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>"
            "<servicedir>" + services.toHtmlEscaped().toUtf8() + "</servicedir>"
            "<policy context='default'><allow send_destination='*'/><allow receive_sender='*'/>"
            "<allow own='*'/></policy></busconfig>"));
        bus.start("dbus-daemon", {"--nofork", "--print-address=1", "--config-file=" + config});
        QVERIFY(bus.waitForReadyRead(4000));
        const auto address = bus.readLine().trimmed();
        QVERIFY(address.startsWith("unix:"));
        qputenv("DBUS_SESSION_BUS_ADDRESS", address);
        for (const auto &id : {"Cold", "Missing"}) {
            QVERIFY(writeFile(dir + "org.example." + id + ".desktop",
                "[Desktop Entry]\nType=Application\nName=Viewer\nDBusActivatable=true\nExec=/bin/true %f\n"));
        }
        QVERIFY(writeScopeRunner(runner));
        const auto script = data + "/record.sh";
        QVERIFY(writeFile(script, "printf '%s' \"$TEST_DOCUMENT_SCOPE\" > \"$XDG_DATA_HOME/scoped\"\n"
                          "printf '%s:%s:%s' \"$1\" \"$#\" \"$2\" > \"$XDG_DATA_HOME/opened\"\n"));
        const auto app = "[Desktop Entry]\nType=Application\nMimeType=text/plain;\nExec=/bin/sh \""
            + script.toUtf8() + "\" ";
        QVERIFY(writeFile(dir + "viewer.desktop", app + "viewer %f\nName=Viewer\nDBusActivatable=true\n"));
        QVERIFY(writeFile(dir + first, app + "reader %f\nName=Reader\n"));
        QVERIFY(writeFile(dir + second, app + "editor %f\nName=Editor\n"));
        QVERIFY(writeFile(dir + "org.example.None.desktop", app + "none\nName=No file support\n"));
        QVERIFY(writeFile(dir + "org.example.Hidden.desktop", app + "hidden %f\nName=Hidden\nNoDisplay=true\n"));
        QVERIFY(writeFile(dir + "mimeinfo.cache", "[MIME Cache]\ntext/plain=org.example.Reader.desktop;"
                           "org.example.Editor.desktop;org.example.Hidden.desktop;org.example.None.desktop;\n"));
    }

    void cleanupTestCase()
    {
        bus.terminate();
        QVERIFY(bus.waitForFinished(4000));
    }

    void coldBusActivationReceivesFirstDocument()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        const auto image = data + "/sample #1.png";
        QVERIFY(writeFile(image, "\x89PNG\r\n\x1a\n"));
        opener.open(image);
        QTRY_COMPARE(launched.count(), 1);
        QVERIFY2(launched.first().first().toBool(), qPrintable(opener.error()));
        QCOMPARE(readFile(data + "/received"), image.toUtf8());
    }

    void disconnectedViewerReportsFailure()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        const auto image = data + "/exit.png";
        QVERIFY(writeFile(image, "\x89PNG\r\n\x1a\n"));
        opener.open(image);
        QTRY_COMPARE_WITH_TIMEOUT(launched.size(), 1, 5000);
        QVERIFY(!launched.first().first().toBool());
        QVERIFY(!opener.error().isEmpty());
        QVERIFY(opened.isEmpty());
    }

    void failedOpenAfterPaneClosesIsNotRecent()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        const auto image = data + "/gone.png";
        QVERIFY(writeFile(image, "\x89PNG\r\n\x1a\n"));
        {
            QObject owner;
            auto *pane = qobject_cast<DocumentOpener *>(opener.createPane(&owner));
            QVERIFY(pane);
            pane->open(image);
            QTRY_VERIFY(!pane->busy());
        }
        QTRY_VERIFY(QFile::exists(data + "/exiting"));
        // A later successful open proves the bus processed the failure.
        const auto after = data + "/after.png";
        QVERIFY(writeFile(after, "\x89PNG\r\n\x1a\n"));
        opener.open(after);
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(opened.first().first().toString(), after);
    }

    void confirmedOpenOutlivesPane()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        const auto image = data + "/closed.png";
        QVERIFY(writeFile(image, "\x89PNG\r\n\x1a\n"));
        {
            QObject owner;
            auto *pane = qobject_cast<DocumentOpener *>(opener.createPane(&owner));
            QVERIFY(pane);
            pane->open(image);
            QTRY_VERIFY(!pane->busy());
            QVERIFY(opened.isEmpty());
        }
        QTRY_COMPARE_WITH_TIMEOUT(opened.size(), 1, 3000);
        QCOMPARE(opened.first().first().toString(), image);
    }

    void invalidActivationIdKeepsExecScoped()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        const auto gif = data + "/sample.gif";
        QVERIFY(writeFile(gif, "GIF89a"));
        opener.open(gif);
        QTRY_VERIFY(!opener.busy());
        QVERIFY2(opener.error().isEmpty(), qPrintable(opener.error()));
        QTRY_COMPARE(readFile(marker), "viewer:2:" + gif.toUtf8());
        QCOMPARE(readFile(data + "/scoped"), "1");
    }

    void failedBusActivationDoesNotRecordAnOpen()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        const auto pdf = data + "/sample.pdf";
        QVERIFY(writeFile(pdf, "%PDF-1.5"));
        opener.open(pdf);
        QTRY_COMPARE(launched.count(), 1);
        QVERIFY(!launched.first().first().toBool());
        QVERIFY(!opener.error().isEmpty());
        QCOMPARE(opened.count(), 0);
    }

    void init()
    {
        QFile::remove(marker);
        QFile::remove(data + "/scoped");
        QFile::remove(runner + ".deny");
        QVERIFY(writeFile(path, "Document\n"));
    }

    void defaultApplicationReceivesOneLiteralPath()
    {
        DocumentOpener opener(nullptr, {runner});
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        opener.open(path);
        QVERIFY(!opener.busy());
        QVERIFY(!launched.count());
        opener.setEnabled(true);
        opener.open(path);
        QVERIFY(opener.busy());
        opener.open(path);
        QTRY_COMPARE(launched.count(), 1);
        QVERIFY2(launched.first().first().toBool(), qPrintable(opener.error()));
        QVERIFY(!opener.busy());
        QTRY_COMPARE(readFile(marker), "reader:2:" + path.toUtf8());
        QCOMPARE(readFile(data + "/scoped"), "1");
    }

    void failedScopeDoesNotFallBackToFiles()
    {
        QVERIFY(writeFile(runner + ".deny", {}));
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        opener.open(path);
        QTRY_COMPARE(launched.count(), 1);
        QVERIFY(!launched.first().first().toBool());
        QVERIFY(!opener.error().isEmpty());
        QCOMPARE(opened.count(), 0);
        QVERIFY(!QFile::exists(marker));
    }

    void openWithDoesNotChangeTheDefault()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy ready(&opener, &DocumentOpener::choicesReady);
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        opener.choose(path);
        QTRY_VERIFY(!opener.busy());
        QVERIFY2(ready.count() == 1, qPrintable(opener.error()));
        const auto apps = opener.applications();
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps.first().toMap().value("id").toString(), first);
        QCOMPARE(apps.first().toMap().value("name").toString(), "Reader");
        QVERIFY(apps.first().toMap().value("isDefault").toBool());
        QCOMPARE(apps.last().toMap().value("id").toString(), second);
        QVERIFY(!apps.last().toMap().value("isDefault").toBool());
        QVERIFY(!QFile::exists(marker));

        opener.launch("org.example.Hidden.desktop");
        QCOMPARE(launched.count(), 1);
        QVERIFY(!launched.takeFirst().first().toBool());
        QVERIFY(!opener.error().isEmpty());
        QVERIFY(!QFile::exists(marker));
        opener.launch(second);
        QTRY_COMPARE(launched.count(), 1);
        QVERIFY2(launched.first().first().toBool(), qPrintable(opener.error()));
        QTRY_COMPARE(readFile(marker), "editor:2:" + path.toUtf8());
        QVERIFY(opener.applications().isEmpty());
        QCOMPARE(readFile(data + "/scoped"), "1");
        QCOMPARE(readFile(settings), defaults);
    }

    void independentPaneChoosers()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QObject owner;
        auto *firstPane = qobject_cast<DocumentOpener *>(opener.createPane(&owner));
        auto *secondPane = qobject_cast<DocumentOpener *>(opener.createPane(&owner));
        QVERIFY(firstPane && secondPane);
        firstPane->choose(path);
        secondPane->choose(path);
        QVERIFY(opener.busy());
        secondPane->cancel();
        QTRY_VERIFY(!opener.busy());
        QVERIFY(!firstPane->applications().isEmpty());
        QVERIFY(secondPane->applications().isEmpty());
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        firstPane->launch(first);
        QTRY_COMPARE(opened.count(), 1);
        QCOMPARE(opened.first().first().toString(), path);
        secondPane->choose(path);
        opener.setEnabled(false);
        QTRY_VERIFY(!opener.busy());
        QVERIFY(secondPane->applications().isEmpty());
        QVERIFY(firstPane->applications().isEmpty());
    }

    void cancelAndDisableDiscardPendingChoices()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy ready(&opener, &DocumentOpener::choicesReady);
        opener.choose(path);
        opener.cancel();
        QTRY_VERIFY(!opener.busy());
        QVERIFY(!ready.count());
        opener.choose(path);
        QTRY_COMPARE(ready.count(), 1);
        opener.setEnabled(false);
        QVERIFY(opener.applications().isEmpty());
        opener.launch(first);
        opener.setEnabled(true);
        opener.launch(second);
        QVERIFY(!opener.busy());
        QVERIFY(!opener.error().isEmpty());
        QVERIFY(!QFile::exists(marker));
    }

    void replacedTargetInvalidatesSelection()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        opener.choose(path);
        QTRY_VERIFY(!opener.busy());
        QVERIFY(!opener.applications().isEmpty());
        QVERIFY(QFile::rename(path, path + ".old"));
        QVERIFY(writeFile(path, "Replacement\n"));
        opener.launch(second);
        QTRY_VERIFY(!opener.busy());
        QVERIFY(!opener.error().isEmpty());
        QVERIFY(!QFile::exists(marker));
    }

    void scriptsOpenAsText()
    {
        const auto script = data + "/script.sh";
        QVERIFY(writeFile(script, "#!/bin/sh\nprintf 'executed' > \"$XDG_DATA_HOME/opened\"\n"));
        QCOMPARE(chmod(QFile::encodeName(script).constData(), 0700), 0);
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        opener.open(script);
        QTRY_VERIFY(!opener.busy());
        QVERIFY2(opener.error().isEmpty(), qPrintable(opener.error()));
        QTRY_COMPARE(readFile(marker), "reader:2:" + script.toUtf8());
    }

    void rejectNonDocumentsAndLaunchers()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        const auto fifo = data + "/pipe";
        const auto launcher = data + "/run.desktop";
        QCOMPARE(mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
        QVERIFY(writeFile(launcher, "[Desktop Entry]\nType=Application\nName=Do not launch\nExec=/bin/false\n"));
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        for (const auto &file : QStringList{"relative.txt", "https://example.invalid/file", path + QChar::Null,
                                            path + ".missing", data, fifo, launcher}) {
            opener.open(file);
            QTRY_COMPARE(launched.count(), 1);
            QVERIFY(!launched.takeFirst().first().toBool());
            QVERIFY(!opener.error().isEmpty());
            QVERIFY(!opener.error().contains(data));
            opener.clearError();
            QVERIFY(opener.error().isEmpty());
        }
        QVERIFY(!QFile::exists(marker));
    }

    void unansweredOpenStaysSilentAfterBothDeadlines()
    {
        DocumentOpener opener(nullptr, {runner});
        opener.setEnabled(true);
        QSignalSpy opened(&opener, &DocumentOpener::opened);
        QSignalSpy launched(&opener, &DocumentOpener::launchFinished);
        const auto image = data + "/timeout.png";
        QVERIFY(writeFile(image, "\x89PNG\r\n\x1a\n"));
        QElapsedTimer elapsed;
        elapsed.start();
        opener.open(image);
        QTRY_VERIFY_WITH_TIMEOUT(!launched.isEmpty(), 28000);
        QVERIFY(elapsed.elapsed() >= 25000);
        QVERIFY(elapsed.elapsed() < 29000);
        QVERIFY(launched.first().first().toBool());
        QTest::qWait(8000);
        QCOMPARE(launched.size(), 1);
        QVERIFY(opened.isEmpty());
        QVERIFY(opener.error().isEmpty());
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir root;
    if (!root.isValid())
        return 2;
    const auto base = root.path().toUtf8();
    qputenv("HOME", base);
    qputenv("XDG_CACHE_HOME", base + "/cache");
    qputenv("XDG_STATE_HOME", base + "/state");
    qputenv("XDG_CONFIG_HOME", base + "/config");
    qputenv("XDG_CONFIG_DIRS", base + "/system-config");
    qputenv("XDG_DATA_HOME", base + "/data");
    qputenv("XDG_DATA_DIRS", base + "/system-data");
    qputenv("XDG_CURRENT_DESKTOP", "Hyprland");
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + base + "/unused-bus");
    qputenv("GIO_USE_VFS", "local");
    QCoreApplication app(argc, argv);
    DocumentOpenerTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "document_opener_test.moc"
