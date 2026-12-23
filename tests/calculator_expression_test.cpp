#include "calculatord/expression.h"

#include <QTest>

#include <limits>

using HyprShelld::Calculator::evaluate;

class CalculatorExpressionTest final : public QObject
{
    Q_OBJECT

private slots:
    void arithmetic_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");
        QTest::addColumn<bool>("approximate");
        QTest::newRow("signed zero") << "-0.00" << "0" << false;
        QTest::newRow("decimals") << "0.1+0.2" << "0.3" << false;
        QTest::newRow("leading zeroes") << "  00009.+ .05 " << "9.05" << false;
        QTest::newRow("scientific") << "2.5e+02 - .25E2" << "225" << false;
        QTest::newRow("precedence") << "(12+4)× 3−9÷ 2" << "43.5" << false;
        QTest::newRow("order") << "8/4*3" << "6" << false;
        QTest::newRow("unary") << "-2^2" << "-4" << false;
        QTest::newRow("signed powers") << "(-2)^-3" << "-0.125" << false;
        QTest::newRow("associativity") << "2^3^2" << "512" << false;
        QTest::newRow("percentage") << "35%" << "0.35" << false;
        QTest::newRow("markup") << "200+10%" << "220" << false;
        QTest::newRow("repeated") << "200+10%-10%" << "198" << false;
        QTest::newRow("discount") << "100+(-20%)" << "80" << false;
        QTest::newRow("rate") << "100*5%" << "5" << false;
        QTest::newRow("divide by rate") << "15/5%" << "300" << false;
        QTest::newRow("fraction") << "1/3*3" << "1" << false;
        QTest::newRow("recurring") << "2/3" << "0.6666666666666667" << true;
        QTest::newRow("precision") << "100000000000000000001-1e20" << "1" << false;
        QTest::newRow("root") << "sqrt(3^2+4^2)" << "5" << false;
        QTest::newRow("fraction root") << "√(1/4)" << "0.5" << false;
        QTest::newRow("irrational") << "sqrt(2)" << "1.414213562373095" << true;
        QTest::newRow("tiny") << "1e−4096" << "1e-4096" << false;
        QTest::newRow("huge") << "10^4096" << "1e4096" << false;
        QTest::newRow("exact difference") << "1e4096+0.25-1e4096" << "0.25" << false;
        QTest::newRow("intermediate") << "1e4096*1e4096/1e4096" << "1e4096" << false;
    }

    void arithmetic()
    {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QFETCH(bool, approximate);
        const auto result = evaluate(input);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QCOMPARE(result.value, expected);
        QCOMPARE(result.approximate, approximate);
        const auto again = evaluate(result.value);
        QCOMPARE(again.value, expected);
        QVERIFY(!again.approximate);
    }

    void rounding()
    {
        QCOMPARE(evaluate("1/3", 34).value, "0." + QString(34, '3'));
        QCOMPARE(evaluate("1.25", 2).value, "1.2");
        QCOMPARE(evaluate("-1.35", 2).value, "-1.4");
        QCOMPARE(evaluate("9.995", 3).value, "10");
        QCOMPARE(evaluate("999.9", 3).value, "1e3");
        QCOMPARE(evaluate("1.234567890123456789e-1234", 8).value, "1.2345679e-1234");
        QCOMPARE(evaluate("1/3", std::numeric_limits<int>::max()).value, "0." + QString(50, '3'));
        QCOMPARE(evaluate("1/3", std::numeric_limits<int>::min()).value, "0.3");
        QVERIFY(evaluate("1.225", 3).approximate);
        QVERIFY(!evaluate("1.2", 3).approximate);
    }

    void rejectionAndRecovery()
    {
        const QStringList invalid{
            "", "  ", ".", "1.2.3", "1,23", "()", "1e", "1e+", "1 e3", "1e 5", "1e9999999999", "2**4",
            "4 +", "10%%", "2 4", "(1", "2)", "2(3)", "0^0", "0^(-2)", "4^0.5", "3/(2-2)", "sqrt(-1)",
            "sqrt", "√3", "1 + text", "1;2", "Infinity", "0x10", "0/0", "1e4096*10", "1e-4096/10",
            "2^4097", "2^2^100", "(1e4096)^4096", QString(1025, '1'), QString(1023, '-') + "1",
            QString(100, '(') + "0" + QString(100, ')'), QStringLiteral("1\0+2")};
        for (const auto &input : invalid) {
            const auto result = evaluate(input);
            QVERIFY2(!result.error.isEmpty(), qPrintable(input));
            QVERIFY(result.value.isEmpty());
            QVERIFY(!result.approximate);
        }
        QCOMPARE(evaluate("2+2").value, "4");
    }

    void limits()
    {
        QCOMPARE(evaluate(QString(64, '(') + "3" + QString(64, ')')).value, "3");
        QVERIFY(!evaluate(QString(65, '(') + "3" + QString(65, ')')).error.isEmpty());
        QCOMPARE(evaluate(QString(1024, '0')).value, "0");
        QCOMPARE(evaluate(QString("1+").repeated(511) + "1").value, "512");
        for (int i = 1; i <= 1000; ++i) {
            const auto expression = QString("(%1/17)*17-%1").arg(i);
            QCOMPARE(evaluate(expression).value, "0");
            QVERIFY(!evaluate(QString("(%1e4096)^4096").arg(i)).error.isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(CalculatorExpressionTest)
#include "calculator_expression_test.moc"
