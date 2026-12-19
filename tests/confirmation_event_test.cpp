#include "confirmation_event.h"

#include <QTest>
#include <QTimeZone>

using namespace HyprShelld;
using namespace Qt::StringLiterals;

namespace {
const QString fromAddress = u"reservations@example.test"_s;
const QString subject = u"Dinner reservation confirmed"_s;
const QString body = u"Your reservation is confirmed.\nDate: January 15, 2027\nTime: 7:00 PM\nLocation: The Oak Room"_s;
}

class ConfirmationEventTest final : public QObject {
    Q_OBJECT
private slots:
    void suggestedDinner()
    {
        const auto event = confirmationEvent(fromAddress, subject, body);
        QCOMPARE(event.size(), 11);
        QCOMPARE(event.value("title"), subject);
        QCOMPARE(event.value("location"), u"The Oak Room"_s);
        QCOMPARE(event.value("startDate"), u"2027-01-15"_s);
        QCOMPARE(event.value("startTime"), u"19:00"_s);
        QCOMPARE(event.value("endDate"), u"2027-01-15"_s);
        QCOMPARE(event.value("endTime"), u"20:00"_s);
        QCOMPARE(event.value("estimatedEnd"), true);
        QCOMPARE(event.value("allDay"), false);
        QCOMPARE(event.value("timeZone"), QString::fromUtf8(QTimeZone::systemTimeZoneId()));
        QVERIFY(event.value("invitationUid").toString().isEmpty());
        QCOMPARE(event.value("mailKey").toString().size(), 64);
    }

    void scheduledEvents_data()
    {
        QTest::addColumn<QString>("topic");
        QTest::addColumn<QString>("message");
        QTest::addColumn<QString>("start");
        QTest::addColumn<QString>("end");
        QTest::addColumn<bool>("allDay");
        QTest::newRow("appointment") << u"Appointment confirmation"_s
            << u"Your appointment is scheduled for Friday, January 15, 2027 at 7:00 AM UTC."_s
            << u"2027-01-15 07:00"_s << u"2027-01-15 08:00"_s << false;
        QTest::newRow("meeting") << u"Meeting confirmed"_s
            << u"When: 15 Jan 2027, 12 pm – 1:45 pm America/Detroit"_s
            << u"2027-01-15 12:00"_s << u"2027-01-15 13:45"_s << false;
        QTest::newRow("concert") << u"Concert ticket confirmation"_s
            << u"Event: Recital\n2027-01-15T23:30Z\nVenue: Town Hall"_s
            << u"2027-01-15 23:30"_s << u"2027-01-16 00:30"_s << false;
        QTest::newRow("delivery") << u"Delivery scheduled"_s
            << u"Date: Jan 15, 2027\nDelivery window: 12:15 AM to 2:00 AM\nTime zone: UTC"_s
            << u"2027-01-15 00:15"_s << u"2027-01-15 02:00"_s << false;
        QTest::newRow("flight") << u"Flight booking confirmed"_s
            << u"Departure: 2027-01-15 07:00 America/New_York\nArrival: 2027-01-15 10:00 America/Los_Angeles"_s
            << u"2027-01-15 07:00"_s << u"2027-01-15 13:00"_s << false;
        QTest::newRow("hotel") << u"Hotel booking confirmed"_s
            << u"Hotel: Lakeside\nCheck-in: 2028-02-28\nCheck-out: 2028-03-01"_s
            << u"2028-02-28 00:00"_s << u"2028-02-29 00:00"_s << true;
        QTest::newRow("all day") << u"Event confirmed"_s << u"Date: 2027-01-15\nTime: All day"_s
            << u"2027-01-15 00:00"_s << u"2027-01-15 00:00"_s << true;
    }

