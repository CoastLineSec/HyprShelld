#include "color_picker_model.h"
#include "screen_color_picker.h"

#include <QGuiApplication>
#include <QSet>
#include <QSignalSpy>
#include <QtTest>

#include <csignal>
#include <cstdio>
#include <cstring>
#include <limits>
#include <unistd.h>

using HyprShelld::ColorPickerModel;
using HyprShelld::ScreenColorPicker;

class ColorPickerTest final : public QObject {
    Q_OBJECT
private slots:
    void cleanup() { qunsetenv("HYPRSHELLD_TEST_PICKER_MODE"); }

    void standardSwatchesAreComplete()
    {
        ColorPickerModel picker;
        const auto swatches = picker.standardColors();
        QCOMPARE(swatches.size(), 51);
        QCOMPARE(QSet<QString>(swatches.begin(), swatches.end()).size(), 51);
        for (const auto &swatch : swatches)
            QVERIFY(HyprShelld::Colors::parseHex(swatch));
    }

    void strictInput_data()
    {
        QTest::addColumn<QString>("format");
        QTest::addColumn<QString>("input");
        QTest::addColumn<bool>("allowAlpha");
        QTest::addColumn<bool>("valid");
        QTest::newRow("hex") << "hex" << "#a1b2c3" << true << true;
        QTest::newRow("hex-alpha-last") << "hex" << "#11223380" << true << true;
        QTest::newRow("hex-opacity-rejected") << "hex" << "#11223380" << false << false;
        QTest::newRow("hex-missing-hash") << "hex" << "112233" << true << false;
        QTest::newRow("hex-short") << "hex" << "#fff" << true << false;
        QTest::newRow("hex-name") << "hex" << "transparent" << true << false;
        QTest::newRow("hex-trailing") << "hex" << "#112233x" << true << false;
        QTest::newRow("rgb") << "rgb" << "rgb(255, 128, 0)" << true << true;
        QTest::newRow("rgb-decimal") << "rgb" << "1.125, 2.25, 3.5" << true << true;
        QTest::newRow("rgba") << "rgb" << "rgba(12, 23, 34, 0.5)" << true << true;
        QTest::newRow("rgb-space-slash") << "rgb" << "rgb(12 23 34 / 0.5)" << true << true;
        QTest::newRow("rgb-empty-alpha") << "rgb" << "rgb(12 23 34 /)" << true << false;
        QTest::newRow("rgb-many-slashes") << "rgb" << "rgb(12/23/34)" << true << false;
        QTest::newRow("rgb-mixed-separators") << "rgb" << "rgb(12,23,34 / 0.5)" << true << false;
        QTest::newRow("rgb-alpha-255") << "rgb" << "rgba(12,23,34,128)" << true << false;
        QTest::newRow("rgb-overflow") << "rgb" << "rgb(256,0,0)" << true << false;
        QTest::newRow("rgb-negative") << "rgb" << "rgb(-1,0,0)" << true << false;
        QTest::newRow("rgb-nan") << "rgb" << "rgb(NaN,0,0)" << true << false;
        QTest::newRow("rgb-exp") << "rgb" << "rgb(1e2,0,0)" << true << false;
        QTest::newRow("hsl") << "hsl" << "hsl(210, 50%, 40%)" << true << true;
        QTest::newRow("hsla") << "hsl" << "hsla(210.125, 50.25%, 40.5%, 0.125)" << true << true;
        QTest::newRow("hsl-no-percent") << "hsl" << "hsl(210,50,40)" << true << false;
        QTest::newRow("hsl-nan") << "hsl" << "hsl(NaN,50%,40%)" << true << false;
        QTest::newRow("hsl-bounds") << "hsl" << "hsl(361,50%,40%)" << true << false;
        QTest::newRow("hsv") << "hsv" << "hsv(360,100%,50%)" << true << true;
        QTest::newRow("hsv-alpha") << "hsv" << "hsv(210,50%,40%,0.2)" << true << true;
        QTest::newRow("hsv-overflow") << "hsv" << "hsv(210,101%,40%)" << true << false;
        QTest::newRow("extra-component") << "rgb" << "1,2,3,0.5,0.1" << true << false;
        QTest::newRow("empty-component") << "rgb" << "1,,3" << true << false;
    }

    void strictInput()
    {
        QFETCH(QString, format);
        QFETCH(QString, input);
        QFETCH(bool, allowAlpha);
        QFETCH(bool, valid);
        ColorPickerModel picker;
        QVERIFY(picker.begin(QColor(QStringLiteral("#abcdef")), allowAlpha));
        picker.setFormat(format);
        const auto previous = picker.color();
        picker.setText(input);
        QCOMPARE(picker.valid(), valid);
        QCOMPARE(picker.text(), input);
        if (!valid) {
            QCOMPARE(picker.color(), previous);
            QVERIFY(!picker.errorMessage().isEmpty());
        }
    }

