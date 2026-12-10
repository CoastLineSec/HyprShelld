#include <libecal/libecal.h>

#include "calendar/calendar_controller.h"
#include "calendar/calendar_event.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTest>
#include <QTimer>
#include <QUrl>
#include <QUuid>

#include <functional>
#include <memory>

using namespace HyprShelld;

namespace {
template<typename T> using Object = std::unique_ptr<T, decltype(&g_object_unref)>;
template<typename T> Object<T> owned(T *value) { return {value, g_object_unref}; }
constexpr auto StateProperty = "hyprshelld-sync-state";

QJsonObject sharedAgenda(const QVariantMap &descriptor, const QString &day = QStringLiteral("2026-09-26"),
                         const QString &zone = QStringLiteral("UTC")) {
    QStringList args{"2026-09-01", "2026-09-30"};
    if (!day.isEmpty()) args.append(day);
    args.append("--shared");
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("TZ", zone);
    process.setProcessEnvironment(env);
    process.start(QStringLiteral(AGENDA_EXECUTABLE), args);
    process.write(QJsonDocument::fromVariant(descriptor).toJson(QJsonDocument::Compact));
    process.closeWriteChannel();
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit || process.exitCode()) {
        QTest::qFail("Shared agenda process timed out or exited unexpectedly", __FILE__, __LINE__);
        return {};
    }
    return QJsonDocument::fromJson(process.readAllStandardOutput()).object();
}

bool waitFor(const std::function<bool()> &condition, int deadline = 15000) {
    QElapsedTimer timer; timer.start();
    do {
        while (g_main_context_pending(nullptr)) g_main_context_iteration(nullptr, false);
        if (condition()) return true;
        QTest::qWait(25);
    } while (timer.elapsed() < deadline);
    return false;
}

QString token(bool active) {
    return (active ? QStringLiteral("active:") : QStringLiteral("paused:"))
        + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString receipt(const QString &state) { return QStringLiteral("hsd-") + QString(state).replace(':', '-'); }

QVariantMap eventDraft(const QString &sourceId) {
    return {{"sourceId", sourceId}, {"title", QStringLiteral("Connected planning")},
            {"notes", QStringLiteral("Notes stay intact")}, {"location", QStringLiteral("Studio")},
            {"allDay", false}, {"startDate", QStringLiteral("2026-09-26")},
            {"endDate", QStringLiteral("2026-09-26")}, {"startTime", QStringLiteral("16:00")},
            {"endTime", QStringLiteral("17:00")}};
}

QVariantMap findRow(const QVariantList &rows, const QString &sourceId, const QString &uid = {}) {
    for (const auto &entry : rows) {
        const auto row = entry.toMap();
        if (row.value("sourceId").toString() == sourceId
            && (uid.isEmpty() || row.value("uid").toString() == uid)) return row;
    }
    return {};
}

Object<ICalComponent> seriesMember(ICalComponent *calendar, const QString &rid = {}) {
    if (!calendar) return owned<ICalComponent>(nullptr);
    for (auto event = owned(i_cal_component_get_first_component(calendar, I_CAL_VEVENT_COMPONENT)); event;
         event = owned(i_cal_component_get_next_component(calendar, I_CAL_VEVENT_COMPONENT))) {
        if (Calendar::recurrenceId(event.get()) == rid) return event;
    }
    return owned<ICalComponent>(nullptr);
}

Object<ICalComponent> receivedSeries(const QString &uid) {
    // Read only the runner's atomic snapshot of accepted synthetic-peer PUTs.
    // The EDS local cache cannot satisfy this observation.
    QFile file(qEnvironmentVariable("HSD_CALENDAR_PEER_RECEIPT"));
    if (!file.open(QIODevice::ReadOnly)) return owned<ICalComponent>(nullptr);
    const auto objects = QJsonDocument::fromJson(file.readAll()).object().value("objects").toObject();
    for (const auto &object : objects) {
        auto calendar = owned(i_cal_component_new_from_string(object.toString().toUtf8().constData()));
        auto master = seriesMember(calendar.get());
        if (master && QString::fromUtf8(i_cal_component_get_uid(master.get())) == uid) return calendar;
    }
    return owned<ICalComponent>(nullptr);
}
}