    void scheduledEvents()
    {
        QFETCH(QString, topic);
        QFETCH(QString, message);
        QFETCH(QString, start);
        QFETCH(QString, end);
        QFETCH(bool, allDay);
        const auto event = confirmationEvent(fromAddress, topic, message);
        QCOMPARE(event.value("startDate").toString() + u' ' + event.value("startTime").toString(), start);
        QCOMPARE(event.value("endDate").toString() + u' ' + event.value("endTime").toString(), end);
        QCOMPARE(event.value("allDay"), allDay);
    }

    void completeConfirmations()
    {
        for (const auto &message : {
                 u"Your reservation is confirmed.\nBooking #ABC123\nDate: January 15, 2028\n"
                 "Time: 7:00 PM – 8:30 PM America/New_York\nLocation: The Oak Room"_s,
                 u"Confirmation code: A-1234\nWhen: 2028-01-15 19:00–20:00 UTC"_s,
                 u"Reservation ID: ABCD12\nStart: 2028-01-15 19:00\nEnd: 2028-01-15 20:00\nTime zone: UTC"_s,
                 u"Booking reference: 123456\nDate: 2028-01-15\nTime: All day"_s}) {
            bool eligible = false;
            const auto event = confirmationEvent(fromAddress, subject, message, &eligible);
            QVERIFY(!event.isEmpty());
            QVERIFY(!event.value("estimatedEnd").toBool());
            QVERIFY(eligible);
            QCOMPARE(event, confirmationEvent(fromAddress, subject, message));
        }
    }

    void incompleteConfirmationsStayManual()
    {
        const auto code = u"Booking #ABC123\n"_s;
        const auto schedule = u"When: 2028-01-15 19:00–20:00 UTC"_s;
        const auto complete = code + schedule;
        for (const auto &message : {
                 schedule, code + body,
                 code + u"When: 2028-01-15 19:00 UTC",
                 code + u"When: 2028-01-15 19:00–20:00",
                 code + u"2028-01-15 19:00–20:00 UTC",
                 code + u"Your reservation is confirmed for 2028-01-15 at 19:00–20:00 UTC.",
                 code + u"Date: 2028-01-15\n19:00–20:00 UTC",
                 code + u"Check-in: 2028-01-15\nCheck-out: 2028-01-16",
                 code + complete, u"Confirmation: Received\n" + schedule, u"Confirmation : Received\n" + schedule,
                 complete + u"\nPayment required to secure your table",
                 complete + u"\nTitle: Action required",
                 complete + u"\nLocation: https://example.test/private",
                 complete + u"\nOn Friday, Sam wrote:\n> Keep this private",
                 complete + u"\nCancellation policy: ask us",
                 complete + u"\nLocation: Code ABC123"}) {
            bool eligible = true;
            const auto event = confirmationEvent(fromAddress, subject, message, &eligible);
            QVERIFY2(!event.isEmpty(), qPrintable(message));
            QVERIFY2(!eligible, qPrintable(message));
            QCOMPARE(event, confirmationEvent(fromAddress, subject, message));
        }
        for (const auto &topic : {u"Your dinner is scheduled"_s, u"Reservation confirmed?"_s,
                                  u"Action needed – reservation confirmed"_s, u"Reservation confirmed unless revoked"_s}) {
            bool eligible = true;
            const auto event = confirmationEvent(fromAddress, topic, complete, &eligible);
            QVERIFY(!event.isEmpty());
            QVERIFY(!eligible);
        }
    }

    void resetsAutomaticEligibility()
    {
        const auto schedule = u"Booking #AB1234\nDate: 2028-01-15\nTime: 19:00–20:00 UTC"_s;
        for (const auto &topic : {u"Re: Reservation confirmed"_s, u"Appointment pending"_s,
                                  u"Booking canceled"_s, u"Appointment rescheduled"_s}) {
            bool eligible = true;
            QVERIFY(confirmationEvent(fromAddress, topic, schedule, &eligible).isEmpty());
            QVERIFY(!eligible);
        }
        bool eligible = true;
        QVERIFY(confirmationEvent(fromAddress, subject, schedule + u"\nTime: 21:00", &eligible).isEmpty());
        QVERIFY(!eligible);
        eligible = true;
        QVERIFY(confirmationEvent(u"bad sender"_s, subject, schedule, &eligible).isEmpty());
        QVERIFY(!eligible);
    }

