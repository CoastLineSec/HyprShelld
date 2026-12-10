#include "configd/time_zone_resolver.h"

#include <QtTest>
#include <limits>

using HyprShelld::resolveTimeZone;

class TimeZoneResolverTest : public QObject {
    Q_OBJECT
private slots:
    void land()
    {
        QCOMPARE(resolveTimeZone(37.7749, -122.4194, 100), "America/Los_Angeles");
        QCOMPARE(resolveTimeZone(51.5072, -0.1276, 1000), "Europe/London");
        QCOMPARE(resolveTimeZone(27.7172, 85.3240, 500), "Asia/Kathmandu");
        QCOMPARE(resolveTimeZone(-33.8688, 151.2093, 500), "Australia/Sydney");
        QCOMPARE(resolveTimeZone(42.3314, -83.0458, 50), "America/Detroit");
        QCOMPARE(resolveTimeZone(42.3001, -83.0165, 50), "America/Toronto");
        // The same fix straddles the Detroit River at lower accuracy.
        QVERIFY(resolveTimeZone(42.3314, -83.0458, 8000).isEmpty());
    }
    void uncertain()
    {
        QVERIFY(resolveTimeZone(0, 0, 20).isEmpty());
        QVERIFY(resolveTimeZone(91, 0, 100).isEmpty());
        QVERIFY(resolveTimeZone(55, 181, 100).isEmpty());
        QVERIFY(resolveTimeZone(51, 0, -1).isEmpty());
        QVERIFY(resolveTimeZone(51, 0, 20001).isEmpty());
        QVERIFY(resolveTimeZone(51, 0, std::numeric_limits<double>::quiet_NaN()).isEmpty());
        QVERIFY(resolveTimeZone(51, 179.9999, 100).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TimeZoneResolverTest)
#include "time_zone_resolver_test.moc"