class CalendarConnectedTest final : public QObject {
    Q_OBJECT
    Object<ESourceRegistry> m_registry = owned<ESourceRegistry>(nullptr);
    Object<ESource> m_personal = owned<ESource>(nullptr);
    Object<ESource> m_readonly = owned<ESource>(nullptr);
    Object<ECalClient> m_personalClient = owned<ECalClient>(nullptr);
    Object<ECalClient> m_readonlyClient = owned<ECalClient>(nullptr);
    QVariantMap m_personalDescriptor;
    QVariantMap m_readonlyDescriptor;

    bool createSource(bool readOnly, Object<ESource> *source, Object<ECalClient> *client, QVariantMap *descriptor) {
        g_autoptr(GError) error = nullptr;
        QUrl url(qEnvironmentVariable("HSD_CALENDAR_TEST_URL"));
        url.setPath(readOnly ? QStringLiteral("/calendars/test/readonly/") : QStringLiteral("/calendars/test/personal/"));
        const auto uid = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto state = token(true);
        *source = owned(e_source_new_with_uid(uid.toUtf8().constData(), nullptr, &error));
        if (!*source) return false;
        e_source_set_parent(source->get(), "local-stub");
        e_source_set_display_name(source->get(), readOnly ? "Read-only" : "Personal");
        auto *calendar = E_SOURCE_BACKEND(e_source_get_extension(source->get(), E_SOURCE_EXTENSION_CALENDAR));
        e_source_backend_set_backend_name(calendar, "caldav");
        e_source_selectable_set_color(E_SOURCE_SELECTABLE(calendar), readOnly ? "#9162b0" : "#447799");
        auto *auth = E_SOURCE_AUTHENTICATION(e_source_get_extension(source->get(), E_SOURCE_EXTENSION_AUTHENTICATION));
        e_source_authentication_set_method(auth, "HyprShelld");
        e_source_authentication_set_user(auth, "calendar-test");
        auto *webdav = E_SOURCE_WEBDAV(e_source_get_extension(source->get(), E_SOURCE_EXTENSION_WEBDAV_BACKEND));
        if (!g_object_class_find_property(G_OBJECT_GET_CLASS(webdav), StateProperty)) return false;
        GUri *uri = g_uri_parse(url.toEncoded().constData(), G_URI_FLAGS_NONE, &error);
        if (!uri) return false;
        e_source_webdav_set_uri(webdav, uri);
        auto certificate = owned(g_tls_certificate_new_from_file(qEnvironmentVariable("HSD_CALENDAR_TEST_CERT").toUtf8().constData(), &error));
        if (!certificate) { g_uri_unref(uri); return false; }
        // Only the private loopback fixture's generated certificate is trusted.
        e_source_webdav_update_ssl_trust(webdav, g_uri_get_host(uri), certificate.get(), E_TRUST_PROMPT_RESPONSE_ACCEPT);
        g_uri_unref(uri);
        e_source_webdav_set_timeout(webdav, 3);
        g_object_set(webdav, StateProperty, state.toUtf8().constData(), nullptr);
        e_source_offline_set_stay_synchronized(E_SOURCE_OFFLINE(e_source_get_extension(source->get(), E_SOURCE_EXTENSION_OFFLINE)), true);
        e_source_refresh_set_enabled(E_SOURCE_REFRESH(e_source_get_extension(source->get(), E_SOURCE_EXTENSION_REFRESH)), false);
        e_source_alarms_set_include_me(E_SOURCE_ALARMS(e_source_get_extension(source->get(), E_SOURCE_EXTENSION_ALARMS)), false);
        if (!e_source_registry_commit_source_sync(m_registry.get(), source->get(), nullptr, &error)) return false;
        *source = owned(e_source_registry_ref_source(m_registry.get(), uid.toUtf8().constData()));
        if (!*source) return false;
        *client = owned(E_CAL_CLIENT(e_cal_client_connect_sync(source->get(), E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                                             static_cast<guint32>(-1), nullptr, &error)));
        if (!*client || !waitFor([&] { return e_client_check_capability(E_CLIENT(client->get()), receipt(state).toUtf8().constData()); })) return false;
        auto *credentials = e_named_parameters_new();
        e_named_parameters_set(credentials, E_SOURCE_CREDENTIAL_USERNAME, "calendar-test");
        e_named_parameters_set(credentials, E_SOURCE_CREDENTIAL_PASSWORD, "synthetic-calendar-password");
        e_named_parameters_set(credentials, "hsd-sync-state", state.toUtf8().constData());
        const bool authenticated = e_source_invoke_authenticate_sync(source->get(), credentials, nullptr, &error);
        e_named_parameters_free(credentials);
        if (!authenticated) return false;
        const auto seedUid = readOnly ? "read-only-event" : "fixture-event";
        if (!waitFor([&] {
            g_autoptr(GError) failure = nullptr;
            ICalComponent *event = nullptr;
            const bool found = e_cal_client_get_object_sync(client->get(), seedUid, nullptr, &event, nullptr, &failure);
            if (event) g_object_unref(event);
            return found;
        })) return false;
        *descriptor = {{"sourceId", uid}, {"accountId", QStringLiteral("21c217fb-e578-4c32-9b20-d5d74027eaac")},
                       {"name", readOnly ? QStringLiteral("Read-only") : QStringLiteral("Personal")},
                       {"accountName", QStringLiteral("Synthetic account")}, {"color", QStringLiteral("#447799")},
                       {"uri", url.toString(QUrl::FullyEncoded)}, {"loginName", QStringLiteral("calendar-test")},
                       {"syncState", state}, {"status", QStringLiteral("online")}, {"error", QString()}, {"retained", false}};
        return true;
    }

