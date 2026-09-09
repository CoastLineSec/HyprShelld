#include "color/color_core.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtTest>

using namespace HyprShelld::Colors;

namespace {
struct ProcessResult {
    bool finished = false;
    QProcess::ExitStatus status = QProcess::CrashExit;
    int code = -1;
    QByteArray output;
    QByteArray error;
};
}

class ColorsCliTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(directory_.isValid());
        QVERIFY(QFileInfo(QStringLiteral(HYPRSHELLD_COLORS_EXECUTABLE)).isExecutable());
        environment_ = QProcessEnvironment::systemEnvironment();
        // Every subprocess is unable to reach or activate a real session service.
        environment_.insert("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + directory_.filePath("missing-bus"));
        environment_.insert("XDG_CONFIG_HOME", directory_.filePath("config"));
        environment_.insert("XDG_STATE_HOME", directory_.filePath("state"));
        environment_.insert("XDG_CACHE_HOME", directory_.filePath("cache"));
        environment_.insert("XDG_DATA_HOME", directory_.filePath("data"));
    }

    void presetOutput_data()
    {
        QTest::addColumn<QString>("preset");
        QTest::addColumn<QString>("mode");
        for (const auto *id : {"hsd", "blue", "purple", "pink", "red", "orange", "yellow", "green", "monochrome"}) {
            for (const auto *mode : {"light", "dark"})
                QTest::newRow(qPrintable(QString::fromLatin1(id) + '-' + mode)) << QString::fromLatin1(id) << QString::fromLatin1(mode);
        }
    }

    void presetOutput()
    {
        QFETCH(QString, preset);
        QFETCH(QString, mode);
        const auto result = run({"--preset", preset, "--mode", mode});
        QVERIFY2(result.finished, result.error.constData());
        QCOMPARE(result.status, QProcess::NormalExit);
        QCOMPARE(result.code, 0);
        QVERIFY2(result.error.isEmpty(), result.error.constData());
        const auto object = parseOutput(result.output);
        verifyExport(object, mode);
        const auto light = generate(Mode::Light, preset);
        const auto dark = generate(Mode::Dark, preset);
        QVERIFY(light && dark);
        QCOMPARE(object.value("palettes").toObject(), pairToObject({*light, *dark}));
        if (preset == "hsd")
            QCOMPARE(object.value("palettes").toObject(), pairToObject(defaultPair()));
    }

    void customSeedOutput_data()
    {
        QTest::addColumn<QString>("seed");
        QTest::addColumn<QString>("mode");
        for (const auto *seed : {"#33CcFF", "#000000", "#ffffff"}) {
            for (const auto *mode : {"light", "dark"})
                QTest::newRow(qPrintable(QString::fromLatin1(seed) + '-' + mode)) << QString::fromLatin1(seed) << QString::fromLatin1(mode);
        }
    }

    void customSeedOutput()
    {
        QFETCH(QString, seed);
        QFETCH(QString, mode);
        const auto result = run({"--seed=" + seed, "--mode=" + mode});
        QVERIFY2(result.finished, result.error.constData());
        QCOMPARE(result.status, QProcess::NormalExit);
        QCOMPARE(result.code, 0);
        QVERIFY2(result.error.isEmpty(), result.error.constData());
        const auto object = parseOutput(result.output);
        verifyExport(object, mode);
        const auto palettes = object.value("palettes").toObject();
        for (const auto *name : {"light", "dark"}) {
            const auto primary = palettes.value(QLatin1String(name)).toObject().value("primary").toObject();
            QCOMPARE(primary.value("rgb").toString(), seed.toLower());
            QCOMPARE(primary.value("opacity").toDouble(), 1.0);
            QCOMPARE(object.value("colors").toObject().value(QLatin1String(name)).toObject().value("seed").toString(), seed.toLower());
        }
    }

    void defaultModeAndDeterministicOutput()
    {
        const auto first = run({"--preset", "purple"});
        const auto second = run({"--preset", "purple", "--mode", "dark"});
        QVERIFY(first.finished && second.finished);
        QCOMPARE(first.code, 0);
        QCOMPARE(second.code, 0);
        QCOMPARE(first.output, second.output);
        verifyExport(parseOutput(first.output), "dark");
    }

    void malformedArguments_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("unknown-option") << QStringList{"--unknown"};
        QTest::newRow("positional") << QStringList{"generate"};
        QTest::newRow("positional-after-preset") << QStringList{"--preset", "blue", "extra"};
        QTest::newRow("both-sources") << QStringList{"--seed", "#123456", "--preset", "blue"};
        QTest::newRow("repeat-seed") << QStringList{"--seed", "#123456", "--seed", "#abcdef"};
        QTest::newRow("repeat-preset") << QStringList{"--preset", "blue", "--preset", "blue"};
        QTest::newRow("repeat-mode") << QStringList{"--preset", "blue", "--mode", "light", "--mode", "dark"};
        QTest::newRow("seed-missing-value") << QStringList{"--seed"};
        QTest::newRow("preset-missing-value") << QStringList{"--preset"};
        QTest::newRow("mode-missing-value") << QStringList{"--mode"};
        QTest::newRow("empty-seed") << QStringList{"--seed="};
        QTest::newRow("empty-preset") << QStringList{"--preset="};
        QTest::newRow("empty-mode") << QStringList{"--preset", "blue", "--mode="};
        QTest::newRow("unknown-preset") << QStringList{"--preset", "invented"};
        QTest::newRow("preset-case") << QStringList{"--preset", "Blue"};
        QTest::newRow("seed-short") << QStringList{"--seed", "#abc"};
        QTest::newRow("seed-alpha") << QStringList{"--seed", "#80123456"};
        QTest::newRow("seed-bare") << QStringList{"--seed", "123456"};
        QTest::newRow("seed-name") << QStringList{"--seed", "red"};
        QTest::newRow("seed-invalid-hex") << QStringList{"--seed", "#gg0000"};
        QTest::newRow("seed-whitespace") << QStringList{"--seed", " #123456"};
        QTest::newRow("seed-newline") << QStringList{"--seed", "#123456\n"};
        QTest::newRow("unsupported-mode") << QStringList{"--preset", "blue", "--mode", "automatic"};
        QTest::newRow("mode-case") << QStringList{"--preset", "blue", "--mode", "Light"};
        QTest::newRow("mode-without-generation") << QStringList{"--mode", "light"};
    }

    void malformedArguments()
    {
        QFETCH(QStringList, arguments);
        const auto result = run(arguments);
        QVERIFY2(result.finished, result.error.constData());
        QCOMPARE(result.status, QProcess::NormalExit);
        QVERIFY(result.code != 0);
        QVERIFY(result.output.isEmpty());
        QVERIFY(!result.error.isEmpty());
    }

    void unavailableSnapshotFailsWithoutGeneration()
    {
        const auto result = run({});
        QVERIFY2(result.finished, result.error.constData());
        QCOMPARE(result.status, QProcess::NormalExit);
        QVERIFY(result.code != 0);
        QVERIFY(result.output.isEmpty());
        QVERIFY(result.error.contains("session bus is unavailable"));
    }

    void helpWorksWithoutSessionBus()
    {
        const auto result = run({"--help"});
        QVERIFY2(result.finished, result.error.constData());
        QCOMPARE(result.status, QProcess::NormalExit);
        QCOMPARE(result.code, 0);
        QVERIFY(result.error.isEmpty());
        QVERIFY(result.output.contains("--seed"));
        QVERIFY(result.output.contains("--preset"));
        QVERIFY(result.output.contains("--mode"));
    }

    void cleanupTestCase()
    {
        // Generation, help, and rejected invocations do not create preferences,
        // caches, a wallpaper result, or another persistence authority.
        QVERIFY(QDir(directory_.path()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden).isEmpty());
    }

