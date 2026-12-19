#include "attachment_calendar.h"
#include "email_attachments.h"

#include <QSignalSpy>
#include <QUuid>

#include <QDateTime>
#include <QTest>
#include <QTimeZone>

using namespace HyprShelld;
using namespace Qt::StringLiterals;

namespace {

QByteArray fixtureEvent(const QByteArray &fields, const QByteArray &method = "REQUEST")
{
    QByteArray document = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n";
    if (!method.isEmpty())
        document += "METHOD:" + method + "\r\n";
    return document + "BEGIN:VEVENT\r\nUID:event@example.test\r\n" + fields
        + "\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
}

} // namespace

class CalendarPreviewTest final : public QObject {
    Q_OBJECT

private slots:
    void previewIsBoundToCurrentAttachment()
    {
        EmailAttachments files;
        const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto data = fixtureEvent("DTSTART;VALUE=DATE:20271223");
        const QVariantMap invite{{"id", id}, {"name", "workshop.ics"}, {"data", data}};
        QVERIFY(files.restore(u"scope"_s, u"draft"_s, {invite}));
        QSignalSpy ready(&files, &EmailAttachments::previewReady);
        files.preview(id);
        QTRY_COMPARE(ready.size(), 1);
        const auto content = ready.first().last().toMap();
        QCOMPARE(content.value("date"), u"2027-12-23"_s);
        QVERIFY(!files.calendarBusy() && files.calendarError().isEmpty());
        files.clear();
        files.openCalendarDay();
        QVERIFY(!files.calendarBusy() && files.calendarError().isEmpty());
    }

    void displaysOnlyEventDetails()
    {
        const auto item = calendarPreview(fixtureEvent(
            "SUMMARY:Plan\\, review and re\r\n lease\r\n"
            "DTSTART;VALUE=DATE:20280229\r\nDTEND;VALUE=DATE:20280301\r\n"
            "LOCATION:Room 2\r\nORGANIZER;CN=Host:mailto:host@example.test\r\n"
            "ATTENDEE:mailto:private@example.test\r\n"
            "URL:https://private.example.test/\r\n"
            "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT10M\r\n"
            "DESCRIPTION:private reminder\r\nEND:VALARM"));
        QCOMPARE(item.size(), 8);
        QCOMPARE(item.value(u"kind"_s).toString(), u"calendar"_s);
        QCOMPARE(item.value(u"method"_s).toString(), u"Invitation"_s);
        QCOMPARE(item.value(u"title"_s).toString(), u"Plan, review and release"_s);
        QCOMPARE(item.value(u"location"_s).toString(), u"Room 2"_s);
        QCOMPARE(item.value(u"organizer"_s).toString(), u"host@example.test"_s);
        QCOMPARE(item.value(u"date"_s).toString(), u"2028-02-29"_s);
        QVERIFY(item.value(u"time"_s).toString().contains(u"All day"));
        const auto text = item.value(u"text"_s).toString();
        QVERIFY(text.contains(u"host@example.test"));
        QVERIFY(!text.contains(u"private"));
        QVERIFY(!text.contains(u"event@example.test"));
    }

    void preservesWallDatesAndConvertsInstants()
    {
        const auto floating = calendarPreview(fixtureEvent("DTSTART:20261231T235900", {}));
        QCOMPARE(floating.value(u"date"_s).toString(), u"2026-12-31"_s);
        QVERIFY(floating.value(u"time"_s).toString().contains(u"Floating"));
        const QDateTime instant(QDate(2027, 1, 1), QTime(1, 0), QTimeZone::UTC);
        const auto localDay = instant.toLocalTime().date().toString(Qt::ISODate);
        const auto utc = calendarPreview(fixtureEvent("DTSTART:20270101T010000Z"));
        QCOMPARE(utc.value(u"date"_s).toString(), localDay);
        const auto zoned = calendarPreview(fixtureEvent("DTSTART;TZID=America/New_York:20261231T200000"));
        QCOMPARE(zoned.value(u"date"_s).toString(), localDay);
        QCOMPARE(zoned.value(u"time"_s), utc.value(u"time"_s));
    }

