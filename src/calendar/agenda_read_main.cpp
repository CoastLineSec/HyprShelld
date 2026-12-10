#include "calendar_read.h"
#include "calendar_event.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <array>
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
    QString deleteToken;
    bool recurring;
};

QJsonObject readAgenda(QDate first, QDate last, QDate selected, bool editable, const QVariantMap *shared) {
    if (shared && !validSharedAgendaSource(*shared)) return emptyResult(QStringLiteral("unavailable"));
    g_autoptr(GCancellable) cancellation = g_cancellable_new();
    g_autoptr(ESourceRegistry) registry = e_source_registry_new_sync(cancellation, nullptr);
    if (!registry) return emptyResult(QStringLiteral("unavailable"));
    const QByteArray uid = shared ? shared->value(QStringLiteral("sourceId")).toString().toUtf8()
                                  : QByteArray(LocalSourceUid);
    g_autoptr(ESource) source = e_source_registry_ref_source(registry, uid.constData());
    if (!source) {
        if (shared) return emptyResult(QStringLiteral("unavailable"));
        auto result = emptyResult(QStringLiteral("no-source"));
        if (editable) result.insert("writable", canCreateLocalCalendar(registry));
        return result;
    }
    if (shared ? !sourceMatches(source, *shared) : !isPrivateLocalCalendar(source))
        return emptyResult(QStringLiteral("unavailable"));
    if (!isSelectedCalendar(registry, source))
        return emptyResult(QStringLiteral("no-calendars"));
    g_autoptr(EClient) client = e_cal_client_connect_sync(source, E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                                          static_cast<guint32>(-1), cancellation, nullptr);
    if (!client) return emptyResult(QStringLiteral("unavailable"));

    // Recheck the registry and policy receipt after connecting and before
    // returning data. A source can be hidden or rebound while EDS is busy.
    const auto stillAdmitted = [&] {
        while (g_main_context_pending(nullptr)) g_main_context_iteration(nullptr, false);
        g_autoptr(ESource) current = e_source_registry_ref_source(registry, uid.constData());
        return current == source && isSelectedCalendar(registry, current)
            && (shared ? sourceMatches(current, *shared) && backendAdmitted(E_CAL_CLIENT(client), *shared)
                       : isPrivateLocalCalendar(current));
    };
    if (!stillAdmitted()) return emptyResult(QStringLiteral("unavailable"));
    const bool writable = !shared && editable && !e_client_is_readonly(client);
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
                             event.value(QStringLiteral("title")).toString(),
                             writable ? agendaDeleteToken(selected, event) : QString{},
                             event.value(QStringLiteral("recurring")).toBool()});
        });
    if (read.failure != ReadFailure::None || !stillAdmitted()) return emptyResult(QStringLiteral("unavailable"));

    const bool cached = shared && (shared->value(QStringLiteral("status")) != QStringLiteral("online")
                                    || !e_client_is_online(client));
    const auto color = shared ? sourceColor(source, *shared) : QString{};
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
        QJsonObject entry{{"title", row.title}, {"allDay", row.allDay}, {"start", row.start}, {"end", row.end}};
        if (shared) {
            entry.insert("sourceId", QString::fromUtf8(uid));
            entry.insert("sourceName", shared->value(QStringLiteral("name")).toString());
            entry.insert("color", color);
            entry.insert("cached", cached);
        } else if (!row.deleteToken.isEmpty()) {
            entry.insert("deleteToken", row.deleteToken);
            entry.insert("recurring", row.recurring);
        }
        events.append(entry);
    }
    const bool partial = read.limited || read.unsupported || rows.size() > count;
    QJsonObject result{{"status", partial ? QStringLiteral("partial") : QStringLiteral("ready")}, {"occupiedDays", days}, {"events", events}};
    if (shared) result.insert("cached", cached);
    else if (editable) result.insert("writable", writable);
    return result;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    auto args = app.arguments();
    const bool editable = args.size() == 5 && args.last() == QStringLiteral("--editable");
    const bool shared = (args.size() == 4 || args.size() == 5) && args.last() == QStringLiteral("--shared");
    if (editable || shared) args.removeLast();
    if (args.size() != 3 && args.size() != 4) return 2;
    const auto first = parseDay(args.at(1));
    const auto last = parseDay(args.at(2));
    const auto selected = args.size() == 4 ? parseDay(args.at(3)) : QDate{};
    if (!first.isValid() || !last.isValid() || last < first || first.daysTo(last) >= 42
        || (args.size() == 4 && (!selected.isValid() || selected < first || selected > last))) return 2;

    QVariantMap descriptor;
    if (shared) {
        // Keep account names and endpoints out of process arguments. One
        // source per child also bounds the effect of a stalled EDS backend.
        std::array<char, 65537> input{};
        const auto length = std::fread(input.data(), 1, input.size(), stdin);
        if (length == input.size() || std::ferror(stdin)) return 2;
        const auto request = QJsonDocument::fromJson(QByteArray::fromRawData(input.data(), qsizetype(length)));
        if (!request.isObject()) return 2;
        descriptor = request.object().toVariantMap();
    }
    auto result = readAgenda(first, last, selected, editable, shared ? &descriptor : nullptr);
    if (shared && !result.contains("cached")) result.insert("cached", false);
    if (editable && !result.contains("writable")) result.insert("writable", false);
    return std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData()) == EOF ? 1 : 0;
}
