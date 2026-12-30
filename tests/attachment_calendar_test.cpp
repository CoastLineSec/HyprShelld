#include "attachment_calendar.h"
#include "application/mail_event.h"
#include "email_attachments.h"

#include <QCryptographicHash>
#include <QSet>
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
                                  "DTSTART;TZID=Eastern Standard Time:20260308T023000",
                                  "DTSTART;TZID=Eastern Standard Time:20261101T013000",
                                  "DTSTART;TZID=America/New_York:20260308T023000",
                                  "DTSTART;TZID=America/New_York:20261101T013000"}) {
            const auto item = calendarPreview(fixtureEvent(fields));
            QVERIFY(!item.value(u"time"_s).toString().isEmpty());
            QVERIFY(item.value(u"date"_s).toString().isEmpty());
            QVERIFY(calendarMailDraft(fixtureEvent(fields)).isEmpty());
        }
    }

    void windowsInvitationMatchesLocalZone_data()
    {
        QTest::addColumn<QByteArray>("fields");
        QTest::addColumn<QByteArray>("definition");
        const QByteArray eastern = "BEGIN:VTIMEZONE\r\nTZID:Eastern Standard Time\r\n"
            "BEGIN:DAYLIGHT\r\nDTSTART:19700308T020000\r\nTZOFFSETFROM:-0500\r\n"
            "TZOFFSETTO:-0400\r\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\r\n"
            "END:DAYLIGHT\r\nEND:VTIMEZONE\r\n";
        QTest::newRow("summer") << QByteArray("DTSTART;TZID=Eastern Standard Time:20270701T170000") << eastern;
        QTest::newRow("winter") << QByteArray("DTSTART;TZID=\"Eastern Standard Time\":20270101T170000\r\n"
                                              "DTEND:20270101T233000Z") << eastern;
        QTest::newRow("different-zones") << QByteArray("DTSTART;TZID=Eastern Standard Time:20270701T120000\r\n"
            "DTEND;TZID=GMT Standard Time:20270701T183000") << QByteArray{};
        QTest::newRow("only-end") << QByteArray("DTSTART;TZID=Europe/London:20270701T120000\r\n"
            "DTEND;TZID=Eastern Standard Time:20270701T090000") << eastern;
        QTest::newRow("crossing") << QByteArray("DTSTART;TZID=Eastern Standard Time:20260307T120000\r\n"
            "DURATION:P1D") << eastern;
    }

    void windowsInvitationMatchesLocalZone()
    {
        QFETCH(QByteArray, fields);
        QFETCH(QByteArray, definition);
        const auto request = fixtureEvent(fields + "\r\nORGANIZER:mailto:host@example.test\r\n"
            "ATTENDEE:mailto:guest@example.test").replace("BEGIN:VEVENT", definition + "BEGIN:VEVENT");
        const auto twin = QByteArray(request).replace("Eastern Standard Time", "America/New_York")
            .replace("GMT Standard Time", "Europe/London");
        QVERIFY(validMailEvent(calendarMailDraft(request)));
        QVERIFY(calendarPreview(request) == calendarPreview(twin));
        QVERIFY(calendarMailDraft(request) == calendarMailDraft(twin));
        QVERIFY(calendarReplyOptions(request) == calendarReplyOptions(twin));
        for (const auto &choice : {u"accept"_s, u"tentative"_s, u"decline"_s})
            QVERIFY(!calendarReply(request, u"guest@example.test"_s, choice).isEmpty());
        const auto update = [](QByteArray data) {
            return data.replace("BEGIN:VEVENT\r\n", "BEGIN:VEVENT\r\nSEQUENCE:2\r\n");
        };
        QVERIFY(validMailEvent(calendarMailChange(update(request))));
        QVERIFY(calendarMailChange(update(request)) == calendarMailChange(update(twin)));
    }

    void windowsZoneNeedsConsistentOffsets()
    {
        const QByteArray start = "DTSTART;TZID=Eastern Standard Time:20260307T120000\r\nDURATION:P1D";
        const QByteArray definition = "BEGIN:VTIMEZONE\r\nTZID:Eastern Standard Time\r\n"
            "BEGIN:STANDARD\r\nDTSTART:20250101T000000\r\nTZOFFSETTO:-0500\r\n"
            "END:STANDARD\r\nEND:VTIMEZONE\r\n";
        auto unknown = [&](const QByteArray &fields, const QByteArray &block) {
            const auto request = fixtureEvent(fields + "\r\nORGANIZER:mailto:host@example.test\r\n"
                "ATTENDEE:mailto:guest@example.test").replace("BEGIN:VEVENT", block + "BEGIN:VEVENT");
            const auto preview = calendarPreview(request);
            QVERIFY(preview.value("time").toString().contains(u"Unknown time zone"));
            QVERIFY(preview.value("date").toString().isEmpty());
            QVERIFY(calendarMailDraft(request).isEmpty());
            QVERIFY(calendarReplyOptions(request).isEmpty());
            QVERIFY(calendarReply(request, u"guest@example.test"_s, u"accept"_s).isEmpty());
        };
        unknown(start, definition);
        unknown(start, QByteArray(definition).replace("-0500", "-0400"));
        unknown("DTSTART:20260308T120000Z\r\nDTEND;TZID=Eastern Standard Time:20260308T130000", definition);
        const QByteArray winter = "DTSTART;TZID=Eastern Standard Time:20270101T150000";
        unknown(winter, definition + definition);
        unknown(winter, QByteArray(definition).replace("TZOFFSETTO:-0500\r\n", ""));
        unknown(winter, QByteArray(definition).replace("-0500", "-0460"));
        unknown(winter, QByteArray(definition).replace("-0500", ""));
        unknown("DTSTART:20260308T120000Z\r\nDTEND;TZID=Customized Time Zone:20260308T130000", {});
        unknown("DTSTART;TZID=eastern standard time:20270101T150000", {});
        unknown("DTSTART;TZID=Customized Time Zone:20270101T150000", {});
        const auto iana = fixtureEvent(start).replace("BEGIN:VEVENT", definition + "BEGIN:VEVENT")
            .replace("Eastern Standard Time", "America/New_York");
        QVERIFY(validMailEvent(calendarMailDraft(iana)));
        const auto huge = fixtureEvent(start).replace("BEGIN:VEVENT", definition.repeated(32) + "BEGIN:VEVENT");
        QVERIFY(calendarPreview(huge).isEmpty());
    }

    void windowsZoneTableUsesAvailableCalendarIds()
    {
        QSet<QByteArray> ids;
        const auto available = QTimeZone::availableTimeZoneIds();
        for (const auto &iana : available) {
            const auto id = QTimeZone::ianaIdToWindowsId(iana);
            if (!id.isEmpty())
                ids.insert(id);
        }
        QVERIFY(ids.contains("Eastern Standard Time"));
        for (const auto &id : ids) {
            // UTC is already understood and retains its original calendar identity.
            const auto expected = id == "UTC" || available.contains(id) ? id : QTimeZone::windowsIdToDefaultIanaId(id);
            const auto draft = calendarMailDraft(fixtureEvent("DTSTART;TZID=\"" + id + "\":20270701T120000"));
            if (expected != "UTC" && !available.contains(expected)) {
                QVERIFY(draft.isEmpty());
                continue;
            }
            QVERIFY(validMailEvent(draft));
            QCOMPARE(draft.value("timeZone").toByteArray(), expected);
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

    void singleAttendeeReply()
    {
        const auto request = fixtureEvent(
            "DTSTART:20270605T120000Z\r\nSEQUENCE:5\r\n"
            "ORGANIZER;CN=Private:mailto:host@example.test\r\n"
            "ATTENDEE;CN=Private;PARTSTAT=NEEDS-ACTION;RSVP=TRUE:mailto:guest@example.test\r\n"
            "ATTENDEE;ROLE=OPT-PARTICIPANT;CUTYPE=INDIVIDUAL:mailto:other@example.test\r\n"
            "ATTENDEE;CUTYPE=GROUP:mailto:group@example.test\r\n"
            "ATTENDEE;ROLE=CHAIR:mailto:host@example.test\r\n"
            "SUMMARY:Private review\r\nDESCRIPTION:Private notes\r\n"
            "URL:https://private.example.test/");
        const auto options = calendarReplyOptions(request);
        QCOMPARE(options.size(), 2);
        QCOMPARE(options.value("organizer"), u"host@example.test"_s);
        QCOMPARE(options.value("attendees").toStringList(), QStringList({u"guest@example.test"_s, u"other@example.test"_s}));
        const QMap<QString, QByteArray> states{{u"accept"_s, "ACCEPTED"}, {u"tentative"_s, "TENTATIVE"},
                                                {u"decline"_s, "DECLINED"}};
        for (auto it = states.cbegin(); it != states.cend(); ++it) {
            const auto reply = calendarReply(request, u"guest@example.test"_s, it.key());
            QVERIFY(reply.startsWith("BEGIN:VCALENDAR\r\n"));
            QVERIFY(reply.contains("\r\nMETHOD:REPLY\r\n"));
            QVERIFY(reply.contains("\r\nUID:event@example.test\r\n"));
            QVERIFY(reply.contains("\r\nSEQUENCE:5\r\n"));
            QVERIFY(reply.contains("\r\nORGANIZER:mailto:host@example.test\r\n"));
            QCOMPARE(reply.count("\r\nATTENDEE"), 1);
            QVERIFY(reply.contains("\r\nATTENDEE;PARTSTAT=" + it.value() + ":mailto:guest@example.test\r\n"));
            const auto stamp = reply.mid(reply.indexOf("DTSTAMP:") + 8, 16);
            QVERIFY(QDateTime::fromString(QString::fromLatin1(stamp), u"yyyyMMdd'T'HHmmss'Z'"_s).isValid());
            QVERIFY(!reply.toLower().contains("private") && !reply.contains("other@") && !reply.contains("group@"));
            QVERIFY(reply.endsWith("END:VEVENT\r\nEND:VCALENDAR\r\n"));
        }
        QVERIFY(calendarReply(request, u"host@example.test"_s, u"accept"_s).isEmpty());
        QVERIFY(calendarReply(request, u"uninvited@example.test"_s, u"accept"_s).isEmpty());
        QVERIFY(calendarReply(request, u"group@example.test"_s, u"accept"_s).isEmpty());
        QVERIFY(calendarReply(request, u"guest@example.test"_s, u"ACCEPTED"_s).isEmpty());
        QVERIFY(calendarReply(request, u"guest@example.test"_s, u"decline\r\n"_s).isEmpty());
    }

    void foldedInvitationIdentity()
    {
        const auto uid = QString(127, QChar(0x65e5)).toUtf8() + "\\,review\\;series@example.test";
        const auto request = fixtureEvent(
            "DTSTART:20270605T120000Z\r\nORGANIZER:mailto:host@example.test\r\n"
            "ATTENDEE:mailto:guest@example.test").replace("event@example.test", uid);
        auto reply = calendarReply(request, u"guest@example.test"_s, u"accept"_s);
        QVERIFY(!reply.isEmpty());
        for (const auto &line : reply.split('\n')) {
            QVERIFY(line.size() <= 76); // Includes the trailing CR.
            QVERIFY(line.isValidUtf8());
        }
        reply.replace("\r\n ", "");
        QVERIFY(reply.contains("\r\nUID:" + uid + "\r\n"));
    }

    void replyRequiresDirectInvitation()
    {
        const QByteArray start = "DTSTART:20270605T120000Z\r\n";
        const QByteArray host = "ORGANIZER:mailto:host@example.test\r\n";
        const QByteArray attendee = "ATTENDEE:mailto:guest@example.test";
        const auto fields = start + host + attendee;
        const auto valid = fixtureEvent(fields);
        const auto reply = calendarReply(valid, u"Guest@example.test"_s, u"tentative"_s);
        QVERIFY(reply.contains("SEQUENCE:0\r\n"));
        QVERIFY(reply.contains("mailto:Guest@example.test\r\n"));
        const auto rejected = [](const QByteArray &input) {
            return calendarReplyOptions(input).isEmpty()
                && calendarReply(input, u"guest@example.test"_s, u"decline"_s).isEmpty();
        };
        for (const auto parameter : {"SENT-BY=\"mailto:delegate@example.test\"", "DELEGATED-TO=\"mailto:x@example.test\"",
                                     "DELEGATED-FROM=\"mailto:x@example.test\"", "MEMBER=\"mailto:group@example.test\"",
                                     "ROLE=NON-PARTICIPANT", "RSVP=FALSE", "CUTYPE=GROUP", "CUTYPE=ROOM",
                                     "RSVP=TRUE;RSVP=FALSE", "PARTSTAT=DELEGATED", "EMAIL=other@example.test"}) {
            QVERIFY2(rejected(fixtureEvent(start + host + "ATTENDEE;" + parameter + ":mailto:guest@example.test")), parameter);
        }
        QVERIFY(rejected(fixtureEvent(start + "ORGANIZER;SENT-BY=\"mailto:other@example.test\":mailto:host@example.test\r\n" + attendee)));
        QVERIFY(rejected(fixtureEvent(fields + "\r\nATTENDEE:mailto:Guest@example.test")));
        QVERIFY(rejected(fixtureEvent(fields + "\r\nRRULE:FREQ=WEEKLY")));
        QVERIFY(rejected(fixtureEvent(fields + "\r\nRECURRENCE-ID:20270605T120000Z")));
        QVERIFY(rejected(fixtureEvent(fields + "\r\nSTATUS:CANCELLED")));
        QVERIFY(rejected(fixtureEvent(fields, "PUBLISH")));
        QVERIFY(rejected(fixtureEvent(fields, "CANCEL")));
        QVERIFY(rejected(fixtureEvent(fields, {})));
        QVERIFY(rejected(fixtureEvent(start + attendee)));
        QVERIFY(rejected(fixtureEvent(start + host + "SUMMARY:Missing attendee")));
        QVERIFY(rejected(QByteArray(valid).replace("host@", "host?foo@")));
        QVERIFY(rejected(QByteArray(valid).replace("host@", "host%2C@")));
        QVERIFY(rejected(QByteArray(valid).replace("UID:event", "UID:bad\\nvalue")));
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
