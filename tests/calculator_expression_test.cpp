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

    void scientific()
    {
        QCOMPARE(evaluate("sin(30)").value, "0.5");
        QCOMPARE(evaluate("cos(60)").value, "0.5");
        QCOMPARE(evaluate("tan(45)").value, "1");
        QCOMPARE(evaluate("sin(180)").value, "0");
        QCOMPARE(evaluate("cos(-270)").value, "0");
        QCOMPARE(evaluate("asin(1)").value, "90");
        QCOMPARE(evaluate("acos(-1)").value, "180");
        QCOMPARE(evaluate("atan(-1)").value, "-45");
        QCOMPARE(evaluate("sin(30+360*1e4096)").value, "0.5");
        QCOMPARE(evaluate("sin(-1e-350)").value, "-1.74532925199433e-352");
        QCOMPARE(evaluate("tan(90+1e-120)").value, "-5.729577951308232e121");
        QCOMPARE(evaluate("1/ln(1+1e-100)").value, "1e100");
        QCOMPARE(evaluate("log(1000)").value, "3");
        QCOMPARE(evaluate("ln(e)").value, "1");
        QCOMPARE(evaluate("exp(0)").value, "1");
        QCOMPARE(evaluate("e^1000").value, evaluate("exp(1000)").value);
        QCOMPARE(evaluate("exp(1)").value, "2.718281828459045");
        QCOMPARE(evaluate("cbrt(-8)").value, "-2");
        QCOMPARE(evaluate("∛(-1/8)").value, "-0.5");
        QCOMPARE(evaluate("(-abs(-3))^2").value, "9");
        QCOMPARE(evaluate("2^3!").value, "64");
        QCOMPARE(evaluate("0!").value, "1");
        QCOMPARE(evaluate("5!+4!").value, "144");
        QCOMPARE(evaluate("1000!").value, "4.023872600770938e2567");
        QCOMPARE(evaluate("4^0.5").value, "2");
        QVERIFY(!evaluate("4^0.5").approximate);
        QCOMPARE(evaluate("64^(-1/3)").value, "0.25");
        QCOMPARE(evaluate("2^0.5").value, evaluate("sqrt(2)").value);
    }

    void quadrantReduction()
    {
        QCOMPARE(evaluate("sin(-390)").value, "-0.5");
        QCOMPARE(evaluate("cos(480)").value, "-0.5");
        QCOMPARE(evaluate("tan(-135)").value, "1");
        QCOMPARE(evaluate("tan(315)").value, "-1");
        QCOMPARE(evaluate("tan(-450-1e-4094)", 34).value, "5.729577951308232087679815481410517e4095");
        QCOMPARE(evaluate("cos(270-1e-4094)", 34).value, "-1.745329251994329576923690768488613e-4096");
        QVERIFY(!evaluate("tan(-270+360*1e4096)").error.isEmpty());

        // A near-limit expression used to spend seconds re-evaluating the
        // large constant part of each angle. Scale back into display range.
        const QString tangent = QStringLiteral("tan(90+1e-4096)");
        const QString input = "(" + (tangent + "+").repeated(62) + tangent + ")*1e-4096";
        const auto result = evaluate(input, 34);
        QCOMPARE(result.value, "-3609.634109324186215238283753288626");
        QVERIFY(result.approximate);
        QCOMPARE(evaluate(QString("sin(180-1e-4096)+").repeated(59) + "sin(180-1e-4096)", 34).value,
                 "1.047197551196597746154214461093168e-4096");
    }

    void endpointPrecision()
    {
        QCOMPARE(evaluate("ln(1-1e-4096)", 34).value, "-1e-4096");
        QCOMPARE(evaluate("log(1+1e-4096)*1e4096", 34).value, "0.4342944819032518276511289189166051");
        QCOMPARE(evaluate("acos(1-1e-4096)", 16, false).value, "1.414213562373095e-2048");
        QCOMPARE(evaluate("asin(-1+1e-4096)").value, "-90");
        QCOMPARE(evaluate("atan(1+1e-4096)").value, "45");
    }

    void radians()
    {
        const auto radians = [](const QString &input) { return evaluate(input, 16, false); };
        QCOMPARE(radians("pi").value, "3.141592653589793");
        QCOMPARE(radians("π").value, radians("pi").value);
        QVERIFY(radians("pi").approximate);
        QCOMPARE(radians("sin(π/6)").value, "0.5");
        QCOMPARE(radians("cos(pi/2)").value, "0");
        QCOMPARE(radians("tan(-π)").value, "0");
        QCOMPARE(radians("asin(1)").value, "1.570796326794897");
        QCOMPARE(radians("atan(1)").value, "0.7853981633974483");
        QCOMPARE(radians("acos(-1)").value, radians("pi").value);
        QCOMPARE(radians("sin(1)").value, "0.8414709848078965");
        QCOMPARE(radians("sin(1e4096)").value, "0.7714409750780569");
        QVERIFY(!radians("tan(-π/2)").error.isEmpty());
        QVERIFY(!radians("tan(3*pi/2)").error.isEmpty());
        QVERIFY(!radians("tan(asin(1))").error.isEmpty());
    }

    void scientificErrors()
    {
        const QStringList invalid{"tan(90)", "tan(-90)", "tan(450)", "asin(1.001)", "acos(-2)",
                                  "asin(1+1e-200)", "log(-1)", "ln(0)", "(-2)^0.2", "0^0.1",
                                  "2.5!", "(-1)!", "1001!", "3!!", "exp(1e4096)", "exp(-1e4096)",
                                  "(1e4096)^4095.5", "1e-4096^4000.1", "sin()", "missing(1)", "2pi"};
        for (const auto &input : invalid) {
            const auto result = evaluate(input);
            QVERIFY2(!result.error.isEmpty(), qPrintable(input));
            QVERIFY(result.value.isEmpty());
        }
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
            "4 +", "10%%", "2 4", "(1", "2)", "2(3)", "0^0", "0^(-2)", "(-4)^0.5", "3/(2-2)", "sqrt(-1)",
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