    void unresolvedTimeHasNoDayAction()
    {
        for (const auto fields : {"DTSTART;TZID=Unknown/Zone:20260301T110000",
                                  "DTSTART;TZID=America/New_York:20260308T023000",
                                  "DTSTART;TZID=America/New_York:20261101T013000"}) {
            const auto item = calendarPreview(fixtureEvent(fields));
            QVERIFY(!item.value(u"time"_s).toString().isEmpty());
            QVERIFY(item.value(u"date"_s).toString().isEmpty());
        }
    }

    void identifiesUpdatesWithoutExpandingRecurrence()
    {
        const QByteArray start = "DTSTART:20270601T120000Z";
        const auto series = calendarPreview(fixtureEvent(start + "\r\nSEQUENCE:3\r\nRRULE:FREQ=DAILY"));
        QCOMPARE(series.value(u"method"_s).toString(), u"Invitation update · Repeating"_s);
        const auto occurrence = calendarPreview(fixtureEvent(start + "\r\nRECURRENCE-ID:20270601T120000Z", "CANCEL"));
        QCOMPARE(occurrence.value(u"method"_s).toString(), u"Cancellation · Single occurrence"_s);
        const auto cancelled = calendarPreview(fixtureEvent(start + "\r\nSTATUS:CANCELLED", "PUBLISH"));
        QCOMPARE(cancelled.value(u"method"_s).toString(), u"Cancellation"_s);
    }

    void ignoresUnusablePresentationFields()
    {
        const auto item = calendarPreview(fixtureEvent("DTSTART:20260605T120000Z\r\n"
            "ORGANIZER:https://example.test/\r\nSUMMARY:Hi\xe2\x80\xaehidden\r\n"
            "LOCATION:" + QByteArray(512, 'a')));
        QCOMPARE(item.value(u"title"_s).toString(), u"Untitled event"_s);
        QVERIFY(item.value(u"organizer"_s).toString().isEmpty());
        QVERIFY(item.value(u"location"_s).toString().isEmpty());
    }

    void rejectsInvalidOrAmbiguousDocuments()
    {
        const QByteArray start = "DTSTART:20261201T113000Z";
        const auto valid = fixtureEvent(start);
        const QList<QByteArray> unsupported{
            {}, "Ordinary text", valid + valid, valid.left(valid.size() - 15),
            fixtureEvent(start, "REPLY"), fixtureEvent("SUMMARY:Missing start"), fixtureEvent("DTSTART;VALUE=DATE:20270229"),
            fixtureEvent("DTSTART:20261001T246000Z"), fixtureEvent("DTSTART;TZID=../system:20261101T120000"),
            fixtureEvent(start + "\r\n" + start), fixtureEvent(start + "\r\nSUMMARY:A\r\nSUMMARY:B"),
            fixtureEvent(start + "\r\nEND:VEVENT\r\nBEGIN:VEVENT\r\nUID:second\r\n" + start),
            fixtureEvent(start + "\r\nBEGIN:VALARM\r\nBEGIN:VALARM\r\nEND:VALARM\r\nEND:VALARM"),
            fixtureEvent(start + "\r\nSUMMARY:" + QByteArray(1, '\0')),
            fixtureEvent(start + "\r\nSUMMARY:" + QByteArray(1, char(0xff))),
            fixtureEvent(start + "\r\nSUMMARY:" + QByteArray(9000, 'a')),
            valid + QByteArray(129 * 1024, 'a')};
        for (const auto &input : unsupported)
            QVERIFY(calendarPreview(input).isEmpty());
    }
};

QTEST_GUILESS_MAIN(CalendarPreviewTest)
#include "attachment_calendar_test.moc"
