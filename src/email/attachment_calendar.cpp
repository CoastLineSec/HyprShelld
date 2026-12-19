#include "attachment_calendar.h"
#include "email_identity.h"

#include <QCoreApplication>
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

struct Start {
    QString date;
    QString time;
};

Start eventStart(icalproperty *property)
{
    // Read wall-clock fields directly. Never load sender-supplied timezone
    // definitions, follow a TZURL or use an attachment string as a file path.
    const auto start = icalproperty_get_dtstart(property);
    const QDate day(start.year, start.month, start.day);
    if (!day.isValid() || day.year() < 1900 || day.year() > 9999)
        return {};
    const auto *parameter = icalproperty_get_first_parameter(property, ICAL_TZID_PARAMETER);
    const QLocale locale;
    if (icaltime_is_date(start)) {
        if (parameter)
            return {};
        return {day.toString(Qt::ISODate), tr("%1 · All day").arg(locale.toString(day, QLocale::LongFormat))};
    }

    const QTime time(start.hour, start.minute, start.second);
    if (!time.isValid())
        return {};
    const auto format = [&](const QDate &date, const QTime &clock) {
        return tr("%1 · %2").arg(locale.toString(date, QLocale::LongFormat),
                                 locale.toString(clock, QLocale::ShortFormat));
    };
    if (!parameter && !icaltime_is_utc(start))
        return {day.toString(Qt::ISODate), tr("%1 · Floating time").arg(format(day, time))};

    QTimeZone zone = QTimeZone::UTC;
    if (parameter) {
        if (icaltime_is_utc(start) || icalproperty_get_next_parameter(property, ICAL_TZID_PARAMETER))
            return {};
        const QByteArray id(icalparameter_get_tzid(parameter));
        if (id.isEmpty() || id.size() > 128 || id.startsWith('/') || id.contains("..") || id.contains(':'))
            return {};
        if (id != "UTC" && !QTimeZone::availableTimeZoneIds().contains(id))
            return {{}, tr("%1 · Unknown time zone").arg(format(day, time))};
        zone = QTimeZone(id);
    }
    const QDateTime instant(day, time, zone, QDateTime::TransitionResolution::Reject);
    if (!instant.isValid())
        return {{}, tr("%1 · Unresolved local time").arg(format(day, time))};
    const auto local = instant.toLocalTime();
    if (!local.isValid() || local.date().year() < 1900 || local.date().year() > 9999)
        return {};
    return {local.date().toString(Qt::ISODate), tr("%1 · Local time").arg(format(local.date(), local.time()))};
}

} // namespace

QVariantMap calendarPreview(const QByteArray &bytes)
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
    if (!event || count(ICAL_DTSTART_PROPERTY) != 1 || count(ICAL_UID_PROPERTY) != 1
        || icalcomponent_count_components(event, ICAL_ANY_COMPONENT)
            != icalcomponent_count_components(event, ICAL_VALARM_COMPONENT))
        return {};
    for (const auto field : {ICAL_SUMMARY_PROPERTY, ICAL_LOCATION_PROPERTY, ICAL_ORGANIZER_PROPERTY,
                             ICAL_STATUS_PROPERTY, ICAL_SEQUENCE_PROPERTY, ICAL_RECURRENCEID_PROPERTY}) {
        if (count(field) > 1)
            return {};
    }
    const auto when = eventStart(icalcomponent_get_first_property(event, ICAL_DTSTART_PROPERTY));
    if (when.time.isEmpty())
        return {};

    const auto sequence = icalcomponent_get_sequence(event);
    if (sequence < 0)
        return {};
    QString kind = tr("Calendar event");
    if (method == ICAL_METHOD_CANCEL || icalcomponent_get_status(event) == ICAL_STATUS_CANCELLED)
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
    QStringList lines{kind, title, when.time};
    if (!location.isEmpty())
        lines.append(tr("Location · %1").arg(location));
    if (!organizer.isEmpty())
        lines.append(tr("Organizer · %1").arg(organizer));
    return {{u"kind"_s, u"calendar"_s}, {u"method"_s, kind}, {u"title"_s, title},
            {u"time"_s, when.time}, {u"date"_s, when.date}, {u"location"_s, location},
            {u"organizer"_s, organizer}, {u"text"_s, lines.join(u'\n')}};
}

} // namespace HyprShelld