    void read(CalendarController *controller) {
        controller->refreshRange({2026, 9, 1}, {2026, 10, 1});
        QVERIFY(waitFor([&] { return !controller->busy(); }, 25000));
    }

private slots:
    void initTestCase() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != "1"
            || qEnvironmentVariable("HSD_CALENDAR_TEST_URL").isEmpty()
            || qEnvironmentVariable("HSD_CALENDAR_TEST_CERT").isEmpty())
            QSKIP("Requires the isolated connected-calendar fixture and qualified private EDS build.");
        g_autoptr(GError) error = nullptr;
        m_registry = owned(e_source_registry_new_sync(nullptr, &error));
        QVERIFY2(m_registry, error ? error->message : "No private source registry");
        QVERIFY(createSource(false, &m_personal, &m_personalClient, &m_personalDescriptor));
        QVERIFY(createSource(true, &m_readonly, &m_readonlyClient, &m_readonlyDescriptor));
    }

    void sharedAgendaReadsOneAdmittedSource() {
        const QJsonArray days{"2026-09-26"};
        const auto month = sharedAgenda(m_readonlyDescriptor, {});
        QCOMPARE(month, (QJsonObject{{"status", "ready"}, {"cached", false},
                                     {"occupiedDays", days}, {"events", QJsonArray{}}}));
        const auto shifted = sharedAgenda(m_readonlyDescriptor, {}, "Pacific/Kiritimati");
        QCOMPARE(shifted["occupiedDays"].toArray(), QJsonArray{"2026-09-27"});
        const auto day = sharedAgenda(m_readonlyDescriptor);
        // The exact projection excludes notes, provider identity, login, event
        // UID, mutation tokens and the other account calendar's event.
        const QJsonObject row{{"title", "Read-only appointment"}, {"allDay", false},
            {"start", "2026-09-26T14:00:00Z"}, {"end", "2026-09-26T15:00:00Z"},
            {"sourceId", m_readonlyDescriptor.value("sourceId").toString()},
            {"sourceName", "Read-only"}, {"color", "#9162b0"}, {"cached", false}};
        QCOMPARE(day, (QJsonObject{{"status", "ready"}, {"cached", false},
                                   {"occupiedDays", days}, {"events", QJsonArray{row}}}));

        auto offline = m_readonlyDescriptor;
        offline["status"] = "offline";
        const auto cached = sharedAgenda(offline);
        QCOMPARE(cached["status"].toString(), "ready");
        QVERIFY(cached["cached"].toBool());
        auto cachedRow = row;
        cachedRow["cached"] = true;
        QCOMPARE(cached["events"].toArray(), QJsonArray{cachedRow});

        const QJsonObject denied{{"status", "unavailable"}, {"cached", false},
                                  {"occupiedDays", QJsonArray{}}, {"events", QJsonArray{}}};
        auto invalid = m_readonlyDescriptor;
        invalid["retained"] = true;
        QCOMPARE(sharedAgenda(invalid), denied);
        invalid = m_readonlyDescriptor;
        invalid["status"] = "pause-unconfirmed";
        QCOMPARE(sharedAgenda(invalid), denied);
        invalid = m_readonlyDescriptor;
        invalid["syncState"] = token(true);
        QCOMPARE(sharedAgenda(invalid), denied);
        invalid = m_readonlyDescriptor;
        invalid["uri"] = m_personalDescriptor.value("uri");
        QCOMPARE(sharedAgenda(invalid), denied);
        invalid = m_readonlyDescriptor;
        invalid["loginName"] = "another-login";
        QCOMPARE(sharedAgenda(invalid), denied);

        auto *calendar = E_SOURCE_SELECTABLE(e_source_get_extension(m_readonly.get(), E_SOURCE_EXTENSION_CALENDAR));
        e_source_selectable_set_selected(calendar, false);
        QVERIFY(e_source_write_sync(m_readonly.get(), nullptr, nullptr));
        const auto hidden = sharedAgenda(m_readonlyDescriptor);
        e_source_selectable_set_selected(calendar, true);
        QVERIFY(e_source_write_sync(m_readonly.get(), nullptr, nullptr));
        QCOMPARE(hidden, (QJsonObject{{"status", "no-calendars"}, {"cached", false},
                                      {"occupiedDays", QJsonArray{}}, {"events", QJsonArray{}}}));
    }

    void recurringPeerRoundTrip() {
        QVERIFY(!qEnvironmentVariable("HSD_CALENDAR_PEER_RECEIPT").isEmpty());
        const auto sourceId = m_personalDescriptor.value("sourceId").toString();
        CalendarController controller;
        controller.setAccountSources({m_personalDescriptor});
        controller.setAccountSourcesAvailable(true);
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY(findRow(controller.calendars(), sourceId).value("writable").toBool());
        auto draft = eventDraft(sourceId);
        draft["startDate"] = QStringLiteral("2026-09-24");
        draft["endDate"] = QStringLiteral("2026-09-24");
        draft["timeZone"] = QStringLiteral("America/New_York");
        draft["recurrence"] = QVariantMap{{"frequency", "daily"}, {"interval", 1},
            {"weekdays", QVariantList{}}, {"end", "count"}, {"count", 4}, {"until", ""}};
        QSignalSpy saved(&controller, &CalendarController::eventSaved);
        QSignalSpy deleted(&controller, &CalendarController::eventDeleted);
        controller.saveEvent(draft);
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(saved.size(), 1);
        QVERIFY(controller.notice().contains("Upload to the provider is not confirmed"));
        const auto uid = saved.first().first().toString();
        const auto rows = [&] {
            QVariantList result;
            for (const auto &entry : controller.events()) {
                const auto row = entry.toMap();
                if (row.value("sourceId").toString() == sourceId && row.value("uid").toString() == uid)
                    result.append(entry);
            }
            return result;
        };
        QCOMPARE(rows().size(), 4);
        QVERIFY(waitFor([&] {
            auto calendar = receivedSeries(uid); auto master = seriesMember(calendar.get());
            if (!master) return false;
            const auto rule = Calendar::recurrenceSettings(master.get(), QTimeZone::UTC);
            return rule.value("frequency").toString() == "daily" && rule.value("count").toInt() == 4;
        }));

        const auto generated = sharedAgenda(m_personalDescriptor)["events"].toArray();
        QCOMPARE(generated.size(), 2);
        QCOMPARE(generated.last().toObject()["title"].toString(), "Connected planning");
        QCOMPARE(generated.last().toObject()["start"].toString(), "2026-09-26T20:00:00Z");
        QVERIFY(!generated.last().toObject().contains("deleteToken"));

        // A moved single occurrence must reach the peer as a detached component
        // with its original recurrence identity, not as a replacement master.
        auto occurrence = rows().at(1).toMap();
        const auto movedRid = occurrence.value("recurrenceId").toString();
        occurrence["title"] = QStringLiteral("Peer occurrence override");
        occurrence["eventStartDate"] = QStringLiteral("2026-09-29");
        occurrence["eventEndDate"] = QStringLiteral("2026-09-29");
        controller.saveEvent(occurrence);
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(saved.size(), 2);
        QVERIFY(waitFor([&] {
            auto calendar = receivedSeries(uid); auto detached = seriesMember(calendar.get(), movedRid);
            if (!detached) return false;
            const auto event = Calendar::projectEvent(detached.get(), QTimeZone::UTC).event;
            return event.value("title").toString() == "Peer occurrence override"
                && event.value("eventStartDate").toString() == "2026-09-29"
                && event.value("timeZone").toString() == "America/New_York";
        }));

        // Deleting a generated occurrence becomes EXDATE while retaining the
        // already moved detached occurrence in the same remote resource.
        const auto removedRid = rows().at(1).toMap().value("recurrenceId");
        controller.deleteEvent(rows().at(1).toMap());
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(deleted.size(), 1); QCOMPARE(rows().size(), 3);
        for (const auto &entry : rows()) QVERIFY(entry.toMap().value("recurrenceId") != removedRid);
        QVERIFY(waitFor([&] {
            auto calendar = receivedSeries(uid); auto master = seriesMember(calendar.get());
            auto detached = seriesMember(calendar.get(), movedRid);
            auto excluded = owned(master ? i_cal_component_get_first_property(master.get(), I_CAL_EXDATE_PROPERTY) : nullptr);
            return bool(master && detached && excluded);
        }));

        const auto movedDay = sharedAgenda(m_personalDescriptor, "2026-09-29")["events"].toArray();
        QCOMPARE(movedDay.size(), 1);
        QCOMPARE(movedDay.first().toObject()["title"].toString(), "Peer occurrence override");
        const auto excludedDay = sharedAgenda(m_personalDescriptor)["events"].toArray();
        QCOMPARE(excludedDay.size(), 1);
        QCOMPARE(excludedDay.first().toObject()["title"].toString(), "Shared planning");

        auto masterDraft = rows().first().toMap().value("seriesDraft").toMap();
        QVERIFY(masterDraft.value("hasExceptions").toBool());
        masterDraft["title"] = QStringLiteral("Peer series metadata");
        controller.saveEvent(masterDraft);
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(saved.size(), 3); QCOMPARE(rows().size(), 3);
        QVERIFY(waitFor([&] {
            auto calendar = receivedSeries(uid); auto master = seriesMember(calendar.get());
            auto detached = seriesMember(calendar.get(), movedRid);
            auto excluded = owned(master ? i_cal_component_get_first_property(master.get(), I_CAL_EXDATE_PROPERTY) : nullptr);
            if (!master || !detached || !excluded) return false;
            const auto event = Calendar::projectEvent(detached.get(), QTimeZone::UTC).event;
            return QString::fromUtf8(i_cal_component_get_summary(master.get())) == "Peer series metadata"
                && event.value("title").toString() == "Peer occurrence override"
                && event.value("eventStartDate").toString() == "2026-09-29"
                && QString::fromUtf8(i_cal_component_get_description(master.get())) == "Notes stay intact";
        }));

        controller.deleteEvent(rows().first().toMap().value("seriesDraft").toMap());
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY2(controller.errorMessage().isEmpty(), qPrintable(controller.errorMessage()));
        QCOMPARE(deleted.size(), 2); QVERIFY(rows().isEmpty());
        QVERIFY(waitFor([&] { return !receivedSeries(uid); }));
    }

    void sourceSelectionAndOfflineRetention() {
        const auto personalId = m_personalDescriptor.value("sourceId").toString();
        const auto readonlyId = m_readonlyDescriptor.value("sourceId").toString();
        CalendarController controller;
        controller.setAccountSources({m_personalDescriptor, m_readonlyDescriptor});
        controller.setAccountSourcesAvailable(true);
        controller.refreshRange({2026, 9, 1}, {2026, 10, 1});
        controller.initialize();
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QCOMPARE(controller.calendars().size(), 3);
        QVERIFY(findRow(controller.calendars(), personalId).value("writable").toBool());
        QVERIFY(findRow(controller.calendars(), readonlyId).value("readOnly").toBool());
        QVERIFY(!findRow(controller.calendars(), readonlyId).value("writable").toBool());
        QCOMPARE(findRow(controller.calendars(), readonlyId).value("color").toString(), QStringLiteral("#9162b0"));
        QVERIFY(!findRow(controller.events(), personalId, QStringLiteral("fixture-event")).isEmpty());
        QSignalSpy saved(&controller, &CalendarController::eventSaved);
        controller.saveEvent(eventDraft(readonlyId));
        QVERIFY(!controller.busy()); QCOMPARE(saved.size(), 0);
        QVERIFY(controller.errorMessage().contains("read-only"));
        controller.saveEvent(eventDraft(personalId));
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QCOMPARE(saved.size(), 1);
        QVERIFY(controller.notice().contains("Upload to the provider is not confirmed"));
        const auto createdUid = saved.first().first().toString();
        auto event = findRow(controller.events(), personalId, createdUid);
        QVERIFY(!event.isEmpty());
        g_autoptr(GError) error = nullptr;
        ICalComponent *independent = nullptr;
        QVERIFY(e_cal_client_get_object_sync(m_personalClient.get(), createdUid.toUtf8().constData(), nullptr, &independent, nullptr, &error));
        QCOMPARE(QString::fromUtf8(i_cal_component_get_description(independent)), QStringLiteral("Notes stay intact"));
        g_object_unref(independent);

        // Duplicate event UIDs in separate calendars never share an action key.
        auto localSource = owned(e_source_registry_ref_source(m_registry.get(), Calendar::LocalSourceUid));
        QVERIFY(localSource);
        auto localClient = owned(E_CAL_CLIENT(e_cal_client_connect_sync(localSource.get(), E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                                                       static_cast<guint32>(-1), nullptr, &error)));
        QVERIFY(localClient);
        QString eventError;
        auto localEvent = owned(Calendar::buildEvent(eventDraft(QString::fromLatin1(Calendar::LocalSourceUid)), nullptr, QTimeZone::UTC, &eventError));
        QVERIFY(localEvent);
        i_cal_component_set_uid(localEvent.get(), createdUid.toUtf8().constData());
        gchar *uid = nullptr;
        QVERIFY(e_cal_client_create_object_sync(localClient.get(), localEvent.get(), E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE, &uid, nullptr, &error));
        g_free(uid);
        read(&controller);
        const auto local = findRow(controller.events(), QString::fromLatin1(Calendar::LocalSourceUid), createdUid);
        QVERIFY(!local.isEmpty());
        QVERIFY(local.value("key") != event.value("key"));
        auto moved = event; moved["sourceId"] = QString::fromLatin1(Calendar::LocalSourceUid);
        moved["title"] = QStringLiteral("Must not move");
        controller.saveEvent(moved);
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QCOMPARE(saved.size(), 1);
        QVERIFY(controller.errorMessage().contains("calendar cannot be changed"));

        // A current pause receipt retains writable cached changes, not upload.
        const auto paused = token(false);
        g_object_set(e_source_get_extension(m_personal.get(), E_SOURCE_EXTENSION_WEBDAV_BACKEND), StateProperty,
                     paused.toUtf8().constData(), nullptr);
        QVERIFY(e_source_write_sync(m_personal.get(), nullptr, &error));
        QVERIFY(waitFor([&] { return e_client_check_capability(E_CLIENT(m_personalClient.get()), receipt(paused).toUtf8().constData()); }));
        auto descriptor = m_personalDescriptor;
        descriptor["syncState"] = paused; descriptor["status"] = QStringLiteral("paused");
        QCOMPARE(sharedAgenda(m_personalDescriptor)["status"].toString(), "unavailable");
        // The app retains this cache, but a confirmed pause withdraws access
        // from the clock, even with a matching receipt.
        QCOMPARE(sharedAgenda(descriptor), (QJsonObject{{"status", "unavailable"}, {"cached", false},
            {"occupiedDays", QJsonArray{}}, {"events", QJsonArray{}}}));
        controller.setAccountSources({descriptor, m_readonlyDescriptor});
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY(findRow(controller.calendars(), personalId).value("writable").toBool());
        QCOMPARE(findRow(controller.calendars(), personalId).value("status").toString(), QStringLiteral("paused"));
        QVERIFY(!findRow(controller.calendars(), personalId).value("online").toBool());
        event = findRow(controller.events(), personalId, createdUid);
        event["title"] = QStringLiteral("Cached edit");
        controller.saveEvent(event);
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QCOMPARE(saved.size(), 2);
        QCOMPARE(findRow(controller.events(), personalId, createdUid).value("title").toString(), QStringLiteral("Cached edit"));
        QVERIFY(e_cal_client_get_object_sync(m_personalClient.get(), createdUid.toUtf8().constData(), nullptr, &independent, nullptr, &error));
        QCOMPARE(QString::fromUtf8(i_cal_component_get_summary(independent)), QStringLiteral("Cached edit"));
        g_object_unref(independent);

        controller.setAccountSourcesAvailable(false);
        QVERIFY(!findRow(controller.calendars(), personalId).value("writable").toBool());
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY(!findRow(controller.events(), personalId, createdUid).isEmpty());
        controller.saveEvent(event);
        QVERIFY(!controller.busy()); QCOMPARE(saved.size(), 2);
        QVERIFY(findRow(controller.calendars(), QString::fromLatin1(Calendar::LocalSourceUid)).value("writable").toBool());
        controller.setAccountSourcesAvailable(true);
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));

        // An unconfirmed pause and changed binding cannot inherit write access.
        descriptor["status"] = QStringLiteral("pause-unconfirmed");
        controller.setAccountSources({descriptor, m_readonlyDescriptor});
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY(!findRow(controller.calendars(), personalId).value("writable").toBool());
        descriptor["status"] = QStringLiteral("paused");
        descriptor["loginName"] = QStringLiteral("different-login");
        controller.setAccountSources({descriptor, m_readonlyDescriptor});
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QCOMPARE(findRow(controller.calendars(), personalId).value("status").toString(), QStringLiteral("source-changed"));
        QVERIFY(findRow(controller.events(), personalId, createdUid).value("stale").toBool());
        descriptor["loginName"] = QStringLiteral("calendar-test");
        descriptor["retained"] = true;
        controller.setAccountSources({descriptor, m_readonlyDescriptor});
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QVERIFY(findRow(controller.calendars(), personalId).value("retained").toBool());

        QSignalSpy removed(&controller, &CalendarController::eventDeleted);
        event = findRow(controller.events(), personalId, createdUid);
        controller.deleteEvent(personalId, createdUid, event.value("revision").toString());
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QCOMPARE(removed.size(), 1);
        QVERIFY(findRow(controller.events(), personalId, createdUid).isEmpty());
        QVERIFY(!findRow(controller.events(), QString::fromLatin1(Calendar::LocalSourceUid), createdUid).isEmpty());
        controller.deleteEvent(createdUid, local.value("revision").toString());
        QVERIFY(waitFor([&] { return !controller.busy(); }, 25000));
        QCOMPARE(removed.size(), 2);
        QVERIFY(findRow(controller.events(), QString::fromLatin1(Calendar::LocalSourceUid), createdUid).isEmpty());
    }
};

QTEST_GUILESS_MAIN(CalendarConnectedTest)
#include "calendar_connected_test.moc"