    void stableReferences()
    {
        const auto key = [](const QString &from, const QString &message) {
            return confirmationEvent(from, subject, message).value("mailKey").toString();
        };
        const auto original = body + u"\nConfirmation code: AB-1234";
        const auto later = QString(body).replace(u"7:00"_s, u"8:00"_s) + u"\nBooking #ab-1234";
        QVERIFY(!key(fromAddress, original).isEmpty());
        QCOMPARE(key(fromAddress, original), key(fromAddress.toUpper(), later));
        QVERIFY(key(fromAddress, original) != key(u"other@example.test"_s, original));
        QVERIFY(key(fromAddress, body) != key(fromAddress, original));
        QVERIFY(key(fromAddress, body) != key(fromAddress, QString(body).replace(u"7:00"_s, u"8:00"_s)));
        QCOMPARE(key(fromAddress, body), key(fromAddress, body + u"\nOn Friday, A wrote:\n> Other details"));
    }

    void policyAndPrivateCodes()
    {
        const auto footer = u"\nCancellation policy: refund until 5 PM\nChange your reservation\nTo change or cancel, visit our site."_s;
        QCOMPARE(confirmationEvent(fromAddress, subject, body + footer), confirmationEvent(fromAddress, subject, body));
        const auto privateCode = confirmationEvent(fromAddress, subject + u" #QWER1234", body + u"\nBooking #QWER1234");
        QCOMPARE(privateCode.value("title"), subject);
    }

    void proposedChangesNeedStableReferences()
    {
        const auto code = u"Booking #AB-1234"_s;
        const auto original = confirmationEvent(fromAddress, subject, body + u'\n' + code);
        const auto update = u"Your dinner reservation has been rescheduled"_s;
        const auto details = u"New date: May 6, 2027\nNew time: 8:00 PM UTC\nConfirmation code: ab-1234"_s;
        const auto revision = confirmationChange(fromAddress, update, details);
        QCOMPARE(revision.size(), 13);
        QCOMPARE(revision.value("action"), u"update"_s);
        QCOMPARE(revision.value("mailKey"), original.value("mailKey"));
        QCOMPARE(revision.value("sequence"), 0);
        QCOMPARE(revision.value("startDate"), u"2027-05-06"_s);
        QCOMPARE(revision.value("startTime"), u"20:00"_s);
        QVERIFY(confirmationEvent(fromAddress, update, details).isEmpty());

        const auto cancelled = u"Reservation cancelled"_s;
        const auto removed = confirmationChange(fromAddress, cancelled, code);
        QCOMPARE(removed.size(), 4);
        QCOMPARE(removed.value("action"), u"cancel"_s);
        QCOMPARE(removed.value("mailKey"), original.value("mailKey"));
        QCOMPARE(removed.value("invitationUid"), QString{});
        QCOMPARE(removed.value("sequence"), 0);
        QVERIFY(confirmationEvent(fromAddress, cancelled, code).isEmpty());
        const auto other = confirmationChange(u"other@example.test"_s, cancelled, code);
        QVERIFY(other.value("mailKey") != removed.value("mailKey"));
        QVERIFY(confirmationChange(fromAddress, cancelled, u"Booking #AB-1235"_s).value("mailKey") != removed.value("mailKey"));
    }