private:
    ProcessResult run(const QStringList &arguments) const
    {
        QProcess process;
        process.setProcessEnvironment(environment_);
        process.setWorkingDirectory(directory_.path());
        process.start(QStringLiteral(HYPRSHELLD_COLORS_EXECUTABLE), arguments);
        ProcessResult result;
        if (!process.waitForStarted(3000)) {
            result.error = process.errorString().toUtf8();
            return result;
        }
        process.closeWriteChannel();
        result.finished = process.waitForFinished(5000);
        if (!result.finished) {
            process.kill();
            process.waitForFinished(1000);
        }
        result.status = process.exitStatus();
        result.code = process.exitCode();
        result.output = process.readAllStandardOutput();
        result.error = process.readAllStandardError();
        return result;
    }

    static QJsonObject parseOutput(const QByteArray &bytes)
    {
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(bytes, &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            QTest::qFail(qPrintable(error.errorString()), __FILE__, __LINE__);
            return {};
        }
        return document.object();
    }

    static void verifyExport(const QJsonObject &object, const QString &mode)
    {
        QCOMPARE(object.keys(), (QStringList{"algorithmVersion", "ansi16", "colors", "palettes"}));
        QCOMPARE(object.value("algorithmVersion").toInt(), AlgorithmVersion);
        QVERIFY(pairFromObject(object.value("palettes").toObject()));
        for (const auto *section : {"colors", "ansi16"}) {
            const auto values = object.value(QLatin1String(section)).toObject();
            QCOMPARE(values.keys(), (QStringList{"current", "dark", "light"}));
            QCOMPARE(values.value("current"), values.value(mode));
            for (const auto *name : {"light", "dark"}) {
                const auto colors = values.value(QLatin1String(name)).toObject();
                QCOMPARE(colors.size(), QString::fromLatin1(section) == "ansi16" ? 16 : 54);
                for (auto it = colors.constBegin(); it != colors.constEnd(); ++it)
                    QVERIFY2(parseHex(it.value().toString()), qPrintable(it.key()));
            }
        }
    }

    QTemporaryDir directory_{QDir::tempPath() + "/hyprshelld-colors-cli.XXXXXX"};
    QProcessEnvironment environment_;
};

QTEST_GUILESS_MAIN(ColorsCliTest)

#include "colors_cli_test.moc"
