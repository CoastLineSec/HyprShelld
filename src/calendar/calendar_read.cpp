#include "calendar_read.h"
#include "calendar_event.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

namespace HyprShelld::Calendar {

bool matchesLocalSource(ESource *source) {
    if (!source || g_strcmp0(e_source_get_uid(source), LocalSourceUid) != 0
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_CALENDAR))
        return false;
    auto *calendar = E_SOURCE_BACKEND(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
    return g_strcmp0(e_source_get_parent(source), "local-stub") == 0
        && g_strcmp0(e_source_backend_get_backend_name(calendar), "local") == 0
        && !e_source_has_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION)
        && !e_source_has_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND);
}

bool isPrivateLocalCalendar(ESource *source) {
    if (!matchesLocalSource(source)) return false;
    if (!e_source_has_extension(source, E_SOURCE_EXTENSION_LOCAL_BACKEND)) return true;
    auto *local = E_SOURCE_LOCAL(e_source_get_extension(source, E_SOURCE_EXTENSION_LOCAL_BACKEND));
    return !e_source_local_get_custom_file(local);
}

bool canCreateLocalCalendar(ESourceRegistry *registry) {
    g_autoptr(ESource) parent = e_source_registry_ref_source(registry, "local-stub");
    return parent && e_source_registry_check_enabled(registry, parent);
}

bool isSelectedLocalCalendar(ESourceRegistry *registry, ESource *source) {
    return isPrivateLocalCalendar(source) && e_source_registry_check_enabled(registry, source)
        && e_source_selectable_get_selected(E_SOURCE_SELECTABLE(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR)));
}

QString agendaDeleteToken(QDate day, const QVariantMap &event) {
    if (!event.value(QStringLiteral("editable")).toBool()) return {};
    const auto uid = event.value(QStringLiteral("uid")).toString();
    const auto revision = event.value(QStringLiteral("revision")).toString();
    if (uid.isEmpty() || uid.size() > 1024 || uid.contains(QChar::Null) || revision.size() != 64) return {};
    const QJsonArray identity{day.toString(Qt::ISODate), uid, event.value(QStringLiteral("recurrenceId")).toString(), revision};
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(identity).toJson(QJsonDocument::Compact),
                                                        QCryptographicHash::Sha256).toHex());
}

RangeRead readOccurrences(ECalClient *client, QDate start, QDate end, const QTimeZone &zone,
                          qsizetype limit, GCancellable *cancellable, GError **error,
                          const std::function<void(const QString &, const QVariantMap &)> &visit) {
    RangeRead result;
    // Include a day on either side in the backend search for floating dates.
    // The occurrence projection below enforces the exact local range.
    const auto from = start.addDays(-1).startOfDay(zone).toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));
    const auto untilUtc = end.addDays(1).startOfDay(zone).toUTC();
    const auto until = untilUtc.date().year() > 9999 ? QStringLiteral("99991231T235959Z")
        : untilUtc.toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));
    const auto query = QStringLiteral("(occur-in-time-range? (make-time \"%1\") (make-time \"%2\"))").arg(from, until).toUtf8();
    GSList *objects = nullptr;
    if (!e_cal_client_get_object_list_sync(client, query.constData(), &objects, cancellable, error)) {
        result.failure = ReadFailure::Query;
        return result;
    }

    QStringList identifiers;
    QSet<QString> seen;
    for (auto *item = objects; item; item = item->next) {
        const auto uid = QString::fromUtf8(i_cal_component_get_uid(I_CAL_COMPONENT(item->data)));
        if (!uid.isEmpty() && !seen.contains(uid)) {
            seen.insert(uid);
            identifiers.append(uid);
        }
    }
    g_slist_free_full(objects, g_object_unref);

    for (const auto &uid : identifiers) {
        if (limit <= 0) {
            result.limited = true;
            break;
        }
        GSList *seriesObjects = nullptr;
        if (!e_cal_client_get_objects_for_uid_sync(client, uid.toUtf8().constData(), &seriesObjects, cancellable, error)) {
            result.failure = ReadFailure::Series;
            break;
        }
        QList<ICalComponent *> components;
        for (auto *item = seriesObjects; item; item = item->next)
            components.append(e_cal_component_get_icalcomponent(E_CAL_COMPONENT(item->data)));
        const auto expanded = expandSeries(components, start, end, zone, client, cancellable, limit);
        g_slist_free_full(seriesObjects, g_object_unref);
        if (!expanded.error.isEmpty()) ++result.unsupported;
        result.limited |= expanded.limited;
        for (const auto &value : expanded.events)
            visit(uid, value.toMap());
        limit -= expanded.events.size();
        if (g_cancellable_is_cancelled(cancellable)) {
            result.failure = ReadFailure::Series;
            break;
        }
    }
    return result;
}

}
