#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTest>

class SettingsSmokeTest final : public QObject {
    Q_OBJECT

private slots:
    void startsWithoutConfigService();
    void startsAtValidatedRouteWithoutConfigService_data();
    void startsAtValidatedRouteWithoutConfigService();
    void rejectsInvalidRouteBeforeQmlLoad_data();
    void rejectsInvalidRouteBeforeQmlLoad();
};

namespace {

[[nodiscard]] QProcessEnvironment isolatedEnvironment(const QString &root)
{
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    environment.insert(QStringLiteral("QT_FATAL_WARNINGS"), QStringLiteral("1"));
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"), root + QStringLiteral("/config"));
    environment.insert(QStringLiteral("XDG_STATE_HOME"), root + QStringLiteral("/state"));
    environment.remove(QStringLiteral("QML_IMPORT_PATH"));
    environment.remove(QStringLiteral("QML2_IMPORT_PATH"));
    environment.remove(QStringLiteral("LD_LIBRARY_PATH"));
    environment.remove(QStringLiteral("QT_PLUGIN_PATH"));
    environment.remove(QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH"));
    return environment;
}

} // namespace

void SettingsSmokeTest::startsWithoutConfigService()
{
    const auto executable = qEnvironmentVariable("HYPRSHELLD_SETTINGS_EXECUTABLE");
    QVERIFY2(!executable.isEmpty(), "HYPRSHELLD_SETTINGS_EXECUTABLE is not set");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setProcessEnvironment(isolatedEnvironment(directory.path()));
    process.start(executable);

    QVERIFY2(process.waitForStarted(), qPrintable(process.errorString()));
    QTest::qWait(750);

    const auto output = process.readAll();
    QCOMPARE(process.state(), QProcess::Running);
    QVERIFY2(!output.contains("QQmlApplicationEngine failed"), output.constData());
    QVERIFY2(!output.contains("module \"HyprShelld"), output.constData());

    process.terminate();
    if (!process.waitForFinished(3000)) {
        process.kill();
        QVERIFY(process.waitForFinished(3000));
    }
}

void SettingsSmokeTest::startsAtValidatedRouteWithoutConfigService_data()
{
    QTest::addColumn<QString>("route");
    QTest::addColumn<QString>("anchor");
    QTest::newRow("search-files") << QString("settings.searchd.files-and-folders") << QString("files-and-folders");
    QTest::newRow("night-light") << QString("settings.appearance.night-light") << QString("night-light");
    QTest::newRow("colors") << QString("settings.appearance.colors") << QString("colors");
    QTest::newRow("authentication") << QString("settings.authentication") << QString();
    QTest::newRow("screen-sharing") << QString("settings.screen-sharing") << QString();
    QTest::newRow("bluetooth") << QString("settings.bluetooth") << QString();
    QTest::newRow("power") << QString("settings.power") << QString();
    QTest::newRow("network") << QString("settings.network") << QString();
    QTest::newRow("time") << QString("settings.time") << QString();
}

void SettingsSmokeTest::startsAtValidatedRouteWithoutConfigService()
{
    QFETCH(QString, route);
    QFETCH(QString, anchor);
    const auto executable = qEnvironmentVariable("HYPRSHELLD_SETTINGS_EXECUTABLE");
    QVERIFY2(!executable.isEmpty(), "HYPRSHELLD_SETTINGS_EXECUTABLE is not set");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setProcessEnvironment(isolatedEnvironment(directory.path()));
    QStringList arguments{QStringLiteral("--route"), route};
    if (!anchor.isEmpty())
        arguments << QStringLiteral("--anchor") << anchor;
    process.start(executable, arguments);

    QVERIFY2(process.waitForStarted(), qPrintable(process.errorString()));
    QTest::qWait(750);

    const auto output = process.readAll();
    QCOMPARE(process.state(), QProcess::Running);
    QVERIFY2(!output.contains("QQmlApplicationEngine failed"), output.constData());
    QVERIFY2(!output.contains("module \"HyprShelld"), output.constData());

    process.terminate();
    if (!process.waitForFinished(3000)) {
        process.kill();
        QVERIFY(process.waitForFinished(3000));
    }
}

void SettingsSmokeTest::rejectsInvalidRouteBeforeQmlLoad_data()
{
    QTest::addColumn<QStringList>("arguments");

    QTest::newRow("unknown-route")
        << QStringList{QStringLiteral("--route"),
                       QStringLiteral("settings.exec.shell")};
    QTest::newRow("missing-anchor")
        << QStringList{QStringLiteral("--route"),
                       QStringLiteral("settings.searchd.web")};
    QTest::newRow("mismatched-anchor")
        << QStringList{QStringLiteral("--route"),
                       QStringLiteral("settings.searchd.web"),
                       QStringLiteral("--anchor"),
                       QStringLiteral("applications")};
    QTest::newRow("unknown-option")
        << QStringList{QStringLiteral("--qml"),
                       QStringLiteral("../../Main.qml")};
}

void SettingsSmokeTest::rejectsInvalidRouteBeforeQmlLoad()
{
    QFETCH(QStringList, arguments);
    const auto executable = qEnvironmentVariable("HYPRSHELLD_SETTINGS_EXECUTABLE");
    QVERIFY2(!executable.isEmpty(), "HYPRSHELLD_SETTINGS_EXECUTABLE is not set");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setProcessEnvironment(isolatedEnvironment(directory.path()));
    process.start(executable, arguments);

    QVERIFY2(process.waitForStarted(), qPrintable(process.errorString()));
    QVERIFY2(process.waitForFinished(5000), qPrintable(process.errorString()));
    const auto output = process.readAll();
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 2);
    QVERIFY2(output.contains("hyprshelld-settings:"), output.constData());
    QVERIFY2(!output.contains("QQmlApplicationEngine"), output.constData());
}

QTEST_GUILESS_MAIN(SettingsSmokeTest)

#include "settings_smoke_test.moc"
