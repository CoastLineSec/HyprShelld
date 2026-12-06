#include "lock_login/presentation.h"
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>
#include <limits>

using namespace HyprShelld;
using namespace HyprShelld::LockLogin;

class LockPresentationTest : public QObject {
    Q_OBJECT
private slots:
    void fallbackKeepsTheDesktopOutOfTheLockBackground() {
        QFile file(QFINDTESTDATA("../data/lock-login/hyprlock-fallback.conf"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto config = QString::fromUtf8(file.readAll());
        const auto background = QRegularExpression(QStringLiteral(R"(background\s*\{([^}]*)\})")).match(config);
        QVERIFY(background.hasMatch());
        const auto block = background.captured(1);
        QVERIFY(block.contains(QRegularExpression(QStringLiteral(R"((?m)^[ \t]*path[ \t]*=[ \t]*$)"))));
        QVERIFY(block.contains(QRegularExpression(QStringLiteral(R"(color\s*=\s*rgba\([0-9a-fA-F]{6}[fF]{2}\))"))));
    }

    void defaultGeometry() {
        const LockLoginConfig config;
        QCOMPARE(layoutError(config), QString{});
        QCOMPARE(layoutError(config, 20), QString{});
        const auto g = resolveLayout(config, {960, 540}, 5);
        QVERIFY(!g.adjusted);
        QCOMPARE(g.authenticationBody.size(), QSizeF(360, 64));
        QCOMPARE(g.authentication.size(), QSizeF(370, 74));
        QCOMPARE(g.authenticationBody.center(), g.authentication.center());
        QCOMPARE(g.authenticationBody.left() - g.authentication.left(), 5.0);
        QCOMPARE(g.authenticationReserved.bottom() - g.authentication.bottom(), 72.0);
        QCOMPARE(g.controls.size(), QSizeF(384, 84));
        QVERIFY(g.authenticationReserved.bottom() + 8 <= g.controls.top());
    }
    void borderKeepsBody() {
        const auto thin = resolveLayout({}, {960, 540}, 1);
        const auto thick = resolveLayout({}, {960, 540}, 20);
        QCOMPARE(thin.authenticationBody, thick.authenticationBody);
        QCOMPARE(thick.authentication.width() - thin.authentication.width(), 38.0);
        QCOMPARE(thick.authentication.height() - thin.authentication.height(), 38.0);
    }
    void joinedOutputGeometry_data() {
        QTest::addColumn<QSizeF>("physical");
        QTest::addColumn<double>("scale");
        QTest::addColumn<int>("border");
        for (const QSizeF physical : {QSizeF(1920, 1080), QSizeF(1080, 1920), QSizeF(1280, 720)})
            for (const double scale : {1.0, 1.25, 1.5, 2.0})
                for (const int border : {0, 5, 20}) {
                    const auto name = QStringLiteral("%1x%2-%3-%4")
                        .arg(physical.width()).arg(physical.height()).arg(scale).arg(border).toLatin1();
                    QTest::newRow(name.constData()) << physical << scale << border;
                }
    }
    void joinedOutputGeometry() {
        QFETCH(QSizeF, physical); QFETCH(double, scale); QFETCH(int, border);
        const auto logical = physical / scale;
        const auto layout = LockLoginConfig{};
        const auto geometry = resolveLayout(layout, logical, border);
        const QRectF bounds(QPointF{}, logical);
        QVERIFY(bounds.contains(geometry.authenticationReserved));
        QVERIFY(bounds.contains(geometry.controls));
        QVERIFY(geometry.clock.isEmpty() || bounds.contains(geometry.clock));
        QVERIFY(geometry.avatar.isEmpty() || bounds.contains(geometry.avatar));
        QVERIFY(!geometry.authenticationReserved.intersects(geometry.controls));
        QCOMPARE(geometry.authenticationBody.height(), 64.0);
        QCOMPARE(geometry.authentication.width(), geometry.authenticationBody.width() + 2 * border);
        QCOMPARE(geometry.authentication.height(), geometry.authenticationBody.height() + 2 * border);
        for (const auto target : {Target::Lock, Target::Login}) {
            Presentation p; p.layout = layout; p.borderWidth = border; p.nativeControls = true;
            p.outputs = {{QStringLiteral("DP-1"), logical, {}, {}, scale}};
            QString error; const auto output = renderNative(p, target, QStringLiteral("/usr/bin/clock"), error);
            QVERIFY2(output, qPrintable(error));
            const auto size = QByteArray("size = ") + QByteArray::number(geometry.authenticationBody.width() * scale, 'f', 2)
                + ',' + QByteArray::number(64 * scale, 'f', 2);
            QVERIFY(output->contains(size));
            QVERIFY(output->contains("hsd-controls {"));
            QVERIFY(output->contains("monitor = \n    size = 70%,64"));
        }
    }
    void nativePixelScale_data() {
        QTest::addColumn<double>("scale"); QTest::addColumn<QByteArray>("clockSize");
        QTest::addColumn<QByteArray>("inputSize"); QTest::addColumn<QByteArray>("clockPosition");
        QTest::addColumn<QByteArray>("inputPosition"); QTest::addColumn<int>("avatarSize");
        QTest::addColumn<int>("fontSize"); QTest::addColumn<int>("border"); QTest::addColumn<int>("radius");
        QTest::newRow("100") << 1.0 << QByteArray("420.00,80.00") << QByteArray("360.00,64.00")
            << QByteArray("20.00,182.00") << QByteArray("0.00,-28.00") << 80 << 40 << 5 << 17;
        QTest::newRow("125") << 1.25 << QByteArray("525.00,100.00") << QByteArray("450.00,80.00")
            << QByteArray("25.00,227.50") << QByteArray("0.00,-35.00") << 100 << 50 << 6 << 21;
        QTest::newRow("150") << 1.5 << QByteArray("630.00,120.00") << QByteArray("540.00,96.00")
            << QByteArray("30.00,273.00") << QByteArray("0.00,-42.00") << 120 << 60 << 8 << 26;
        QTest::newRow("200") << 2.0 << QByteArray("840.00,160.00") << QByteArray("720.00,128.00")
            << QByteArray("40.00,364.00") << QByteArray("0.00,-56.00") << 160 << 80 << 10 << 34;
    }
    void nativePixelScale() {
        QFETCH(double, scale); QFETCH(QByteArray, clockSize); QFETCH(QByteArray, inputSize);
        QFETCH(QByteArray, clockPosition); QFETCH(QByteArray, inputPosition); QFETCH(int, avatarSize);
        QFETCH(int, fontSize); QFETCH(int, border); QFETCH(int, radius);
        Presentation p; p.layout.clock.offsetX = 20; p.borderWidth = 5; p.cornerRadius = 17; p.nativeControls = true;
        p.outputs = {{QStringLiteral("DP-1"), {960, 540}, {}, QStringLiteral("/prepared/avatar.png"), scale},
                     {QStringLiteral("DP-2"), {960, 540}, {}, {}, 1}};
        for (const auto target : {Target::Lock, Target::Login}) {
            QString error; const auto bytes = renderNative(p, target, QStringLiteral("/usr/bin/clock"), error);
            QVERIFY2(bytes, qPrintable(error));
            const auto block = [&](const QByteArray &kind, const QByteArray &monitor, int occurrence = 0) {
                qsizetype at = -1;
                do { at = bytes->indexOf(kind + " {\n    monitor = " + monitor + '\n', at + 1); } while (at >= 0 && occurrence-- > 0);
                return at < 0 ? QByteArray{} : bytes->mid(at, bytes->indexOf("}\n", at) - at + 2);
            };
            const auto clock = block("shape", "DP-1", 1);
            QVERIFY(clock.contains("size = " + clockSize + '\n'));
            QVERIFY(clock.contains("position = " + clockPosition + '\n'));
            QVERIFY(clock.contains("rounding = " + QByteArray::number(radius) + '\n'));
            const auto input = block("input-field", "DP-1");
            QVERIFY(input.contains("size = " + inputSize + '\n'));
            QVERIFY(input.contains("position = " + inputPosition + '\n'));
            QVERIFY(input.contains("outline_thickness = " + QByteArray::number(border) + '\n'));
            QVERIFY(input.contains("rounding = " + QByteArray::number(radius) + '\n'));
            QVERIFY(block("label", "DP-1").contains("font_size = " + QByteArray::number(fontSize) + '\n'));
            QVERIFY(block("image", "DP-1").contains("size = " + QByteArray::number(avatarSize) + '\n'));
            QVERIFY(block("image", "DP-1").contains("rounding = -1\n"));
            const auto controls = block("hsd-controls", "DP-1");
            QVERIFY(controls.contains("size = 384.00,84.00\n"));
            QVERIFY(controls.contains("position = 0.00,-204.00\n"));
            QVERIFY(controls.contains("font_size = 11\n"));
            QVERIFY(block("input-field", "DP-2").contains("size = 360.00,64.00\n"));
            QVERIFY(block("input-field", "DP-2").contains("outline_thickness = 5\n"));
        }
    }
    void optInAppliesToTheManagedLockOnly() {
        Presentation p;
        p.outputs = {{QStringLiteral("DP-1"), {1280, 960}, {}, {}, 1.25}};
        p.notificationHelper = QStringLiteral("/usr/bin/hyprshelld-lock-notification");
        QString error;
        const auto lock = renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error);
        QVERIFY(lock);
        QVERIFY(lock->contains("text = cmd[update:1000] '/usr/bin/hyprshelld-lock-notification'"));
        const auto login = renderNative(p, Target::Login, QStringLiteral("/usr/bin/clock"), error);
        QVERIFY(login);
        QVERIFY(!login->contains("hyprshelld-lock-notification"));
        p.nativeControls = true;
        p.outputs.front().logicalSize = {240, 360};
        const auto compact = renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error);
        QVERIFY(compact);
        QVERIFY(compact->contains("placeholder_text = $PAMPROMPT"));
        QVERIFY(!compact->contains("hyprshelld-lock-notification"));
    }
    void rejectsInvalidNativeScale() {
        for (const double scale : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::max(), 100.0}) {
            Presentation p; p.outputs = {{QStringLiteral("DP-1"), {960, 540}, {}, {}, scale}};
            QString error;
            QVERIFY(!renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error));
            QVERIFY(!renderNative(p, Target::Login, QStringLiteral("/usr/bin/clock"), error));
        }
    }
    void compact_data() {
        QTest::addColumn<QSizeF>("size");
        QTest::newRow("portrait") << QSizeF(360, 640);
        QTest::newRow("small") << QSizeF(640, 400);
        QTest::newRow("minimum") << QSizeF(240, 360);
        QTest::newRow("fractional") << QSizeF(1536, 864);
        QTest::newRow("large") << QSizeF(3840, 2160);
    }
    void compact() {
        QFETCH(QSizeF, size);
        auto config = LockLoginConfig{};
        config.clock.offsetY = -400;
        const auto g = resolveLayout(config, size, 20);
        QVERIFY(g.adjusted);
        const QRectF bounds(QPointF{}, size);
        QVERIFY(g.clock.isEmpty() || bounds.contains(g.clock));
        QVERIFY(g.avatar.isEmpty() || bounds.contains(g.avatar));
        QVERIFY(bounds.contains(g.authenticationReserved));
        QVERIFY(bounds.contains(g.controls));
        QVERIFY(!g.clock.intersects(g.avatar));
        QVERIFY(!g.avatar.intersects(g.authenticationReserved));
        QVERIFY(!g.authenticationReserved.intersects(g.controls));
        QVERIFY(!g.clock.intersects(g.controls));
        QCOMPARE(g.authenticationBody.height(), 64.0);
    }
    void invalidGeometry() {
        QCOMPARE(resolveLayout({}, {10, 10}, 1).authenticationBody, QRectF{});
        QCOMPARE(resolveLayout({}, {std::numeric_limits<double>::infinity(), 540}, 1).authenticationBody, QRectF{});
        auto config = LockLoginConfig{};
        config.clock = config.avatar;
        QVERIFY(!layoutError(config).isEmpty());
        QVERIFY(!previewLayout(config, {960, 540}, 1).adjusted);
        QVERIFY(previewLayout(config, {960, 540}, 1).clock.intersects(previewLayout(config, {960, 540}, 1).avatar));
        QVERIFY(resolveLayout(config, {960, 540}, 1).adjusted);
    }
    void anchors() {
        auto config = LockLoginConfig{};
        config.clock = {QStringLiteral("top-left"), 0, 0};
        QCOMPARE(previewLayout(config, {960, 540}, 0).clock.topLeft(), QPointF(24, 24));
        config.clock.anchor = QStringLiteral("bottom-right");
        QCOMPARE(previewLayout(config, {960, 540}, 0).clock.bottomRight(), QPointF(936, 516));
    }
    void timeRoundTrip_data() {
        QTest::addColumn<QString>("locale");
        for (const auto &name : {"", "en-US", "ar-EG", "ja-JP", "zh-Hans-CN", "C"})
            QTest::newRow(name[0] ? name : "system") << QString::fromLatin1(name);
    }
    void timeRoundTrip() {
        QFETCH(QString, locale);
        for (const auto &cycle : {QStringLiteral("12h"), QStringLiteral("24h")}) {
            const TimeDisplay time{cycle, locale, true, false, true};
            const auto encoded = encodeTimeDisplay(time);
            QVERIFY(!encoded.isEmpty());
            const auto decoded = decodeTimeDisplay(encoded);
            QVERIFY(decoded);
            QCOMPARE(*decoded, time);
        }
    }
    void rejectTimeData() {
        QVERIFY(!decodeTimeDisplay({}));
        QVERIFY(!decodeTimeDisplay(QByteArray(1025, 'a')));
        QVERIFY(!decodeTimeDisplay("not base64!"));
        const auto bad = [](const QByteArray &json) {
            return json.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        };
        QVERIFY(!decodeTimeDisplay(bad(R"({"hourCycle":"24h","hourCycle":"12h","locale":"","leadingZero":false,"showPeriod":true,"showSeconds":false})")));
        QVERIFY(!decodeTimeDisplay(bad(R"({"hourCycle":"24h","locale":"","leadingZero":false,"showPeriod":true,"showSeconds":false,"command":"evil"})")));
        QVERIFY(!decodeTimeDisplay(bad(R"({"hourCycle":"24h","locale":"not-real","leadingZero":false,"showPeriod":true,"showSeconds":false})")));
        QVERIFY(encodeTimeDisplay({QStringLiteral("23h"), {}}).isEmpty());
    }
    void nativeStringSafety() {
        QVERIFY(safeNativeValue(QStringLiteral("Noto Sans CJK 日本語")));
        QVERIFY(safeNativeValue(QStringLiteral("/tmp/a directory/image.png")));
        for (const auto &text : {"Bad\nsource = /tmp/evil", "Bad#comment", "$HOME", "bad{key}", "bad\\newline", " leading", "trailing "})
            QVERIFY(!safeNativeValue(QString::fromUtf8(text)));
        QCOMPARE(escapeMarkup(QStringLiteral("<b>A&B\"'</b>")), QStringLiteral("&lt;b&gt;A&amp;B&quot;&apos;&lt;/b&gt;"));
    }
    void renderLock() {
        Presentation p;
        p.outputs = {{QStringLiteral("DP-1"), {960, 540}, QStringLiteral("/tmp/prepared/image.png"), QStringLiteral("/tmp/prepared/avatar.png")}};
        QString error;
        const auto output = renderNative(p, Target::Lock, QStringLiteral("/usr/libexec/hyprshelld/hyprshelld-lock-clock"), error);
        QVERIFY(output);
        QVERIFY(error.isEmpty());
        QVERIFY(output->contains("module = hyprlock"));
        QVERIFY(output->contains("placeholder_text = $PAMPROMPT"));
        QVERIFY(output->contains("size = 360.00,64.00"));
        QVERIFY(output->contains("outline_thickness = 1"));
        QVERIFY(output->contains("background {\n    monitor = \n    path = \n"));
        QVERIFY(output->contains("zindex = -4"));
        QVERIFY(output->contains("input-field {\n    monitor = \n    size = 70%,64\n"));
        QVERIFY(output->contains("zindex = -3"));
        QVERIFY(output->contains("position = 0.00,-28.00"));
        QVERIFY(output->contains("path = /tmp/prepared/image.png"));
        QVERIFY(output->contains("path = /tmp/prepared/avatar.png\n    size = 80\n"));
        QVERIFY(!output->contains("path = /tmp/prepared/avatar.png\n    size = 80.00"));
        QVERIFY(!output->contains("screenshot"));
        QVERIFY(!output->contains("onclick"));
        QVERIFY(!output->contains("$USER"));
        QVERIFY(!output->contains("source ="));
        const auto artifacts = qEnvironmentVariable("HSD_LOCK_RENDER_ARTIFACTS");
        if (!artifacts.isEmpty()) {
            QFile file(artifacts + QStringLiteral("/hyprlock.conf"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(*output), output->size());
        }
    }
    void renderLoginUsesSameLayout() {
        Presentation p;
        QString error;
        const auto login = renderNative(p, Target::Login, QStringLiteral("/usr/libexec/hyprshelld/hyprshelld-lock-clock"), error);
        const auto lock = renderNative(p, Target::Lock, QStringLiteral("/usr/libexec/hyprshelld/hyprshelld-lock-clock"), error);
        QVERIFY(login && lock);
        QVERIFY(login->contains("placeholder_text_username = Username"));
        QVERIFY(login->contains("placeholder_text = $GREETD_PROMPT"));
        QVERIFY(!login->contains("module = hyprlock"));
        QVERIFY(login->contains("position = 0.00,-28.00"));
        QVERIFY(lock->contains("position = 0.00,-28.00"));
    }
    void controlsRequireQualifiedNativeRenderer() {
        for (const auto target : {Target::Lock, Target::Login}) {
            Presentation p;
            QString error;
            const auto stock = renderNative(p, target, QStringLiteral("/usr/bin/clock"), error);
            QVERIFY(stock);
            QVERIFY(!stock->contains("hsd-controls"));
            p.nativeControls = true;
            const auto native = renderNative(p, target, QStringLiteral("/usr/bin/clock"), error);
            QVERIFY(native);
            QVERIFY(native->contains("hsd-controls {"));
            QVERIFY(native->contains("size = 384.00,84.00"));
            QVERIFY(!native->contains("onclick"));
            QVERIFY(!native->contains("exec ="));
            QVERIFY(!native->contains("target ="));
            QCOMPARE(native->contains("module = hyprlock"), target == Target::Lock);
        }
    }
    void opaqueFallbackAndContrast() {
        Presentation p;
        p.palette[QStringLiteral("card")] = {1, 1, 1, 0.1};
        p.palette[QStringLiteral("onSurface")] = {1, 1, 1, 0.01};
        QString error;
        const auto output = renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error);
        QVERIFY(output);
        QVERIFY(output->contains("path = \n"));
        QVERIFY(!output->contains("xray = 1"));
        QVERIFY(!output->contains("screenshot"));
    }
    void rejectsConfigInjection() {
        Presentation p;
        QString error;
        p.fontFamily = QStringLiteral("Sans\nexec = evil");
        QVERIFY(!renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error));
        p.fontFamily = QStringLiteral("Sans");
        QVERIFY(!renderNative(p, Target::Lock, QStringLiteral("/usr/bin/$USER"), error));
        QVERIFY(!renderNative(p, Target::Lock, QStringLiteral("clock"), error));
        p.outputs = {{QStringLiteral("DP-1"), {960, 540}, QStringLiteral("/tmp/#invalid"), {}}};
        QVERIFY(!renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error));
        p.outputs = {{QStringLiteral("DP-1\n}"), {960, 540}, {}, {}}};
        QVERIFY(!renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error));
        p.outputs = {{QStringLiteral("DP-1"), {960, 540}, {}, {}}, {QStringLiteral("DP-1"), {960, 540}, {}, {}}};
        QVERIFY(!renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error));
    }
    void authenticationStatusRemainsReadable() {
        for (const bool border : {false, true}) {
            Presentation p;
            p.borderEnabled = border;
            p.palette[QStringLiteral("canvas")] = {1, 1, 1, 1};
            p.palette[QStringLiteral("card")] = {1, 1, 1, 1};
            p.palette[QStringLiteral("onSurface")] = {0, 0, 0, 1};
            p.palette[QStringLiteral("primary")] = {1, 1, 1, 0};
            p.palette[QStringLiteral("error")] = {1, 1, 1, 1};
            p.palette[QStringLiteral("warning")] = {1, 1, 1, 0};
            QString error;
            const auto output = renderNative(p, Target::Lock, QStringLiteral("/usr/bin/clock"), error);
            QVERIFY(output);
            QVERIFY(output->contains("swap_font_color = true"));
            QVERIFY(output->contains("check_color = rgba(000000ff)"));
            QVERIFY(output->contains("fail_color = rgba(000000ff)"));
            QVERIFY(output->contains("capslock_color = rgba(000000ff)"));
        }
    }
};
QTEST_GUILESS_MAIN(LockPresentationTest)
#include "lock_presentation_test.moc"
