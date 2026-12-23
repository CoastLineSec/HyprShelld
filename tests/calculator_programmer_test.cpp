#include "calculatord/programmer.h"

#include <QRandomGenerator>
#include <QTest>

#include <limits>

using HyprShelld::Calculator::Programmer;

class CalculatorProgrammerTest final : public QObject
{
    Q_OBJECT

    Programmer engine;

    QString compute(const QString &left, const QString &op, const QString &right, int base = 10,
                    int width = 8, bool signedMode = false) const
    {
        return engine.compute(left, op, right, base, width, signedMode).value("value").toString();
    }

private slots:
    void allRepresentations()
    {
        const auto result = engine.compute("0xfF", {}, {}, 16, 8, true);
        QCOMPARE(result.value("value"), "FF");
        QCOMPARE(result.value("hex"), "FF");
        QCOMPARE(result.value("decimal"), "-1");
        QCOMPARE(result.value("octal"), "377");
        QCOMPARE(result.value("binary"), "11111111");
        QVERIFY(result.value("error").toString().isEmpty());
        QCOMPARE(compute("0B1011", {}, {}, 2), "00001011");
        QCOMPARE(compute("0o015", {}, {}, 8), "15");
        QCOMPARE(compute(" 0XF ", {}, {}, 16), "F");
        QCOMPARE(compute("0B", {}, {}, 16), "B");
        QCOMPARE(compute("000", {}, {}), "0");
        QCOMPARE(compute("−0", {}, {}, 10, 8, true), "0");
        QCOMPARE(compute("+127", {}, {}, 10, 8, true), "127");
        QCOMPARE(compute("0b" + QString(64, '1'), {}, {}, 2, 64), QString(64, '1'));
    }

    void wordBoundaries()
    {
        QCOMPARE(compute("127", "+", "1", 10, 8, true), "-128");
        QCOMPARE(compute("-128", "-", "1", 10, 8, true), "127");
        QCOMPARE(compute("-128", "*", "-1", 10, 8, true), "-128");
        QCOMPARE(compute("0", "-", "1"), "255");
        QCOMPARE(compute("255", "+", "1"), "0");
        QCOMPARE(compute("255", "*", "255"), "1");
        QCOMPARE(compute("65535", "+", "1", 10, 16), "0");
        QCOMPARE(compute("2147483647", "+", "1", 10, 32, true), "-2147483648");
        QCOMPARE(compute("9007199254740993", "+", "2", 10, 64), "9007199254740995");
        QCOMPARE(compute("18446744073709551615", "+", "1", 10, 64), "0");
        QCOMPARE(compute("18446744073709551615", "*", "18446744073709551615", 10, 64), "1");
        QCOMPARE(compute("9223372036854775807", "+", "1", 10, 64, true), "-9223372036854775808");
        QCOMPARE(compute("-9223372036854775808", "-", "1", 10, 64, true), "9223372036854775807");
        QCOMPARE(compute("0", "TOGGLE", "63", 10, 64, true), "-9223372036854775808");
        QCOMPARE(compute("-9223372036854775808", "TOGGLE", "63", 10, 64, true), "0");
        QCOMPARE(compute("9223372036854775808", "SHR", "63", 10, 64), "1");
        QCOMPARE(compute("-9223372036854775808", "SHR", "63", 10, 64, true), "-1");
    }

    void bitOperations()
    {
        QCOMPARE(compute("0xaa", "AND", "0x0F", 16), "A");
        QCOMPARE(compute("0xC0", "OR", "0xF", 16), "CF");
        QCOMPARE(compute("0xaa", "XOR", "0xFF", 16), "55");
        QCOMPARE(compute("0", "NOT", {}, 16), "FF");
        QCOMPARE(compute("F0", "SHR", "4", 16, 8, true), "FF");
        QCOMPARE(compute("F0", "SHR", "4", 16), "F");
        QCOMPARE(compute("-3", "SHR", "1", 10, 8, true), "-2");
        QCOMPARE(compute("-3", "SHR", "0", 10, 8, true), "-3");
        QCOMPARE(compute("1", "SHL", "10", 16, 16), "400");
        QCOMPARE(compute("1", "SHL", "10", 2, 16), "0000010000000000");
        QCOMPARE(compute("0", "TOGGLE", "0", 16), "1");
        QCOMPARE(compute("0", "TOGGLE", "10", 16, 16), "400");
    }

