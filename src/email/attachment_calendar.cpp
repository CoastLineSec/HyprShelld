#include "attachment_calendar.h"
#include "email_identity.h"
#include "email_rsvp.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>

#include <libical/ical.h>

#include <memory>

namespace HyprShelld {
namespace {

using namespace Qt::StringLiterals;

QString tr(const char *source)
{
    return QCoreApplication::translate("EmailAttachments", source);
}

// Bound the tree before libical allocates components. Unfold first so a
// continuation cannot conceal a component boundary or split a UTF-8 character.
QByteArray calendarInput(QByteArray data)
{
    if (data.size() > 128 * 1024 || data.contains('\0') || data.count('\n') > 2048)
        return {};
    if (data.startsWith("\xef\xbb\xbf"))
        data.remove(0, 3);
    if (data.left(15).toUpper() != "BEGIN:VCALENDAR")
        return {};
    data.replace("\r\n", "\n").replace("\n ", "").replace("\n\t", "");
    if (!data.isValidUtf8() || data.contains('\r'))
        return {};

    QList<QByteArray> stack;
    int components = 0;
    auto lines = data.split('\n');
    for (auto &line : lines) {
        if (line.size() > 8192)
            return {};
        if (line.isEmpty())
            continue;
        const auto token = line.left(6).toUpper();
        if (token == "BEGIN:") {
            const auto name = line.mid(6).toUpper();
            if (++components > 32)
                return {};
            const bool allowed = stack.isEmpty() ? components == 1 && name == "VCALENDAR"
                : stack.last() == "VCALENDAR" ? name == "VEVENT" || name == "VTIMEZONE"
                : stack.last() == "VEVENT" ? name == "VALARM"
                : stack.last() == "VTIMEZONE" && (name == "STANDARD" || name == "DAYLIGHT");
            if (!allowed)
                return {};
            stack.append(name);
        } else if (token.startsWith("END:")) {
            if (stack.isEmpty() || stack.takeLast() != line.mid(4).toUpper())
                return {};
        } else if (stack.isEmpty() || line.startsWith(' ') || line.startsWith('\t') || !line.contains(':')
                   || token.startsWith("BEGIN") || token.startsWith("END")) {
            return {};
        } else if (stack.last() == "STANDARD" || stack.last() == "DAYLIGHT") {
            // libical normalizes malformed offsets (e.g. -0460 to -0500).
            // They must never count as evidence for a mapped zone.
            const auto key = line.left(13).toUpper();
            if (key.startsWith("TZOFFSETFROM:") || key.startsWith("TZOFFSETFROM;")
                || key.startsWith("TZOFFSETTO:") || key.startsWith("TZOFFSETTO;")) {
                static const QRegularExpression offset(u"^[+-](?:[01][0-9]|2[0-3])[0-5][0-9](?:[0-5][0-9])?$"_s);
                const auto value = line.mid(line.indexOf(':') + 1);
                if (!offset.match(QString::fromLatin1(value)).hasMatch() || value == "-0000" || value == "-000000")
                    line = "X-IGNORED-OFFSET:1";
            }
        } else if (stack.last() == "VEVENT") {
            // libical can wrap an out-of-range SEQUENCE to zero or truncate a
            // duration before we see it. Reject those inputs before conversion.
            const auto name = line.left(8).toUpper();
            if (name == "SEQUENCE") {
                bool valid = false;
                const auto sequence = line.mid(line.lastIndexOf(':') + 1).toInt(&valid);
                if (!valid || sequence < 0)
                    return {};
            } else if (name == "DURATION") {
                unsigned digits = 0;
                for (const auto c : QByteArrayView(line).sliced(line.lastIndexOf(':') + 1)) {
                    digits = c >= '0' && c <= '9' ? digits + 1 : 0;
                    if (digits > 9)
                        return {};
                }
            }
        }
    }
    return stack.isEmpty() ? lines.join('\n') : QByteArray{};
}

QString label(const char *value)
{
    if (!value)
        return {};
    const auto text = QString::fromUtf8(value).simplified();
    return EmailIdentity::safeText(text, 256) ? text : QString{};
}

struct EventTime {
    QDate day;
    QTime time;
    QTimeZone zone;
    bool allDay = false;
    bool floating = false;
    QByteArray windowsId;

