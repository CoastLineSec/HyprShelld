#include "time_formatter.h"

#include "config/time_preferences.h"

#include <QSignalSpy>
#include <QTimeZone>
#include <QtTest>

using HyprShelld::TimeFormatter;

class TimeFormatterTest final : public QObject {
    Q_OBJECT
private slots:
    void hourCycleAndPadding_data()
    {
        QTest::addColumn<int>("hour");
        QTest::addColumn<QString>("twelve");
        QTest::addColumn<QString>("twentyFour");
        QTest::newRow("midnight") << 0 << "12:05 AM" << "00:05";
        QTest::newRow("morning") << 1 << "1:05 AM" << "01:05";
        QTest::newRow("single-digit") << 9 << "9:05 AM" << "09:05";
        QTest::newRow("noon") << 12 << "12:05 PM" << "12:05";
        QTest::newRow("afternoon") << 13 << "1:05 PM" << "13:05";
        QTest::newRow("last-hour") << 23 << "11:05 PM" << "23:05";
    }

    void hourCycleAndPadding()
    {
        QFETCH(int, hour);
        QFETCH(QString, twelve);
        QFETCH(QString, twentyFour);
        TimeFormatter formatter;
        formatter.setLocaleName(QStringLiteral("en_US"));
        const QDateTime value(QDate(2026, 9, 12), QTime(hour, 5, 9), QTimeZone::UTC);
        formatter.setHourCycle(QStringLiteral("12h"));
        QVERIFY(!formatter.leadingZero());
        QVERIFY(formatter.showPeriod());
        QCOMPARE(formatter.formatTime(value).simplified(), twelve);
        const auto withoutPeriod = twelve.section(QLatin1Char(' '), 0, 0);
        formatter.setShowPeriod(false);
        QCOMPARE(formatter.formatTime(value), withoutPeriod);
        QCOMPARE(formatter.formatAccessibleTime(value).simplified(), twelve);
        const auto paddedTwelve = withoutPeriod.section(QLatin1Char(':'), 0, 0)
            .rightJustified(2, QLatin1Char('0')) + QStringLiteral(":05:09");
        formatter.setLeadingZero(true);
        QCOMPARE(formatter.formatTime(value, true), paddedTwelve);
        QCOMPARE(formatter.formatAccessibleTime(value, true).simplified(),
                 paddedTwelve + QLatin1Char(' ') + twelve.section(QLatin1Char(' '), 1));
        formatter.setHourCycle(QStringLiteral("24h"));
        for (bool leadingZero : {false, true}) {
            formatter.setLeadingZero(leadingZero);
            for (bool showPeriod : {false, true}) {
                formatter.setShowPeriod(showPeriod);
                QCOMPARE(formatter.formatTime(value), twentyFour);
                QCOMPARE(formatter.formatTime(value, true), twentyFour + QStringLiteral(":09"));
                QCOMPARE(formatter.formatAccessibleTime(value), twentyFour);
            }
        }
    }

    void localizedDigitsAndSeparators()
    {
        TimeFormatter formatter;
        formatter.setLocaleName(QStringLiteral("ar_EG"));
        formatter.setHourCycle(QStringLiteral("12h"));
        const QLocale arabic(QStringLiteral("ar_EG"));
        const auto value = QDateTime(QDate(2026, 1, 1), QTime(13, 7, 9), QTimeZone::UTC);
        formatter.setLeadingZero(true);
        const auto rendered = formatter.formatTime(value, true);
        QVERIFY(rendered.contains(arabic.zeroDigit() + arabic.toString(1)));
        QVERIFY(rendered.contains(arabic.zeroDigit() + arabic.toString(7)));
        QVERIFY(rendered.contains(arabic.pmText()));
        QVERIFY(!rendered.contains(QStringLiteral("13")));
        QCOMPARE(formatter.localizedNumber(7, 2), arabic.zeroDigit() + arabic.toString(7));
        QCOMPARE(formatter.localizedNumber(2026), QStringLiteral("٢٠٢٦"));
        QCOMPARE(formatter.dayPeriods(), QStringList({arabic.amText(), arabic.pmText()}));

        formatter.setLocaleName(QStringLiteral("fi_FI"));
        formatter.setHourCycle(QStringLiteral("24h"));
        QCOMPARE(formatter.timeSeparator(), QStringLiteral("."));
        QCOMPARE(formatter.formatTime(value, true), QStringLiteral("13.07.09"));
    }