    void alphaOrderIsExplicit()
    {
        ColorPickerModel picker;
        picker.setText(QStringLiteral("#12345680"));
        QCOMPARE(picker.color().red(), 0x12);
        QCOMPARE(picker.color().green(), 0x34);
        QCOMPARE(picker.color().blue(), 0x56);
        QCOMPARE(picker.color().alpha(), 0x80);
        QCOMPARE(picker.formatted(QStringLiteral("hex")), QStringLiteral("#12345680"));
        picker.setFormat(QStringLiteral("rgb"));
        QVERIFY(!picker.text().contains(QStringLiteral(", 128)")));
    }

    void boundedAndExactDraft()
    {
        ColorPickerModel picker;
        QVERIFY(picker.begin(QColor(Qt::red), false));
        const auto original = picker.color();
        picker.setText(QString(4096, QLatin1Char('x')));
        QVERIFY(!picker.valid());
        QCOMPARE(picker.text().size(), 161);
        QCOMPARE(picker.color(), original);
        QVERIFY(!picker.setHsv(std::numeric_limits<double>::quiet_NaN(), 1, 1));
        QCOMPARE(picker.color(), original);
        QVERIFY(!picker.setAlpha(0.5));
        QCOMPARE(picker.color(), original);
        QVERIFY(picker.setHsv(210.125, 0.50125, 0.40125));
        QCOMPARE(picker.hue(), 210.125);
        QCOMPARE(picker.saturation(), 0.50125);
        QCOMPARE(picker.value(), 0.40125);
        QVERIFY(picker.valid());
    }

    void hueSurvivesAchromaticDrags()
    {
        ColorPickerModel picker;
        QVERIFY(picker.setHsv(240, 1, 1));
        QVERIFY(picker.setHsv(240, 0, 1));
        QCOMPARE(picker.hue(), 240.0);
        QVERIFY(picker.setAlpha(0.5));
        QCOMPARE(picker.hue(), 240.0);
        QVERIFY(picker.setHsv(picker.hue(), 1, 1));
        QCOMPARE(picker.color().blue(), 255);
        QCOMPARE(picker.color().red(), 0);
        QVERIFY(picker.setHsv(130, 0.4, 0));
        QCOMPARE(picker.hue(), 130.0);
        QCOMPARE(picker.saturation(), 0.4);
        QVERIFY(picker.setAlpha(0.3));
        QCOMPARE(picker.hue(), 130.0);
        QCOMPARE(picker.saturation(), 0.4);
    }

    void allEditableFormatsRoundTripAlpha_data()
    {
        QTest::addColumn<QString>("format");
        for (const auto *format : {"hex", "rgb", "hsl", "hsv"})
            QTest::newRow(format) << QString::fromLatin1(format);
    }

    void allEditableFormatsRoundTripAlpha()
    {
        QFETCH(QString, format);
        ColorPickerModel picker;
        QVERIFY(picker.begin(QColor(QStringLiteral("#8074ac32")), true));
        const auto original = picker.color();
        picker.setFormat(format);
        const auto formatted = picker.formatted(format);
        picker.setText(formatted);
        QVERIFY2(picker.valid(), qPrintable(formatted));
        QVERIFY(std::abs(picker.color().alphaF() - original.alphaF()) < 0.005);
        QVERIFY(std::abs(picker.color().red() - original.red()) <= 1);
        QVERIFY(std::abs(picker.color().green() - original.green()) <= 1);
        QVERIFY(std::abs(picker.color().blue() - original.blue()) <= 1);
    }

    void captureResult_data()
    {
        QTest::addColumn<QByteArray>("mode");
        QTest::addColumn<int>("pickedCount");
        QTest::addColumn<int>("cancelCount");
        QTest::addColumn<int>("failedCount");
        QTest::newRow("valid") << QByteArray("valid") << 1 << 0 << 0;
        QTest::newRow("cancel") << QByteArray("cancel") << 0 << 1 << 0;
        QTest::newRow("empty") << QByteArray("empty") << 0 << 1 << 0;
        QTest::newRow("invalid") << QByteArray("invalid") << 0 << 0 << 1;
        QTest::newRow("many-colors") << QByteArray("many") << 0 << 0 << 1;
        QTest::newRow("exit-failure") << QByteArray("failure") << 0 << 0 << 1;
        QTest::newRow("crash") << QByteArray("crash") << 0 << 0 << 1;
        QTest::newRow("flood-stdout") << QByteArray("flood") << 0 << 0 << 1;
        QTest::newRow("flood-stderr") << QByteArray("stderr-flood") << 0 << 0 << 1;
        QTest::newRow("timeout") << QByteArray("wait") << 0 << 0 << 1;
    }

