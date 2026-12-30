#include <libecal/libecal.h>

#include "calendar_event.h"

#include <QCryptographicHash>
#include <QMap>
#include <QUuid>

#include <algorithm>
#include <memory>

namespace HyprShelld::Calendar {
namespace {
const QDate lastRepeatDate(9999, 12, 31);

template<typename T> using Object = std::unique_ptr<T, decltype(&g_object_unref)>;
template<typename T> Object<T> owned(T *value) { return {value, g_object_unref}; }

QString string(const char *value) { return QString::fromUtf8(value ? value : ""); }
QDate date(ICalTime *value) {
    return {i_cal_time_get_year(value), i_cal_time_get_month(value), i_cal_time_get_day(value)};
}
QDateTime dateTime(ICalComponent *component, ICalPropertyKind kind, ICalTime *value, const QTimeZone &fallback) {
    // Resolving a foreign wall time in the viewer's zone first would shift it
    // when the viewer skips that hour, even if the event is in UTC.
    const QTime time(i_cal_time_get_hour(value), i_cal_time_get_minute(value), i_cal_time_get_second(value));
    if (i_cal_time_is_utc(value)) return QDateTime(date(value), time, QTimeZone::UTC).toTimeZone(fallback);
    if (auto *zone = i_cal_time_get_timezone(value))
        return QDateTime::fromSecsSinceEpoch(i_cal_time_as_timet_with_zone(value, zone), fallback);
    auto property = owned(i_cal_component_get_first_property(component, kind));
    auto parameter = owned(property ? i_cal_property_get_first_parameter(property.get(), I_CAL_TZID_PARAMETER) : nullptr);
    if (parameter) {
        const auto id = string(i_cal_parameter_get_tzid(parameter.get())).toUtf8();
        const QTimeZone named(id);
        if (!named.isValid()) return {};
        return QDateTime(date(value), time, named).toTimeZone(fallback);
    }
    return QDateTime(date(value), time, fallback);
}
bool has(ICalComponent *value, ICalPropertyKind kind) {
    return i_cal_component_count_properties(value, kind) != 0;
}
QString zoneId(ICalComponent *component, ICalPropertyKind kind) {
    auto property = owned(i_cal_component_get_first_property(component, kind));
    auto parameter = owned(property ? i_cal_property_get_first_parameter(property.get(), I_CAL_TZID_PARAMETER) : nullptr);
    if (parameter) return string(i_cal_parameter_get_tzid(parameter.get()));
    auto value = owned(kind == I_CAL_DTSTART_PROPERTY ? i_cal_component_get_dtstart(component) : i_cal_component_get_dtend(component));
    return value && i_cal_time_is_utc(value.get()) ? QStringLiteral("UTC") : QStringLiteral("floating");
}
ICalTimezone *nativeZone(const QString &id) {
    if (id == QStringLiteral("UTC")) return i_cal_timezone_get_utc_timezone();
    auto *zone = i_cal_timezone_get_builtin_timezone(id.toUtf8().constData());
    return zone ? zone : i_cal_timezone_get_builtin_timezone_from_tzid(id.toUtf8().constData());
}
QString recurrenceReason(ICalComponent *value, const QTimeZone &zone) {
    return recurrenceSettings(value, zone).value(QStringLiteral("frequency")) == QStringLiteral("custom")
        ? QStringLiteral("This recurrence pattern is read-only here. Its rules and exceptions are preserved.") : QString();
}
QString readOnlyReason(ICalComponent *value) {
    if (has(value, I_CAL_ATTENDEE_PROPERTY) || has(value, I_CAL_ORGANIZER_PROPERTY))
        return QStringLiteral("Invitations are read-only in this version.");
    if (i_cal_component_count_properties(value, I_CAL_DESCRIPTION_PROPERTY) > 1)
        return QStringLiteral("This event has multiple descriptions and cannot be edited here.");
    if (i_cal_component_count_properties(value, I_CAL_DTSTART_PROPERTY) != 1
        || i_cal_component_count_properties(value, I_CAL_DTEND_PROPERTY) != 1)
        return QStringLiteral("This event uses an unsupported date representation.");
    if (i_cal_component_get_sequence(value) == G_MAXINT)
        return QStringLiteral("This event cannot accept another revision.");
    return {};
}
bool textValid(const QString &value, qsizetype maximum) {
    return value.size() <= maximum && !value.contains(QChar::Null);
}
void replaceDate(ICalComponent *component, ICalPropertyKind kind, QDate value) {
    i_cal_component_remove_property_by_kind(component, kind);
    const auto bytes = value.toString(QStringLiteral("yyyyMMdd")).toUtf8();
    auto time = owned(i_cal_time_new_from_string(bytes.constData()));
    i_cal_component_take_property(component, kind == I_CAL_DTSTART_PROPERTY
        ? i_cal_property_new_dtstart(time.get()) : i_cal_property_new_dtend(time.get()));
}
void replaceTime(ICalComponent *component, ICalPropertyKind kind, QDateTime value, const QString &id) {
    i_cal_component_remove_property_by_kind(component, kind);
    const auto bytes = value.toString(QStringLiteral("yyyyMMdd'T'HHmmss")).toUtf8()
        + (id == QStringLiteral("UTC") ? "Z" : "");
    auto time = owned(i_cal_time_new_from_string(bytes.constData()));
    auto *property = kind == I_CAL_DTSTART_PROPERTY ? i_cal_property_new_dtstart(time.get()) : i_cal_property_new_dtend(time.get());
    if (id != QStringLiteral("UTC") && id != QStringLiteral("floating"))
        i_cal_property_take_parameter(property, i_cal_parameter_new_tzid(id.toUtf8().constData()));
    i_cal_component_take_property(component, property);
}
QString wallField(const QVariantMap &draft, const QString &field) {
    auto name = QStringLiteral("event") + field;
    name[5] = name.at(5).toUpper();
    return draft.value(name, draft.value(field)).toString();
}
QString occurrenceMatchKey(ICalComponent *component, const QTimeZone &fallback) {
    auto rid = owned(i_cal_component_get_recurrenceid(component));
    if (!rid || i_cal_time_is_null_time(rid.get())) return {};
    if (i_cal_time_is_date(rid.get())) return QStringLiteral("date:") + date(rid.get()).toString(Qt::ISODate);
    auto property = owned(i_cal_component_get_first_property(component, I_CAL_RECURRENCEID_PROPERTY));
    auto parameter = owned(property ? i_cal_property_get_first_parameter(property.get(), I_CAL_TZID_PARAMETER) : nullptr);
    if (!parameter && !i_cal_time_is_utc(rid.get())) return QStringLiteral("floating:") + recurrenceId(component);
    const auto instant = dateTime(component, I_CAL_RECURRENCEID_PROPERTY, rid.get(), fallback);
    return instant.isValid() ? QStringLiteral("instant:") + QString::number(instant.toSecsSinceEpoch())
                             : QStringLiteral("unresolved:") + recurrenceId(component);
}
void setOccurrenceDates(ICalComponent *component, ICalTime *start, ICalTime *end) {
    auto first = owned(i_cal_component_get_first_property(component, I_CAL_DTSTART_PROPERTY));
    auto last = owned(i_cal_component_get_first_property(component, I_CAL_DTEND_PROPERTY));
    if (first) i_cal_property_set_dtstart(first.get(), start);
    if (last) i_cal_property_set_dtend(last.get(), end);
    i_cal_component_remove_property_by_kind(component, I_CAL_RECURRENCEID_PROPERTY);
    auto *rid = i_cal_property_new_recurrenceid(start);
    auto tzid = owned(first ? i_cal_property_get_first_parameter(first.get(), I_CAL_TZID_PARAMETER) : nullptr);
    if (tzid) i_cal_property_take_parameter(rid, i_cal_parameter_clone(tzid.get()));
    i_cal_component_take_property(component, rid);
    for (const auto kind : {I_CAL_RRULE_PROPERTY, I_CAL_RDATE_PROPERTY, I_CAL_EXRULE_PROPERTY, I_CAL_EXDATE_PROPERTY})
        i_cal_component_remove_property_by_kind(component, kind);
}
}

QVariantMap recurrenceSettings(ICalComponent *component, const QTimeZone &zone) {
    QVariantMap result {{QStringLiteral("frequency"), QStringLiteral("none")}, {QStringLiteral("interval"), 1},
        {QStringLiteral("weekdays"), QVariantList{}}, {QStringLiteral("end"), QStringLiteral("never")},
        {QStringLiteral("count"), 1}, {QStringLiteral("until"), QString()}};
    const auto custom = [&] { result[QStringLiteral("frequency")] = QStringLiteral("custom"); return result; };
    if (has(component, I_CAL_RDATE_PROPERTY) || has(component, I_CAL_EXRULE_PROPERTY)
        || i_cal_component_count_properties(component, I_CAL_RRULE_PROPERTY) > 1) return custom();
    auto property = owned(i_cal_component_get_first_property(component, I_CAL_RRULE_PROPERTY));
    if (!property) return result;
    auto rule = owned(i_cal_property_get_rrule(property.get()));
    if (!rule) return custom();
    // libical parses these calendar-scale extensions, but our Gregorian form
    // cannot represent them. Never silently replace them with an ordinary rule.
    gchar *ruleText = i_cal_recurrence_to_string(rule.get());
    const QByteArray canonical(ruleText ? ruleText : ""); g_free(ruleText);
    if (canonical.contains("RSCALE=") || canonical.contains("SKIP=")) return custom();
    const auto frequency = i_cal_recurrence_get_freq(rule.get());
    const QMap<int, QString> frequencies {{I_CAL_DAILY_RECURRENCE, QStringLiteral("daily")},
        {I_CAL_WEEKLY_RECURRENCE, QStringLiteral("weekly")}, {I_CAL_MONTHLY_RECURRENCE, QStringLiteral("monthly")},
        {I_CAL_YEARLY_RECURRENCE, QStringLiteral("yearly")}};
    if (!frequencies.contains(frequency)) return custom();
    result[QStringLiteral("frequency")] = frequencies.value(frequency);
    const auto interval = i_cal_recurrence_get_interval(rule.get());
    if (interval < 1 || interval > 99) return custom();
    result[QStringLiteral("interval")] = interval;
    for (const auto part : {I_CAL_BY_MONTH, I_CAL_BY_WEEK_NO, I_CAL_BY_YEAR_DAY, I_CAL_BY_MONTH_DAY,
                           I_CAL_BY_HOUR, I_CAL_BY_MINUTE, I_CAL_BY_SECOND, I_CAL_BY_SET_POS})
        if (i_cal_recurrence_get_by_array_size(rule.get(), part)) return custom();
    QVariantList days;
    for (guint i = 0; i < i_cal_recurrence_get_by_array_size(rule.get(), I_CAL_BY_DAY); ++i) {
        const auto value = i_cal_recurrence_get_by(rule.get(), I_CAL_BY_DAY, i);
        if (frequency != I_CAL_WEEKLY_RECURRENCE || i_cal_recurrence_day_position(value) != 0) return custom();
        const auto day = i_cal_recurrence_day_day_of_week(value);
        if (day < I_CAL_SUNDAY_WEEKDAY || day > I_CAL_SATURDAY_WEEKDAY) return custom();
        days.append(day == I_CAL_SUNDAY_WEEKDAY ? 7 : day - 1);
    }
    auto start = owned(i_cal_component_get_dtstart(component));
    if (start && frequency == I_CAL_WEEKLY_RECURRENCE && days.isEmpty())
        days.append(date(start.get()).dayOfWeek()); // BYDAY defaults to DTSTART.
    result[QStringLiteral("weekdays")] = days;
    const auto count = i_cal_recurrence_get_count(rule.get());
    auto until = owned(i_cal_recurrence_get_until(rule.get()));
    if (count < 0 || count > 999 || (count && until && !i_cal_time_is_null_time(until.get()))) return custom();
    if (count) { result[QStringLiteral("end")] = QStringLiteral("count"); result[QStringLiteral("count")] = count; }
    else if (until && !i_cal_time_is_null_time(until.get())) {
        if (!i_cal_time_is_valid_time(until.get())) return custom();
        auto untilDate = date(until.get());
        const auto id = zoneId(component, I_CAL_DTSTART_PROPERTY);
        const QTimeZone eventZone(id == QStringLiteral("floating") ? zone : QTimeZone(id.toUtf8()));
        // The date picker represents an inclusive day. A foreign cutoff
        // before that day's start time actually excludes that day.
        const auto clock = [](ICalTime *time) {
            return QTime(i_cal_time_get_hour(time), i_cal_time_get_minute(time), i_cal_time_get_second(time));
        };
        auto cutoff = clock(until.get());
        // All-day occurrences already follow the written calendar date,
        // even for providers that attach a UTC time to it.
        if (start && !i_cal_time_is_date(start.get()) && i_cal_time_is_utc(until.get()) && eventZone.isValid()) {
            const auto local = QDateTime::fromSecsSinceEpoch(i_cal_time_as_timet(until.get()), eventZone);
            untilDate = local.date();
            cutoff = local.time();
        }
        if (start && !i_cal_time_is_date(start.get()) && !i_cal_time_is_date(until.get())
            && untilDate > date(start.get()) && cutoff < clock(start.get()))
            untilDate = untilDate.addDays(-1);
        // The last UTC instant can fall on 1 January 10000 east of UTC.
        untilDate = std::min(untilDate, lastRepeatDate);
        result[QStringLiteral("end")] = QStringLiteral("until"); result[QStringLiteral("until")] = untilDate.toString(Qt::ISODate);
    }
    return result;
}

QString recurrenceId(ICalComponent *component) {
    gchar *value = e_cal_util_component_get_recurid_as_string(component);
    const auto result = string(value); g_free(value); return result;
}

QString seriesRevision(const QList<ICalComponent *> &components) {
    QStringList parts;
    for (auto *component : components) parts.append(recurrenceId(component) + QLatin1Char(':') + eventRevision(component));
    if (components.size() == 1 && recurrenceId(components.first()).isEmpty()
        && !e_cal_util_component_has_recurrences(components.first())) return eventRevision(components.first());
    parts.sort();
    return QString::fromLatin1(QCryptographicHash::hash(parts.join(QLatin1Char('\n')).toUtf8(), QCryptographicHash::Sha256).toHex());
}

namespace {
ICalTimezone *resolveZone(const gchar *id, gpointer data, GCancellable *cancellable, GError **error) {
    auto *zone = nativeZone(string(id));
    if (zone) return zone;
    if (data && e_cal_client_get_timezone_sync(E_CAL_CLIENT(data), id, &zone, cancellable, error)) return zone;
    return nullptr;
}
void attachZones(ICalComponent *component, ECalClient *client, GCancellable *cancellable) {
    for (const auto kind : {I_CAL_DTSTART_PROPERTY, I_CAL_DTEND_PROPERTY}) {
        const auto id = zoneId(component, kind);
        if (id == QStringLiteral("floating")) continue;
        auto *zone = resolveZone(id.toUtf8().constData(), client, cancellable, nullptr);
        if (!zone) continue;
        auto value = owned(kind == I_CAL_DTSTART_PROPERTY ? i_cal_component_get_dtstart(component) : i_cal_component_get_dtend(component));
        if (!value) continue;
        i_cal_time_set_timezone(value.get(), zone);
        auto property = owned(i_cal_component_get_first_property(component, kind));
        if (!property) continue;
        if (kind == I_CAL_DTSTART_PROPERTY) i_cal_property_set_dtstart(property.get(), value.get());
        else i_cal_property_set_dtend(property.get(), value.get());
    }
}
struct Expansion {
    OccurrenceResult result;
    QTimeZone zone;
    QDate start;
    QDate end;
    qsizetype limit;
    QVariantMap master;
    QString revision;
    QMap<QString, ICalComponent *> detached;
    ECalClient *client;
    GCancellable *cancellable;
    bool recurring;
    QString reason;
    void append(ICalComponent *component, const QString &rid) {
        if (i_cal_component_get_status(component) == I_CAL_STATUS_CANCELLED) return;
        auto clone = owned(i_cal_component_clone(component));
        attachZones(clone.get(), client, cancellable);
        auto projected = projectEvent(clone.get(), zone);
        if (!projected.error.isEmpty()) { result.error = projected.error; return; }
        auto &event = projected.event;
        if (event.value(QStringLiteral("allDay")).toBool()) {
            if (QDate::fromString(event.value(QStringLiteral("startDate")).toString(), Qt::ISODate) >= end
                || QDate::fromString(event.value(QStringLiteral("endDate")).toString(), Qt::ISODate) <= start) return;
        } else if (event.value(QStringLiteral("start")).toDateTime() >= end.startOfDay(zone)
                   || event.value(QStringLiteral("end")).toDateTime() <= start.startOfDay(zone)) return;
        if (result.events.size() >= limit) { result.limited = true; return; }
        if (event.value(QStringLiteral("title")).toString().size() > 1024
            || event.value(QStringLiteral("location")).toString().size() > 4096
            || event.value(QStringLiteral("notes")).toString().size() > 65536) {
            result.error = QStringLiteral("An event exceeds the supported text limits. Its saved data is unchanged."); return;
        }
        event[QStringLiteral("revision")] = revision;
        event[QStringLiteral("recurrenceId")] = rid;
        event[QStringLiteral("recurring")] = recurring;
        event[QStringLiteral("editScope")] = recurring ? QStringLiteral("occurrence") : QStringLiteral("series");
        if (recurring) {
            event[QStringLiteral("recurrence")] = master.value(QStringLiteral("recurrence"));
            event[QStringLiteral("recurrenceEditable")] = false;
            event[QStringLiteral("seriesDraft")] = master;
        }
        if (!reason.isEmpty()) { event[QStringLiteral("editable")] = false; event[QStringLiteral("readOnlyReason")] = reason; }
        result.events.append(event);
    }
};
gboolean collectOccurrence(ICalComponent *master, ICalTime *start, ICalTime *end,
                           gpointer data, GCancellable *cancellable, GError **) {
    auto &state = *static_cast<Expansion *>(data);
    if (cancellable && g_cancellable_is_cancelled(cancellable)) return false;
    auto occurrence = owned(i_cal_component_clone(master));
    setOccurrenceDates(occurrence.get(), start, end);
    const auto rid = recurrenceId(occurrence.get());
    if (!state.detached.contains(occurrenceMatchKey(occurrence.get(), state.zone))) state.append(occurrence.get(), rid);
    return !state.result.limited;
}
}

OccurrenceResult expandSeries(const QList<ICalComponent *> &components, QDate start, QDate end,
                              const QTimeZone &zone, ECalClient *client, GCancellable *cancellable, qsizetype limit) {
    Expansion state {{}, zone, start, end, limit, {}, seriesRevision(components), {}, client, cancellable, false, {}};
    ICalComponent *master = nullptr;
    for (auto *component : components) {
        const auto rid = recurrenceId(component);
        if (rid.isEmpty()) {
            if (master) { state.result.error = QStringLiteral("This series contains more than one master event."); return state.result; }
            master = component;
        } else {
            const auto match = occurrenceMatchKey(component, zone);
            if (state.detached.contains(match)) { state.result.error = QStringLiteral("This series contains conflicting occurrences."); return state.result; }
            auto property = owned(i_cal_component_get_first_property(component, I_CAL_RECURRENCEID_PROPERTY));
            auto range = owned(property ? i_cal_property_get_first_parameter(property.get(), I_CAL_RANGE_PARAMETER) : nullptr);
            if (range) {
                state.result.error = QStringLiteral("A recurring series uses an unsupported range exception and is not displayed. Its saved data is unchanged.");
                return state.result;
            }
            state.detached.insert(match, component);
        }
    }
    state.recurring = !state.detached.isEmpty() || (master && e_cal_util_component_has_recurrences(master));
    if (master) {
        auto native = owned(i_cal_component_clone(master));
        attachZones(native.get(), client, cancellable);
        const auto projected = projectEvent(native.get(), zone);
        if (!projected.error.isEmpty()) { state.result.error = projected.error; return state.result; }
        state.master = projected.event;
        state.master[QStringLiteral("revision")] = state.revision;
        state.master[QStringLiteral("editScope")] = QStringLiteral("series");
        state.master[QStringLiteral("hasExceptions")] = !state.detached.isEmpty() || has(master, I_CAL_EXDATE_PROPERTY);
        state.reason = state.master.value(QStringLiteral("readOnlyReason")).toString();
        if (!state.recurring) state.append(master, {});
        else {
            auto first = owned(i_cal_time_new_from_timet_with_zone(start.startOfDay(zone).toSecsSinceEpoch(), false, i_cal_timezone_get_utc_timezone()));
            auto last = owned(i_cal_time_new_from_timet_with_zone(end.startOfDay(zone).toSecsSinceEpoch(), false, i_cal_timezone_get_utc_timezone()));
            auto *defaultZone = nativeZone(QString::fromUtf8(zone.id()));
            GError *error = nullptr;
            const auto success = e_cal_recur_generate_instances_sync(native.get(), first.get(), last.get(), collectOccurrence,
                &state, resolveZone, client, defaultZone ? defaultZone : i_cal_timezone_get_utc_timezone(), cancellable, &error);
            if (!success && !state.result.limited) state.result.error = QStringLiteral("The recurring calendar range could not be read completely. Refresh before editing.");
            g_clear_error(&error);
        }
    } else if (state.recurring) {
        state.reason = QStringLiteral("The original recurring series is unavailable. This occurrence is read-only.");
    }
    for (auto *component : state.detached) {
        if (cancellable && g_cancellable_is_cancelled(cancellable)) break;
        state.append(component, recurrenceId(component));
    }
    return state.result;
}

ICalComponent *occurrenceComponent(ICalComponent *master, const QString &rid, ECalClient *client, QString *error, GCancellable *cancellable) {
    *error = {};
    auto time = owned(i_cal_time_new_from_string(rid.toUtf8().constData()));
    if (!time || i_cal_time_is_null_time(time.get()) || !i_cal_time_is_valid_time(time.get())) {
        *error = QStringLiteral("Refresh and select this occurrence again."); return nullptr;
    }
    const auto id = zoneId(master, I_CAL_DTSTART_PROPERTY);
    auto *zone = id == QStringLiteral("floating") ? nullptr : resolveZone(id.toUtf8().constData(), client, cancellable, nullptr);
    if (zone) i_cal_time_set_timezone(time.get(), zone);
    auto native = owned(i_cal_component_clone(master));
    attachZones(native.get(), client, cancellable);
    const auto fallback = QTimeZone::systemTimeZone();
    const QTimeZone qtZone = id == QStringLiteral("floating") ? fallback : QTimeZone(id.toUtf8());
    if (!qtZone.isValid()) { *error = QStringLiteral("This occurrence uses an unsupported time zone."); return nullptr; }
    auto first = owned(i_cal_time_new_from_timet_with_zone(date(time.get()).addDays(-1).startOfDay(qtZone).toSecsSinceEpoch(), false, i_cal_timezone_get_utc_timezone()));
    auto last = owned(i_cal_time_new_from_timet_with_zone(date(time.get()).addDays(2).startOfDay(qtZone).toSecsSinceEpoch(), false, i_cal_timezone_get_utc_timezone()));
    struct Selected { QString rid; ICalComponent *component = nullptr; } selected {rid};
    const auto callback = [](ICalComponent *value, ICalTime *start, ICalTime *end, gpointer data, GCancellable *, GError **) -> gboolean {
        auto &selection = *static_cast<Selected *>(data);
        gchar *text = i_cal_time_as_ical_string(start);
        const bool matches = selection.rid == string(text); g_free(text);
        if (!matches) return true;
        selection.component = i_cal_component_clone(value);
        setOccurrenceDates(selection.component, start, end);
        return false;
    };
    auto *defaultZone = zone ? zone : nativeZone(QString::fromUtf8(fallback.id()));
    e_cal_recur_generate_instances_sync(native.get(), first.get(), last.get(), callback, &selected,
        resolveZone, client, defaultZone ? defaultZone : i_cal_timezone_get_utc_timezone(), cancellable, nullptr);
    if (!selected.component) *error = QStringLiteral("This occurrence no longer exists. Refresh the series.");
    return selected.component;
}

QVariantList mergeEventProjection(const QVariantList &fresh, const QVariantList &previous,
                                 const QSet<QString> &retainedSources, const QSet<QString> &readSources,
                                 bool *limited) {
    *limited = fresh.size() > EventDisplayLimit;
    QVariantList events = fresh.first(std::min(fresh.size(), EventDisplayLimit));
    for (const auto &entry : previous) {
        auto event = entry.toMap();
        const auto sourceId = event.value(QStringLiteral("sourceId")).toString();
        if (!retainedSources.contains(sourceId) || readSources.contains(sourceId)) continue;
        if (events.size() >= EventDisplayLimit) { *limited = true; continue; }
        event.insert(QStringLiteral("stale"), true);
        events.append(event);
    }
    return events;
}

bool validRange(QDate start, QDate end) {
    return start.isValid() && end.isValid() && start.year() >= 1900 && end <= QDate(10000, 1, 1)
        && start < end && start.daysTo(end) <= 93;
}

QString eventRevision(ICalComponent *component) {
    // EDS can cache a computed end date on recurrence rules after a read.
    // Omit that derived parameter from the revision without changing the stored event.
    g_autoptr(ICalComponent) copy = nullptr;
    if (i_cal_component_count_properties(component, I_CAL_RRULE_PROPERTY)
        || i_cal_component_count_properties(component, I_CAL_EXRULE_PROPERTY)) {
        copy = i_cal_component_clone(component);
        for (auto kind : {I_CAL_RRULE_PROPERTY, I_CAL_EXRULE_PROPERTY}) {
            for (auto rule = owned(i_cal_component_get_first_property(copy, kind)); rule;
                 rule = owned(i_cal_component_get_next_property(copy, kind))) {
                i_cal_property_remove_parameter_by_name(rule.get(), E_CAL_EVOLUTION_ENDDATE_PARAMETER);
            }
        }
        component = copy;
    }
    gchar *serialized = i_cal_component_as_ical_string(component);
    const QByteArray bytes(serialized ? serialized : "");
    g_free(serialized);
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

EventResult projectEvent(ICalComponent *component, const QTimeZone &zone) {
    EventResult result;
    if (!component || i_cal_component_isa(component) != I_CAL_VEVENT_COMPONENT) {
        result.error = QStringLiteral("The calendar returned an unsupported event.");
        return result;
    }
    auto start = owned(i_cal_component_get_dtstart(component));
    auto end = owned(i_cal_component_get_dtend(component));
    if (!start || !end || !i_cal_time_is_valid_time(start.get()) || !i_cal_time_is_valid_time(end.get())
        || i_cal_time_is_null_time(start.get()) || i_cal_time_is_null_time(end.get())) {
        result.error = QStringLiteral("An event has an unsupported or missing date range.");
        return result;
    }
    const bool allDay = i_cal_time_is_date(start.get());
    const auto first = allDay ? date(start.get()).startOfDay(zone) : dateTime(component, I_CAL_DTSTART_PROPERTY, start.get(), zone);
    const auto last = allDay ? date(end.get()).startOfDay(zone) : dateTime(component, I_CAL_DTEND_PROPERTY, end.get(), zone);
    if (!allDay && (!first.isValid() || !last.isValid())) {
        result.error = QStringLiteral("An event uses an unsupported date or time zone.");
        return result;
    }
    QString reason = readOnlyReason(component);
    if (reason.isEmpty()) reason = recurrenceReason(component, zone);
    const auto id = allDay ? QStringLiteral("floating") : zoneId(component, I_CAL_DTSTART_PROPERTY);
    const auto endId = allDay ? id : zoneId(component, I_CAL_DTEND_PROPERTY);
    const QTimeZone eventZone = id == QStringLiteral("floating") ? zone : QTimeZone(id.toUtf8());
    if (!allDay && (!eventZone.isValid() || id != endId) && reason.isEmpty())
        reason = QStringLiteral("This event uses a custom or mixed time zone. Its original time-zone data is preserved; editing is unavailable.");
    if (allDay != bool(i_cal_time_is_date(end.get()))
        || (allDay ? date(start.get()) >= date(end.get()) : first >= last))
        reason = QStringLiteral("This event has an unsupported date range.");
    const auto uid = string(i_cal_component_get_uid(component));
    if (uid.isEmpty()) { result.error = QStringLiteral("An event has no identifier."); return result; }
    result.event = {
        {QStringLiteral("uid"), uid}, {QStringLiteral("revision"), eventRevision(component)},
        {QStringLiteral("title"), string(i_cal_component_get_summary(component))},
        {QStringLiteral("location"), string(i_cal_component_get_location(component))},
        {QStringLiteral("notes"), string(i_cal_component_get_description(component))},
        {QStringLiteral("allDay"), allDay}, {QStringLiteral("start"), first}, {QStringLiteral("end"), last},
        {QStringLiteral("startDate"), (allDay ? date(start.get()) : first.date()).toString(Qt::ISODate)},
        {QStringLiteral("endDate"), (allDay ? date(end.get()) : last.date()).toString(Qt::ISODate)},
        {QStringLiteral("startTime"), allDay ? QStringLiteral("00:00") : first.time().toString(QStringLiteral("HH:mm"))},
        {QStringLiteral("endTime"), allDay ? QStringLiteral("00:00") : last.time().toString(QStringLiteral("HH:mm"))},
        {QStringLiteral("timeZone"), id},
        {QStringLiteral("eventStartDate"), date(start.get()).toString(Qt::ISODate)},
        {QStringLiteral("eventEndDate"), date(end.get()).toString(Qt::ISODate)},
        {QStringLiteral("eventStartTime"), allDay ? QStringLiteral("00:00") : QTime(i_cal_time_get_hour(start.get()), i_cal_time_get_minute(start.get())).toString(QStringLiteral("HH:mm"))},
        {QStringLiteral("eventEndTime"), allDay ? QStringLiteral("00:00") : QTime(i_cal_time_get_hour(end.get()), i_cal_time_get_minute(end.get())).toString(QStringLiteral("HH:mm"))},
        {QStringLiteral("recurring"), static_cast<bool>(e_cal_util_component_has_recurrences(component) || has(component, I_CAL_RECURRENCEID_PROPERTY))},
        {QStringLiteral("recurrenceId"), recurrenceId(component)},
        {QStringLiteral("recurrence"), recurrenceSettings(component, zone)},
        {QStringLiteral("recurrenceEditable"), recurrenceReason(component, zone).isEmpty() && !has(component, I_CAL_RECURRENCEID_PROPERTY)},
        {QStringLiteral("editScope"), has(component, I_CAL_RECURRENCEID_PROPERTY) ? QStringLiteral("occurrence") : QStringLiteral("series")},
        {QStringLiteral("editable"), reason.isEmpty()}, {QStringLiteral("readOnlyReason"), reason}
    };
    auto transparency = owned(i_cal_component_get_first_property(component, I_CAL_TRANSP_PROPERTY));
    if (transparency && (i_cal_property_get_transp(transparency.get()) == I_CAL_TRANSP_TRANSPARENT
        || i_cal_property_get_transp(transparency.get()) == I_CAL_TRANSP_TRANSPARENTNOCONFLICT))
        result.event.insert(QStringLiteral("transparent"), true);
    return result;
}

ICalComponent *buildEvent(const QVariantMap &draft, ICalComponent *original,
                         const QTimeZone &zone, QString *error) {
    const auto fail = [error](const QString &message) -> ICalComponent * { *error = message; return nullptr; };
    *error = {};
    for (const auto &key : {"title", "location", "notes"})
        if (!draft.contains(QLatin1String(key)) || draft.value(QLatin1String(key)).metaType().id() != QMetaType::QString)
            return fail(QStringLiteral("Complete the event's title and date fields."));
    if (draft.value(QStringLiteral("allDay")).metaType().id() != QMetaType::Bool)
        return fail(QStringLiteral("Choose a valid event type."));
    const auto title = draft.value(QStringLiteral("title")).toString();
    const auto location = draft.value(QStringLiteral("location")).toString();
    const auto notes = draft.value(QStringLiteral("notes")).toString();
    if (title.trimmed().isEmpty() || !textValid(title, 1024) || !textValid(location, 4096) || !textValid(notes, 65536))
        return fail(QStringLiteral("Enter a title and keep the event text within its allowed length."));
    const auto startDate = QDate::fromString(wallField(draft, QStringLiteral("startDate")), Qt::ISODate);
    const auto endDate = QDate::fromString(wallField(draft, QStringLiteral("endDate")), Qt::ISODate);
    if (!startDate.isValid() || !endDate.isValid() || startDate.year() < 1900 || endDate.year() > 9999)
        return fail(QStringLiteral("Choose valid event dates between 1900 and 9999."));
    const bool allDay = draft.value(QStringLiteral("allDay")).toBool();
    const auto id = draft.value(QStringLiteral("timeZone"), original ? zoneId(original, I_CAL_DTSTART_PROPERTY)
                                                                   : QString::fromUtf8(zone.id())).toString();
    const QTimeZone eventZone = id == QStringLiteral("floating") ? zone : QTimeZone(id.toUtf8());
    if (!eventZone.isValid() || (!allDay && id != QStringLiteral("floating") && !nativeZone(id)))
        return fail(QStringLiteral("Choose an available IANA time zone."));
    QVariantMap previous;
    if (original) {
        const auto projected = projectEvent(original, zone);
        if (!projected.error.isEmpty()) return fail(projected.error);
        previous = projected.event;
        if (!previous.value(QStringLiteral("editable")).toBool()) return fail(previous.value(QStringLiteral("readOnlyReason")).toString());
        if (draft.value(QStringLiteral("uid")).toString() != previous.value(QStringLiteral("uid")).toString()
            || draft.value(QStringLiteral("revision")).toString() != previous.value(QStringLiteral("revision")).toString())
            return fail(QStringLiteral("This event changed. Reload it before saving your changes."));
    }
    const auto unchangedEndpoint = [&](const QString &prefix) {
        if (!original || allDay != previous.value(QStringLiteral("allDay")).toBool()
            || wallField(draft, prefix + QStringLiteral("Date")) != wallField(previous, prefix + QStringLiteral("Date"))) return false;
        if (allDay) return true;
        if (id != previous.value(QStringLiteral("timeZone")).toString()
            || wallField(draft, prefix + QStringLiteral("Time")) != wallField(previous, prefix + QStringLiteral("Time"))) return false;
        const auto exactKey = prefix == QStringLiteral("start") ? QStringLiteral("exactStart") : QStringLiteral("exactEnd");
        const auto exact = draft.value(exactKey).toDateTime();
        return !exact.isValid() || exact == previous.value(prefix).toDateTime();
    };
    const bool unchangedStart = unchangedEndpoint(QStringLiteral("start"));
    const bool unchangedEnd = unchangedEndpoint(QStringLiteral("end"));
    const bool unchangedDates = unchangedStart && unchangedEnd;
    QDateTime first, last;
    if (allDay) {
        if (endDate <= startDate) return fail(QStringLiteral("An all-day event must end after its first day."));
    } else {
        const auto startText = wallField(draft, QStringLiteral("startTime"));
        const auto endText = wallField(draft, QStringLiteral("endTime"));
        const auto startTime = QTime::fromString(startText, QStringLiteral("HH:mm"));
        const auto endTime = QTime::fromString(endText, QStringLiteral("HH:mm"));
        if (!startTime.isValid() || !endTime.isValid() || startTime.toString(QStringLiteral("HH:mm")) != startText
            || endTime.toString(QStringLiteral("HH:mm")) != endText)
            return fail(QStringLiteral("Choose valid hours and minutes."));
        first = unchangedStart ? previous.value(QStringLiteral("start")).toDateTime()
                               : QDateTime(startDate, startTime, eventZone, QDateTime::TransitionResolution::Reject);
        last = unchangedEnd ? previous.value(QStringLiteral("end")).toDateTime()
                              : QDateTime(endDate, endTime, eventZone, QDateTime::TransitionResolution::Reject);
        if (!unchangedDates) {
            const auto exact = [&](const QString &key, QDate wantedDate, QTime wantedTime, QDateTime ordinary) {
                // A drag can supply exact seconds, but a TZID wall time cannot
                // retain the distinction between the two sides of a clock fold.
                if (!ordinary.isValid()) return ordinary;
                const auto candidate = draft.value(key).toDateTime().toTimeZone(eventZone);
                return candidate.isValid() && candidate.date() == wantedDate && candidate.time().hour() == wantedTime.hour()
                    && candidate.time().minute() == wantedTime.minute() && candidate.time().msec() == 0 ? candidate : ordinary;
            };
            if (!unchangedStart) first = exact(QStringLiteral("exactStart"), startDate, startTime, first);
            if (!unchangedEnd) last = exact(QStringLiteral("exactEnd"), endDate, endTime, last);
        }
        if (!first.isValid() || !last.isValid())
            return fail(QStringLiteral("This local time is skipped or repeated by daylight saving. Choose an unambiguous time."));
        if (first >= last) return fail(QStringLiteral("The end must be later than the start."));
    }
    auto component = owned(original ? i_cal_component_clone(original) : i_cal_component_new(I_CAL_VEVENT_COMPONENT));
    if (!original) i_cal_component_set_uid(component.get(), QUuid::createUuid().toString(QUuid::WithoutBraces).toUtf8().constData());
    i_cal_component_set_summary(component.get(), title.toUtf8().constData());
    i_cal_component_set_location(component.get(), location.toUtf8().constData());
    i_cal_component_set_description(component.get(), notes.toUtf8().constData());
    if (!unchangedDates) {
        i_cal_component_remove_property_by_kind(component.get(), I_CAL_DURATION_PROPERTY);
        if (allDay) {
            if (!unchangedStart) replaceDate(component.get(), I_CAL_DTSTART_PROPERTY, startDate);
            if (!unchangedEnd) replaceDate(component.get(), I_CAL_DTEND_PROPERTY, endDate);
        } else {
            if (!unchangedStart) replaceTime(component.get(), I_CAL_DTSTART_PROPERTY, first.toTimeZone(eventZone), id);
            if (!unchangedEnd) replaceTime(component.get(), I_CAL_DTEND_PROPERTY, last.toTimeZone(eventZone), id);
        }
    }
    const auto oldRepeat = previous.value(QStringLiteral("recurrence")).toMap();
    auto recurrence = draft.value(QStringLiteral("recurrence"), oldRepeat).toMap();
    const auto frequency = recurrence.value(QStringLiteral("frequency"), QStringLiteral("none")).toString();
    const auto oldDate = QDate::fromString(wallField(previous, QStringLiteral("startDate")), Qt::ISODate);
    auto days = recurrence.value(QStringLiteral("weekdays")).toList();
    const auto oldDays = oldRepeat.value(QStringLiteral("weekdays")).toList();
    const auto oldUntil = QDate::fromString(oldRepeat.value(QStringLiteral("until")).toString(), Qt::ISODate);
    // The editor may already have shifted the submitted end. Only a
    // series that previously ended in the final year can use the ceiling.
    const bool lastYear = oldUntil.year() == lastRepeatDate.year();
    const bool moved = original && startDate != oldDate;
    if ((!original || recurrence != oldRepeat || allDay != previous.value(QStringLiteral("allDay")).toBool()
         || id != previous.value(QStringLiteral("timeZone")).toString()
         || (!unchangedStart && oldRepeat.value(QStringLiteral("end")) == QStringLiteral("until"))
         || (moved && frequency == QStringLiteral("weekly")))
        && (!original || !has(original, I_CAL_RECURRENCEID_PROPERTY))) {
        // The editor previews these shifts. Apply the same rule when a
        // caller submits a moved date with the original recurrence intact.
        if (moved && frequency == oldRepeat.value(QStringLiteral("frequency")).toString()
            && !draft.value(QStringLiteral("repeatDatesReviewed")).toBool()) {
            const bool follows = frequency == QStringLiteral("weekly") && days == oldDays
                && days.size() == 1 && days.first().toInt() == oldDate.dayOfWeek();
            if (follows)
                days = QVariantList{startDate.dayOfWeek()};
            if ((follows || frequency == QStringLiteral("monthly") || frequency == QStringLiteral("yearly"))
                && recurrence.value(QStringLiteral("end")) == QStringLiteral("until")
                && oldRepeat.value(QStringLiteral("end")) == QStringLiteral("until")
                && recurrence.value(QStringLiteral("until")) == oldRepeat.value(QStringLiteral("until"))) {
                const auto shifted = oldUntil.addDays(oldDate.daysTo(startDate));
                recurrence[QStringLiteral("until")] = (lastYear ? std::min(shifted, lastRepeatDate) : shifted).toString(Qt::ISODate);
            }
        }
        const QMap<QString, ICalRecurrenceFrequency> frequencies {{QStringLiteral("daily"), I_CAL_DAILY_RECURRENCE},
            {QStringLiteral("weekly"), I_CAL_WEEKLY_RECURRENCE}, {QStringLiteral("monthly"), I_CAL_MONTHLY_RECURRENCE},
            {QStringLiteral("yearly"), I_CAL_YEARLY_RECURRENCE}};
        if (frequency != QStringLiteral("none") && !frequencies.contains(frequency))
            return fail(QStringLiteral("Choose a supported repeat pattern."));
        if (original && has(original, I_CAL_EXDATE_PROPERTY) && frequency == QStringLiteral("none"))
            return fail(QStringLiteral("This series has skipped occurrences. Keep its repeat pattern or delete the series explicitly."));
        i_cal_component_remove_property_by_kind(component.get(), I_CAL_RRULE_PROPERTY);
        if (frequency != QStringLiteral("none")) {
            const int interval = recurrence.value(QStringLiteral("interval"), 1).toInt();
            if (interval < 1 || interval > 99) return fail(QStringLiteral("Repeat intervals must be between 1 and 99."));
            auto rule = owned(i_cal_recurrence_new());
            i_cal_recurrence_set_freq(rule.get(), frequencies.value(frequency));
            i_cal_recurrence_set_interval(rule.get(), static_cast<gshort>(interval));
            // Preserve a foreign series' week boundary when changing its interval.
            auto oldProperty = owned(original ? i_cal_component_get_first_property(original, I_CAL_RRULE_PROPERTY) : nullptr);
            auto oldRule = owned(oldProperty ? i_cal_property_get_rrule(oldProperty.get()) : nullptr);
            i_cal_recurrence_set_week_start(rule.get(), oldRule ? i_cal_recurrence_get_week_start(oldRule.get()) : I_CAL_MONDAY_WEEKDAY);
            if (days.size() > 7 || (frequency != QStringLiteral("weekly") && !days.isEmpty()))
                return fail(QStringLiteral("Choose weekdays only for a weekly repeat."));
            QSet<int> unique;
            for (const auto &value : days) {
                bool valid = false; const int day = value.toInt(&valid);
                if (!valid || day < 1 || day > 7 || unique.contains(day)) return fail(QStringLiteral("Choose valid, distinct repeat weekdays."));
                unique.insert(day);
            }
            if (frequency == QStringLiteral("weekly")
                && (moved || days != oldDays || oldRepeat.value(QStringLiteral("frequency")) != frequency)
                && !unique.contains(startDate.dayOfWeek()))
                return fail(QStringLiteral("Select the start weekday or choose a matching start date."));
            auto sorted = unique.values(); std::sort(sorted.begin(), sorted.end());
            i_cal_recurrence_resize_by_array(rule.get(), I_CAL_BY_DAY, static_cast<guint>(sorted.size()));
            for (qsizetype index = 0; index < sorted.size(); ++index)
                i_cal_recurrence_set_by(rule.get(), I_CAL_BY_DAY, static_cast<guint>(index), static_cast<gshort>(sorted.at(index) == 7 ? 1 : sorted.at(index) + 1));
            const auto ending = recurrence.value(QStringLiteral("end"), QStringLiteral("never")).toString();
            if (ending == QStringLiteral("count")) {
                const int count = recurrence.value(QStringLiteral("count")).toInt();
                if (count < 1 || count > 999) return fail(QStringLiteral("Repeat counts must be between 1 and 999."));
                i_cal_recurrence_set_count(rule.get(), count);
            } else if (ending == QStringLiteral("until")) {
                const auto until = QDate::fromString(recurrence.value(QStringLiteral("until")).toString(), Qt::ISODate);
                if (!until.isValid() || until < startDate || until.year() > 9999) return fail(QStringLiteral("The repeat end date must be on or after the first event."));
                // This is a date boundary, not a user-entered wall time.
                // endOfDay includes the final hour even when it occurs twice.
                auto untilInstant = until.endOfDay(eventZone).toUTC();
                if (lastYear && untilInstant.date() > lastRepeatDate)
                    untilInstant = QDateTime(lastRepeatDate, QTime(23, 59, 59), QTimeZone::UTC);
                if (!allDay && id != QStringLiteral("floating") && (!untilInstant.isValid() || untilInstant.date().year() > 9999))
                    return fail(QStringLiteral("The repeat end date cannot be stored in this time zone. Choose an earlier date."));
                const auto text = allDay ? until.toString(QStringLiteral("yyyyMMdd"))
                    : id == QStringLiteral("floating") ? until.toString(QStringLiteral("yyyyMMdd")) + QStringLiteral("T235959")
                    : untilInstant.toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));
                auto untilTime = owned(i_cal_time_new_from_string(text.toUtf8().constData()));
                // A null UNTIL would silently turn a bounded series into an endless one.
                if (!untilTime || i_cal_time_is_null_time(untilTime.get()) || !i_cal_time_is_valid_time(untilTime.get()))
                    return fail(QStringLiteral("The repeat end date cannot be stored in this time zone. Choose an earlier date."));
                i_cal_recurrence_set_until(rule.get(), untilTime.get());
            } else if (ending != QStringLiteral("never")) return fail(QStringLiteral("Choose a valid repeat ending."));
            auto *property = oldProperty ? i_cal_property_clone(oldProperty.get()) : i_cal_property_new_rrule(rule.get());
            if (oldProperty) {
                i_cal_property_set_rrule(property, rule.get());
                i_cal_property_remove_parameter_by_name(property, E_CAL_EVOLUTION_ENDDATE_PARAMETER);
            }
            i_cal_component_take_property(component.get(), property);
        }
    }
    const auto now = owned(i_cal_time_new_from_timet_with_zone(QDateTime::currentSecsSinceEpoch(), false, i_cal_timezone_get_utc_timezone()));
    i_cal_component_set_dtstamp(component.get(), now.get());
    i_cal_component_set_sequence(component.get(), original ? i_cal_component_get_sequence(original) + 1 : 0);
    return component.release();
}
}