    void calendarDateAndLocaleOrder()
    {
        const auto instant = QDateTime(QDate(2028, 3, 1), QTime(0, 5), QTimeZone::UTC);
        const auto evening = instant.toTimeZone(QTimeZone("America/New_York"));
        QCOMPARE(evening.date(), QDate(2028, 2, 29));

        TimeFormatter formatter;
        formatter.setLocaleName(QStringLiteral("en_US"));
        const QLocale american(QStringLiteral("en_US"));
        QCOMPARE(formatter.formatDate(evening, QStringLiteral("long")), american.toString(evening.date(), QLocale::LongFormat));
        QCOMPARE(formatter.formatDate(instant, QStringLiteral("short")), american.toString(instant.date(), QLocale::ShortFormat));
        QCOMPARE(formatter.formatDate(evening, QStringLiteral("custom"), QStringLiteral("yyyy-MM-dd")), QStringLiteral("2028-02-29"));
        QCOMPARE(formatter.stackedDate(evening), QStringLiteral("02\n29"));
        QCOMPARE(formatter.stackedDate(instant), QStringLiteral("03\n01"));

        formatter.setLocaleName(QStringLiteral("en_GB"));
        QCOMPARE(formatter.stackedDate(evening), QStringLiteral("29\n02"));
        formatter.setLocaleName(QStringLiteral("ar_EG"));
        QCOMPARE(formatter.stackedDate(evening), QStringLiteral("٢٩\n٠٢"));
        QVERIFY(formatter.formatDate({}, QStringLiteral("short")).isEmpty());
        QVERIFY(formatter.stackedDate({}).isEmpty());
    }

    void periodOrder()
    {
        TimeFormatter formatter;
        formatter.setHourCycle(QStringLiteral("12h"));
        for (const auto &name : {"zh_CN", "ko_KR", "ja_JP", "hu_HU"}) {
            formatter.setLocaleName(QString::fromLatin1(name));
            formatter.setShowPeriod(true);
            const QLocale locale(QString::fromLatin1(name));
            const auto value = QDateTime(QDate(2026, 1, 1), QTime(13, 7, 9), QTimeZone::UTC);
            const auto text = formatter.formatTime(value);
            QVERIFY(formatter.periodBeforeHour());
            QVERIFY2(text.startsWith(locale.pmText()), qPrintable(text));
            formatter.setShowPeriod(false);
            const auto hidden = formatter.formatTime(value);
            QVERIFY2(hidden.startsWith(locale.toString(1)), qPrintable(hidden));
            QVERIFY(!hidden.contains(locale.pmText()));
            QVERIFY(formatter.formatAccessibleTime(value).startsWith(locale.pmText()));
        }
    }

    void canonicalSchedulesNeverChange()
    {
        TimeFormatter formatter;
        formatter.setLocaleName(QStringLiteral("en_GB"));
        formatter.setHourCycle(QStringLiteral("12h"));
        QCOMPARE(formatter.formatMinutes(0).simplified(), QStringLiteral("12:00 am"));
        QCOMPARE(formatter.formatMinutes(13 * 60 + 7).simplified(), QStringLiteral("1:07 pm"));
        formatter.setLeadingZero(true);
        QCOMPARE(formatter.formatMinutes(13 * 60 + 7).simplified(), QStringLiteral("01:07 pm"));
        formatter.setShowPeriod(false);
        QCOMPARE(formatter.formatMinutes(13 * 60 + 7), QStringLiteral("01:07"));
        formatter.setLeadingZero(false);
        QCOMPARE(formatter.formatMinutes(13 * 60 + 7), QStringLiteral("1:07"));
        formatter.setHourCycle(QStringLiteral("24h"));
        QCOMPARE(formatter.formatMinutes(13 * 60 + 7), QStringLiteral("13:07"));
        QCOMPARE(formatter.formatMinutes(9 * 60 + 7), QStringLiteral("09:07"));
        QVERIFY(formatter.formatMinutes(-1).isEmpty());
        QVERIFY(formatter.formatMinutes(1440).isEmpty());
        QVERIFY(formatter.formatTime(QDateTime()).isEmpty());
        QVERIFY(formatter.formatAccessibleTime(QDateTime()).isEmpty());
        QVERIFY(formatter.formatDateTime(QDateTime()).isEmpty());
    }

    void dateAndDeclaredZoneSurviveFormatting_data()
    {
        QTest::addColumn<QByteArray>("zone");
        QTest::newRow("utc") << QByteArray("UTC");
        QTest::newRow("date-line") << QByteArray("Pacific/Kiritimati");
        QTest::newRow("quarter-hour") << QByteArray("Asia/Kathmandu");
        QTest::newRow("half-hour-dst") << QByteArray("Australia/Lord_Howe");
        QTest::newRow("us-dst") << QByteArray("America/New_York");
    }