    QDateTime instant() const
    {
        return QDateTime(day, time, zone, QDateTime::TransitionResolution::Reject);
    }
};

EventTime eventTime(icalproperty *property)
{
    // Read wall-clock fields directly. Never load sender-supplied timezone
    // definitions, follow a TZURL or use an attachment string as a file path.
    const auto value = icalproperty_isa(property) == ICAL_DTSTART_PROPERTY
        ? icalproperty_get_dtstart(property) : icalproperty_get_dtend(property);
    const QDate day(value.year, value.month, value.day);
    if (!day.isValid() || day.year() < 1900 || day.year() > 9999)
        return {};
    const auto *parameter = icalproperty_get_first_parameter(property, ICAL_TZID_PARAMETER);
    if (icaltime_is_date(value)) {
        if (parameter)
            return {};
        // Date-only arithmetic is independent of local midnight transitions.
        return {day, QTime(0, 0), QTimeZone::UTC, true};
    }
    const QTime time(value.hour, value.minute, value.second);
    if (!time.isValid())
        return {};
    if (!parameter && !icaltime_is_utc(value))
        return {day, time, QTimeZone::systemTimeZone(), false, true};
    if (!parameter)
        return {day, time, QTimeZone::UTC};
    if (icaltime_is_utc(value) || icalproperty_get_next_parameter(property, ICAL_TZID_PARAMETER))
        return {};
    const QByteArray id(icalparameter_get_tzid(parameter));
    if (id.isEmpty() || id.size() > 128 || id.startsWith('/') || id.contains("..") || id.contains(':'))
        return {};
    const auto available = QTimeZone::availableTimeZoneIds();
    if (id == "UTC" || available.contains(id))
        return {day, time, QTimeZone(id)};
    const auto iana = QTimeZone::windowsIdToDefaultIanaId(id);
    if (iana.isEmpty() || (iana != "UTC" && !available.contains(iana)))
        return {day, time, {}};
    return {day, time, QTimeZone(iana), false, false, id};
}

// A sender's declaration can contradict a mapping, never supply its rules.
bool offsetsAgree(icalcomponent *calendar, const EventTime &mapped,
                  const QDateTime &first, const QDateTime &last)
{
    if (mapped.windowsId.isEmpty())
        return true;
    bool found = false;
    for (auto *zone = icalcomponent_get_first_component(calendar, ICAL_VTIMEZONE_COMPONENT); zone;
         zone = icalcomponent_get_next_component(calendar, ICAL_VTIMEZONE_COMPONENT)) {
        bool matches = false;
        for (auto *id = icalcomponent_get_first_property(zone, ICAL_TZID_PROPERTY); id;
             id = icalcomponent_get_next_property(zone, ICAL_TZID_PROPERTY)) {
            if (mapped.windowsId == icalproperty_get_tzid(id))
                matches = true;
        }
        if (!matches)
            continue;
        if (found || icalcomponent_count_properties(zone, ICAL_TZID_PROPERTY) != 1)
            return false;
        found = true;
        QSet<int> offsets;
        for (auto *rule = icalcomponent_get_first_component(zone, ICAL_ANY_COMPONENT); rule;
             rule = icalcomponent_get_next_component(zone, ICAL_ANY_COMPONENT)) {
            for (auto *field = icalcomponent_get_first_property(rule, ICAL_ANY_PROPERTY); field;
                 field = icalcomponent_get_next_property(rule, ICAL_ANY_PROPERTY)) {
                if (icalproperty_isa(field) == ICAL_TZOFFSETFROM_PROPERTY)
                    offsets.insert(icalproperty_get_tzoffsetfrom(field));
                if (icalproperty_isa(field) == ICAL_TZOFFSETTO_PROPERTY)
                    offsets.insert(icalproperty_get_tzoffsetto(field));
            }
        }
        if (!offsets.contains(mapped.zone.offsetFromUtc(first)) || !offsets.contains(mapped.zone.offsetFromUtc(last)))
            return false;
    }
    return true;
}

struct Start {
    QString date;
    QString time;
};

Start eventStart(const EventTime &start)
{
    if (!start.day.isValid())
        return {};
    const QLocale locale;
    if (start.allDay)
        return {start.day.toString(Qt::ISODate), tr("%1 · All day").arg(locale.toString(start.day, QLocale::LongFormat))};
    const auto format = [&](const QDate &date, const QTime &clock) {
        return tr("%1 · %2").arg(locale.toString(date, QLocale::LongFormat),
                                 locale.toString(clock, QLocale::ShortFormat));
    };
    const auto wall = format(start.day, start.time);
    if (start.floating)
        return {start.day.toString(Qt::ISODate), tr("%1 · Floating time").arg(wall)};
    if (!start.zone.isValid())
        return {{}, tr("%1 · Unknown time zone").arg(wall)};
    const auto instant = start.instant();
    if (!instant.isValid())
        return {{}, tr("%1 · Unresolved local time").arg(wall)};
    const auto local = instant.toLocalTime();
    if (!local.isValid() || local.date().year() < 1900 || local.date().year() > 9999)
        return {};
    return {local.date().toString(Qt::ISODate), tr("%1 · Local time").arg(format(local.date(), local.time()))};
}

QDateTime eventEnd(icalcomponent *event, const EventTime &start, const EventTime &end)
{
    const auto first = start.instant();
    if (!first.isValid())
        return {};
    QDateTime last;
    if (icalcomponent_count_properties(event, ICAL_DTEND_PROPERTY)) {
        if (end.allDay != start.allDay || end.floating != start.floating || !end.instant().isValid())
            return {};
        last = end.instant().toTimeZone(start.zone);
    } else if (auto *duration = icalcomponent_get_first_property(event, ICAL_DURATION_PROPERTY)) {
        const auto span = icalproperty_get_duration(duration);
        if (span.is_neg || icaldurationtype_is_bad_duration(span) || (start.allDay && (span.hours || span.minutes || span.seconds)))
            return {};
        // Calendar days precede elapsed hours. A nominal day can span 23 or 25 hours.
        const auto day = start.day.addDays(qint64(span.weeks) * 7 + span.days);
        const auto base = QDateTime(day, start.time, start.zone, QDateTime::TransitionResolution::Reject);
        last = base.addSecs(qint64(span.hours) * 3600 + qint64(span.minutes) * 60 + span.seconds);
    } else {
        last = start.allDay ? first.addDays(1) : first.addSecs(3600);
    }
    return last;
}

QVariantMap eventDraft(icalcomponent *event, const EventTime &start, const QDateTime &last, const QString &title,
                       const QString &location, const QString &organizer, bool cancelled, int sequence)
{
    const auto count = [event](icalproperty_kind field) { return icalcomponent_count_properties(event, field); };
    for (const auto field : {ICAL_RRULE_PROPERTY, ICAL_RDATE_PROPERTY, ICAL_RECURRENCEID_PROPERTY,
                             ICAL_EXDATE_PROPERTY, ICAL_EXRULE_PROPERTY}) {
        if (count(field))
            return {};
    }
    const auto uid = QString::fromUtf8(icalcomponent_get_uid(event));
    if (uid.trimmed().isEmpty() || !EmailIdentity::safeText(uid, 512)
        || (count(ICAL_ORGANIZER_PROPERTY) && organizer.isEmpty())
        || count(ICAL_DTEND_PROPERTY) + count(ICAL_DURATION_PROPERTY) > 1)
        return {};

    const auto digest = QCryptographicHash::hash(organizer.toUtf8() + '\0' + uid.toUtf8(), QCryptographicHash::Sha256);
    const auto key = QString::fromLatin1(digest.toHex());
    if (cancelled)
        return {{u"mailKey"_s, key}, {u"invitationUid"_s, uid}, {u"action"_s, u"cancel"_s}, {u"sequence"_s, sequence}};

    const auto first = start.instant();
    if (!first.isValid() || start.time.second())
        return {};
    const bool estimated = !start.allDay && !count(ICAL_DTEND_PROPERTY) && !count(ICAL_DURATION_PROPERTY);
    // Do not flatten a repeated wall time or sub-minute precision into editor fields.
    if (!last.isValid() || last <= first || last.date().year() > 9999 || last.time().second()
        || !QDateTime(last.date(), last.time(), start.zone, QDateTime::TransitionResolution::Reject).isValid())
        return {};
    return {{u"mailKey"_s, key}, {u"invitationUid"_s, uid},
            {u"title"_s, title}, {u"location"_s, location}, {u"allDay"_s, start.allDay},
            {u"timeZone"_s, QString::fromUtf8(start.allDay ? QTimeZone::systemTimeZoneId() : start.zone.id())},
            {u"startDate"_s, start.day.toString(Qt::ISODate)},
            {u"endDate"_s, (start.allDay ? last.date().addDays(-1) : last.date()).toString(Qt::ISODate)},
            {u"startTime"_s, start.time.toString(u"HH:mm")}, {u"endTime"_s, last.time().toString(u"HH:mm")},
            {u"estimatedEnd"_s, estimated}};
}

bool replyParticipant(icalproperty *field, const QString &address, bool attendee)
{
    if (!EmailRsvp::validMailbox(address))
        return false;
    QSet<icalparameter_kind> seen;
    for (auto *parameter = icalproperty_get_first_parameter(field, ICAL_ANY_PARAMETER); parameter;
         parameter = icalproperty_get_next_parameter(field, ICAL_ANY_PARAMETER)) {
        const auto kind = icalparameter_isa(parameter);
        if (seen.contains(kind))
            return false;
        seen.insert(kind);
        switch (kind) {
        case ICAL_CN_PARAMETER:
        case ICAL_LANGUAGE_PARAMETER:
        case ICAL_DIR_PARAMETER:
            break; // Ignore presentation fields. No directory lookups.
        case ICAL_EMAIL_PARAMETER:
            if (address.compare(QString::fromUtf8(icalparameter_get_email(parameter)), Qt::CaseInsensitive) != 0)
                return false;
            break;
        case ICAL_VALUE_PARAMETER:
            if (icalparameter_get_value(parameter) != ICAL_VALUE_CALADDRESS)
                return false;
            break;
        case ICAL_CUTYPE_PARAMETER:
            if (icalparameter_get_cutype(parameter) != ICAL_CUTYPE_INDIVIDUAL)
                return false;
            break;
        case ICAL_ROLE_PARAMETER: {
            const auto role = icalparameter_get_role(parameter);
            if (!attendee || (role != ICAL_ROLE_REQPARTICIPANT && role != ICAL_ROLE_OPTPARTICIPANT && role != ICAL_ROLE_CHAIR))
                return false;
            break;
        }
        case ICAL_PARTSTAT_PARAMETER: {
            const auto state = icalparameter_get_partstat(parameter);
            if (!attendee || (state != ICAL_PARTSTAT_NEEDSACTION && state != ICAL_PARTSTAT_ACCEPTED
                && state != ICAL_PARTSTAT_DECLINED && state != ICAL_PARTSTAT_TENTATIVE))
                return false;
            break;
        }
        case ICAL_RSVP_PARAMETER:
            if (!attendee || icalparameter_get_rsvp(parameter) != ICAL_RSVP_TRUE)
                return false;
            break;
        default:
            // Delegation, SENT-BY, group membership and unknown routing
            // parameters cannot authorize a direct response.
            return false;
        }
    }
    return true;
}

QVariantMap replyRequest(icalcomponent *event, const QString &organizer, const QString &uid, int sequence)
{
    auto *host = icalcomponent_get_first_property(event, ICAL_ORGANIZER_PROPERTY);
    if (!host || !replyParticipant(host, organizer, false) || icalcomponent_count_properties(event, ICAL_ATTENDEE_PROPERTY) > 256)
        return {};
    QSet<QString> seen;
    QStringList attendees;
    for (auto *field = icalcomponent_get_first_property(event, ICAL_ATTENDEE_PROPERTY); field;
         field = icalcomponent_get_next_property(event, ICAL_ATTENDEE_PROPERTY)) {
        const auto uri = QString::fromUtf8(icalproperty_get_attendee(field));
        if (!uri.startsWith(u"mailto:", Qt::CaseInsensitive))
            continue;
        const auto address = uri.mid(7);
        const auto key = address.toLower();
        if (seen.contains(key))
            return {};
        seen.insert(key);
        if (address.compare(organizer, Qt::CaseInsensitive) != 0 && replyParticipant(field, address, true))
            attendees.append(address);
    }
    if (attendees.isEmpty())
        return {};
    return {{u"organizer"_s, organizer}, {u"attendees"_s, attendees}, {u"uid"_s, uid}, {u"sequence"_s, sequence}};
}

enum class CalendarRequest { Preview, Create, Change, Reply };

QVariantMap readCalendar(const QByteArray &bytes, CalendarRequest request)
{
    const auto input = calendarInput(bytes);
    if (input.isEmpty() || icalerror_get_errors_are_fatal())
        return {};
    std::unique_ptr<icalcomponent, decltype(&icalcomponent_free)> calendar(
        icalcomponent_new_from_string(input.constData()), icalcomponent_free);
    auto *root = calendar.get();
    if (!root || icalcomponent_isa(root) != ICAL_VCALENDAR_COMPONENT || icalcomponent_count_errors(root)
        || icalcomponent_count_properties(root, ICAL_VERSION_PROPERTY) != 1
        || icalcomponent_count_properties(root, ICAL_METHOD_PROPERTY) > 1
        || icalcomponent_count_components(root, ICAL_VEVENT_COMPONENT) != 1
        || icalcomponent_count_components(root, ICAL_ANY_COMPONENT)
            != 1 + icalcomponent_count_components(root, ICAL_VTIMEZONE_COMPONENT))
        return {};
    const auto *version = icalcomponent_get_first_property(root, ICAL_VERSION_PROPERTY);
    const auto method = icalcomponent_get_method(root);
    if (QByteArray(icalproperty_get_version(version)) != "2.0"
        || (method != ICAL_METHOD_NONE && method != ICAL_METHOD_PUBLISH
            && method != ICAL_METHOD_REQUEST && method != ICAL_METHOD_CANCEL))
        return {};

    auto *event = icalcomponent_get_first_component(root, ICAL_VEVENT_COMPONENT);
    const auto count = [event](icalproperty_kind field) { return icalcomponent_count_properties(event, field); };
    if (!event || count(ICAL_DTSTART_PROPERTY) > 1 || count(ICAL_UID_PROPERTY) != 1
        || icalcomponent_count_components(event, ICAL_ANY_COMPONENT)
            != icalcomponent_count_components(event, ICAL_VALARM_COMPONENT))
        return {};
    for (const auto field : {ICAL_SUMMARY_PROPERTY, ICAL_LOCATION_PROPERTY, ICAL_ORGANIZER_PROPERTY,
                             ICAL_STATUS_PROPERTY, ICAL_SEQUENCE_PROPERTY, ICAL_RECURRENCEID_PROPERTY}) {
        if (count(field) > 1)
            return {};
    }
    const auto status = icalcomponent_get_status(event);
    const bool cancelled = method == ICAL_METHOD_CANCEL || status == ICAL_STATUS_CANCELLED;
    const auto first = icalcomponent_get_first_property(event, ICAL_DTSTART_PROPERTY);
    if (!first && (!cancelled || count(ICAL_DTEND_PROPERTY) || count(ICAL_DURATION_PROPERTY)))
        return {};
    auto start = first ? eventTime(first) : EventTime{};
    const auto endProperty = icalcomponent_get_first_property(event, ICAL_DTEND_PROPERTY);
    const auto end = endProperty ? eventTime(endProperty) : EventTime{};
    const auto last = eventEnd(event, start, end);
    if ((end.day.isValid() && !end.zone.isValid())
        || (last.isValid() && (!offsetsAgree(root, start, start.instant(), last)
                              || !offsetsAgree(root, end, start.instant(), last))))
        start.zone = {};
    const auto when = first ? eventStart(start) : Start{{}, tr("No date provided")};
    if (when.time.isEmpty())
        return {};

    const auto sequence = icalcomponent_get_sequence(event);
    if (sequence < 0)
        return {};
    QString kind = tr("Calendar event");
    if (cancelled)
        kind = tr("Cancellation");
    else if (method == ICAL_METHOD_REQUEST)
        kind = sequence > 0 ? tr("Invitation update") : tr("Invitation");
    else if (sequence > 0)
        kind = tr("Event update");
    if (count(ICAL_RECURRENCEID_PROPERTY))
        kind = tr("%1 · Single occurrence").arg(kind);
    else if (count(ICAL_RRULE_PROPERTY) || count(ICAL_RDATE_PROPERTY))
        kind = tr("%1 · Repeating").arg(kind);

    auto title = label(icalcomponent_get_summary(event));
    if (title.isEmpty())
        title = tr("Untitled event");
    const auto location = label(icalcomponent_get_location(event));
    QString organizer;
    if (const auto *field = icalcomponent_get_first_property(event, ICAL_ORGANIZER_PROPERTY)) {
        const auto uri = QString::fromUtf8(icalproperty_get_organizer(field));
        if (uri.startsWith(u"mailto:", Qt::CaseInsensitive) && EmailIdentity::validAddress(QStringView(uri).mid(7)))
            organizer = uri.mid(7);
    }
    if (request != CalendarRequest::Preview) {
        const bool change = request == CalendarRequest::Change;
        const bool reply = request == CalendarRequest::Reply;
        if (reply) {
            if (cancelled || method != ICAL_METHOD_REQUEST || organizer.isEmpty())
                return {};
        } else if (change != (cancelled || sequence > 0) || (change && organizer.isEmpty())) {
            return {};
        }
        if (status != ICAL_STATUS_NONE && (cancelled ? status != ICAL_STATUS_CANCELLED
            : status != ICAL_STATUS_CONFIRMED && status != ICAL_STATUS_TENTATIVE))
            return {};
        auto draft = eventDraft(event, start, last, title, location, organizer, cancelled, sequence);
        if (draft.isEmpty())
            return {};
        if (reply)
            return replyRequest(event, organizer, draft.value(u"invitationUid"_s).toString(), sequence);
        if (change && !cancelled) {
            draft.insert(u"action"_s, u"update"_s);
            draft.insert(u"sequence"_s, sequence);
        }
        return draft;
    }
    QStringList lines{kind, title, when.time};
    if (!location.isEmpty())
        lines.append(tr("Location · %1").arg(location));
    if (!organizer.isEmpty())
        lines.append(tr("Organizer · %1").arg(organizer));
    return {{u"kind"_s, u"calendar"_s}, {u"method"_s, kind}, {u"title"_s, title},
            {u"time"_s, when.time}, {u"date"_s, when.date}, {u"location"_s, location},
            {u"organizer"_s, organizer}, {u"text"_s, lines.join(u'\n')}};
}

} // namespace

QVariantMap calendarPreview(const QByteArray &bytes)
{
    return readCalendar(bytes, CalendarRequest::Preview);
}

QVariantMap calendarMailDraft(const QByteArray &bytes)
{
    return readCalendar(bytes, CalendarRequest::Create);
}

QVariantMap calendarMailChange(const QByteArray &bytes)
{
    return readCalendar(bytes, CalendarRequest::Change);
}

QVariantMap calendarReplyOptions(const QByteArray &bytes)
{
    const auto request = readCalendar(bytes, CalendarRequest::Reply);
    if (request.isEmpty())
        return {};
    return {{u"organizer"_s, request.value(u"organizer"_s)}, {u"attendees"_s, request.value(u"attendees"_s)}};
}

QByteArray calendarReply(const QByteArray &bytes, const QString &verifiedAddress, const QString &decision)
{
    const auto state = decision == u"accept" ? u"ACCEPTED"_s
        : decision == u"tentative" ? u"TENTATIVE"_s : decision == u"decline" ? u"DECLINED"_s : QString{};
    if (state.isEmpty() || !EmailRsvp::validMailbox(verifiedAddress))
        return {};
    // Reparse the exact attachment at action time. Never build a response
    // from the preview labels or an address supplied by the invitation UI.
    const auto request = readCalendar(bytes, CalendarRequest::Reply);
    if (!request.value(u"attendees"_s).toStringList().contains(verifiedAddress, Qt::CaseInsensitive))
        return {};
    return EmailRsvp::encode(request.value(u"uid"_s).toString(), request.value(u"sequence"_s).toInt(),
                             request.value(u"organizer"_s).toString(), verifiedAddress, state, QDateTime::currentDateTimeUtc());
}

} // namespace HyprShelld
