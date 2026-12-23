#include "calculatord/units.h"

#include <QLocale>
#include <QTest>

using HyprShelld::Calculator::UnitConverter;

class CalculatorUnitsTest final : public QObject
{
    Q_OBJECT

    UnitConverter converter;
    const QLocale initialLocale;

    QString value(int group, int from, int to, const QString &input, int precision = 16) const
    {
        return converter.convert(group, from, to, input, precision).value("value").toString();
    }

private slots:
    void init() { QLocale::setDefault(QLocale::c()); }
    void cleanup() { QLocale::setDefault(initialLocale); }

    void categories()
    {
        const auto names = converter.categories();
        QCOMPARE(names.size(), 12);
        QCOMPARE(names.first(), "Length");
        for (int i = 0; i < names.size(); ++i) {
            auto list = converter.units(i);
            QVERIFY(list.size() >= 2);
            QCOMPARE(list.removeDuplicates(), 0);
        }
        QVERIFY(converter.units(-1).isEmpty());
        QVERIFY(converter.units(names.size()).isEmpty());
        QCOMPARE(value(0, 0, 1, "1"), "3.280839895013123");
        QVERIFY(converter.convert(0, 0, 1, "1", 16).value("approximate").toBool());
        QCOMPARE(value(0, 1, 0, "1"), "0.3048");
        QVERIFY(!converter.convert(0, 1, 0, "1", 16).value("approximate").toBool());
        QCOMPARE(value(0, 5, 6, "25.4"), "1");
        QCOMPARE(value(0, 6, 1, "12"), "1");
    }

    void temperatures()
    {
        QCOMPARE(value(1, 0, 1, "0"), "32");
        QCOMPARE(value(1, 1, 0, "212"), "100");
        QCOMPARE(value(1, 1, 0, "−40"), "-40");
        QCOMPARE(value(1, 0, 2, "-273.15"), "0");
        QCOMPARE(value(1, 1, 3, "-459.67"), "0");
        QCOMPARE(value(1, 3, 0, "0"), "-273.15");
        QCOMPARE(value(1, 1, 2, "32"), "273.15");
        QCOMPARE(value(1, 0, 1, "37"), "98.6");
        QVERIFY(value(1, 0, 1, "-273.1500000000000000000000001", 10).isEmpty());
        QVERIFY(value(1, 1, 1, "-459.68").isEmpty());
        QVERIFY(value(1, 2, 0, "-1e-100").isEmpty());
        QVERIFY(value(1, 3, 2, "-0.1").isEmpty());
    }

    void knownValues()
    {
        QCOMPARE(value(2, 1, 0, "1"), "0.45359237");
        QCOMPARE(value(3, 8, 1, "1"), "43560");
        QCOMPARE(value(4, 1, 0, "1"), "3.785411784");
        QCOMPARE(value(4, 2, 0, "1"), "4.54609");
        QCOMPARE(value(4, 1, 10, "1"), "128");
        QCOMPARE(value(4, 2, 14, "1"), "160");
        QCOMPARE(value(4, 9, 12, "1"), "48");
        QCOMPARE(value(5, 1, 0, "60"), "96.56064");
        QCOMPARE(value(6, 6, 2, "1"), "604800");
        QCOMPARE(value(7, 0, 1, "1"), "3600000");
        QCOMPARE(value(8, 5, 0, "1"), "735.49875");
        QCOMPARE(value(9, 5, 6, "1"), "760");
        QCOMPARE(value(9, 1, 0, "1"), "6.894757293168361");
        QCOMPARE(value(10, 0, 3, "1"), "1000000000");
        QCOMPARE(value(10, 1, 3, "1"), "1073741824");
        QCOMPARE(value(10, 3, 2, "1"), "8");
        QCOMPARE(value(11, 0, 1, "180"), "3.141592653589793");
        QCOMPARE(value(11, 1, 1, "2"), "2");
        QVERIFY(!converter.convert(11, 1, 1, "2", 16).value("approximate").toBool());
        QCOMPARE(value(11, 2, 0, ".5"), "180");
    }

    void roundTrips()
    {
        for (int i = 0; i < converter.categories().size(); ++i) {
            const int count = converter.units(i).size();
            for (int j = 0; j < count; ++j) {
                for (int k = 0; k < count; ++k) {
                    const auto converted = value(i, j, k, "12.3456789", 34);
                    QVERIFY(!converted.isEmpty());
                    QCOMPARE(value(i, k, j, converted, 16), "12.3456789");
                }
            }
        }
    }

    void localeAndValidation()
    {
        QCOMPARE(value(0, 0, 1, "1", 10), "3.280839895");
        QCOMPARE(value(0, 0, 2, " +.1E+4 "), "1");
        for (const auto &bad : QStringList{"", ",", "1,23", "1e", "1e-", "3+4", "1%", "(5)", "4 m",
                                           "1 000", "pi", "exp(1)", "1e50000", "1\n2", QString(257, '1')}) {
            const auto response = converter.convert(1, 0, 1, bad, 16);
            QVERIFY(!response.value("error").toString().isEmpty());
            QVERIFY(response.value("value").toString().isEmpty());
        }
        QVERIFY(value(-1, 0, 1, "1").isEmpty());
        QVERIFY(value(12, 0, 1, "1").isEmpty());
        QVERIFY(value(0, -1, 1, "1").isEmpty());
        QVERIFY(value(0, 0, 100, "1").isEmpty());
        QLocale::setDefault(QLocale("de_DE"));
        QCOMPARE(value(0, 0, 2, "1,5e3"), "1,5");
        QCOMPARE(value(0, 0, 2, "1.5e3"), "1,5");
        QVERIFY(value(0, 0, 2, "1.005,3").isEmpty());
    }
};

QTEST_GUILESS_MAIN(CalculatorUnitsTest)
#include "calculator_units_test.moc"