    void dateAndDeclaredZoneSurviveFormatting()
    {
        QFETCH(QByteArray, zone);
        const QTimeZone timeZone(zone);
        QVERIFY(timeZone.isValid());
        const auto value = QDateTime(QDate(2026, 1, 1), QTime(0, 7, 9), timeZone);
        const auto original = value;
        TimeFormatter formatter;
        formatter.setLocaleName(QStringLiteral("en_US"));
        formatter.setHourCycle(QStringLiteral("24h"));
        const auto date = QLocale(QStringLiteral("en_US")).toString(value.date(), QLocale::ShortFormat);
        QCOMPARE(formatter.formatDateTime(value, true), date + QStringLiteral(" 00:07:09"));
        QCOMPARE(formatter.formatDateTime(value, false, true),
                 date + QStringLiteral(" 00:07 ") + value.timeZoneAbbreviation());
        formatter.setHourCycle(QStringLiteral("12h"));
        QCOMPARE(formatter.formatDateTime(value, false, true).simplified(),
                 date + QStringLiteral(" 12:07 AM ") + value.timeZoneAbbreviation());
        formatter.setShowPeriod(false);
        QCOMPARE(formatter.formatDateTime(value, true, true),
                 date + QStringLiteral(" 12:07:09 ") + value.timeZoneAbbreviation());
        const auto morning = value.addSecs(9 * 60 * 60);
        QCOMPARE(formatter.formatDateTime(morning, false), date + QStringLiteral(" 9:07"));
        formatter.setLeadingZero(true);
        QCOMPARE(formatter.formatDateTime(morning, false), date + QStringLiteral(" 09:07"));
        QCOMPARE(value, original);
        QCOMPARE(value.timeZone(), timeZone);
    }

    void preferencesValidateAndNotifyWithoutGlobalLocaleMutation()
    {
        const QLocale before;
        TimeFormatter formatter;
        QSignalSpy changed(&formatter, &TimeFormatter::changed);
        formatter.setLocaleName(QStringLiteral("ja_JP"));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(formatter.canonicalLocaleName(), QLocale(QStringLiteral("ja_JP")).bcp47Name());
        formatter.setLocaleName(QStringLiteral("ja_JP"));
        formatter.setLocaleName(QStringLiteral("not-a-locale"));
        formatter.setHourCycle(QStringLiteral("hh"));
        QCOMPARE(changed.size(), 1);
        QCOMPARE(formatter.localeName(), QStringLiteral("ja_JP"));
        QCOMPARE(QLocale(), before);
        formatter.setLocaleName(QString());
        QVERIFY(formatter.canonicalLocaleName().isEmpty());
        QCOMPARE(changed.size(), 2);
        const auto revision = formatter.revision();
        formatter.setLeadingZero(true);
        QCOMPARE(changed.size(), 3);
        QCOMPARE(formatter.revision(), revision + 1);
        formatter.setLeadingZero(true);
        QCOMPARE(changed.size(), 3);
        formatter.setShowPeriod(false);
        QCOMPARE(changed.size(), 4);
        QCOMPARE(formatter.revision(), revision + 2);
        formatter.setShowPeriod(false);
        QCOMPARE(changed.size(), 4);
        QCOMPARE(QLocale(), before);
    }

    void zoneNamesFollowLocaleAndInstant()
    {
        TimeFormatter formatter;
        const QString id = QStringLiteral("America/Los_Angeles");
        const QTimeZone zone(id.toUtf8());
        QVERIFY(zone.isValid());
        for (const QString &language : {QStringLiteral("en_US"), QStringLiteral("fr_FR")}) {
            formatter.setLocaleName(language);
            const QLocale locale(language);
            QCOMPARE(formatter.formatTimeZone(id),
                     zone.displayName(QTimeZone::GenericTime, QTimeZone::LongName, locale));
            for (const int month : {1, 7}) {
                const QDateTime instant(QDate(2026, month, 1), QTime(12, 0), QTimeZone::UTC);
                const auto expected = zone.displayName(instant, QTimeZone::LongName, locale);
                QVERIFY(!expected.isEmpty());
                QCOMPARE(formatter.formatTimeZone(id, instant), expected);
            }
        }
        QVERIFY(formatter.formatTimeZone(QStringLiteral("Unknown/Place")).isEmpty());
        QVERIFY(formatter.formatTimeZone(QString()).isEmpty());
    }

    void localeChoicesUseTheValidatedCatalog()
    {
        TimeFormatter formatter;
        const auto choices = formatter.localeOptions();
        QVERIFY(choices.size() > 100);
        QCOMPARE(choices.front().toMap().value(QStringLiteral("value")).toString(), QString());
        QSet<QString> seen;
        for (const auto &choice : choices) {
            const auto map = choice.toMap();
            const auto value = map.value(QStringLiteral("value")).toString();
            QVERIFY(HyprShelld::TimePreferences::isValidLocale(value));
            QVERIFY(!map.value(QStringLiteral("label")).toString().isEmpty());
            QVERIFY(!seen.contains(value));
            seen.insert(value);
        }
    }
};

QTEST_GUILESS_MAIN(TimeFormatterTest)
#include "time_formatter_test.moc"
