#include "calendar_read.h"
#include "calendar_event.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QUrl>
#include <QUuid>

namespace HyprShelld::Calendar {

namespace {
constexpr auto StateProperty = "hyprshelld-sync-state";
constexpr auto PolicyCapability = "hsd-calendar-policy-v1";

bool boundedText(const QVariantMap &value, const QString &key, int maximum, bool required = true) {
    const auto field = value.value(key);
    if (field.metaType().id() != QMetaType::QString) return false;
    const auto text = field.toString();
    return (!required || !text.isEmpty()) && text.size() <= maximum && !text.contains(QChar::Null);
}

QByteArray canonicalUri(const QString &text) {
    QUrl uri(text, QUrl::StrictMode);
    if (!uri.isValid() || uri.scheme() != QStringLiteral("https") || uri.host().isEmpty()
        || !uri.userInfo().isEmpty() || uri.hasFragment() || uri.hasQuery() || uri.port() == 0) return {};
    if (uri.port() == 443) uri.setPort(-1);
    return uri.toEncoded(QUrl::FullyEncoded);
}

QString receiptForState(const QString &state) {
    const auto colon = state.indexOf(QLatin1Char(':'));
    if (colon < 0) return {};
    const auto action = state.left(colon);
    const auto uuid = state.mid(colon + 1);
    if ((action != QStringLiteral("active") && action != QStringLiteral("paused"))
        || uuid.size() != 36 || QUuid(uuid).isNull()
        || QUuid(uuid).toString(QUuid::WithoutBraces) != uuid) return {};
    return QStringLiteral("hsd-%1-%2").arg(action, uuid);
}

bool validColor(const QString &color) {
    if (color.size() != 7 || color.front() != QLatin1Char('#')) return false;
    for (const auto digit : QStringView(color).mid(1))
        if (!(digit >= QLatin1Char('0') && digit <= QLatin1Char('9'))
            && !(digit.toLower() >= QLatin1Char('a') && digit.toLower() <= QLatin1Char('f'))) return false;
    return true;
}
}

bool validAccountSources(const QVariantList &sources) {
    if (sources.size() > 256) return false;
    const QSet<QString> statuses {QStringLiteral("online"), QStringLiteral("offline"),
        QStringLiteral("paused"), QStringLiteral("locked"), QStringLiteral("reconnect-required"),
        QStringLiteral("unavailable"), QStringLiteral("source-changed"), QStringLiteral("pause-unconfirmed")};
    QSet<QString> identifiers;
    for (const auto &entry : sources) {
        if (entry.metaType().id() != QMetaType::QVariantMap) return false;
        const auto source = entry.toMap();
        if (!boundedText(source, QStringLiteral("sourceId"), 256)
            || !boundedText(source, QStringLiteral("name"), 1024)
            || !boundedText(source, QStringLiteral("accountId"), 256)
            || !boundedText(source, QStringLiteral("accountName"), 1024)
            || !boundedText(source, QStringLiteral("uri"), 8192)
            || !boundedText(source, QStringLiteral("loginName"), 1024)
            || !boundedText(source, QStringLiteral("syncState"), 43)
            || !boundedText(source, QStringLiteral("error"), 2048, false)
            || !statuses.contains(source.value(QStringLiteral("status")).toString())
            || canonicalUri(source.value(QStringLiteral("uri")).toString()).isEmpty()
            || receiptForState(source.value(QStringLiteral("syncState")).toString()).isEmpty()) return false;
        const auto uid = source.value(QStringLiteral("sourceId")).toString();
        const auto account = source.value(QStringLiteral("accountId")).toString();
        const auto canonicalId = [](const QString &id) {
            return id.size() == 36 && !QUuid(id).isNull() && QUuid(id).toString(QUuid::WithoutBraces) == id;
        };
        if (!canonicalId(uid) || !canonicalId(account) || identifiers.contains(uid)
            || source.value(QStringLiteral("local")).toBool()) return false;
        identifiers.insert(uid);
        if (!validColor(source.value(QStringLiteral("color")).toString())) return false;
    }
    return true;
}

bool validSharedAgendaSource(const QVariantMap &descriptor) {
    const auto retained = descriptor.value(QStringLiteral("retained"));
    if (retained.metaType().id() != QMetaType::Bool || retained.toBool()
        || descriptor.contains(QStringLiteral("local")) || !validAccountSources({descriptor})) return false;
    const auto status = descriptor.value(QStringLiteral("status")).toString();
    const auto state = descriptor.value(QStringLiteral("syncState")).toString();
    return (status == QStringLiteral("online") || status == QStringLiteral("offline"))
        && state.startsWith(QStringLiteral("active:"));
}

QString sourceColor(ESource *source, const QVariantMap &descriptor) {
    auto *calendar = E_SOURCE_SELECTABLE(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
    const auto color = QString::fromUtf8(e_source_selectable_get_color(calendar));
    return validColor(color) ? color : descriptor.value(QStringLiteral("color")).toString();
}

bool sourceMatches(ESource *source, const QVariantMap &descriptor) {
    if (!source || QString::fromUtf8(e_source_get_uid(source)) != descriptor.value(QStringLiteral("sourceId")).toString()
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_CALENDAR)) return false;
    const auto *backend = e_source_backend_get_backend_name(E_SOURCE_BACKEND(
        e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR)));
    if (descriptor.value(QStringLiteral("local")).toBool())
        return matchesLocalSource(source);
    if (g_strcmp0(backend, "caldav") != 0
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION)
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND)) return false;
    auto *auth = E_SOURCE_AUTHENTICATION(e_source_get_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION));
    if (g_strcmp0(e_source_authentication_get_method(auth), "HyprShelld") != 0
        || QString::fromUtf8(e_source_authentication_get_user(auth)) != descriptor.value(QStringLiteral("loginName")).toString()) return false;
    auto *webdav = E_SOURCE_WEBDAV(e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND));
    if (!g_object_class_find_property(G_OBJECT_GET_CLASS(webdav), StateProperty)) return false;
    gchar *state = nullptr;
    g_object_get(webdav, StateProperty, &state, nullptr);
    const bool stateMatches = QString::fromUtf8(state) == descriptor.value(QStringLiteral("syncState")).toString();
    g_free(state);
    GUri *uri = e_source_webdav_dup_uri(webdav);
    gchar *serialized = uri ? g_uri_to_string_partial(uri, G_URI_HIDE_USERINFO) : nullptr;
    const auto actualUri = canonicalUri(QString::fromUtf8(serialized));
    g_free(serialized);
    if (uri) g_uri_unref(uri);
    return stateMatches && !actualUri.isEmpty()
        && actualUri == canonicalUri(descriptor.value(QStringLiteral("uri")).toString());
}

