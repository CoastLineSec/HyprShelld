#include "attachment_calendar.h"
#include "application/mail_event.h"
#include "email_attachments.h"

#include <QCryptographicHash>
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
        QVERIFY(content.value("canAdd").toBool());
        QVERIFY(!content.contains("proposal"));
        files.addCalendarEvent(u"another"_s);
        QVERIFY(!files.calendarBusy());
        files.clear();
        files.addCalendarEvent(id);
        files.openCalendarDay();
        QVERIFY(!files.calendarBusy() && files.calendarError().isEmpty());
    }

    void projectedCalendarFile()
    {
        auto event = calendarMailDraft(fixtureEvent("DTSTART;VALUE=DATE:20270205\r\n"
            "DTEND;VALUE=DATE:20270207\r\nSUMMARY:Meet\\, greet\r\n"
            "ORGANIZER:mailto:private@example.test\r\nATTENDEE:mailto:guest@example.test"));
        QVERIFY(validMailEvent(event));
        event["location"] = QString(85, QChar(0x65e5));
        const auto file = personalCalendarFile(event);
        QVERIFY(file.contains("DTEND;VALUE=DATE:20270207"));
        QVERIFY(!file.contains("ATTENDEE") && !file.contains("private") && !file.contains("METHOD:"));
        const auto copy = calendarMailDraft(file);
        QCOMPARE(copy.value("location"), event.value("location"));
        QCOMPARE(copy.value("title"), event.value("title"));
        event["location"] = u"Place\r\nATTACH:somewhere"_s;
        QVERIFY(personalCalendarFile(event).isEmpty());
        event = calendarMailDraft(fixtureEvent("DTSTART;TZID=America/New_York:20270407T150000"));
        QVERIFY(personalCalendarFile(event).contains("DTSTART:20270407T190000Z"));
        event["sourceId"] = u"unapproved"_s;
        QVERIFY(!validMailEvent(event));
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

    void privateDraftHasOnlyReviewedFields()
    {
        const auto draft = calendarMailDraft(fixtureEvent(
            "SUMMARY:Plan\\, review and re\r\n lease\r\n"
            "DTSTART;TZID=America/New_York:20271231T233000\r\nDTEND:20280101T060000Z\r\n"
            "LOCATION:Room 2\r\nORGANIZER;CN=Host:mailto:host@example.test\r\n"
            "ATTENDEE:mailto:private@example.test\r\nDESCRIPTION:Private message\r\n"
            "URL:https://private.example.test/\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\n"
            "TRIGGER:-PT10M\r\nDESCRIPTION:Private reminder\r\nEND:VALARM"));
        const auto key = QCryptographicHash::hash("host@example.test\0event@example.test"_ba, QCryptographicHash::Sha256);
        const QVariantMap expected{
            {"title", "Plan, review and release"}, {"location", "Room 2"}, {"allDay", false},
            {"startDate", "2027-12-31"}, {"startTime", "23:30"}, {"endDate", "2028-01-01"}, {"endTime", "01:00"},
            {"timeZone", "America/New_York"}, {"estimatedEnd", false}, {"mailKey", QString::fromLatin1(key.toHex())},
            {"invitationUid", "event@example.test"}};
        QCOMPARE(draft, expected);
        const auto rescheduled = calendarMailDraft(fixtureEvent(
            "DTSTART:20271231T233000Z\r\nORGANIZER:mailto:host@example.test"));
        QCOMPARE(rescheduled.value("mailKey"), draft.value("mailKey"));
        const auto unrelated = calendarMailDraft(fixtureEvent(
            "DTSTART:20271231T233000Z\r\nORGANIZER:mailto:another@example.test"));
        QVERIFY(unrelated.value("mailKey") != draft.value("mailKey"));
    }

    void allDayDraftUsesInclusiveLastDate()
    {
        const auto draft = calendarMailDraft(fixtureEvent(
            "DTSTART;VALUE=DATE:20280228\r\nDTEND;VALUE=DATE:20280301", "PUBLISH"));
        QCOMPARE(draft.value("startDate"), u"2028-02-28"_s);
        QCOMPARE(draft.value("endDate"), u"2028-02-29"_s);
        QCOMPARE(draft.value("startTime"), u"00:00"_s);
        QCOMPARE(draft.value("endTime"), u"00:00"_s);
        QCOMPARE(draft.value("allDay"), true);
        const auto single = calendarMailDraft(fixtureEvent("DTSTART;VALUE=DATE:20280228", {}));
        QCOMPARE(single.value("endDate"), u"2028-02-28"_s);
        QCOMPARE(single.value("estimatedEnd"), false);
    }

    void durationAndEstimate()
    {
        const auto timed = calendarMailDraft(fixtureEvent("DTSTART:20271231T233000Z"));
        QCOMPARE(timed.value("estimatedEnd"), true);
        QCOMPARE(timed.value("timeZone"), u"UTC"_s);
        QCOMPARE(timed.value("endDate"), u"2028-01-01"_s);
        QCOMPARE(timed.value("endTime"), u"00:30"_s);
        const auto floating = calendarMailDraft(fixtureEvent("DTSTART:20271231T120000\r\nDURATION:PT45M"));
        QCOMPARE(floating.value("timeZone"), QString::fromUtf8(QTimeZone::systemTimeZoneId()));
        QCOMPARE(floating.value("endTime"), u"12:45"_s);
        QCOMPARE(floating.value("estimatedEnd"), false);
        const auto overnight = calendarMailDraft(fixtureEvent(
            "DTSTART;TZID=America/New_York:20260307T100000\r\nDURATION:P1D"));
        QCOMPARE(overnight.value("endDate"), u"2026-03-08"_s);
        QCOMPARE(overnight.value("endTime"), u"10:00"_s);
    }

    void unsupportedEventsStayPreviewOnly()
    {
        const QByteArray start = "DTSTART:20270601T120000Z";
        for (const auto field : {"STATUS:CANCELLED", "SEQUENCE:1", "RRULE:FREQ=DAILY", "RDATE:20270605T123000Z",
                                 "EXDATE:20270605T123000Z", "RECURRENCE-ID:20270605T123000Z",
                                 "DTEND:20270601T120000Z", "DTEND:20270531T130000Z", "DTEND:20270601T120100",
                                 "DTEND;VALUE=DATE:20270602", "DTEND:20270601T130001Z", "DTEND:20270601T130000Z\r\nDURATION:PT1H",
                                 "DTEND;TZID=Unknown/Zone:20270601T153000", "DTEND;TZID=America/New_York:20271107T013000",
                                 "DURATION:-PT1H", "DURATION:PT0H", "ORGANIZER:https://example.test/"}) {
            const auto data = fixtureEvent(start + "\r\n" + field);
            QVERIFY2(!calendarPreview(data).isEmpty(), field);
            QVERIFY2(calendarMailDraft(data).isEmpty(), field);
        }
        QVERIFY(calendarMailDraft(fixtureEvent(start, "CANCEL")).isEmpty());
        QVERIFY(calendarMailDraft(fixtureEvent("DTSTART;VALUE=DATE:20280228\r\nDURATION:PT1H")).isEmpty());
        QVERIFY(calendarMailDraft(fixtureEvent("DTSTART:20270601T120001Z")).isEmpty());
        QVERIFY(calendarMailDraft(fixtureEvent(start).replace("event@example.test", QByteArray(513, 'a'))).isEmpty());
        QVERIFY(calendarMailDraft(fixtureEvent(start).replace("event@example.test", "bad\\nuid")).isEmpty());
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
            QVERIFY(calendarMailDraft(fixtureEvent(fields)).isEmpty());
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

    void changeUsesOrganizerAndUid()
    {
        const QByteArray fields = "ORGANIZER:mailto:person@example.test\r\nSUMMARY:Review";
        const auto original = fixtureEvent(fields + "\r\nDTSTART:20270101T120000Z");
        const auto later = fixtureEvent(fields + "\r\nSEQUENCE:3\r\nDTSTART:20270102T130000Z");
        const auto identity = calendarMailDraft(original);
        QVERIFY(calendarMailChange(original).isEmpty());
        QVERIFY(calendarMailDraft(later).isEmpty());
        const auto review = calendarMailChange(later);
        QCOMPARE(review.size(), 13);
        QCOMPARE(review.value("action"), u"update"_s);
        QCOMPARE(review.value("sequence"), 3);
        QCOMPARE(review.value("startDate"), u"2027-01-02"_s);
        QCOMPARE(review.value("mailKey"), identity.value("mailKey"));
        QCOMPARE(review.value("invitationUid"), identity.value("invitationUid"));

        const auto cancelled = fixtureEvent(fields + "\r\nSEQUENCE:4", "CANCEL");
        const auto remove = calendarMailChange(cancelled);
        QCOMPARE(remove.size(), 4);
        QCOMPARE(remove.value("action"), u"cancel"_s);
        QCOMPARE(remove.value("sequence"), 4);
        QCOMPARE(remove.value("mailKey"), identity.value("mailKey"));
        QCOMPARE(remove.value("invitationUid"), identity.value("invitationUid"));
        QVERIFY(calendarMailDraft(cancelled).isEmpty());
        const auto preview = calendarPreview(cancelled);
        QCOMPARE(preview.value("method"), u"Cancellation"_s);
        QVERIFY(preview.value("date").toString().isEmpty());
        QVERIFY(!preview.value("time").toString().isEmpty());
        const auto cancelledStatus = calendarMailChange(fixtureEvent(fields + "\r\nSTATUS:CANCELLED", "PUBLISH"));
        QCOMPARE(cancelledStatus.value("action"), u"cancel"_s);
        QCOMPARE(cancelledStatus.value("sequence"), 0);

        const auto other = calendarMailChange(QByteArray(later).replace("person@", "another@"));
        QVERIFY(other.value("mailKey") != identity.value("mailKey"));
        const auto otherUid = calendarMailChange(QByteArray(later).replace("event@", "other@"));
        QVERIFY(otherUid.value("mailKey") != identity.value("mailKey"));
    }

    void uncertainChangesCannotBeApplied()
    {
        const QByteArray fields = "ORGANIZER:mailto:person@example.test\r\nSEQUENCE:3";
        const QByteArray start = "DTSTART:20270102T130000Z";
        for (const auto extra : {"RECURRENCE-ID:20270101T130000Z", "RRULE:FREQ=WEEKLY", "RDATE:20270103T130000Z",
                                 "EXDATE:20270101T130000Z", "SEQUENCE:4", "ORGANIZER:mailto:other@example.test",
                                 "UID:another", "DTSTART:20270101T130000Z"}) {
            const auto details = fields + "\r\n" + start + "\r\n" + extra;
            QVERIFY2(calendarMailChange(fixtureEvent(details)).isEmpty(), extra);
            QVERIFY2(calendarMailChange(fixtureEvent(details, "CANCEL")).isEmpty(), extra);
        }
        QVERIFY(calendarMailChange(fixtureEvent(fields)).isEmpty());
        QVERIFY(calendarMailChange(fixtureEvent(start, "CANCEL")).isEmpty());
        QVERIFY(calendarMailChange(fixtureEvent(start + "\r\nSEQUENCE:3")).isEmpty());
        QVERIFY(calendarMailChange(fixtureEvent(fields + "\r\nSTATUS:CONFIRMED", "CANCEL")).isEmpty());
        QVERIFY(calendarMailChange(fixtureEvent(fields + "\r\nDTSTART;TZID=Unknown/Zone:20270101T120000")).isEmpty());
        QVERIFY(calendarMailChange(fixtureEvent(fields, "CANCEL").replace("mailto:", "https:")).isEmpty());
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
            fixtureEvent(start + "\r\nSEQUENCE:4294967296"), fixtureEvent(start + "\r\nSEQUENCE:0abc"),
            fixtureEvent(start + "\r\nDURATION:PT4294967297H"),
            fixtureEvent(start + "\r\n" + start), fixtureEvent(start + "\r\nSUMMARY:A\r\nSUMMARY:B"),
            fixtureEvent(start + "\r\nEND:VEVENT\r\nBEGIN:VEVENT\r\nUID:second\r\n" + start),
            fixtureEvent(start + "\r\nBEGIN:VALARM\r\nBEGIN:VALARM\r\nEND:VALARM\r\nEND:VALARM"),
            fixtureEvent(start + "\r\nSUMMARY:" + QByteArray(1, '\0')),
            fixtureEvent(start + "\r\nSUMMARY:" + QByteArray(1, char(0xff))),
            fixtureEvent(start + "\r\nSUMMARY:" + QByteArray(9000, 'a')),
            valid + QByteArray(129 * 1024, 'a')};
        for (const auto &input : unsupported) {
            QVERIFY(calendarPreview(input).isEmpty());
            QVERIFY(calendarMailDraft(input).isEmpty());
            QVERIFY(calendarMailChange(input).isEmpty());
        }
    }
};

QTEST_GUILESS_MAIN(CalendarPreviewTest)
#include "attachment_calendar_test.moc"
