#include <libecal/libecal.h>

#include "calendar/calendar_event.h"
#include "calendar/calendar_controller.h"
#include "application/mail_event_history.h"

#include <QSignalSpy>
#include <QTest>

using namespace HyprShelld;
using namespace HyprShelld::Calendar;

namespace {
QVariantMap draft(bool allDay = false) {
    return {{"title", QStringLiteral("Planning")}, {"location", QStringLiteral("Studio")},
            {"notes", QStringLiteral("Keep these notes\nSecond line")}, {"allDay", allDay},
            {"startDate", QStringLiteral("2026-09-24")}, {"endDate", QStringLiteral("2026-09-25")},
            {"startTime", QStringLiteral("23:58")}, {"endTime", QStringLiteral("00:59")}};
}
QVariantMap accountSource() {
    return {{"sourceId", QStringLiteral("b7e1ca9b-0b54-4f79-b8b7-65a6cfaa7c53")},
            {"name", QStringLiteral("Personal")}, {"accountId", QStringLiteral("20971d15-3c58-4f0b-ae7d-3d69fa95a5f2")},
            {"accountName", QStringLiteral("Example account")}, {"color", QStringLiteral("#447799")},
            {"uri", QStringLiteral("https://calendar.example.invalid/dav/personal/")},
            {"loginName", QStringLiteral("user@example.invalid")},
            {"syncState", QStringLiteral("paused:fc03868d-3aa5-42c4-821b-a787b49e990d")},
            {"status", QStringLiteral("paused")}, {"error", QString()}, {"retained", false}};
}
}

