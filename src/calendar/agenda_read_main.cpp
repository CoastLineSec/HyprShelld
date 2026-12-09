#include "calendar_read.h"
#include "calendar_event.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cstdio>
#include <tuple>

using namespace HyprShelld::Calendar;

namespace {
constexpr int DayEventLimit = 128;

QDate parseDay(const QString &value) {
    const auto day = QDate::fromString(value, Qt::ISODate);
    return day.isValid() && day.year() >= 1900 && day.toString(Qt::ISODate) == value ? day : QDate{};
}

QJsonObject emptyResult(const QString &status) {
    return {{"status", status}, {"occupiedDays", QJsonArray{}}, {"events", QJsonArray{}}};
}

struct DayEvent {
    bool allDay;
    QString start;
    QString end;
    QString title;
};

QJsonObject readAgenda(QDate first, QDate last, QDate selected) {
    g_autoptr(GCancellable) cancellation = g_cancellable_new();
    g_autoptr(ESourceRegistry) registry = e_source_registry_new_sync(cancellation, nullptr);
    if (!registry) return emptyResult(QStringLiteral("unavailable"));
    g_autoptr(ESource) source = e_source_registry_ref_source(registry, LocalSourceUid);
    if (!source) return emptyResult(QStringLiteral("no-source"));
    if (!matchesLocalSource(source)) return emptyResult(QStringLiteral("unavailable"));
    if (e_source_has_extension(source, E_SOURCE_EXTENSION_LOCAL_BACKEND)) {
        auto *local = E_SOURCE_LOCAL(e_source_get_extension(source, E_SOURCE_EXTENSION_LOCAL_BACKEND));
        if (e_source_local_get_custom_file(local)) return emptyResult(QStringLiteral("unavailable"));
    }
    auto *calendar = E_SOURCE_SELECTABLE(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
    if (!e_source_registry_check_enabled(registry, source) || !e_source_selectable_get_selected(calendar))
        return emptyResult(QStringLiteral("no-calendars"));
    g_autoptr(EClient) client = e_cal_client_connect_sync(source, E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                                          static_cast<guint32>(-1), cancellation, nullptr);
    if (!client) return emptyResult(QStringLiteral("unavailable"));

    // Reading the day on its own keeps unrelated events in a busy month from
    // consuming the occurrence budget before the selected day is reached.
    if (selected.isValid()) {
        first = selected;
        last = selected;
    }
    QSet<QDate> occupied;
    QList<DayEvent> rows;
    const auto zone = QTimeZone::systemTimeZone();
    const auto read = readOccurrences(E_CAL_CLIENT(client), first, last.addDays(1), zone, EventDisplayLimit,
        cancellation, nullptr, [&](const QString &, const QVariantMap &event) {
            const bool allDay = event.value(QStringLiteral("allDay")).toBool();
            const auto start = event.value(QStringLiteral("start")).toDateTime();
            const auto end = event.value(QStringLiteral("end")).toDateTime();
            const auto startDate = event.value(QStringLiteral("startDate")).toString();
            const auto endDate = event.value(QStringLiteral("endDate")).toString();
            const auto from = allDay ? QDate::fromString(startDate, Qt::ISODate) : start.toTimeZone(zone).date();
            const auto through = allDay ? QDate::fromString(endDate, Qt::ISODate).addDays(-1)
                                        : end.addMSecs(-1).toTimeZone(zone).date();
            for (auto day = std::max(first, from); day <= std::min(last, through); day = day.addDays(1))
                occupied.insert(day);
            if (selected.isValid() && selected >= from && selected <= through)
                rows.append({allDay, allDay ? startDate : start.toUTC().toString(Qt::ISODate),
                             allDay ? endDate : end.toUTC().toString(Qt::ISODate),
                             event.value(QStringLiteral("title")).toString()});
        });
    if (read.failure != ReadFailure::None) return emptyResult(QStringLiteral("unavailable"));

    QJsonArray days;
    for (auto day = first; day <= last; day = day.addDays(1))
        if (occupied.contains(day)) days.append(day.toString(Qt::ISODate));
    const auto count = std::min<qsizetype>(DayEventLimit, rows.size());
    std::partial_sort(rows.begin(), rows.begin() + count, rows.end(), [](const DayEvent &a, const DayEvent &b) {
        if (a.allDay != b.allDay) return a.allDay;
        return std::tie(a.start, a.title, a.end) < std::tie(b.start, b.title, b.end);
    });
    QJsonArray events;
    for (qsizetype i = 0; i < count; ++i) {
        const auto &row = rows.at(i);
        events.append(QJsonObject{{"title", row.title}, {"allDay", row.allDay}, {"start", row.start}, {"end", row.end}});
    }
    const bool partial = read.limited || read.unsupported || rows.size() > count;
    return {{"status", partial ? QStringLiteral("partial") : QStringLiteral("ready")}, {"occupiedDays", days}, {"events", events}};
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 3 && args.size() != 4) return 2;
    const auto first = parseDay(args.at(1));
    const auto last = parseDay(args.at(2));
    const auto selected = args.size() == 4 ? parseDay(args.at(3)) : QDate{};
    if (!first.isValid() || !last.isValid() || last < first || first.daysTo(last) >= 42
        || (args.size() == 4 && (!selected.isValid() || selected < first || selected > last))) return 2;

    const auto result = QJsonDocument(readAgenda(first, last, selected)).toJson(QJsonDocument::Compact);
    return std::puts(result.constData()) == EOF ? 1 : 0;
}