    void uncertainChanges()
    {
        const auto code = u"\nConfirmation #ABC123"_s;
        const auto update = u"Appointment rescheduled"_s;
        const auto cancel = u"Appointment canceled"_s;
        for (const auto text : {u"Appointment not canceled", u"Appointment cancellation policy",
                               u"Appointment cancellation requested", u"Appointment could be canceled",
                               u"Reservation cancellation deadline", u"Free cancellation with your reservation",
                               u"Your booking will not be canceled", u"Your booking cannot be canceled",
                               u"Reservation changed and canceled", u"Meeting was not rescheduled",
                               u"Your appointment may be rescheduled", u"Appointment was canceled?",
                               u"Appointment scheduled", u"Re: Appointment canceled"})
            QVERIFY2(confirmationChange(fromAddress, QString::fromUtf16(text), body + code).isEmpty(),
                     qPrintable(QString::fromUtf16(text)));
        QVERIFY(confirmationChange(fromAddress, update, body).isEmpty());
        QVERIFY(confirmationChange(fromAddress, update, code).isEmpty());
        QVERIFY(confirmationChange(fromAddress, cancel, body).isEmpty());
        QVERIFY(confirmationChange(fromAddress, cancel, u"On Friday, Mark wrote:" + code).isEmpty());
        QVERIFY(confirmationChange(fromAddress, cancel, code + u"\nBooking #ABCD").isEmpty());
        QVERIFY(confirmationChange(fromAddress, update, body + code + u"\nNew time: 10 am").isEmpty());
    }

    void noSuggestion()
    {
        for (const auto &line : {u"Date: 01/02/2027\nTime: 7 pm", u"Date: 2027-02-29\nTime: 8:00",
                                 u"Date: January 15\nTime: 10 AM", u"Date: January 15, 2027\nTime: 7",
                                 u"Date: Monday, January 15, 2027\nTime: 8 AM",
                                 u"2027-01-15 at 7 pm CST", u"2027-01-15 at 7 pm UTC+2",
                                 u"2027-01-15 at 7 pm Unknown/Area", u"2027-01-15 10:00-07:00",
                                 u"2027-01-15T07:00-08:00", u"2027-01-15 7:30-9:00 PM",
                                 u"2027-03-14 02:30 America/New_York", u"2027-11-07 01:30 America/New_York",
                                 u"2027-01-15", u"Check-in: 2027-01-15", u"2027-01-15 20:00\nTime: 9 pm",
                                 u"2027-01-15 20:00\nDate: 2027-01-16", u"2027-01-15 20:00\nDoors: 6 pm",
                                 u"2027-01-15 20:00\nYour reservation has been canceled",
                                 u"2027-01-15 20:00\nConfirmation #1234\nBooking #1235",
                                 u"> When: 2027-01-15 20:00", u"-----Original Message-----\n2027-01-15 20:00",
                                 u"2027-01-15 20:00\nLocation: Office\u202eA"}) {
            QVERIFY2(confirmationEvent(fromAddress, subject, QString::fromUtf16(line)).isEmpty(), qPrintable(QString::fromUtf16(line)));
        }
        for (const auto &topic : {u"Re: Event confirmed", u"Fwd: Event confirmed", u"Booking cancellation",
                                  u"Reservation rescheduled", u"Appointment changed", u"Delivery delayed",
                                  u"Updated reservation", u"Booking pending", u"Meeting not confirmed",
                                  u"Confirm your reservation", u"Your reservation is not confirmed"})
            QVERIFY2(confirmationEvent(fromAddress, QString::fromUtf16(topic), body).isEmpty(), qPrintable(QString::fromUtf16(topic)));
        QVERIFY(confirmationEvent(fromAddress, u"Ordinary message"_s, u"2027-01-15 20:00"_s).isEmpty());
        QVERIFY(confirmationEvent(u"bad fromAddress"_s, subject, body).isEmpty());
        QVERIFY(confirmationEvent(fromAddress, subject, body + QString(65536, u'a')).isEmpty());
    }
};

QTEST_GUILESS_MAIN(ConfirmationEventTest)
#include "confirmation_event_test.moc"
