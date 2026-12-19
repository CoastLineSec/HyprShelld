#include "maps.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QTest>
#include <QUrlQuery>

using namespace HyprShelld;

class MapsTest final : public QObject {
    Q_OBJECT
    Maps maps;
    QList<QUrl> launched;

public slots:
    void capture(const QUrl &url) { launched.append(url); }

private slots:
    void initTestCase()
    {
        QDesktopServices::setUrlHandler("https", this, "capture");
    }
    void cleanupTestCase()
    {
        QDesktopServices::unsetUrlHandler("https");
    }
    void init() { launched.clear(); }

    void destinations_data()
    {
        QTest::addColumn<QString>("provider");
        QTest::addColumn<bool>("directions");
        QTest::addColumn<QByteArray>("prefix");
        QTest::newRow("apple-search") << "apple" << false << QByteArray("https://maps.apple.com/search?query=");
        QTest::newRow("apple-directions") << "apple" << true << QByteArray("https://maps.apple.com/directions?destination=");
        QTest::newRow("google-search") << "google" << false << QByteArray("https://www.google.com/maps/search/?api=1&query=");
        QTest::newRow("google-directions") << "google" << true << QByteArray("https://www.google.com/maps/dir/?api=1&destination=");
    }
    void destinations()
    {
        QFETCH(QString, provider);
        QFETCH(bool, directions);
        QFETCH(QByteArray, prefix);
        const auto address = QStringLiteral("  Café + Hall #4\n München &destination=Paris %26?  ");
        QVERIFY(maps.canOpen(address));
        QVERIFY(launched.isEmpty());
        QVERIFY(maps.open(provider, address, directions));
        QCOMPARE(launched.size(), 1);
        const auto url = launched.first();
        QCOMPARE(url.toEncoded(), prefix + "Caf%C3%A9%20%2B%20Hall%20%234%20M%C3%BCnchen%20%26destination%3DParis%20%2526%3F");
        QVERIFY(!url.hasFragment());
        const QUrlQuery query(url);
        QCOMPARE(query.queryItems().size(), provider == "apple" ? 1 : 2);
        QCOMPARE(query.queryItemValue(directions ? "destination" : "query", QUrl::FullyDecoded), address.simplified());
    }

    void coordinates()
    {
        QVERIFY(maps.open("apple", "42.33, -83.04", false));
        QVERIFY(maps.open("google", "-90, 180", true));
        QCOMPARE(launched.size(), 2);
        QCOMPARE(launched.first().toEncoded(), QByteArray("https://maps.apple.com/place?coordinate=42.33%2C-83.04"));
        QCOMPARE(launched.last().toEncoded(), QByteArray("https://www.google.com/maps/dir/?api=1&destination=-90%2C180"));
    }

    void rejectsUnreviewableDestinations()
    {
        const QStringList rejected{
            "", "   ", ",,,", "https://meeting.test", "Join at https://meeting.test/private",
            "www.example.test", "meet.example.test/room", "javascript:alert(1)", "file:///tmp",
            "alice@example.test", "50, 181", "-90.01,0", "45,1,2", "45.2;23.1",
            QStringLiteral("Main\u202e St"), QStringLiteral("Street\0Hidden"),
            QString(513, u'x'), QString(260, QChar(0x754c))
        };
        for (const auto &destination : rejected) {
            QVERIFY2(!maps.canOpen(destination), qPrintable(destination));
            QVERIFY(!maps.open("apple", destination, false));
            QVERIFY(!maps.open("google", destination, true));
        }
        for (const auto *provider : {"ask", "APPLE", "google.test", "https://example.test"})
            QVERIFY(!maps.open(provider, "Detroit", true));
        QVERIFY(launched.isEmpty());
    }

    void copyWithoutLookup()
    {
        const QString address = QStringLiteral("45 Maple St\nDetroit, MI");
        maps.copy(address);
        QCOMPARE(QGuiApplication::clipboard()->text(), address);
        QVERIFY(launched.isEmpty());
    }
};

QTEST_MAIN(MapsTest)
#include "maps_test.moc"