EClient *connectCalendar(ESource *source, GCancellable *cancellable, GError **error) {
    // Cache clients must not wait for remote connectivity or credentials.
    auto *client = e_cal_client_connect_sync(source, E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                             static_cast<guint32>(-1), cancellable, error);
    if (!client || !matchesLocalSource(source)) return client;
    // EDS queues the proxy's initial writable flag before opening the file.
    // Dispatch it before refreshing, or it can overwrite the newer reply.
    g_autoptr(GMainContext) context = e_client_ref_main_context(client);
    for (int pass = 0; pass < 32; ++pass) {
        if (!g_main_context_iteration(context, false)) break;
    }
    if (e_client_is_readonly(client) && !e_client_retrieve_properties_sync(client, cancellable, error))
        g_clear_object(&client);
    return client;
}

bool backendAdmitted(ECalClient *client, const QVariantMap &descriptor) {
    if (descriptor.value(QStringLiteral("local")).toBool()) return true;
    const auto receipt = receiptForState(descriptor.value(QStringLiteral("syncState")).toString()).toUtf8();
    return e_client_check_capability(E_CLIENT(client), PolicyCapability)
        && !receipt.isEmpty() && e_client_check_capability(E_CLIENT(client), receipt.constData());
}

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

bool isSelectedCalendar(ESourceRegistry *registry, ESource *source) {
    return source && e_source_has_extension(source, E_SOURCE_EXTENSION_CALENDAR)
        && e_source_registry_check_enabled(registry, source)
        && e_source_selectable_get_selected(E_SOURCE_SELECTABLE(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR)));
}

bool isSelectedLocalCalendar(ESourceRegistry *registry, ESource *source) {
    return isPrivateLocalCalendar(source) && isSelectedCalendar(registry, source);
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