    void invalidInput()
    {
        for (const auto &bad : QStringList{"", " ", "256", "-1", "1.5", "1e2", "+", "++1", "1 0",
                                           "1+2", "0b1", "0x5", "٣", QString(67, '0')}) {
            const auto response = engine.compute(bad, {}, {}, 10, 8, false);
            QVERIFY2(!response.value("error").toString().isEmpty(), qPrintable(bad));
            for (const auto *key : {"value", "decimal", "binary", "octal", "hex"})
                QVERIFY(response.contains(key) && response.value(key).toString().isEmpty());
        }
        QVERIFY(compute("F", {}, {}, 12).isEmpty());
        QVERIFY(compute("1", {}, {}, 10, 0).isEmpty());
        QVERIFY(compute("1", {}, {}, 10, 65).isEmpty());
        QVERIFY(compute("1", "xor", "1").isEmpty());
        QVERIFY(compute("128", {}, {}, 10, 8, true).isEmpty());
        QVERIFY(compute("-129", {}, {}, 10, 8, true).isEmpty());
        QVERIFY(compute("18446744073709551616", {}, {}, 10, 64).isEmpty());
        QVERIFY(compute("9223372036854775808", {}, {}, 10, 64, true).isEmpty());
        QVERIFY(compute("-9223372036854775809", {}, {}, 10, 64, true).isEmpty());
        QVERIFY(compute("100", "AND", "1", 16).isEmpty());
        QVERIFY(compute("FF", "+", "100", 16).isEmpty());
        QVERIFY(compute("0x", {}, {}, 16).isEmpty());
        QVERIFY(compute("-1", {}, {}, 16, 8, true).isEmpty());
        QVERIFY(compute("1", "AND", "2", 2).isEmpty());
        QVERIFY(compute("0o8", {}, {}, 8).isEmpty());
        for (const auto *op : {"SHR", "SHL", "TOGGLE"}) {
            for (const auto &bad : QStringList{"", "-1", "8", "0x1", "F", QString(67, '0')})
                QVERIFY(compute("1", op, bad, 16).isEmpty());
            QVERIFY(compute("1", op, "64", 16, 64).isEmpty());
        }
    }

    void randomized()
    {
        QRandomGenerator random(0xb812dc);
        for (const int width : {8, 16, 32, 64}) {
            const quint64 mask = std::numeric_limits<quint64>::max() >> (64 - width);
            for (const bool signedMode : {false, true}) {
                for (int i = 0; i < 250; ++i) {
                    const quint64 a = random.generate64() & mask;
                    const quint64 b = random.generate64() & mask;
                    const int count = random.bounded(width);
                    auto signedValue = [width](quint64 value) {
                        return static_cast<qint64>(value << (64 - width)) >> (64 - width);
                    };
                    const int base = QList<int>{2, 8, 10, 16}.at(i % 4);
                    auto format = [&](quint64 value) {
                        if (base == 10 && signedMode)
                            return QString::number(signedValue(value));
                        return QString::number(value, base);
                    };
                    const auto right = signedMode ? quint64(signedValue(a) >> count) : a >> count;
                    const QMap<QString, quint64> expected{
                        {"AND", a & b}, {"OR", a | b}, {"XOR", a ^ b}, {"NOT", ~a},
                        {"+", a + b}, {"-", a - b}, {"*", a * b}, {"SHL", a << count},
                        {"SHR", right}, {"TOGGLE", a ^ (quint64(1) << count)}};
                    for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
                        const auto &op = it.key();
                        const bool shift = op == "SHL" || op == "SHR" || op == "TOGGLE";
                        const auto rhs = shift ? QString::number(count) : format(b);
                        const auto result = engine.compute(format(a), op, rhs, base, width, signedMode);
                        QVERIFY(result.value("error").toString().isEmpty());
                        QCOMPARE(result.value("binary").toString().size(), width);
                        QCOMPARE(result.value("hex").toString().toULongLong(nullptr, 16), it.value() & mask);
                        if (signedMode)
                            QCOMPARE(result.value("decimal").toString().toLongLong(), signedValue(it.value()));
                    }
                }
            }
        }
    }
};

QTEST_GUILESS_MAIN(CalculatorProgrammerTest)
#include "calculator_programmer_test.moc"
