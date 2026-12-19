#include "attachment_calendar.h"
#include "email_identity.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QLocale>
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
    for (const auto &line : data.split('\n')) {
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
    return stack.isEmpty() ? data : QByteArray{};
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
    if (id != "UTC" && !QTimeZone::availableTimeZoneIds().contains(id))
        return {day, time, {}};
    return {day, time, QTimeZone(id)};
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

QVariantMap eventDraft(icalcomponent *event, const EventTime &start, const QString &title,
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
    QDateTime last;
    bool estimated = false;
    if (auto *property = icalcomponent_get_first_property(event, ICAL_DTEND_PROPERTY)) {
        const auto end = eventTime(property);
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
        estimated = !start.allDay;
        last = start.allDay ? first.addDays(1) : first.addSecs(3600);
    }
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

enum class CalendarRequest { Preview, Create, Change };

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
    const auto start = first ? eventTime(first) : EventTime{};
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
        if (change != (cancelled || sequence > 0) || (change && organizer.isEmpty()))
            return {};
        if (status != ICAL_STATUS_NONE && (cancelled ? status != ICAL_STATUS_CANCELLED
            : status != ICAL_STATUS_CONFIRMED && status != ICAL_STATUS_TENTATIVE))
            return {};
        auto draft = eventDraft(event, start, title, location, organizer, cancelled, sequence);
        if (change && !cancelled && !draft.isEmpty()) {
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

} // namespace HyprShelld