class CalendarEventTest final : public QObject {
    Q_OBJECT
private slots:
    void advertisedTimeZonesAreAuthorable() {
        CalendarController controller;
        const auto zones = controller.timeZones();
        QVERIFY(zones.contains(QStringLiteral("UTC")));
        QVERIFY(zones.contains(QStringLiteral("America/New_York")));
        auto candidate = draft();
        candidate["startTime"] = QStringLiteral("12:00");
        candidate["endTime"] = QStringLiteral("13:00");
        candidate["endDate"] = candidate.value("startDate");
        for (const auto &id : zones) {
            candidate["timeZone"] = id;
            QString error;
            g_autoptr(ICalComponent) event = buildEvent(candidate, nullptr, QTimeZone::UTC, &error);
            QVERIFY2(event, qPrintable(id + QStringLiteral(": ") + error));
            QCOMPARE(projectEvent(event, QTimeZone::UTC).event.value("timeZone").toString(), id);
        }
    }
    void failedSourceProjectionRemainsBounded() {
        QVariantList fresh, previous;
        for (int i = 0; i < 6000; ++i) {
            fresh.append(QVariantMap{{"sourceId", "read"}, {"key", QString::number(i)}});
            previous.append(QVariantMap{{"sourceId", "retained"}, {"key", QString::number(i)}});
        }
        previous.append(QVariantMap{{"sourceId", "removed"}, {"key", "removed"}});
        bool limited = false;
        auto merged = mergeEventProjection(fresh, previous, {"read", "retained"}, {"read"}, &limited);
        QVERIFY(limited); QCOMPARE(merged.size(), EventDisplayLimit);
        QCOMPARE(merged.first(), fresh.first());
        QVERIFY(merged.last().toMap().value("stale").toBool());
        QVERIFY(!previous.first().toMap().contains("stale"));
        // Alternating failed sources must never accumulate an unbounded view.
        for (int pass = 0; pass < 4; ++pass) {
            merged = mergeEventProjection(fresh, merged, {"read", "retained"}, {"read"}, &limited);
            QCOMPARE(merged.size(), EventDisplayLimit);
        }
        merged = mergeEventProjection({}, merged, {"read", "retained"}, {"read", "retained"}, &limited);
        QVERIFY(merged.isEmpty()); QVERIFY(!limited);
    }
    void timedRoundTrip() {
        QString error;
        auto *component = buildEvent(draft(), nullptr, QTimeZone("America/New_York"), &error);
        QVERIFY2(component, qPrintable(error));
        const auto event = projectEvent(component, QTimeZone("America/New_York"));
        QVERIFY(event.error.isEmpty());
        QCOMPARE(event.event.value("startTime").toString(), QStringLiteral("23:58"));
        QCOMPARE(event.event.value("endTime").toString(), QStringLiteral("00:59"));
        QCOMPARE(event.event.value("notes"), draft().value("notes"));
        QVERIFY(event.event.value("editable").toBool());
        g_object_unref(component);
    }
    void allDayExclusiveEnd() {
        QString error;
        auto *component = buildEvent(draft(true), nullptr, QTimeZone("Pacific/Honolulu"), &error);
        QVERIFY2(component, qPrintable(error));
        auto event = projectEvent(component, QTimeZone("Pacific/Auckland")).event;
        QCOMPARE(event.value("startDate").toString(), QStringLiteral("2026-09-24"));
        QCOMPARE(event.value("endDate").toString(), QStringLiteral("2026-09-25"));
        QVERIFY(event.value("allDay").toBool());
        g_object_unref(component);
        auto invalid = draft(true);
        invalid["endDate"] = invalid["startDate"];
        QVERIFY(!buildEvent(invalid, nullptr, QTimeZone::UTC, &error));
        QVERIFY(!error.isEmpty());
    }
    void exactTitleOnlyPreservation() {
        auto *component = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:keep-identity\r\nDTSTART:20260924T235859Z\r\n"
            "DTEND:20260925T005901Z\r\nSUMMARY:Original\r\nLOCATION:Desk\r\n"
            "DESCRIPTION:Keep notes\\nNext line\r\nX-UNKNOWN:must survive\r\nEND:VEVENT\r\n");
        auto event = projectEvent(component, QTimeZone::UTC).event;
        event["title"] = QStringLiteral("Changed");
        QString error;
        auto *changed = buildEvent(event, component, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        gchar *serialized = i_cal_component_as_ical_string(changed);
        const QByteArray output(serialized);
        g_free(serialized);
        QVERIFY(output.contains("DTSTART:20260924T235859Z"));
        QVERIFY(output.contains("DTEND:20260925T005901Z"));
        QVERIFY(output.contains("X-UNKNOWN:must survive"));
        QCOMPARE(QString::fromUtf8(i_cal_component_get_description(changed)), QStringLiteral("Keep notes\nNext line"));
        QCOMPARE(QString::fromUtf8(i_cal_component_get_uid(changed)), QStringLiteral("keep-identity"));
        g_object_unref(changed);
        g_object_unref(component);
    }
    void staleRevisionRefused() {
        QString error;
        auto *component = buildEvent(draft(), nullptr, QTimeZone::UTC, &error);
        QVERIFY(component);
        auto event = projectEvent(component, QTimeZone::UTC).event;
        i_cal_component_set_summary(component, "Changed by another client");
        QVERIFY(!buildEvent(event, component, QTimeZone::UTC, &error));
        QVERIFY(error.contains("changed"));
        g_object_unref(component);
    }
    void namedZoneAndFoldPreserved() {
        auto *component = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:named-zone\r\nDTSTART;TZID=America/New_York:20260924T100058\r\n"
            "DTEND;TZID=America/New_York:20260924T110059\r\nSUMMARY:Named\r\nEND:VEVENT\r\n");
        auto event = projectEvent(component, QTimeZone::UTC).event;
        QCOMPARE(event.value("startTime").toString(), QStringLiteral("14:00"));
        event["title"] = QStringLiteral("Retitled");
        QString error;
        auto *changed = buildEvent(event, component, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        gchar *serialized = i_cal_component_as_ical_string(changed);
        QVERIFY(QByteArray(serialized).contains("DTSTART;TZID=America/New_York:20260924T100058"));
        g_free(serialized); g_object_unref(changed); g_object_unref(component);
        component = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:fold\r\nDTSTART:20261101T053010Z\r\n"
            "DTEND:20261101T053059Z\r\nSUMMARY:Fold with seconds\r\nEND:VEVENT\r\n");
        event = projectEvent(component, QTimeZone("America/New_York")).event;
        QCOMPARE(event.value("startTime"), event.value("endTime"));
        event["title"] = QStringLiteral("Retitled during a fold");
        changed = buildEvent(event, component, QTimeZone("America/New_York"), &error);
        QVERIFY2(changed, qPrintable(error));
        g_object_unref(changed); g_object_unref(component);
    }
    void endpointPrecisionAndExactMoves() {
        g_autoptr(ICalComponent) component = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:precise\r\nDTSTART:20260924T100058Z\r\nDTEND:20260924T110059Z\r\nSUMMARY:Precise\r\nEND:VEVENT\r\n");
        auto event = projectEvent(component, QTimeZone::UTC).event;
        event["eventEndTime"] = QStringLiteral("11:30");
        QString error;
        g_autoptr(ICalComponent) changed = buildEvent(event, component, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        auto projected = projectEvent(changed, QTimeZone::UTC).event;
        QCOMPARE(projected.value("start").toDateTime().time(), QTime(10, 0, 58));
        QCOMPARE(projected.value("end").toDateTime().time(), QTime(11, 30));
        event = projectEvent(component, QTimeZone::UTC).event;
        event["exactStart"] = event.value("start").toDateTime().addSecs(-1);
        g_autoptr(ICalComponent) nudged = buildEvent(event, component, QTimeZone::UTC, &error);
        QVERIFY2(nudged, qPrintable(error));
        QCOMPARE(projectEvent(nudged, QTimeZone::UTC).event.value("start").toDateTime().time(), QTime(10, 0, 57));
    }
    void complexEventsReadOnly_data() {
        QTest::addColumn<QByteArray>("property");
        QTest::newRow("custom-recurrence") << QByteArray("RRULE:FREQ=MONTHLY;BYDAY=2MO\r\n");
        QTest::newRow("attendee") << QByteArray("ATTENDEE:mailto:example@example.invalid\r\n");
        QTest::newRow("organizer") << QByteArray("ORGANIZER:mailto:example@example.invalid\r\n");
    }
    void complexEventsReadOnly() {
        QFETCH(QByteArray, property);
        const auto bytes = QByteArray("BEGIN:VEVENT\r\nUID:readonly\r\nDTSTART:20260924T100000Z\r\n"
                                     "DTEND:20260924T110000Z\r\nSUMMARY:Complex\r\n") + property + "END:VEVENT\r\n";
        auto *component = i_cal_component_new_from_string(bytes.constData());
        auto event = projectEvent(component, QTimeZone::UTC).event;
        QVERIFY(!event.value("editable").toBool());
        QString error;
        QVERIFY(!buildEvent(event, component, QTimeZone::UTC, &error));
        QVERIFY(!error.isEmpty());
        g_object_unref(component);
    }
    void invalidFields_data() {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QVariant>("value");
        QTest::newRow("blank") << QStringLiteral("title") << QVariant(QStringLiteral("  "));
        QTest::newRow("date") << QStringLiteral("startDate") << QVariant(QStringLiteral("2026-02-30"));
        QTest::newRow("time") << QStringLiteral("startTime") << QVariant(QStringLiteral("24:00"));
        QTest::newRow("time-normalization") << QStringLiteral("startTime") << QVariant(QStringLiteral("9:00"));
        QTest::newRow("reverse") << QStringLiteral("endDate") << QVariant(QStringLiteral("2026-09-23"));
        QTest::newRow("bool-string") << QStringLiteral("allDay") << QVariant(QStringLiteral("false"));
        QTest::newRow("nul") << QStringLiteral("notes") << QVariant(QString(QChar::Null));
    }
    void invalidFields() {
        QFETCH(QString, key); QFETCH(QVariant, value);
        auto event = draft(); event[key] = value;
        QString error;
        QVERIFY(!buildEvent(event, nullptr, QTimeZone::UTC, &error));
        QVERIFY(!error.isEmpty());
    }
    void daylightSavingAmbiguity() {
        auto event = draft();
        event["startDate"] = QStringLiteral("2026-03-08"); event["endDate"] = QStringLiteral("2026-03-08");
        event["startTime"] = QStringLiteral("02:30"); event["endTime"] = QStringLiteral("04:00");
        QString error;
        QVERIFY(!buildEvent(event, nullptr, QTimeZone("America/New_York"), &error));
        event["startDate"] = QStringLiteral("2026-11-01"); event["endDate"] = QStringLiteral("2026-11-01");
        event["startTime"] = QStringLiteral("01:30"); event["endTime"] = QStringLiteral("04:00");
        QVERIFY(!buildEvent(event, nullptr, QTimeZone("America/New_York"), &error));
    }
    void projectionAcrossViewerClockChange_data() {
        QTest::addColumn<QByteArray>("id");
        QTest::newRow("utc") << QByteArray("UTC");
        QTest::newRow("named-zone") << QByteArray("Asia/Kolkata");
    }
    void projectionAcrossViewerClockChange() {
        QFETCH(QByteArray, id);
        const QTimeZone viewer("America/New_York");
        const QTimeZone eventZone(id);
        auto event = draft();
        event["timeZone"] = QString::fromUtf8(id);
        event["startDate"] = event["endDate"] = QStringLiteral("2026-03-08");
        event["startTime"] = QStringLiteral("02:30");
        event["endTime"] = QStringLiteral("03:15");
        QString error;
        g_autoptr(ICalComponent) component = buildEvent(event, nullptr, viewer, &error);
        QVERIFY2(component, qPrintable(error));
        const auto projected = projectEvent(component, viewer);
        QVERIFY2(projected.error.isEmpty(), qPrintable(projected.error));
        QCOMPARE(projected.event.value("start").toDateTime(), QDateTime({2026, 3, 8}, {2, 30}, eventZone));
        QVERIFY(projected.event.value("editable").toBool());
        const auto expanded = expandSeries({component}, {2026, 3, 7}, {2026, 3, 9}, viewer, nullptr, nullptr);
        QCOMPARE(expanded.events.size(), 1);
        QCOMPARE(expanded.events.first().toMap().value("start"), projected.event.value("start"));
    }
    void exactMoveCannotLoseFold() {
        const QTimeZone zone("America/New_York");
        auto event = draft();
        event["startDate"] = event["endDate"] = QStringLiteral("2026-11-01");
        event["startTime"] = QStringLiteral("01:30");
        event["endTime"] = QStringLiteral("04:00");
        // A local TZID serializes both occurrences of 01:30 identically.
        // Ask for a different time so the saved instant stays unambiguous.
        QString error;
        for (int hour : {5, 6}) {
            event["exactStart"] = QDateTime({2026, 11, 1}, {hour, 30}, QTimeZone::UTC).toTimeZone(zone);
            g_autoptr(ICalComponent) moved = buildEvent(event, nullptr, zone, &error);
            QVERIFY(!moved);
            QVERIFY(error.contains("daylight saving"));
        }
    }
    void boundedRange() {
        QVERIFY(validRange({2026, 9, 1}, {2026, 10, 15}));
        QVERIFY(validRange({9999, 12, 31}, {10000, 1, 1}));
        QVERIFY(!validRange({9999, 12, 31}, {10000, 1, 2}));
        QVERIFY(!validRange({2026, 9, 1}, {2027, 1, 1}));
        QVERIFY(!validRange({2026, 9, 1}, {2026, 9, 1}));
    }
    void recurrenceAuthoringAndBoundedExpansion() {
        auto candidate = draft();
        candidate["startDate"] = QStringLiteral("2026-03-06");
        candidate["endDate"] = QStringLiteral("2026-03-06");
        candidate["startTime"] = QStringLiteral("10:00");
        candidate["endTime"] = QStringLiteral("11:00");
        candidate["timeZone"] = QStringLiteral("America/New_York");
        candidate["recurrence"] = QVariantMap{{"frequency", "daily"}, {"interval", 1}, {"weekdays", QVariantList{}}, {"end", "count"}, {"count", 5}, {"until", ""}};
        QString error;
        g_autoptr(ICalComponent) master = buildEvent(candidate, nullptr, QTimeZone::UTC, &error);
        QVERIFY2(master, qPrintable(error));
        auto expanded = expandSeries({master}, {2026, 3, 1}, {2026, 4, 1}, QTimeZone::UTC, nullptr, nullptr);
        QVERIFY2(expanded.error.isEmpty(), qPrintable(expanded.error));
        QCOMPARE(expanded.events.size(), 5);
        const auto before = expanded.events.at(0).toMap();
        const auto after = expanded.events.at(2).toMap();
        QCOMPARE(before.value("eventStartTime").toString(), QStringLiteral("10:00"));
        QCOMPARE(before.value("startTime").toString(), QStringLiteral("15:00"));
        QCOMPARE(after.value("startTime").toString(), QStringLiteral("14:00"));
        QVERIFY(before.value("recurring").toBool());
        QCOMPARE(before.value("recurrenceId").toString(), QStringLiteral("20260306T100000"));
        QCOMPARE(before.value("seriesDraft").toMap().value("timeZone").toString(), QStringLiteral("America/New_York"));
        expanded = expandSeries({master}, {2026, 3, 1}, {2026, 4, 1}, QTimeZone::UTC, nullptr, nullptr, 2);
        QCOMPARE(expanded.events.size(), 2);
        QVERIFY(expanded.limited);
    }
    void recurrenceExceptionsAndPreciseEdits() {
        g_autoptr(ICalComponent) master = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:series\r\nDTSTART;TZID=America/New_York:20260924T100058\r\n"
            "DTEND;TZID=America/New_York:20260924T110059\r\nSUMMARY:Recurring\r\nDESCRIPTION:Keep notes\r\n"
            "RRULE:FREQ=DAILY;COUNT=4\r\nEXDATE;TZID=America/New_York:20260925T100058\r\nX-UNKNOWN:keep\r\nEND:VEVENT\r\n");
        g_autoptr(ICalComponent) detached = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:series\r\nRECURRENCE-ID;TZID=America/New_York:20260926T100058\r\n"
            "DTSTART;TZID=America/New_York:20260928T120058\r\nDTEND;TZID=America/New_York:20260928T130059\r\n"
            "SUMMARY:Moved\r\nX-EXCEPTION:keep\r\nEND:VEVENT\r\n");
        auto expanded = expandSeries({master, detached}, {2026, 9, 1}, {2026, 10, 1}, QTimeZone::UTC, nullptr, nullptr);
        QVERIFY2(expanded.error.isEmpty(), qPrintable(expanded.error));
        QCOMPARE(expanded.events.size(), 3);
        QStringList dates;
        for (const auto &event : expanded.events) dates.append(event.toMap().value("eventStartDate").toString());
        QVERIFY(dates.contains("2026-09-24")); QVERIFY(dates.contains("2026-09-27")); QVERIFY(dates.contains("2026-09-28"));
        auto editor = projectEvent(master, QTimeZone::UTC).event;
        editor["title"] = QStringLiteral("Only title");
        QString error;
        g_autoptr(ICalComponent) changed = buildEvent(editor, master, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        gchar *text = i_cal_component_as_ical_string(changed);
        const QByteArray serialized(text); g_free(text);
        QVERIFY(serialized.contains("EXDATE;TZID=America/New_York:20260925T100058"));
        QVERIFY(serialized.contains("X-UNKNOWN:keep"));
        QVERIFY(serialized.contains("DTSTART;TZID=America/New_York:20260924T100058"));
        g_autoptr(ICalComponent) occurrence = occurrenceComponent(master, QStringLiteral("20260927T100058"), nullptr, &error);
        QVERIFY2(occurrence, qPrintable(error));
        QCOMPARE(recurrenceId(occurrence), QStringLiteral("20260927T100058"));
        QCOMPARE(i_cal_component_count_properties(occurrence, I_CAL_RRULE_PROPERTY), 0);
        const auto selected = projectEvent(occurrence, QTimeZone::UTC);
        QVERIFY2(selected.error.isEmpty(), qPrintable(selected.error));
        QCOMPARE(selected.event.value("eventStartDate").toString(), QStringLiteral("2026-09-27"));
        QCOMPARE(selected.event.value("start").toDateTime().time().second(), 58);
        QCOMPARE(selected.event.value("end").toDateTime().time().second(), 59);
    }
    void timeEditsPreserveSeriesDates_data() {
        QTest::addColumn<QByteArray>("zone");
        QTest::addColumn<QByteArray>("start");
        QTest::addColumn<QByteArray>("until");
        QTest::addColumn<QString>("newTime");
        QTest::addColumn<QString>("newZone");
        QTest::addColumn<int>("expected");
        QTest::newRow("last-start") << QByteArray("America/New_York") << QByteArray("20260306")
            << QByteArray("20260309T140000Z") << QString("14:00") << QString() << 4;
        QTest::newRow("before-last-start") << QByteArray("America/New_York") << QByteArray("20260306")
            << QByteArray("20260309T130000Z") << QString("08:00") << QString() << 3;
        QTest::newRow("midnight-zone-change") << QByteArray("America/New_York") << QByteArray("20260306")
            << QByteArray("20260309T040000Z") << QString() << QString("Europe/Paris") << 3;
        QTest::newRow("end-of-day") << QByteArray("America/New_York") << QByteArray("20260306")
            << QByteArray("20260310T035959Z") << QString("14:00") << QString() << 4;
        QTest::newRow("floating") << QByteArray() << QByteArray("20260306")
            << QByteArray("20260309T100000") << QString("14:00") << QString() << 4;
        QTest::newRow("repeated-last-hour") << QByteArray("America/Santiago") << QByteArray("20260401")
            << QByteArray("20260404T130000Z") << QString("14:00") << QString() << 4;
    }
    void timeEditsPreserveSeriesDates() {
        QFETCH(QByteArray, zone); QFETCH(QByteArray, start); QFETCH(QByteArray, until);
        QFETCH(QString, newTime); QFETCH(QString, newZone); QFETCH(int, expected);
        const auto prefix = (zone.isEmpty() ? QByteArray() : ";TZID=" + zone) + ":" + start;
        const auto text = "BEGIN:VEVENT\r\nUID:daily\r\nDTSTART" + prefix + "T100000\r\nDTEND" + prefix
            + "T160000\r\nSUMMARY:Daily\r\nRRULE:FREQ=DAILY;UNTIL=" + until + "\r\nEND:VEVENT\r\n";
        g_autoptr(ICalComponent) original = i_cal_component_new_from_string(text.constData());
        const auto day = QDate::fromString(QString::fromLatin1(start), "yyyyMMdd");
        const QTimeZone viewer("Asia/Tokyo");
        const auto dates = [day, viewer](ICalComponent *component) {
            const auto expanded = expandSeries({component}, day.addDays(-1), day.addDays(10), viewer, nullptr, nullptr);
            QStringList dates;
            for (const auto &item : expanded.events) dates << item.toMap().value("eventStartDate").toString();
            return dates;
        };
        const auto before = dates(original);
        QCOMPARE(before.size(), expected);
        auto event = projectEvent(original, viewer).event;
        if (!newTime.isEmpty()) event["eventStartTime"] = newTime;
        if (!newZone.isEmpty()) event["timeZone"] = newZone;
        QString error;
        g_autoptr(ICalComponent) changed = buildEvent(event, original, viewer, &error);
        QVERIFY2(changed, qPrintable(error));
        QCOMPARE(dates(changed), before);
    }
    void allDayRepeatEndsOnWrittenDate_data() {
        QTest::addColumn<QByteArray>("zone");
        QTest::addColumn<QByteArray>("until");
        QTest::newRow("west") << QByteArray("America/New_York") << QByteArray("20260309T000000Z");
        QTest::newRow("east") << QByteArray("Europe/Berlin") << QByteArray("20260308T230000Z");
        QTest::newRow("far-east") << QByteArray("Asia/Tokyo") << QByteArray("20260309T235959Z");
    }
    void allDayRepeatEndsOnWrittenDate() {
        QFETCH(QByteArray, zone); QFETCH(QByteArray, until);
        const QTimeZone viewer(zone);
        const auto end = QDate::fromString(QString::fromLatin1(until.left(8)), "yyyyMMdd");
        for (const QByteArray frequency : {"DAILY", "WEEKLY;BYDAY=TU,TH", "WEEKLY", "MONTHLY", "YEARLY"}) {
            const auto rule = "RRULE:FREQ=" + frequency + ";UNTIL=" + until;
            const auto text = "BEGIN:VEVENT\r\nUID:series\r\nDTSTART;VALUE=DATE:20260303\r\n"
                "DTEND;VALUE=DATE:20260304\r\nSUMMARY:Series\r\n" + rule + "\r\nEND:VEVENT\r\n";
            g_autoptr(ICalComponent) original = i_cal_component_new_from_string(text.constData());
            const auto event = projectEvent(original, viewer).event;
            auto repeat = event.value("recurrence").toMap();
            QCOMPARE(repeat.value("until").toString(), end.toString(Qt::ISODate));
            auto changed = event;
            changed["title"] = "Edited";
            changed["eventEndDate"] = "2026-03-05";
            QString error;
            g_autoptr(ICalComponent) untouched = buildEvent(changed, original, viewer, &error);
            QVERIFY2(untouched, qPrintable(error));
            g_autofree gchar *raw = i_cal_component_as_ical_string(untouched);
            QVERIFY(QByteArray(raw).contains(rule));

            changed["eventStartDate"] = "2026-03-05";
            changed["eventEndDate"] = "2026-03-06";
            g_autoptr(ICalComponent) moved = buildEvent(changed, original, viewer, &error);
            QVERIFY2(moved, qPrintable(error));
            const auto expected = frequency == "DAILY" || frequency.contains("TU,TH") ? end : end.addDays(2);
            g_autofree gchar *saved = i_cal_component_as_ical_string(moved);
            QVERIFY(QByteArray(saved).contains("UNTIL=" + expected.toString("yyyyMMdd").toLatin1() + "\r\n"));
            if (frequency == "DAILY") {
                const auto dates = [&](ICalComponent *series) {
                    const auto expanded = expandSeries({series}, {2026, 3, 1}, {2026, 3, 15}, viewer, nullptr, nullptr);
                    QStringList result;
                    for (const auto &item : expanded.events) result << item.toMap().value("eventStartDate").toString();
                    return result;
                };
                const auto before = dates(original);
                QVERIFY(!before.isEmpty());
                QCOMPARE(before.last(), end.toString(Qt::ISODate));
                QCOMPARE(dates(moved), before.mid(2));
            }
            changed = event;
            repeat["interval"] = 2;
            changed["recurrence"] = repeat;
            g_autoptr(ICalComponent) interval = buildEvent(changed, original, viewer, &error);
            QVERIFY2(interval, qPrintable(error));
            QCOMPARE(recurrenceSettings(interval, viewer)["until"].toString(), end.toString(Qt::ISODate));
            changed["allDay"] = false;
            changed["timeZone"] = QString::fromLatin1(zone);
            changed["eventStartTime"] = "10:00";
            changed["eventEndTime"] = "11:00";
            g_autoptr(ICalComponent) timed = buildEvent(changed, original, viewer, &error);
            QVERIFY2(timed, qPrintable(error));
            QCOMPARE(recurrenceSettings(timed, viewer)["until"].toString(), end.toString(Qt::ISODate));
        }
    }
    void weeklyMoveFollowsTheStart_data() {
        QTest::addColumn<int>("shift");
        QTest::addColumn<bool>("allDay");
        QTest::addColumn<bool>("count");
        QTest::newRow("later") << 2 << false << false;
        QTest::newRow("earlier") << -12 << false << false;
        QTest::newRow("all-day") << 10 << true << false;
        QTest::newRow("count") << -2 << false << true;
    }
    void weeklyMoveFollowsTheStart() {
        QFETCH(int, shift); QFETCH(bool, allDay); QFETCH(bool, count);
        const auto times = allDay ? QByteArray("DTSTART;VALUE=DATE:20260303\r\nDTEND;VALUE=DATE:20260304")
            : QByteArray("DTSTART;TZID=America/New_York:20260303T100000\r\nDTEND;TZID=America/New_York:20260303T110000");
        const auto end = count ? QByteArray("COUNT=4")
            : allDay ? QByteArray("UNTIL=20260324") : QByteArray("UNTIL=20260324T140000Z");
        const auto text = "BEGIN:VEVENT\r\nUID:weekly\r\n" + times
            + "\r\nSUMMARY:Weekly\r\nRRULE:FREQ=WEEKLY;BYDAY=TU;WKST=SU;" + end + "\r\nEND:VEVENT\r\n";
        g_autoptr(ICalComponent) original = i_cal_component_new_from_string(text.constData());
        const auto start = QDate(2026, 3, 3).addDays(shift);
        auto event = projectEvent(original, QTimeZone::UTC).event;
        event["eventStartDate"] = start.toString(Qt::ISODate);
        event["eventEndDate"] = start.addDays(allDay ? 1 : 0).toString(Qt::ISODate);
        QString error;
        g_autoptr(ICalComponent) changed = buildEvent(event, original, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        const auto expanded = expandSeries({changed}, {2026, 2, 1}, {2026, 5, 1}, QTimeZone::UTC, nullptr, nullptr);
        QCOMPARE(expanded.events.size(), 4);
        for (int i = 0; i < 4; ++i)
            QCOMPARE(expanded.events[i].toMap().value("eventStartDate").toString(), start.addDays(7 * i).toString(Qt::ISODate));
        g_autoptr(ICalProperty) property = i_cal_component_get_first_property(changed, I_CAL_RRULE_PROPERTY);
        g_autoptr(ICalRecurrence) rule = i_cal_property_get_rrule(property);
        QCOMPARE(i_cal_recurrence_get_week_start(rule), I_CAL_SUNDAY_WEEKDAY);
    }
    void implicitWeekdayAndReviewedEnd() {
        g_autoptr(ICalComponent) original = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:weekly\r\nDTSTART:20260303T100000Z\r\nDTEND:20260303T110000Z\r\n"
            "SUMMARY:Weekly\r\nRRULE:FREQ=WEEKLY;UNTIL=20260324T100000Z\r\nEND:VEVENT\r\n");
        auto event = projectEvent(original, QTimeZone::UTC).event;
        auto repeat = event["recurrence"].toMap();
        QCOMPARE(repeat.value("weekdays").toList(), QVariantList{2});
        event["eventStartDate"] = event["eventEndDate"] = QStringLiteral("2026-03-05");
        repeat["weekdays"] = QVariantList{4};
        event["recurrence"] = repeat;
        event["repeatDatesReviewed"] = true;
        QString error;
        g_autoptr(ICalComponent) changed = buildEvent(event, original, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        QCOMPARE(recurrenceSettings(changed, QTimeZone::UTC).value("until").toString(), QString("2026-03-24"));
    }
    void reviewedEndSurvivesMovingSeriesByOneWeek() {
        g_autoptr(ICalComponent) original = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:reviewed\r\nDTSTART:20260303T100000Z\r\nDTEND:20260303T110000Z\r\n"
            "SUMMARY:Weekly\r\nRRULE:FREQ=WEEKLY;BYDAY=TU;UNTIL=20260603T235959Z\r\nEND:VEVENT\r\n");
        auto event = projectEvent(original, QTimeZone::UTC).event;
        event["eventStartDate"] = event["eventEndDate"] = QStringLiteral("2026-03-10");
        // The user confirmed the old end date without changing the rule.
        event["repeatDatesReviewed"] = true;
        QString error;
        g_autoptr(ICalComponent) changed = buildEvent(event, original, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        QCOMPARE(recurrenceSettings(changed, QTimeZone::UTC).value("until").toString(), QString("2026-06-03"));
    }
    void foreignWeekdaysAreOnlyCheckedWhenEdited() {
        g_autoptr(ICalComponent) original = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:weekly\r\nDTSTART:20260303T100000Z\r\nDTEND:20260303T110000Z\r\n"
            "SUMMARY:Weekly\r\nRRULE:FREQ=WEEKLY;BYDAY=MO,TH;UNTIL=20260330T100000Z\r\nEND:VEVENT\r\n");
        auto event = projectEvent(original, QTimeZone::UTC).event;
        event["title"] = QStringLiteral("New title");
        QString error;
        g_autoptr(ICalComponent) changed = buildEvent(event, original, QTimeZone::UTC, &error);
        QVERIFY2(changed, qPrintable(error));
        const auto serialized = [](ICalComponent *component) {
            g_autoptr(ICalProperty) rule = i_cal_component_get_first_property(component, I_CAL_RRULE_PROPERTY);
            g_autofree gchar *bytes = i_cal_property_as_ical_string(rule);
            return QByteArray(bytes);
        };
        QCOMPARE(serialized(changed), serialized(original));
        event["eventStartDate"] = event["eventEndDate"] = QStringLiteral("2026-03-04");
        QVERIFY(!buildEvent(event, original, QTimeZone::UTC, &error));
        event["eventStartDate"] = event["eventEndDate"] = QStringLiteral("2026-03-05");
        g_autoptr(ICalComponent) moved = buildEvent(event, original, QTimeZone::UTC, &error);
        QVERIFY2(moved, qPrintable(error));
        QCOMPARE(recurrenceSettings(moved, QTimeZone::UTC).value("until").toString(), QString("2026-03-30"));
    }
    void commonRecurrenceChoices_data() {
        QTest::addColumn<QString>("frequency"); QTest::addColumn<int>("expected");
        QTest::newRow("daily") << QStringLiteral("daily") << 8;
        QTest::newRow("weekly") << QStringLiteral("weekly") << 3;
        QTest::newRow("monthly") << QStringLiteral("monthly") << 1;
        QTest::newRow("yearly") << QStringLiteral("yearly") << 1;
    }
    void commonRecurrenceChoices() {
        QFETCH(QString, frequency); QFETCH(int, expected);
        auto event = draft(true); event["startDate"] = QStringLiteral("2026-09-01"); event["endDate"] = QStringLiteral("2026-09-02");
        event["recurrence"] = QVariantMap{{"frequency", frequency}, {"interval", 1},
            {"weekdays", frequency == "weekly" ? QVariantList{2, 4} : QVariantList{}}, {"end", "until"}, {"until", "2026-09-08"}};
        QString error;
        g_autoptr(ICalComponent) component = buildEvent(event, nullptr, QTimeZone::UTC, &error);
        QVERIFY2(component, qPrintable(error));
        const auto expanded = expandSeries({component}, {2026, 9, 1}, {2026, 10, 1}, QTimeZone::UTC, nullptr, nullptr);
        QVERIFY2(expanded.error.isEmpty(), qPrintable(expanded.error));
        QCOMPARE(expanded.events.size(), expected);
    }
    void recurrenceEndOutsideUtcRange() {
        auto event = draft();
        event["timeZone"] = QStringLiteral("America/New_York");
        event["recurrence"] = QVariantMap{{"frequency", "daily"}, {"end", "until"}, {"until", "9999-12-31"}};
        QString error;
        g_autoptr(ICalComponent) overflow = buildEvent(event, nullptr, QTimeZone::UTC, &error);
        QVERIFY(!overflow);
        QVERIFY(error.contains("repeat end date"));
        event["timeZone"] = QStringLiteral("UTC");
        g_autoptr(ICalComponent) lastDay = buildEvent(event, nullptr, QTimeZone::UTC, &error);
        QVERIFY2(lastDay, qPrintable(error));
        QCOMPARE(recurrenceSettings(lastDay, QTimeZone::UTC).value("until").toString(), QStringLiteral("9999-12-31"));
    }
    void existingLastYearSeriesStaysBounded_data() {
        QTest::addColumn<QByteArray>("zone");
        QTest::addColumn<QByteArray>("frequency");
        QTest::addColumn<QByteArray>("until");
        QTest::addColumn<int>("shift");
        for (const QByteArray zone : {"America/New_York", "Europe/Berlin", "Asia/Tokyo", ""}) {
            const auto label = zone.isEmpty() ? QByteArray("all-day") : zone;
            QTest::newRow((label + "-daily").constData()) << zone << QByteArray("DAILY") << QByteArray("99991231T235959Z") << 1;
            QTest::newRow((label + "-weekly").constData()) << zone << QByteArray("WEEKLY") << QByteArray("99991231") << 1;
            QTest::newRow((label + "-monthly").constData()) << zone << QByteArray("MONTHLY") << QByteArray("99991215") << 20;
            QTest::newRow((label + "-yearly").constData()) << zone << QByteArray("YEARLY") << QByteArray("99991130") << 60;
        }
    }
    void existingLastYearSeriesStaysBounded() {
        QFETCH(QByteArray, zone); QFETCH(QByteArray, frequency); QFETCH(QByteArray, until); QFETCH(int, shift);
        const bool allDay = zone.isEmpty();
        const auto times = allDay ? QByteArray("DTSTART;VALUE=DATE:20260303\r\nDTEND;VALUE=DATE:20260304")
            : "DTSTART;TZID=" + zone + ":20260303T080000\r\nDTEND;TZID=" + zone + ":20260303T110000";
        const auto rule = "RRULE:FREQ=" + frequency + ";UNTIL=" + until;
        const auto text = "BEGIN:VEVENT\r\nUID:series\r\n" + times + "\r\nSUMMARY:Series\r\n" + rule + "\r\nEND:VEVENT\r\n";
        g_autoptr(ICalComponent) original = i_cal_component_new_from_string(text.constData());
        const QTimeZone viewer("Asia/Tokyo");
        const auto event = projectEvent(original, viewer).event;
        const auto end = QDate::fromString(QString::fromLatin1(until.left(8)), "yyyyMMdd");
        const auto repeat = event.value("recurrence").toMap();
        QCOMPARE(repeat.value("until").toString(), end.toString(Qt::ISODate));
        QString error;
        auto title = event;
        title["title"] = "Updated";
        g_autoptr(ICalComponent) unchanged = buildEvent(title, original, viewer, &error);
        QVERIFY2(unchanged, qPrintable(error));
        g_autofree gchar *raw = i_cal_component_as_ical_string(unchanged);
        QVERIFY(QByteArray(raw).contains(rule));

        for (const int delta : {-1, shift}) {
            auto moved = event;
            const auto start = QDate(2026, 3, 3).addDays(delta);
            moved["eventStartDate"] = start.toString(Qt::ISODate);
            moved["eventEndDate"] = start.addDays(allDay ? 1 : 0).toString(Qt::ISODate);
            g_autoptr(ICalComponent) changed = buildEvent(moved, original, viewer, &error);
            QVERIFY2(changed, qPrintable(error));
            const auto expected = frequency == "DAILY" || delta > 0 ? QDate(9999, 12, 31) : end.addDays(-1);
            QCOMPARE(recurrenceSettings(changed, viewer)["until"].toString(), expected.toString(Qt::ISODate));
            g_autofree gchar *written = i_cal_component_as_ical_string(changed);
            if (allDay)
                QVERIFY(QByteArray(written).contains("UNTIL=" + expected.toString("yyyyMMdd").toLatin1() + "\r\n"));
            else if (zone == "America/New_York" && expected == QDate(9999, 12, 31))
                QVERIFY(QByteArray(written).contains("UNTIL=99991231T235959Z"));
            const auto expanded = expandSeries({changed}, start, start.addDays(7), viewer, nullptr, nullptr);
            QVERIFY(!expanded.events.isEmpty());
            QCOMPARE(expanded.events.first().toMap()["eventStartDate"].toString(), start.toString(Qt::ISODate));
        }
        auto reviewed = event;
        auto adjusted = repeat;
        adjusted["interval"] = 2;
        adjusted["until"] = "9999-12-31";
        reviewed["recurrence"] = adjusted;
        reviewed["repeatDatesReviewed"] = true;
        reviewed["eventStartTime"] = "09:00";
        reviewed["timeZone"] = "America/New_York";
        g_autoptr(ICalComponent) saved = buildEvent(reviewed, original, viewer, &error);
        QVERIFY2(saved, qPrintable(error));
        QCOMPARE(recurrenceSettings(saved, viewer)["until"].toString(), QString("9999-12-31"));
    }
    void earlierSeriesStillRejectsUnrepresentableEnd() {
        g_autoptr(ICalComponent) original = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:daily\r\nDTSTART;TZID=America/New_York:20260303T080000\r\n"
            "DTEND;TZID=America/New_York:20260303T110000\r\nSUMMARY:Daily\r\n"
            "RRULE:FREQ=DAILY;UNTIL=99981231T235959Z\r\nEND:VEVENT\r\n");
        auto event = projectEvent(original, QTimeZone::UTC).event;
        auto repeat = event.value("recurrence").toMap();
        repeat["until"] = "9999-12-31";
        event["recurrence"] = repeat;
        QString error;
        g_autoptr(ICalComponent) rejected = buildEvent(event, original, QTimeZone::UTC, &error);
        QVERIFY(!rejected);
        QVERIFY(error.contains("repeat end date"));
    }
    void cachedRecurrenceEndDoesNotChangeRevision() {
        const QByteArray original = "BEGIN:VEVENT\r\nUID:standup\r\nDTSTART:20261207T090000Z\r\n"
            "DTEND:20261207T093000Z\r\nRRULE:FREQ=DAILY;COUNT=4\r\nSUMMARY:Standup\r\nEND:VEVENT\r\n";
        auto cachedText = original;
        cachedText.replace("RRULE:", "RRULE;X-EVOLUTION-ENDDATE=20261210T090000Z:");
        g_autoptr(ICalComponent) plain = i_cal_component_new_from_string(original.constData());
        g_autoptr(ICalComponent) cached = i_cal_component_new_from_string(cachedText.constData());
        QVERIFY(plain && cached);
        QCOMPARE(seriesRevision({plain}), seriesRevision({cached}));
        g_autofree gchar *stored = i_cal_component_as_ical_string(cached);
        QVERIFY(QByteArray(stored).contains("X-EVOLUTION-ENDDATE"));

        cachedText.replace("COUNT=4", "COUNT=5");
        g_autoptr(ICalComponent) edited = i_cal_component_new_from_string(cachedText.constData());
        QVERIFY(edited);
        QVERIFY(seriesRevision({plain}) != seriesRevision({edited}));
    }
    void complexSeriesDisplayIsReadOnly() {
        g_autoptr(ICalComponent) master = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:custom\r\nDTSTART:20260914T100000Z\r\nDTEND:20260914T110000Z\r\n"
            "SUMMARY:Second Monday\r\nRRULE:FREQ=MONTHLY;BYDAY=2MO\r\nEND:VEVENT\r\n");
        const auto expanded = expandSeries({master}, {2026, 9, 1}, {2026, 10, 1}, QTimeZone::UTC, nullptr, nullptr);
        QVERIFY2(expanded.error.isEmpty(), qPrintable(expanded.error));
        QCOMPARE(expanded.events.size(), 1);
        QVERIFY(!expanded.events.first().toMap().value("editable").toBool());
        QCOMPARE(expanded.events.first().toMap().value("recurrence").toMap().value("frequency").toString(), QStringLiteral("custom"));
    }
    void equivalentDetachedRecurrenceZonesDoNotDuplicate() {
        g_autoptr(ICalComponent) master = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:zones\r\nDTSTART;TZID=America/New_York:20260924T100000\r\n"
            "DTEND;TZID=America/New_York:20260924T110000\r\nSUMMARY:Original\r\nRRULE:FREQ=DAILY;COUNT=2\r\nEND:VEVENT\r\n");
        g_autoptr(ICalComponent) detached = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:zones\r\nRECURRENCE-ID:20260925T140000Z\r\nDTSTART:20260925T160000Z\r\n"
            "DTEND:20260925T170000Z\r\nSUMMARY:Moved\r\nEND:VEVENT\r\n");
        const auto expanded = expandSeries({master, detached}, {2026, 9, 1}, {2026, 10, 1}, QTimeZone::UTC, nullptr, nullptr);
        QVERIFY2(expanded.error.isEmpty(), qPrintable(expanded.error));
        QCOMPARE(expanded.events.size(), 2);
        QCOMPARE(expanded.events.last().toMap().value("recurrenceId").toString(), QStringLiteral("20260925T140000Z"));
    }
    void customTimeZoneIsPreservedReadOnly() {
        g_autoptr(ICalComponent) calendar = i_cal_component_new_from_string(
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VTIMEZONE\r\nTZID:Custom/Fixed\r\nBEGIN:STANDARD\r\n"
            "DTSTART:19700101T000000\r\nTZOFFSETFROM:+0230\r\nTZOFFSETTO:+0230\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n"
            "BEGIN:VEVENT\r\nUID:custom-zone\r\nDTSTART;TZID=Custom/Fixed:20260924T100058\r\n"
            "DTEND;TZID=Custom/Fixed:20260924T110059\r\nSUMMARY:Custom zone\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
        g_autoptr(ICalComponent) component = i_cal_component_get_first_component(calendar, I_CAL_VEVENT_COMPONENT);
        const auto revision = eventRevision(component);
        auto projected = projectEvent(component, QTimeZone::UTC);
        QVERIFY2(projected.error.isEmpty(), qPrintable(projected.error));
        QVERIFY(!projected.event.value("editable").toBool());
        QCOMPARE(projected.event.value("timeZone").toString(), QStringLiteral("Custom/Fixed"));
        projected.event["title"] = QStringLiteral("Must refuse");
        QString error;
        QVERIFY(!buildEvent(projected.event, component, QTimeZone::UTC, &error));
        QCOMPARE(eventRevision(component), revision);
    }
    void preEpochAndAllDayExpansion() {
        g_autoptr(ICalComponent) master = i_cal_component_new_from_string(
            "BEGIN:VEVENT\r\nUID:history\r\nDTSTART;VALUE=DATE:19500101\r\nDTEND;VALUE=DATE:19500103\r\n"
            "SUMMARY:History\r\nRRULE:FREQ=WEEKLY;COUNT=2\r\nEND:VEVENT\r\n");
        const auto expanded = expandSeries({master}, {1950, 1, 1}, {1950, 2, 1}, QTimeZone("Pacific/Auckland"), nullptr, nullptr);
        QVERIFY2(expanded.error.isEmpty(), qPrintable(expanded.error));
        QCOMPARE(expanded.events.size(), 2);
        QCOMPARE(expanded.events.first().toMap().value("startDate").toString(), QStringLiteral("1950-01-01"));
        QCOMPARE(expanded.events.first().toMap().value("endDate").toString(), QStringLiteral("1950-01-03"));
    }
    void constructorIsInert() {
        CalendarController controller;
        QVERIFY(!controller.ready()); QVERIFY(!controller.busy());
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        QVERIFY(!controller.busy());
        controller.saveEvent(draft());
        QVERIFY(!controller.errorMessage().isEmpty());
        controller.setMutationsAllowed(false);
        controller.saveEvent(draft());
        QVERIFY(controller.errorMessage().contains("disabled"));
        controller.deleteEvent(QStringLiteral("event"), QString(64, QLatin1Char('a')));
        QVERIFY(controller.errorMessage().contains("disabled"));
    }
    void accountDescriptorsAreNativeAndInert() {
        CalendarController controller;
        controller.setAccountSources({accountSource()});
        QCOMPARE(controller.calendars().size(), 2);
        QVERIFY(!controller.busy());
        QVERIFY(!controller.ready());
        const auto row = controller.calendars().last().toMap();
        QCOMPARE(row.value("sourceId"), accountSource().value("sourceId"));
        QCOMPARE(row.value("accountName"), accountSource().value("accountName"));
        QVERIFY(!row.value("available").toBool());
        QVERIFY(!row.value("writable").toBool());
        QVERIFY(!row.contains("uri")); QVERIFY(!row.contains("loginName"));
        QVERIFY(!row.contains("syncState"));
        QVERIFY(controller.metaObject()->indexOfMethod("setAccountSources(QVariantList)") < 0);
        QVERIFY(controller.metaObject()->indexOfMethod("setAccountSourcesAvailable(bool)") < 0);
        controller.setAccountSourcesAvailable(true);
        QVERIFY(!controller.calendars().last().toMap().value("writable").toBool());
        auto candidate = draft(); candidate["sourceId"] = accountSource().value("sourceId");
        controller.saveEvent(candidate);
        QVERIFY(controller.errorMessage().contains("draft has been kept"));
        QVERIFY(!controller.busy());
        controller.setAccountSourcesAvailable(false);
        QCOMPARE(controller.calendars().size(), 2);
    }
    void invalidAccountDescriptors_data() {
        QTest::addColumn<QString>("field"); QTest::addColumn<QVariant>("value");
        QTest::newRow("local-uid") << QStringLiteral("sourceId") << QVariant(QString::fromLatin1(LocalSourceUid));
        QTest::newRow("missing-uid") << QStringLiteral("sourceId") << QVariant(QString());
        QTest::newRow("http") << QStringLiteral("uri") << QVariant(QStringLiteral("http://example.invalid/calendar/"));
        QTest::newRow("userinfo") << QStringLiteral("uri") << QVariant(QStringLiteral("https://private@example.invalid/calendar/"));
        QTest::newRow("fragment") << QStringLiteral("uri") << QVariant(QStringLiteral("https://example.invalid/calendar/#part"));
        QTest::newRow("query") << QStringLiteral("uri") << QVariant(QStringLiteral("https://example.invalid/calendar/?part"));
        QTest::newRow("bad-port") << QStringLiteral("uri") << QVariant(QStringLiteral("https://example.invalid:0/calendar/"));
        QTest::newRow("null-state") << QStringLiteral("syncState") << QVariant(QStringLiteral("paused:00000000-0000-0000-0000-000000000000"));
        QTest::newRow("bad-state") << QStringLiteral("syncState") << QVariant(QStringLiteral("yes"));
        QTest::newRow("bad-status") << QStringLiteral("status") << QVariant(QStringLiteral("uploaded"));
        QTest::newRow("bad-color") << QStringLiteral("color") << QVariant(QStringLiteral("#zzzzzz"));
        QTest::newRow("empty-login") << QStringLiteral("loginName") << QVariant(QString());
        QTest::newRow("null-name") << QStringLiteral("name") << QVariant(QString(QChar::Null));
        QTest::newRow("wrong-type") << QStringLiteral("accountId") << QVariant(42);
        QTest::newRow("noncanonical-uid") << QStringLiteral("sourceId") << QVariant(QStringLiteral("B7E1CA9B-0B54-4F79-B8B7-65A6CFAA7C53"));
        QTest::newRow("null-account") << QStringLiteral("accountId") << QVariant(QStringLiteral("00000000-0000-0000-0000-000000000000"));
        QTest::newRow("local-spoof") << QStringLiteral("local") << QVariant(true);
    }
    void invalidAccountDescriptors() {
        QFETCH(QString, field); QFETCH(QVariant, value);
        CalendarController controller;
        controller.setAccountSources({accountSource()});
        controller.setAccountSourcesAvailable(true);
        auto invalid = accountSource(); invalid[field] = value;
        controller.setAccountSources({invalid});
        QVERIFY(controller.errorMessage().contains("could not be verified"));
        QCOMPARE(controller.calendars().size(), 2);
        QCOMPARE(controller.calendars().last().toMap().value("sourceId"), accountSource().value("sourceId"));
        QVERIFY(!controller.calendars().last().toMap().value("writable").toBool());
    }
    void duplicateAccountDescriptorsRejected() {
        CalendarController controller;
        controller.setAccountSources({accountSource(), accountSource()});
        QCOMPARE(controller.calendars().size(), 1);
        QVERIFY(controller.errorMessage().contains("could not be verified"));
    }
    void localServiceCrudAndReopen() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        QString uid;
        QVariantMap saved;
        {
            CalendarController controller;
            controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
            controller.initialize();
            QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
            QVERIFY2(controller.ready(), qPrintable(controller.errorMessage()));
            QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
            QSignalSpy created(&controller, &CalendarController::eventSaved);
            controller.saveEvent(draft());
            QTRY_COMPARE_WITH_TIMEOUT(created.size(), 1, 25000);
            uid = created.first().first().toString();
            QCOMPARE(controller.events().size(), 1);
            saved = controller.events().first().toMap();
            QCOMPARE(saved.value("uid").toString(), uid);
            QCOMPARE(saved.value("sourceId").toString(), QString::fromLatin1(LocalSourceUid));
            QCOMPARE(saved.value("sourceName").toString(), QStringLiteral("Calendard"));
            QVERIFY(!saved.value("key").toString().isEmpty());
            QVERIFY(controller.calendars().first().toMap().value("writable").toBool());
            QVERIFY(controller.notice().isEmpty());
        }
        {
            CalendarController controller;
            controller.refreshRange({2026, 9, 1}, {2026, 10, 1}); controller.initialize();
            QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
            QCOMPARE(controller.events().size(), 1);
            auto edit = controller.events().first().toMap();
            edit["title"] = QStringLiteral("Reopened and edited");
            QSignalSpy updated(&controller, &CalendarController::eventSaved);
            controller.saveEvent(edit);
            QTRY_COMPARE_WITH_TIMEOUT(updated.size(), 1, 25000);
            QCOMPARE(controller.events().first().toMap().value("notes"), draft().value("notes"));
            controller.saveEvent(saved);
            QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
            QVERIFY(controller.errorMessage().contains("changed"));
            QCOMPARE(updated.size(), 1);
            controller.deleteEvent(uid, saved.value("revision").toString());
            QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
            QVERIFY(controller.errorMessage().contains("changed"));
            QSignalSpy removed(&controller, &CalendarController::eventDeleted);
            controller.deleteEvent(uid, controller.events().first().toMap().value("revision").toString());
            QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 25000);
            QCOMPARE(controller.events().size(), 0);
        }
    }
    void mailDraftLookupAndReplay() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        auto message = draft();
        message.remove("notes");
        message["timeZone"] = "America/New_York";
        message["mailKey"] = QString(64, QLatin1Char('b'));
        message["invitationUid"] = "sample-42@example.invalid";
        const auto expectedUid = QStringLiteral("hs-mail-") + message.value("mailKey").toString();
        {
            CalendarController controller;
            controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
            controller.initialize();
            QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
            QSignalSpy reviewed(&controller, &CalendarController::mailEventReviewed);
            QSignalSpy saved(&controller, &CalendarController::eventSaved);
            controller.reviewMailEvent(message);
            QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 1, 25000);
            QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
            QCOMPARE(reviewed.first().at(0).toMap().value("displayDate").toString(), "2026-09-25");
            QVERIFY(reviewed.first().at(1).toMap().isEmpty());
            QVERIFY(controller.events().isEmpty());
            auto copy = message;
            copy["notes"] = QStringLiteral("Private note");
            controller.saveEvent(copy);
            QTRY_COMPARE_WITH_TIMEOUT(saved.size(), 1, 25000);
            QCOMPARE(saved.first().first().toString(), expectedUid);
            QCOMPARE(controller.events().size(), 1);
            const auto stored = controller.events().first().toMap();
            QCOMPARE(stored.value("uid").toString(), expectedUid);
            QCOMPARE(stored.value("notes").toString(), "Private note");
            QVERIFY(!stored.contains("invitationUid"));
            QVERIFY(!stored.contains("mailKey"));

            copy["title"] = "Changed during review";
            controller.saveEvent(copy);
            QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
            QVERIFY(controller.errorMessage().contains("already"));
            QCOMPARE(saved.size(), 1);
            QCOMPARE(controller.events().size(), 1);
            QCOMPARE(controller.events().first().toMap(), stored);
        }
        // Search by UID, including when the event is outside the current range.
        CalendarController reopened;
        reopened.refreshRange({2027, 3, 1}, {2027, 4, 1});
        reopened.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!reopened.busy(), 25000);
        QVERIFY(reopened.events().isEmpty());
        QSignalSpy reviewed(&reopened, &CalendarController::mailEventReviewed);
        reopened.reviewMailEvent(message);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 1, 25000);
        QVERIFY2(reopened.errorMessage().isEmpty(), qPrintable(reopened.errorMessage()));
        auto match = reviewed.last().at(1).toMap();
        QCOMPARE(match.value("uid").toString(), expectedUid);
        QVERIFY(match.value("editable").toBool());
        QCOMPARE(match.value("notes").toString(), "Private note");
        QVERIFY(reopened.events().isEmpty());

        // A UID supplied by an unrelated invitation may match a pre-existing
        // calendar object. This must not be treated as its own editable copy.
        auto other = message;
        other["mailKey"] = QString(64, QLatin1Char('c'));
        other["invitationUid"] = expectedUid;
        reopened.reviewMailEvent(other);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 2, 25000);
        const auto original = reviewed.last().at(1).toMap();
        QCOMPARE(original.value("uid").toString(), expectedUid);
        QVERIFY(!original.value("editable").toBool());

        other["invitationUid"] = QStringLiteral("a'\") (uid? \"") + expectedUid;
        reopened.reviewMailEvent(other);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 3, 25000);
        QVERIFY2(reopened.errorMessage().isEmpty(), qPrintable(reopened.errorMessage()));
        QVERIFY(reviewed.last().at(1).toMap().isEmpty());

        QSignalSpy edited(&reopened, &CalendarController::eventSaved);
        match["title"] = QStringLiteral("Updated by user");
        reopened.saveEvent(match);
        QTRY_VERIFY_WITH_TIMEOUT(!reopened.busy(), 25000);
        QVERIFY2(reopened.errorMessage().isEmpty(), qPrintable(reopened.errorMessage()));
        QCOMPARE(edited.size(), 1);
        reopened.reviewMailEvent(message);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 4, 25000);
        match = reviewed.last().at(1).toMap();
        QCOMPARE(match.value("title").toString(), "Updated by user");
        QSignalSpy removed(&reopened, &CalendarController::eventDeleted);
        QSignalSpy forgotten(&reopened, &CalendarController::mailChangeCommitted);
        reopened.deleteEvent(match);
        QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 25000);
        QCOMPARE(forgotten.size(), 1);
        QVERIFY(forgotten.first().last().toBool());
        QCOMPARE(forgotten.first().first().toMap().value("mailKey"), message.value("mailKey"));
        reopened.reviewMailEvent(message);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 5, 25000);
        QVERIFY(reviewed.last().at(1).toMap().isEmpty());
    }
    void mailDraftBoundaries() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QSignalSpy reviewed(&controller, &CalendarController::mailEventReviewed);
        auto singleDay = draft(true);
        singleDay["endDate"] = singleDay["startDate"];
        singleDay["mailKey"] = QString(64, QLatin1Char('a'));
        singleDay["invitationUid"] = QString();
        controller.reviewMailEvent(singleDay);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 1, 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(reviewed.first().at(0).toMap().value("endDate").toString(), "2026-09-24");
        QCOMPARE(reviewed.first().at(0).toMap().value("displayDate").toString(), "2026-09-24");

        auto invalid = singleDay;
        invalid["mailKey"] = "not-an-event-key";
        controller.reviewMailEvent(invalid);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 2, 25000);
        QVERIFY(!controller.errorMessage().isEmpty());
        QVERIFY(reviewed.last().first().toMap().isEmpty());
        controller.saveEvent(invalid);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(controller.errorMessage().contains("identified"));

        controller.reviewMailEvent(singleDay);
        controller.setMutationsAllowed(false);
        controller.setMutationsAllowed(true);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 3, 25000);
        QVERIFY(!controller.errorMessage().isEmpty());
        QVERIFY(reviewed.last().first().toMap().isEmpty());
        QVERIFY(controller.events().isEmpty());

        singleDay["endDate"] = QStringLiteral("2027-09-24");
        controller.reviewMailEvent(singleDay);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 4, 25000);
        QCOMPARE(reviewed.last().first().toMap().value("conflictCount").toInt(), -1);
    }
    void mailEventChangesAndConflicts() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QSignalSpy reviewed(&controller, &CalendarController::mailEventReviewed);
        QSignalSpy committed(&controller, &CalendarController::mailChangeCommitted);
        connect(&controller, &CalendarController::mailChangeCommitted, &controller,
                [](const QVariantMap &event, bool removed) { QVERIFY(recordMailEvent(event, removed)); });

        auto series = draft();
        series["startDate"] = QStringLiteral("2026-09-23");
        series["endDate"] = series.value("startDate");
        series["startTime"] = QStringLiteral("10:00");
        series["endTime"] = QStringLiteral("11:00");
        series["timeZone"] = QStringLiteral("UTC");
        series["recurrence"] = QVariantMap{{"frequency", "daily"}, {"interval", 1},
            {"weekdays", QVariantList{}}, {"end", "count"}, {"count", 3}, {"until", ""}};
        controller.saveEvent(series);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(controller.events().size(), 3);
        const auto master = controller.events().first().toMap().value("seriesDraft").toMap();

        auto add = draft();
        const QString key(64, QLatin1Char('d'));
        add["mailKey"] = key;
        add["invitationUid"] = QStringLiteral("reservation-42@example.invalid");
        add["mailRevision"] = QStringLiteral("1000");
        add["timeZone"] = QStringLiteral("UTC");
        add["endDate"] = add.value("startDate");
        add["startTime"] = QStringLiteral("08:30");
        add["endTime"] = QStringLiteral("10:00");
        controller.reviewMailEvent(add);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 1, 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        // An event ending exactly at the next start is not an overlap.
        QCOMPARE(reviewed.last().first().toMap().value("conflictCount").toInt(), 0);
        controller.saveEvent(add);
        QTRY_COMPARE_WITH_TIMEOUT(committed.size(), 1, 25000);
        QCOMPARE(committed.last().first().toMap().value("mailRevision").toString(), "1000");
        QVERIFY(savedMailEvent(key));
        const auto saved = controller.events();

        auto update = add;
        update["action"] = QStringLiteral("update");
        update["sequence"] = 1;
        update["estimatedEnd"] = true;
        update["startTime"] = QStringLiteral("08:45");
        update["endTime"] = QStringLiteral("09:45");
        controller.reviewMailEvent(update);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 2, 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        const auto proposed = reviewed.last().first().toMap();
        auto edit = reviewed.last().last().toMap();
        QVERIFY(proposed.value("durationPreserved").toBool());
        QCOMPARE(proposed.value("endTime").toString(), "10:15");
        // Count the recurring appointment, not the personal copy being moved.
        QCOMPARE(proposed.value("conflictCount").toInt(), 1);
        QCOMPARE(controller.events(), saved);
        QCOMPARE(committed.size(), 1);
        edit["mailChange"] = proposed;
        edit["eventStartTime"] = proposed.value("startTime");
        edit["eventEndTime"] = proposed.value("endTime");

        auto rebound = master;
        rebound["mailChange"] = proposed;
        controller.saveEvent(rebound);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(controller.errorMessage().contains("does not match"));
        QCOMPARE(committed.size(), 1);

        controller.saveEvent(edit);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(committed.size(), 2);
        QCOMPARE(committed.last().first().toMap(), proposed);
        QVERIFY(!committed.last().last().toBool());
        controller.reviewMailEvent(update);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 3, 25000);
        QVERIFY(controller.errorMessage().contains("outdated"));
        QVERIFY(reviewed.last().first().toMap().isEmpty());

        QVariantMap cancel{{"action", "cancel"}, {"sequence", 2}, {"mailRevision", "2000"},
                           {"mailKey", key}, {"invitationUid", add.value("invitationUid")}};
        controller.reviewMailEvent(cancel);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 4, 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        auto target = reviewed.last().last().toMap();
        QCOMPARE(target.value("eventEndTime").toString(), "10:15");
        QCOMPARE(target.value("notes"), add.value("notes"));
        QCOMPARE(controller.events().size(), 4);
        target["mailChange"] = reviewed.last().first().toMap();
        // A newer receipt written after review invalidates a pending change.
        QVERIFY(recordMailEvent(cancel, false));
        controller.deleteEvent(target);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(committed.size(), 2);
        QVERIFY(controller.errorMessage().contains("out of date"));
        QCOMPARE(controller.events().size(), 4);

        cancel["sequence"] = 3;
        controller.reviewMailEvent(cancel);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 5, 25000);
        target = reviewed.last().last().toMap();
        target["mailChange"] = reviewed.last().first().toMap();
        controller.deleteEvent(target);
        QTRY_COMPARE_WITH_TIMEOUT(committed.size(), 3, 25000);
        QVERIFY(committed.last().last().toBool());
        QVERIFY(!savedMailEvent(key));
        QCOMPARE(controller.events().size(), 3);
        controller.reviewMailEvent(cancel);
        QTRY_COMPARE_WITH_TIMEOUT(reviewed.size(), 6, 25000);
        QVERIFY(controller.errorMessage().contains("No matching personal copy"));
        controller.deleteEvent(master);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(controller.events().isEmpty());
    }
    void localServiceRestartPersistence() {
        const auto phase = qEnvironmentVariable("HYPRSHELLD_CALENDAR_RESTART_PHASE");
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1" || phase.isEmpty())
            QSKIP("The isolated wrapper runs this before and after restarting EDS.");
        CalendarController controller;
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.ready(), qPrintable(controller.errorMessage()));
        if (phase == "seed") {
            QCOMPARE(controller.events().size(), 0);
            QSignalSpy created(&controller, &CalendarController::eventSaved);
            controller.saveEvent(draft(true));
            QTRY_COMPARE_WITH_TIMEOUT(created.size(), 1, 25000);
            QCOMPARE(controller.events().size(), 1);
        } else {
            QCOMPARE(phase, QStringLiteral("verify"));
            QCOMPARE(controller.events().size(), 1);
            const auto event = controller.events().first().toMap();
            QVERIFY(event.value("allDay").toBool());
            QCOMPARE(event.value("startDate"), draft(true).value("startDate"));
            QCOMPARE(event.value("endDate"), draft(true).value("endDate"));
            QCOMPARE(event.value("notes"), draft(true).value("notes"));
            QSignalSpy removed(&controller, &CalendarController::eventDeleted);
            controller.deleteEvent(event.value("uid").toString(), event.value("revision").toString());
            QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 25000);
            QCOMPARE(controller.events().size(), 0);
        }
    }
    void localRecurringCrudAndExceptionRetention() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1") QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1}); controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.ready(), qPrintable(controller.errorMessage()));
        auto candidate = draft();
        candidate["startDate"] = QStringLiteral("2026-09-24"); candidate["endDate"] = QStringLiteral("2026-09-24");
        candidate["startTime"] = QStringLiteral("10:00"); candidate["endTime"] = QStringLiteral("11:00");
        candidate["timeZone"] = QStringLiteral("America/New_York");
        candidate["recurrence"] = QVariantMap{{"frequency", "daily"}, {"interval", 1}, {"weekdays", QVariantList{}}, {"end", "count"}, {"count", 4}, {"until", ""}};
        QSignalSpy saved(&controller, &CalendarController::eventSaved);
        controller.saveEvent(candidate);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(saved.size(), 1);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(controller.events().size(), 4);
        const auto stale = controller.events().at(1).toMap();
        auto occurrence = stale;
        occurrence["title"] = QStringLiteral("Only this occurrence");
        occurrence["eventStartDate"] = QStringLiteral("2026-09-29");
        occurrence["eventEndDate"] = QStringLiteral("2026-09-29");
        controller.saveEvent(occurrence);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(saved.size(), 2);
        QCOMPARE(controller.events().size(), 4);
        QCOMPARE(controller.events().last().toMap().value("eventStartDate").toString(), QStringLiteral("2026-09-29"));
        QCOMPARE(controller.events().last().toMap().value("recurrenceId"), stale.value("recurrenceId"));
        QCOMPARE(controller.events().last().toMap().value("title").toString(), QStringLiteral("Only this occurrence"));
        controller.saveEvent(stale);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(controller.errorMessage().contains("changed"));
        QCOMPARE(saved.size(), 2);
        auto master = controller.events().first().toMap().value("seriesDraft").toMap();
        QVERIFY(master.value("hasExceptions").toBool());
        master["title"] = QStringLiteral("Series title");
        controller.saveEvent(master);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(saved.size(), 3);
        QCOMPARE(controller.events().first().toMap().value("title").toString(), QStringLiteral("Series title"));
        QCOMPARE(controller.events().last().toMap().value("title").toString(), QStringLiteral("Only this occurrence"));
        master = controller.events().first().toMap().value("seriesDraft").toMap();
        master["eventStartTime"] = QStringLiteral("10:30");
        controller.saveEvent(master);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(saved.size(), 3);
        QVERIFY(controller.errorMessage().contains("exceptions"));
        const auto current = controller.events().first().toMap();
        const auto moved = controller.draftForTimes(current, current.value("start").toDateTime().addSecs(1801), current.value("end").toDateTime().addSecs(1801));
        QVERIFY(!moved.isEmpty());
        controller.saveEvent(moved);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(saved.size(), 4);
        QCOMPARE(controller.events().first().toMap().value("start").toDateTime().time().second(), 1);
        QSignalSpy removed(&controller, &CalendarController::eventDeleted);
        auto selected = controller.events().at(1).toMap();
        const auto removedRid = selected.value("recurrenceId");
        controller.deleteEvent(selected);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(removed.size(), 1); QCOMPARE(controller.events().size(), 3);
        for (const auto &event : controller.events()) QVERIFY(event.toMap().value("recurrenceId") != removedRid);
        controller.deleteEvent(controller.events().last().toMap());
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(removed.size(), 2); QCOMPARE(controller.events().size(), 2);
        controller.deleteEvent(controller.events().first().toMap().value("seriesDraft").toMap());
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(removed.size(), 3); QVERIFY(controller.events().isEmpty());
    }
    void unavailableServiceRetries() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1"
            || qEnvironmentVariable("HYPRSHELLD_CALENDAR_RESTART_PHASE") != "unavailable")
            QSKIP("The isolated wrapper runs this with no EDS services available.");
        CalendarController controller;
        QSignalSpy activity(&controller, &CalendarController::busyChanged);
        controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(!controller.ready()); QVERIFY(!controller.errorMessage().isEmpty());
        QCOMPARE(activity.size(), 2);
        controller.initialize();
        QVERIFY(controller.busy());
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(activity.size(), 4);
        QVERIFY(!controller.ready()); QVERIFY(!controller.errorMessage().isEmpty());
    }
    void accountFailureDoesNotDisableLocalCalendar() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        controller.setAccountSources({accountSource()});
        controller.setAccountSourcesAvailable(true);
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(controller.ready());
        QCOMPARE(controller.calendars().size(), 2);
        QVERIFY(controller.calendars().first().toMap().value("writable").toBool());
        QVERIFY(!controller.calendars().last().toMap().value("available").toBool());
        QVERIFY(!controller.calendars().last().toMap().value("error").toString().isEmpty());
        QSignalSpy saved(&controller, &CalendarController::eventSaved);
        controller.saveEvent(draft());
        QTRY_COMPARE_WITH_TIMEOUT(saved.size(), 1, 25000);
        const auto localEvent = controller.events().first().toMap();
        controller.setAccountSourcesAvailable(false);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(controller.events().first().toMap().value("uid"), localEvent.value("uid"));
        QVERIFY(controller.calendars().first().toMap().value("writable").toBool());
        QSignalSpy removed(&controller, &CalendarController::eventDeleted);
        controller.deleteEvent(localEvent.value("sourceId").toString(), localEvent.value("uid").toString(),
                               localEvent.value("revision").toString());
        QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 25000);
        controller.setAccountSources({});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(controller.calendars().size(), 1);
    }
    void independentClientAndUnsupportedSeries() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1}); controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY2(controller.ready(), qPrintable(controller.errorMessage()));
        g_autoptr(GError) failure = nullptr;
        g_autoptr(ESourceRegistry) registry = e_source_registry_new_sync(nullptr, &failure);
        QVERIFY2(registry, failure ? failure->message : "No registry");
        g_autoptr(ESource) source = e_source_registry_ref_source(registry, LocalSourceUid);
        QVERIFY(source);
        g_autoptr(EClient) baseClient = e_cal_client_connect_sync(source, E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                                                 static_cast<guint32>(-1), nullptr, &failure);
        auto *client = E_CAL_CLIENT(baseClient);
        QVERIFY2(client, failure ? failure->message : "No calendar");
        QString error;
        g_autoptr(ICalComponent) series = buildEvent(draft(true), nullptr, QTimeZone::UTC, &error);
        i_cal_component_take_property(series, i_cal_property_new_from_string("RRULE:FREQ=DAILY;COUNT=3"));
        gchar *uid = nullptr;
        QVERIFY(e_cal_client_create_object_sync(client, series, E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE, &uid, nullptr, &failure));
        const auto seriesUid = QByteArray(uid); g_free(uid);
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(controller.events().size(), 3);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QVERIFY(e_cal_client_remove_object_sync(client, seriesUid.constData(), nullptr, E_CAL_OBJ_MOD_ALL,
                                                E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE, nullptr, &failure));
        QSignalSpy created(&controller, &CalendarController::eventSaved);
        controller.saveEvent(draft());
        QTRY_COMPARE_WITH_TIMEOUT(created.size(), 1, 25000);
        const auto stale = controller.events().first().toMap();
        const auto eventUid = stale.value("uid").toString().toUtf8();
        g_autoptr(ICalComponent) event = nullptr;
        QVERIFY(e_cal_client_get_object_sync(client, eventUid.constData(), nullptr, &event, nullptr, &failure));
        i_cal_component_set_summary(event, "Changed independently");
        QVERIFY(e_cal_client_modify_object_sync(client, event, E_CAL_OBJ_MOD_ALL,
                                                E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE, nullptr, &failure));
        controller.saveEvent(stale);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(created.size(), 1);
        QVERIFY(controller.errorMessage().contains("changed"));
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(controller.events().first().toMap().value("title").toString(), QStringLiteral("Changed independently"));
        QCOMPARE(controller.events().first().toMap().value("notes"), draft().value("notes"));
        QSignalSpy removed(&controller, &CalendarController::eventDeleted);
        controller.deleteEvent(QString::fromUtf8(eventUid), controller.events().first().toMap().value("revision").toString());
        QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 25000);
    }
    void rangeBurstCoalesces() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        QSignalSpy activity(&controller, &CalendarController::busyChanged);
        QSignalSpy ranges(&controller, &CalendarController::eventsChanged);
        controller.refreshRange({2026, 1, 1}, {2026, 1, 2});
        controller.initialize();
        for (int i = 0; i < 10000; ++i) {
            const auto day = QDate(2026, 3, 1).addDays(i % 281);
            controller.refreshRange(day, day.addDays(1 + i % 93));
        }
        QTRY_COMPARE_WITH_TIMEOUT(activity.size(), 4, 25000);
        QCOMPARE(ranges.size(), 1);
        QVERIFY(controller.ready());
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
    }
    void disableDuringSaveDispatch() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(controller.ready());
        QSignalSpy saved(&controller, &CalendarController::eventSaved);
        connect(&controller, &CalendarController::busyChanged, &controller, [&] {
            if (controller.busy()) controller.setMutationsAllowed(false);
        }, Qt::SingleShotConnection);
        controller.saveEvent(draft());
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(saved.size(), 0);
        QVERIFY(!controller.errorMessage().isEmpty());
        controller.setMutationsAllowed(true);
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QVERIFY(controller.events().isEmpty());
    }
    void rangeRefreshReentrancy() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        QSignalSpy activity(&controller, &CalendarController::busyChanged);
        QSignalSpy ranges(&controller, &CalendarController::eventsChanged);
        connect(&controller, &CalendarController::readyChanged, &controller, [&] {
            if (controller.ready()) controller.refreshRange({2026, 11, 1}, {2026, 12, 1});
        });
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        controller.refreshRange({2026, 10, 1}, {2026, 11, 1});
        QTRY_COMPARE_WITH_TIMEOUT(activity.size(), 4, 25000);
        QTRY_VERIFY_WITH_TIMEOUT(!controller.busy(), 25000);
        QCOMPARE(activity.size(), 4);
        QCOMPARE(ranges.size(), 1);
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
    }
    void idlePublishesCoherentStateBeforeReentrantSave() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1")
            QSKIP("Run through the isolated EDS test wrapper.");
        CalendarController controller;
        QSignalSpy saved(&controller, &CalendarController::eventSaved);
        bool submitted = false;
        connect(&controller, &CalendarController::busyChanged, &controller, [&] {
            if (controller.busy() || submitted) return;
            submitted = true;
            QVERIFY(controller.ready());
            QVERIFY(controller.calendars().first().toMap().value("writable").toBool());
            QVERIFY(controller.errorMessage().isEmpty());
            controller.saveEvent(draft());
            QVERIFY(controller.busy());
        });
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QTRY_COMPARE_WITH_TIMEOUT(saved.size(), 1, 25000);
        QVERIFY(!controller.busy());
        QCOMPARE(controller.events().size(), 1);
        const auto event = controller.events().first().toMap();
        QSignalSpy removed(&controller, &CalendarController::eventDeleted);
        controller.deleteEvent(event.value("uid").toString(), event.value("revision").toString());
        QTRY_COMPARE_WITH_TIMEOUT(removed.size(), 1, 25000);
        QVERIFY(controller.events().isEmpty());
    }
};

QTEST_GUILESS_MAIN(CalendarEventTest)
#include "calendar_event_test.moc"
