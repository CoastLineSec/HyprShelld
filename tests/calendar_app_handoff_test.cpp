#include "calendar_app_handoff.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace {
constexpr auto first = "example.Calendar.desktop";
constexpr auto second = "example.Other.desktop";
constexpr auto native = "io.github.CoastLineSec.HyprShelld.Calendard.desktop";
constexpr auto selected = "2024-02-29";

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(contents) == contents.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
} // namespace

class CalendarAppHandoffTest : public QObject {
    Q_OBJECT
private:
    QString generic() const { return qEnvironmentVariable("XDG_CONFIG_HOME") + "/mimeapps.list"; }
    QString specific() const { return qEnvironmentVariable("XDG_CONFIG_HOME") + "/hyprland-mimeapps.list"; }
    QString marker() const { return qEnvironmentVariable("XDG_DATA_HOME") + "/opened"; }

    void selectApp(const QByteArray &id)
    {
        QVERIFY(writeFile(generic(), "[Default Applications]\ntext/calendar=" + id + ";\n"));
    }

    void enable(HyprShelld::CalendarAppHandoff &handoff)
    {
        handoff.setCalendardEnabled(true);
        handoff.setSelectedDay(selected);
        handoff.setActive(true);
    }

private slots:
    void initTestCase()
    {
        const auto data = qEnvironmentVariable("XDG_DATA_HOME");
        const auto dir = data + "/applications/";
        QVERIFY(QDir().mkpath(dir));
        QVERIFY(QDir().mkpath(qEnvironmentVariable("XDG_CONFIG_HOME")));
        const auto script = data + "/fixture.sh";
        QVERIFY(writeFile(script, "printf '%s' \"$#\" > \"$XDG_DATA_HOME/opened\"\n"));
        const QByteArray content = "[Desktop Entry]\nType=Application\nName=Calendar fixture\nExec=/bin/sh " +
            script.toUtf8() + " %U\nMimeType=text/calendar;\n";
        QVERIFY(writeFile(dir + first, content));
        QVERIFY(writeFile(dir + second, content));
        QVERIFY(writeFile(dir + "example.Text.desktop", "[Desktop Entry]\nType=Application\nName=Editor\nExec=/usr/bin/true\nMimeType=text/plain;\n"));
        QVERIFY(writeFile(dir + "mimeinfo.cache", "[MIME Cache]\ntext/calendar=example.Calendar.desktop;example.Other.desktop;\ntext/plain=example.Text.desktop;\n"));
    }

    void init()
    {
        QFile::remove(generic());
        QFile::remove(specific());
        QFile::remove(marker());
    }

    void installedHandlersDoNotReplaceFreshShellDefault()
    {
        HyprShelld::CalendarAppHandoff handoff;
        enable(handoff);
        QCOMPARE(handoff.route(), "calendard");
        QVERIFY(!QFile::exists(generic()));
        handoff.setCalendardEnabled(false);
        QCOMPARE(handoff.route(), "choose");
        QCOMPARE(handoff.choices().size(), 2);
    }

    void explicitNativeAndMissingSelections()
    {
        HyprShelld::CalendarAppHandoff handoff;
        enable(handoff);
        selectApp(native);
        handoff.refresh();
        QCOMPARE(handoff.route(), "calendard");
        handoff.setCalendardEnabled(false);
        QCOMPARE(handoff.route(), "choose");
        handoff.setCalendardEnabled(true);
        selectApp("example.missing.desktop");
        handoff.refresh();
        QCOMPARE(handoff.route(), "choose");
    }

    void saveChoiceAndLaunchWithoutPassingEventData()
    {
        selectApp("example.missing.desktop");
        HyprShelld::CalendarAppHandoff handoff;
        enable(handoff);
        QSignalSpy saved(&handoff, &HyprShelld::CalendarAppHandoff::choiceSaved);
        handoff.choose("example.Text.desktop");
        QVERIFY(!handoff.errorText().isEmpty());
        QVERIFY(!saved.count());
        handoff.choose(first);
        QCOMPARE(saved.count(), 1);
        QCOMPARE(handoff.route(), "external");
        QVERIFY(readFile(generic()).contains(first));

        QSignalSpy opened(&handoff, &HyprShelld::CalendarAppHandoff::opened);
        handoff.openDay("2024-02-30");
        QVERIFY(!handoff.busy());
        handoff.openDay(selected);
        QTRY_COMPARE(opened.count(), 1);
        QTRY_COMPARE(readFile(marker()), "0");
    }

    void recheckExternalDefaultBeforeLaunch()
    {
        selectApp(first);
        HyprShelld::CalendarAppHandoff handoff;
        enable(handoff);
        QCOMPARE(handoff.route(), "external");
        selectApp(second);
        handoff.openDay(selected);
        QVERIFY(!handoff.busy());
        QVERIFY(!handoff.errorText().isEmpty());
        QVERIFY(!QFile::exists(marker()));
        QSignalSpy opened(&handoff, &HyprShelld::CalendarAppHandoff::opened);
        handoff.openDay(selected);
        handoff.setSelectedDay("2024-03-01");
        QTRY_COMPARE(readFile(marker()), "0");
        QTRY_VERIFY(!handoff.findChild<QFutureWatcherBase *>());
        QVERIFY(!handoff.busy());
        QVERIFY(!opened.count());
    }

    void choiceRespectsAChangedDefault()
    {
        selectApp("example.missing.desktop");
        HyprShelld::CalendarAppHandoff handoff;
        enable(handoff);
        QCOMPARE(handoff.route(), "choose");
        selectApp(second);
        const auto current = readFile(generic());
        QSignalSpy saved(&handoff, &HyprShelld::CalendarAppHandoff::choiceSaved);
        handoff.choose(first);
        QVERIFY(!saved.count());
        QCOMPARE(handoff.route(), "external");
        QCOMPARE(readFile(generic()), current);
    }

    void repairDesktopSpecificChoicePreservesOtherPreferences()
    {
        selectApp(first);
        const auto original = readFile(generic());
        QVERIFY(writeFile(specific(),
            "# keep this comment\n[Default Applications]\ntext/calendar=missing.desktop;\ntext/html=browser.desktop;\n"));
        HyprShelld::CalendarAppHandoff handoff;
        enable(handoff);
        QCOMPARE(handoff.route(), "choose");
        QSignalSpy saved(&handoff, &HyprShelld::CalendarAppHandoff::choiceSaved);
        handoff.choose(second);
        QCOMPARE(saved.count(), 1);
        QCOMPARE(handoff.route(), "external");
        QCOMPARE(readFile(generic()), original);
        const auto updated = readFile(specific());
        QVERIFY(updated.contains("# keep this comment"));
        QVERIFY(updated.contains("text/html=browser.desktop;"));
        QVERIFY(updated.contains("text/calendar=example.Other.desktop;missing.desktop;"));
    }
};

int main(int argc, char **argv)
{
    QTemporaryDir root;
    if (!root.isValid())
        return 2;
    const auto base = root.path().toUtf8();
    qputenv("XDG_CACHE_HOME", base + "/cache");
    qputenv("XDG_STATE_HOME", base + "/state");
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + base + "/unused-bus");
    qputenv("XDG_CONFIG_HOME", base + "/config");
    qputenv("XDG_CONFIG_DIRS", base + "/system-config");
    qputenv("XDG_DATA_HOME", base + "/data");
    qputenv("XDG_DATA_DIRS", base + "/system-data");
    qputenv("XDG_CURRENT_DESKTOP", "Hyprland");
    QCoreApplication app(argc, argv);
    CalendarAppHandoffTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "calendar_app_handoff_test.moc"
