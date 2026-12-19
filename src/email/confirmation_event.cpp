#include "confirmation_event.h"
#include "email_identity.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>

namespace HyprShelld {
namespace {

using namespace Qt::StringLiterals;
constexpr auto insensitive = QRegularExpression::CaseInsensitiveOption;

struct Endpoint {
    QDate day;
    QTime time;
    QByteArray zone;
};

struct Confirmation {
    QString title;
    QString location;
    QString reference;
    Endpoint start;
    Endpoint end;
    bool checkIn = false;
    bool checkOut = false;
    bool allDay = false;
    bool fullyLabelled = true;
};

template<typename T>
bool assign(T &target, const T &value)
{
    if (target != T{} && target != value)
        return false;
    target = value;
    return true;
}

bool readDate(QString &text, Endpoint &point)
{
    static const QRegularExpression date(
        uR"(\A(?:([A-Za-z]{3,9}),? )?(?:(\d{4}-\d{2}-\d{2})|([A-Za-z]{3,9})\.? (\d{1,2}),? (\d{4})|(\d{1,2}) ([A-Za-z]{3,9})\.? (\d{4}))(?=$|[ ,@T]))"_s,
        insensitive);
    const auto parsed = date.match(text);
    if (!parsed.hasMatch())
        return false;
    QDate day;
    const auto english = QLocale::c();
    if (parsed.hasCaptured(2)) {
        day = QDate::fromString(parsed.captured(2), Qt::ISODate);
    } else {
        const bool monthFirst = parsed.hasCaptured(3);
        const auto name = parsed.captured(monthFirst ? 3 : 7);
        const auto number = parsed.captured(monthFirst ? 4 : 6).toInt();
        for (int month = 1; month <= 12; ++month) {
            if (name.compare(english.monthName(month), Qt::CaseInsensitive) == 0
                || name.compare(english.monthName(month, QLocale::ShortFormat), Qt::CaseInsensitive) == 0) {
                day = QDate(parsed.captured(monthFirst ? 5 : 8).toInt(), month, number);
                break;
            }
        }
    }
    if (!day.isValid() || day.year() < 1900)
        return false;
    if (parsed.hasCaptured(1)) {
        const auto weekday = parsed.captured(1);
        if (weekday.compare(english.dayName(day.dayOfWeek()), Qt::CaseInsensitive) != 0
            && weekday.compare(english.dayName(day.dayOfWeek(), QLocale::ShortFormat), Qt::CaseInsensitive) != 0)
            return false;
    }
    if (!assign(point.day, day))
        return false;
    text = text.mid(parsed.capturedEnd()).trimmed();
    return true;
}

bool readClock(QString &text, Endpoint &point)
{
    static const QRegularExpression clock(
        uR"(\A(\d{1,2})(?::(\d{2}))?(?: ?([ap])\.?m\.?)?(?=$|[ Z]))"_s, insensitive);
    const auto parsed = clock.match(text);
    if (!parsed.hasMatch())
        return false;
    auto hour = parsed.captured(1).toInt();
    if (parsed.hasCaptured(3)) {
        if (hour < 1 || hour > 12)
            return false;
        hour = hour % 12 + (parsed.captured(3).compare(u"p", Qt::CaseInsensitive) == 0 ? 12 : 0);
    } else if (!parsed.hasCaptured(2)) {
        return false;
    }
    const QTime time(hour, parsed.captured(2).toInt());
    if (!time.isValid() || !assign(point.time, time))
        return false;
    text = text.mid(parsed.capturedEnd()).trimmed();
    return true;
}

bool readZone(QString text, Endpoint &point)
{
    if (text.startsWith(u'(') && text.endsWith(u')'))
        text = text.mid(1, text.size() - 2);
    auto id = text.toUtf8();
    if (id == "Z" || id == "GMT" || id == "UTC")
        id = "UTC";
    else if (!id.contains('/') || id.size() > 100 || !QTimeZone::availableTimeZoneIds().contains(id))
        return false;
    return assign(point.zone, id);
}

bool readSchedule(QString text, Confirmation &event, bool finish)
{
    auto &point = finish ? event.end : event.start;
    if (text.endsWith(u'.'))
        text.chop(1);
    if (readDate(text, point)) {
        if (text.isEmpty())
            return true;
        // An ISO timestamp's negative offset is not a time range.
        if (text.startsWith(u'T', Qt::CaseInsensitive) && text.contains(u'-'))
            return false;
        static const QRegularExpression separator(uR"(\A(?:, ?|T(?=\d)|at |@ ))"_s, insensitive);
        text.remove(separator);
    }
    if (text.compare(u"all day", Qt::CaseInsensitive) == 0) {
        event.allDay = true;
        return true;
    }
    static const QRegularExpression range(uR"( *(?:[-–—]|\bto\b) *(?=\d))"_s, insensitive);
    const auto split = range.match(text);
    if (split.hasMatch()) {
        if (finish)
            return false;
        auto first = text.left(split.capturedStart());
        auto last = text.mid(split.capturedEnd());
        static const QRegularExpression period(uR"(\d ?[ap]\.?m\b)"_s, insensitive);
        if (period.match(first).hasMatch() != period.match(last).hasMatch()
            || !readClock(first, point) || !first.isEmpty() || !readClock(last, event.end))
            return false;
        return last.isEmpty() || readZone(last, point);
    }
    return readClock(text, point) && (text.isEmpty() || readZone(text, point));
}

QString reservationCode(const QString &line)
{
    static const QRegularExpression reference(
        uR"(\A(?:confirmation *: *|(?:confirmation|reservation|booking|appointment|ticket)(?: (?:number|no\.?|code|reference|id)(?: *[:#] *| )| *# *))([a-z0-9][a-z0-9-]{3,39})\z)"_s,
        insensitive);
    return reference.match(line).captured(1).toUpper();
}

bool confirmedStatement(const QString &line)
{
    static const QRegularExpression confirmed(
        uR"(\A(?:your )?(?:(?:dinner|restaurant|table|lunch|hotel|flight|concert|event|medical|dental|delivery) )?(?:reservation|booking|appointment|meeting|interview|flight|delivery|tickets?|event|webinar) (?:(?:is |has been |are |have been )?confirmed|confirmation)[.!]?\z)"_s,
        insensitive);
    return confirmed.match(line).hasMatch();
}

bool automaticCandidate(const Confirmation &event, const QString &subject, bool flight)
{
    // A manual suggestion can use nearby prose, local time and an estimated
    // end. Automatic additions require one complete, self-contained schedule.
    if (!event.fullyLabelled || !confirmedStatement(subject) || event.reference.isEmpty()
        || (!event.allDay && (!event.end.time.isValid() || event.start.zone.isEmpty()))
        || (flight && event.end.zone.isEmpty()))
        return false;

    // Prevent a free-form title or location from adding links or instructions
    // to the calendar without review. Uncertain cases stay manual.
    static const QRegularExpression unsafe(
        uR"([@:/\\<>?]|\w\.\w|\b(?:pay|payment|confirm|verify|click|call|urgent|pending|action|required|must|request|reply|cancel|reschedule|tentative|hold|waitlist|provisional|if|not|unless|until|before|after)\b)"_s,
        insensitive);
    static const QRegularExpression fullCode(uR"(\A[A-Z0-9]+(?:-[A-Z0-9]+)*\z)"_s);
    return fullCode.match(event.reference).hasMatch()
        && !unsafe.match(event.title).hasMatch() && !unsafe.match(event.location).hasMatch()
        && !event.location.contains(event.reference, Qt::CaseInsensitive);
}

bool readLine(const QString &line, Confirmation &event)
{
    static const QRegularExpression field(
        uR"(\A(?:(?:event|appointment|reservation|delivery|departure|meeting|concert|show) )?(date(?: (?:and|&) time)?|time|window|when|time ?zone|start(?:s| date| time)?|end(?:s| date| time)?|check[ -]?in|check[ -]?out|depart(?:ure|s)|arriv(?:al|es)|location|venue|address|where|title|event|restaurant|hotel) *: *(.+)\z)"_s,
        insensitive);
    const auto label = field.match(line);
    if (label.hasMatch()) {
        const auto key = label.captured(1).toLower();
        const auto value = label.captured(2);
        if (key == u"location" || key == u"address" || key == u"where" || key == u"venue")
            return assign(event.location, value);
        if (key == u"title" || key == u"event" || key == u"restaurant" || key == u"hotel")
            return assign(event.title, value);
        if (key == u"time zone" || key == u"timezone")
            return readZone(value, event.start);
        if (key.startsWith(u"check")) {
            const bool checkout = key.endsWith(u"out");
            if (checkout)
                event.checkOut = true;
            else
                event.checkIn = true;
            return readSchedule(value, event, checkout);
        }
        return readSchedule(value, event, key.startsWith(u"end") || key.startsWith(u"arriv"));
    }

    if (!confirmedStatement(line))
        event.fullyLabelled = false;
    static const QRegularExpression inlineSchedule(
        uR"(\b(?:confirmed|scheduled|booked|rescheduled|changed|moved) (?:on|for|at|to) (.+)\z)"_s, insensitive);
    const auto phrase = inlineSchedule.match(line);
    if (phrase.hasMatch())
        return readSchedule(phrase.captured(1), event, false);

    // Only accept an unlabelled schedule when the entire line is the date
    // and time. Do not infer which of several different times is the event.
    static const QRegularExpression possibleTime(
        uR"(\b(?:\d{4}-\d{1,2}-\d{1,2}|\d{1,2}/\d{1,2}/\d{2,4}|\d{1,2}:\d{2}|\d{1,2} ?[ap]\.?m\b|(?:jan|feb|mar|apr|may|jun|jul|aug|sep|oct|nov|dec)[a-z]*\.? \d{1,2}\b))"_s,
        insensitive);
    return !possibleTime.match(line).hasMatch() || readSchedule(line, event, false);
}

QString confirmationKey(const QString &sender, const Confirmation &event, const QByteArray &zoneId)
{
    const auto &start = event.start;
    const auto normalize = [](const QString &text) { return text.simplified().toCaseFolded().toUtf8(); };
    const auto identity = !event.reference.isEmpty() ? "ref:" + event.reference.toUtf8()
        : "when:" + normalize(event.title) + '\0' + start.day.toString(Qt::ISODate).toLatin1() + '\0'
            + start.time.toString(Qt::ISODate).toLatin1() + '\0' + zoneId + '\0' + normalize(event.location);
    const auto key = QCryptographicHash::hash("confirmation\0"_ba + normalize(sender) + '\0' + identity,
                                             QCryptographicHash::Sha256);
    return QString::fromLatin1(key.toHex());
}

QVariantMap makeDraft(const QString &sender, const Confirmation &event, bool flight)
{
    const auto &start = event.start;
    const auto &end = event.end;
    if (!start.day.isValid() || event.checkIn != event.checkOut
        || (event.checkIn && (!end.day.isValid() || end.day <= start.day))
        || (flight && start.zone.isEmpty()) || (!end.zone.isEmpty() && start.zone.isEmpty())
        || !EmailIdentity::safeText(event.title, 256) || !EmailIdentity::safeText(event.location, 256))
        return {};
    const auto zone = start.zone.isEmpty() ? QTimeZone::systemTimeZone() : QTimeZone(start.zone);
    if (!zone.isValid())
        return {};
    const auto allDay = event.allDay || (event.checkIn && !start.time.isValid() && !end.time.isValid());
    const bool estimated = !allDay && !end.time.isValid();
    auto lastDay = end.day.isValid() ? end.day : start.day;
    auto lastTime = end.time;
    if (allDay) {
        if (start.time.isValid() || end.time.isValid())
            return {};
        if (event.checkOut)
            lastDay = lastDay.addDays(-1);
        if (lastDay < start.day || lastDay >= QDate(9999, 12, 31))
            return {};
    } else {
        const QDateTime first(start.day, start.time, zone, QDateTime::TransitionResolution::Reject);
        if (!start.time.isValid() || !first.isValid() || (estimated && end.day.isValid()))
            return {};
        const auto endZone = end.zone.isEmpty() ? zone : QTimeZone(end.zone);
        const auto last = estimated ? first.addSecs(3600)
            : QDateTime(lastDay, end.time, endZone, QDateTime::TransitionResolution::Reject).toTimeZone(zone);
        if (!last.isValid() || last <= first || last.date().year() > 9999
            || !QDateTime(last.date(), last.time(), zone, QDateTime::TransitionResolution::Reject).isValid())
            return {};
        lastDay = last.date();
        lastTime = last.time();
    }

    const auto key = confirmationKey(sender, event, zone.id());
    return {{u"mailKey"_s, key}, {u"invitationUid"_s, QString{}},
            {u"title"_s, event.title}, {u"location"_s, event.location}, {u"allDay"_s, allDay},
            {u"timeZone"_s, QString::fromUtf8(zone.id())}, {u"startDate"_s, start.day.toString(Qt::ISODate)},
            {u"endDate"_s, lastDay.toString(Qt::ISODate)},
            {u"startTime"_s, allDay ? u"00:00"_s : start.time.toString(u"HH:mm")},
            {u"endTime"_s, allDay ? u"00:00"_s : lastTime.toString(u"HH:mm")}, {u"estimatedEnd"_s, estimated}};
}

QVariantMap readConfirmation(const QString &sender, const QString &subject, const QString &body, bool change,
                             bool *eligibleForAutomatic)
{
    static const QRegularExpression reply(uR"(\A *(?:re|fwd?) *:)"_s, insensitive);
    if (!EmailIdentity::validAddress(sender) || subject.trimmed().isEmpty()
        || !EmailIdentity::safeText(subject, 256) || reply.match(subject).hasMatch()
        || body.isEmpty() || body.size() > 65536 || body.count(u'\n') > 512)
        return {};
    static const QRegularExpression quoted(
        uR"(\A(?:>|--$|-+ *(?:original|forwarded) message|(?:begin )?forwarded message:|from:|on .+ wrote:$))"_s, insensitive);
    static const QRegularExpression policy(
        uR"(\A(?:cancell?ation (?:policy|terms)|to change or cancel|(?:to |how to )?(?:change|modify|cancel|manage)(?: or (?:cancel|change))? your (?:reservation|booking|appointment))\b)"_s,
        insensitive);
    Confirmation event;
    QStringList lines;
    for (const auto &raw : body.split(u'\n')) {
        if (raw.size() > 2048)
            return {};
        const auto line = raw.simplified();
        if (quoted.match(line).hasMatch()) {
            event.fullyLabelled = false;
            break;
        }
        if (line.isEmpty())
            continue;
        if (policy.match(line).hasMatch()) {
            event.fullyLabelled = false;
            continue;
        }
        if (!EmailIdentity::safeText(line, 2048))
            return {};
        lines.append(line);
    }

    static const QRegularExpression kind(
        uR"(\b(?:reservations?|bookings?|appointments?|meetings?|interviews?|flights?|concerts?|tickets?|showtime|hotel|check[ -]?in|dinner|lunch|delivery|webinar|event)\b)"_s,
        insensitive);
    static const QRegularExpression positive(uR"(\b(?:confirmed|confirmation|booked|scheduled)\b)"_s, insensitive);
    static const QRegularExpression uncertain(
        uR"(\b(?:pending|unconfirmed|declined|(?:not|never|isn't|isn’t|wasn't|wasn’t) (?:yet |been )?(?:confirmed|booked|scheduled|cancell?ed|rescheduled|changed|updated)|awaiting confirmation|confirm (?:your|the)|please confirm|request received|verification code)\b)"_s,
        insensitive);
    static const QRegularExpression cancellation(uR"(\b(?:cancell?ed|cancell?ation)\b)"_s, insensitive);
    static const QRegularExpression revision(uR"(\b(?:reschedul(?:ed?|ing)|updated?|changed?|postponed|delayed|moved)\b)"_s, insensitive);
    const auto text = subject + u'\n' + lines.join(u'\n');
    const auto headline = text.left(512);
    if (!kind.match(headline).hasMatch() || uncertain.match(text).hasMatch())
        return {};

    const bool cancelled = cancellation.match(text).hasMatch();
    const bool revised = revision.match(text).hasMatch();
    if (change) {
        // A request or possibility is not a notice of an actual change.
        static const QRegularExpression conditional(
            uR"(\b(?:if|may(?! \d)|might|could|request(?:ed)?|policy|proposed|possible|will be|can be|cannot be|never|not|no longer)\b|\?)"_s, insensitive);
        static const QRegularExpression cancelNotice(
            uR"(\bcancell?ed\b|(?:\A|\n)(?:(?:booking|reservation|appointment|meeting|event|flight|delivery) )?cancell?ation(?: confirmation| confirmed)?(?:\n|\z))"_s,
            insensitive);
        static const QRegularExpression updateNotice(
            uR"(\b(?:rescheduled|updated|changed|moved|postponed|delayed|schedule change|time change)\b)"_s, insensitive);
        if (cancelled == revised || conditional.match(headline).hasMatch()
            || !(cancelled ? cancelNotice : updateNotice).match(headline).hasMatch())
            return {};
    } else if (cancelled || revised || !positive.match(headline).hasMatch()) {
        return {};
    }

    static const QRegularExpression genericStatus(uR"(\Aconfirmation *: *[a-z-]+\z)"_s, insensitive);
    static const QRegularExpression changedField(uR"(\A(?:new|updated|revised) (?=[^:]{1,24}:))"_s, insensitive);
    for (auto line : lines) {
        const auto code = reservationCode(line);
        if (!code.isEmpty()) {
            if (!event.reference.isEmpty() || genericStatus.match(line).hasMatch())
                event.fullyLabelled = false;
            if (!assign(event.reference, code))
                return {};
        } else if (!cancelled) {
            if (change)
                line.remove(changedField);
            if (!readLine(line, event))
                return {};
        }
    }
    // Changed times and titles can never serve as the identity of the old
    // event. Bind a change to a labelled code from this sender or abstain.
    if (change && event.reference.isEmpty())
        return {};
    if (cancelled)
        return {{u"mailKey"_s, confirmationKey(sender, event, {})}, {u"invitationUid"_s, QString{}},
                {u"action"_s, u"cancel"_s}, {u"sequence"_s, 0}};
    if (event.title.isEmpty())
        event.title = subject.simplified();
    if (!event.reference.isEmpty() && event.title.contains(event.reference, Qt::CaseInsensitive))
        event.title.remove(event.reference, Qt::CaseInsensitive).remove(QRegularExpression(u"[ #:-]+$"_s));
    if (event.title.isEmpty())
        return {};
    static const QRegularExpression flight(uR"(\bflights?\b)"_s, insensitive);
    const bool isFlight = flight.match(headline).hasMatch();
    auto draft = makeDraft(sender, event, isFlight);
    if (eligibleForAutomatic && !draft.isEmpty())
        *eligibleForAutomatic = automaticCandidate(event, subject.simplified(), isFlight);
    if (change && !draft.isEmpty()) {
        draft.insert(u"action"_s, u"update"_s);
        draft.insert(u"sequence"_s, 0);
    }
    return draft;
}

} // namespace

QVariantMap confirmationEvent(const QString &sender, const QString &subject, const QString &body,
                               bool *eligibleForAutomatic)
{
    if (eligibleForAutomatic)
        *eligibleForAutomatic = false;
    return readConfirmation(sender, subject, body, false, eligibleForAutomatic);
}

QVariantMap confirmationChange(const QString &sender, const QString &subject, const QString &body)
{
    return readConfirmation(sender, subject, body, true, nullptr);
}

} // namespace HyprShelld
