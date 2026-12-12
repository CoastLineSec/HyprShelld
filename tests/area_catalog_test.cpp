#include "coordinator/components/area_catalog.h"

#include <QBuffer>
#include <QTest>
#include <limits>

namespace {

HyprShelld::AreaCatalog readCatalog(QByteArray bytes)
{
    QBuffer input(&bytes);
    if (!input.open(QIODevice::ReadOnly))
        return {};
    return HyprShelld::AreaCatalog::read(input);
}

class AreaCatalogTest final : public QObject {
    Q_OBJECT
private slots:
    void returnsOnlyNearbyCityNames()
    {
        const auto catalog = readCatalog(R"(<gweather format="1.0"><region><country><state>
            <location><name>Exact street or station</name><coordinates>30 20</coordinates></location>
            <city><_name>Harbor</_name><coordinates>30.03 20.02</coordinates></city>
            <city><name xml:lang="fr">Wrong translation</name><name>West</name><coordinates>30 19</coordinates></city>
            <city><_name>Malformed</_name><coordinates>north east</coordinates></city>
            </state></country></region></gweather>)");
        QCOMPARE(catalog.labelFor(30.001, 19.994, 2), QStringLiteral("Harbor area"));
        QCOMPARE(catalog.labelFor(30.041, 20.042, 3000), QStringLiteral("Harbor area"));
        QCOMPARE(catalog.labelFor(30, 19, 3000), QStringLiteral("West area"));
        QVERIFY(catalog.labelFor(0, 0, 100).isEmpty());
        QVERIFY(catalog.labelFor(30, 20, 49000).isEmpty());
        QVERIFY(catalog.labelFor(30, 20, -1).isEmpty());
        QVERIFY(catalog.labelFor(91, 20, 500).isEmpty());
        QVERIFY(catalog.labelFor(30, 181, 500).isEmpty());
        QVERIFY(catalog.labelFor(30, 20, std::numeric_limits<double>::quiet_NaN()).isEmpty());
    }

    void crossesTheDateLine()
    {
        const auto catalog = readCatalog(R"(<gweather format="1.0"><region><country>
            <city><name>East</name><coordinates>45 179.95</coordinates></city>
            <city><name>West</name><coordinates>45 -177</coordinates></city>
            </country></region></gweather>)");
        QCOMPARE(catalog.labelFor(45, -179.98, 1500), QStringLiteral("East area"));
    }

    void rejectsPartialAndUnknownCatalogs()
    {
        QVERIFY(readCatalog(R"(<gweather format="2"/>)").isEmpty());
        QVERIFY(readCatalog(R"(<gweather format="1.0"><region><country>
            <city><name>Partial</name><coordinates>45 0</coordinates></city>)").isEmpty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(AreaCatalogTest)
#include "area_catalog_test.moc"