    void captureResult()
    {
        QFETCH(QByteArray, mode);
        QFETCH(int, pickedCount);
        QFETCH(int, cancelCount);
        QFETCH(int, failedCount);
        qputenv("HYPRSHELLD_TEST_PICKER_MODE", mode);
        // Only the timeout case needs a short deadline. Other cases launch
        // a fresh Qt process, which can take longer on a busy test host.
        ScreenColorPicker picker(nullptr, QCoreApplication::applicationFilePath(), mode == "wait" ? 150 : 1000);
        QSignalSpy picked(&picker, &ScreenColorPicker::picked);
        QSignalSpy cancelled(&picker, &ScreenColorPicker::cancelled);
        QSignalSpy failed(&picker, &ScreenColorPicker::failed);
        QVERIFY(picker.start());
        QVERIFY(!picker.start());
        QTRY_COMPARE_WITH_TIMEOUT(picked.size() + cancelled.size() + failed.size(), 1, 2000);
        QCOMPARE(picked.size(), pickedCount);
        QCOMPARE(cancelled.size(), cancelCount);
        QCOMPARE(failed.size(), failedCount);
        QVERIFY(!picker.busy());
        if (pickedCount)
            QCOMPARE(qvariant_cast<QColor>(picked.first().first()), QColor(QStringLiteral("#A1B2C3")));
        if (failedCount)
            QVERIFY(!picker.errorMessage().isEmpty());
        else
            QVERIFY(picker.errorMessage().isEmpty());
    }

    void captureCancelAndReuse()
    {
        qputenv("HYPRSHELLD_TEST_PICKER_MODE", "wait");
        ScreenColorPicker picker(nullptr, QCoreApplication::applicationFilePath(), 1000);
        QSignalSpy picked(&picker, &ScreenColorPicker::picked);
        QSignalSpy cancelled(&picker, &ScreenColorPicker::cancelled);
        QSignalSpy failed(&picker, &ScreenColorPicker::failed);
        QVERIFY(picker.start());
        picker.cancel();
        QTRY_COMPARE_WITH_TIMEOUT(cancelled.size(), 1, 2000);
        QVERIFY(!picker.busy());
        QCOMPARE(picked.size(), 0);
        QCOMPARE(failed.size(), 0);
        qputenv("HYPRSHELLD_TEST_PICKER_MODE", "valid");
        QVERIFY(picker.start());
        QTRY_COMPARE_WITH_TIMEOUT(picked.size(), 1, 2000);
        QCOMPARE(cancelled.size(), 1);
        QCOMPARE(failed.size(), 0);
    }

    void missingCaptureBackend()
    {
        ScreenColorPicker picker(nullptr, QStringLiteral("/nonexistent/hyprshelld-test-picker"), 1000);
        QSignalSpy failed(&picker, &ScreenColorPicker::failed);
        QVERIFY(picker.start());
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 2000);
        QVERIFY(!picker.busy());
        QVERIFY(!picker.errorMessage().isEmpty());
    }
};

int main(int argc, char **argv)
{
    if (argc == 3 && std::strcmp(argv[1], "--format=hex") == 0
        && std::strcmp(argv[2], "--no-fancy") == 0) {
        const auto mode = qgetenv("HYPRSHELLD_TEST_PICKER_MODE");
        if (mode == "valid") { std::fputs("#A1B2C3\n", stdout); return 0; }
        if (mode == "cancel") return 2;
        if (mode == "empty") return 0;
        if (mode == "invalid") { std::fputs("#BAD VALUE\n", stdout); return 0; }
        if (mode == "many") { std::fputs("#112233\n#445566\n", stdout); return 0; }
        if (mode == "failure") { std::fputs("private backend diagnostic\n", stderr); return 1; }
        if (mode == "crash") { std::raise(SIGKILL); return 1; }
        if (mode == "flood" || mode == "stderr-flood") {
            const auto bytes = QByteArray(20000, 'x');
            std::fwrite(bytes.constData(), 1, bytes.size(), mode == "flood" ? stdout : stderr);
            return 0;
        }
        if (mode == "wait") { for (;;) pause(); }
        return 9;
    }
    QGuiApplication application(argc, argv);
    ColorPickerTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "color_picker_test.moc"
