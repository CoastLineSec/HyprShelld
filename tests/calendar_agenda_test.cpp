#include <libecal/libecal.h>

#include "application/mail_calendar_preferences.h"
#include "application/mail_event_history.h"
#include "calendar/calendar_event.h"
#include "calendar/calendar_controller.h"
#include "calendar/calendar_read.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTest>
#include <QUuid>

using namespace HyprShelld::Calendar;

namespace {
QStringList range(const QString &day = {}) {
    QStringList args{QStringLiteral("2026-03-01"), QStringLiteral("2026-04-11")};
    if (!day.isEmpty()) args.append(day);
    return args;
}

QJsonObject readAgenda(const QStringList &args, int expectedExit = 0, bool unavailable = false,
                       const QByteArray &input = {}) {
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("TZ"), QStringLiteral("America/New_York"));
    if (unavailable) env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QStringLiteral("unix:path=/nonexistent-hsd-session"));
    process.setProcessEnvironment(env);
    process.start(QStringLiteral(AGENDA_EXECUTABLE), args);
    if (!input.isEmpty()) process.write(input);
    process.closeWriteChannel();
    if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit
        || process.exitCode() != expectedExit) {
        QTest::qFail("Agenda process timed out or exited unexpectedly", __FILE__, __LINE__);
        return {};
    }
    return QJsonDocument::fromJson(process.readAllStandardOutput()).object();
}

QVariantMap confirmation(QDate date, QChar key) {
    const auto day = date.toString(Qt::ISODate);
    return {{"mailKey", QString(64, key)}, {"mailRevision", QString::number(QDateTime::currentMSecsSinceEpoch())},
            {"title", "Appointment"}, {"location", "Studio"}, {"timeZone", "UTC"}, {"invitationUid", ""},
            {"allDay", false}, {"estimatedEnd", false}, {"startDate", day}, {"endDate", day},
            {"startTime", "17:00"}, {"endTime", "18:00"}};
}

QVariantMap mailRequest(const QVariantMap &event) {
    // Exercise the same variant types as the helper's stdin JSON.
    const QJsonObject action{{"action", "addMail"}, {"event", QJsonObject::fromVariantMap(event)}};
    return QJsonDocument::fromJson(QJsonDocument(action).toJson()).object().toVariantMap();
}

bool insert(ECalClient *client, const QByteArray &fields) {
    const auto text = QByteArray("BEGIN:VEVENT\r\n") + fields + "END:VEVENT\r\n";
    g_autoptr(ICalComponent) component = i_cal_component_new_from_string(text.constData());
    g_autofree gchar *uid = nullptr;
    return component && e_cal_client_create_object_sync(client, component, E_CAL_OPERATION_FLAG_NONE, &uid, nullptr, nullptr);
}
}

class CalendarAgendaTest final : public QObject {
    Q_OBJECT

    void automaticMail(const QVariantMap &event) {
        using namespace HyprShelld;
        const auto write = &CalendarController::applyLocalAgendaAction;
        const auto request = mailRequest(event);
        const auto key = event.value("mailKey").toString();
        const auto day = event.value("startDate").toString();
        const auto date = QDate::fromString(day, Qt::ISODate);
        const auto events = [&] {
            return readAgenda({day, day, day, "--editable"})["events"].toArray();
        };
        auto settings = mailCalendarPreferences();
        QVERIFY(!automaticMailCalendarAllowed());
        QVERIFY(!write(request, automaticMailCalendarAllowed).isEmpty());
        settings["automatic"] = true;
        QVERIFY(saveMailCalendarPreferences(settings));
        int checks = 0;
        const auto revoke = [&] {
            if (++checks == 2) {
                settings["automatic"] = false;
                if (!saveMailCalendarPreferences(settings)) return false;
            }
            return automaticMailCalendarAllowed();
        };
        QVERIFY(!write(request, revoke).isEmpty());
        QCOMPARE(checks, 2);
        QVERIFY(!automaticMailCalendarAllowed());
        QVERIFY(!knownMailEvent(key));
        QVERIFY(events().isEmpty());
        settings["automatic"] = true;
        QVERIFY(saveMailCalendarPreferences(settings));

        const auto nextDay = date.addDays(1).toString(Qt::ISODate);
        for (const auto &overrides : {QVariantMap{{"estimatedEnd", true}},
                 QVariantMap{{"mailRevision", "0"}}, QVariantMap{{"invitationUid", "meeting"}},
                 QVariantMap{{"sourceId", "other"}}, QVariantMap{{"uid", "unrelated"}},
                 QVariantMap{{"action", "update"}, {"sequence", 1}},
                 QVariantMap{{"endDate", nextDay}},
                 QVariantMap{{"startDate", "2001-01-02"}, {"endDate", "2001-01-02"}}}) {
            auto invalid = event;
            invalid.insert(overrides);
            QVERIFY(!write(mailRequest(invalid), automaticMailCalendarAllowed).isEmpty());
        }
        QVERIFY(!knownMailEvent(key));
        QCOMPARE(write(request, automaticMailCalendarAllowed), QString{});
        QVERIFY(savedMailEvent(key));
        QVERIFY(!write(request, automaticMailCalendarAllowed).isEmpty());
        const auto overlap = confirmation(date, QLatin1Char('b'));
        QVERIFY(write(mailRequest(overlap), automaticMailCalendarAllowed).contains("free"));
        QVERIFY(!knownMailEvent(overlap.value("mailKey").toString()));
        const auto rows = events();
        QCOMPARE(rows.size(), 1);
        const auto saved = rows.first().toObject();
        QCOMPARE(saved["start"].toString(), day + "T17:00:00Z");
        QCOMPARE(saved["end"].toString(), day + "T18:00:00Z");
        const QVariantMap remove{{"operation", "delete"}, {"day", day}, {"scope", "series"},
                                 {"token", saved["deleteToken"].toString()}};
        QCOMPARE(write(remove, [] { return true; }), QString{});
        QVERIFY(!savedMailEvent(key));
        QVERIFY(knownMailEvent(key));
        QVERIFY(!write(request, automaticMailCalendarAllowed).isEmpty());
        QVERIFY(events().isEmpty());

        auto stay = overlap;
        stay["allDay"] = true;
        stay["startTime"] = "00:00";
        stay["endTime"] = "00:00";
        stay["endDate"] = date.addDays(31).toString(Qt::ISODate);
        QVERIFY(!write(mailRequest(stay), automaticMailCalendarAllowed).isEmpty());
        stay["endDate"] = date.addDays(30).toString(Qt::ISODate);
        QCOMPARE(write(mailRequest(stay), automaticMailCalendarAllowed), QString{});
        const auto days = events();
        QCOMPARE(days.size(), 1);
        QVERIFY(days.first().toObject()["allDay"].toBool());
        QCOMPARE(days.first().toObject()["end"].toString(), date.addDays(31).toString(Qt::ISODate));
    }

private slots:
    void quickActions() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != QStringLiteral("1"))
            QSKIP("Use the disposable EDS fixture.");
        qputenv("TZ", QByteArrayLiteral("America/New_York"));
        const auto day = QStringLiteral("2026-03-08");
        const auto read = [](const QString &day) { return readAgenda(range(day) << QStringLiteral("--editable")); };
        const auto add = [&](const QString &title, bool allDay) -> QVariantMap {
            return {{"operation", "add"}, {"day", day}, {"requestId", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                    {"allDay", allDay}, {"title", title}, {"startTime", "13:00"}, {"endTime", "14:00"}};
        };
        const auto remove = [](const QString &day, const QString &token, const QString &scope) -> QVariantMap {
            return {{"operation", "delete"}, {"day", day}, {"token", token}, {"scope", scope}};
        };
        const auto allow = [] { return true; };
        const auto write = &HyprShelld::CalendarController::applyLocalAgendaAction;
        const auto empty = read(day);
        QCOMPARE(empty["status"].toString(), "no-source");
        QVERIFY(empty["writable"].toBool());
        const auto future = confirmation(QDate::currentDate().addDays(30), QLatin1Char('a'));
        QVERIFY(!write(mailRequest(future), allow).isEmpty());
        QCOMPARE(read(day)["status"].toString(), "no-source");
        auto timed = add("Time change", false);
        g_autoptr(ESourceRegistry) parentRegistry = e_source_registry_new_sync(nullptr, nullptr);
        QVERIFY(parentRegistry);
        g_autoptr(ESource) parent = e_source_registry_ref_source(parentRegistry, "local-stub");
        QVERIFY(parent);
        // A distribution may install a read-only local-stub. Apply a disabled
        // parent to this registry and persist it only when the fixture permits it.
        const bool writableParent = e_source_get_writable(parent);
        e_source_set_enabled(parent, false);
        QVERIFY(!canCreateLocalCalendar(parentRegistry));
        if (writableParent) {
            QVERIFY(e_source_write_sync(parent, nullptr, nullptr));
            QVERIFY(!read(day)["writable"].toBool());
            QVERIFY(!write(timed, allow).isEmpty());
            QCOMPARE(read(day)["status"].toString(), "no-source");
        }
        e_source_set_enabled(parent, true);
        if (writableParent) QVERIFY(e_source_write_sync(parent, nullptr, nullptr));
        QVERIFY(canCreateLocalCalendar(parentRegistry));
        QVERIFY(read(day)["writable"].toBool());
        auto lastDay = add("Last day", true);
        lastDay["day"] = "9999-12-31";
        QVERIFY(write(lastDay, allow).contains("earlier day"));
        QVERIFY(!write(timed, [] { return false; }).isEmpty());
        auto invalid = timed;
        invalid["startTime"] = "02:30"; // skipped local hour
        QVERIFY(!write(invalid, allow).isEmpty());
        QCOMPARE(read(day)["status"].toString(), "no-source");
        QCOMPARE(write(timed, allow), QString{});
        // Reconnect immediately after a lost confirmation. Each retry must
        // resolve to the original event and keep edit controls available.
        for (int retry = 0; retry < 4; ++retry) {
            QCOMPARE(write(timed, allow), QString{});
            const auto snapshot = read(day);
            QVERIFY(snapshot["writable"].toBool());
            const auto events = snapshot["events"].toArray();
            QCOMPARE(events.size(), 1);
            QCOMPARE(events.first().toObject()["deleteToken"].toString().size(), 64);
        }
        auto changed = timed;
        changed["title"] = "Changed retry";
        QVERIFY(!write(changed, allow).isEmpty());
        const auto allDay = add("Day off", true);
        QCOMPARE(write(allDay, allow), QString{});
        auto rows = read(day)["events"].toArray();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toObject()["title"].toString(), "Day off");
        QCOMPARE(rows.last().toObject()["start"].toString(), "2026-03-08T17:00:00Z");
        const auto token = rows.last().toObject()["deleteToken"].toString();
        QCOMPARE(token.size(), 64);
        QVERIFY(!rows.last().toObject()["recurring"].toBool());
        QVERIFY(!rows.last().toObject().contains("uid"));
        auto erase = remove(day, token, "series");
        int checks = 0;
        QVERIFY(!write(erase, [&] { return ++checks == 1; }).isEmpty()); // default changed during lookup
        QCOMPARE(read(day)["events"].toArray().size(), 2);
        QCOMPARE(write(erase, allow), QString{});
        QCOMPARE(read(day)["events"].toArray().size(), 1);
        QVERIFY(!write(erase, allow).isEmpty());

        g_autoptr(ESourceRegistry) registry = e_source_registry_new_sync(nullptr, nullptr);
        QVERIFY(registry);
        g_autoptr(ESource) source = e_source_registry_ref_source(registry, LocalSourceUid);
        QVERIFY(source);
        g_autoptr(EClient) client = connectCalendar(source, nullptr, nullptr);
        QVERIFY(client);
        auto *cal = E_CAL_CLIENT(client);
        QVERIFY(insert(cal, "UID:quick-r\r\nDTSTART:20260311T180000Z\r\nDTEND:20260311T183000Z\r\nRRULE:FREQ=DAILY;COUNT=3\r\nSUMMARY:Lunch\r\n"));
        const auto first = QStringLiteral("2026-03-11");
        const auto second = QStringLiteral("2026-03-12");
        const auto third = QStringLiteral("2026-03-13");
        const auto row = [&](const QString &day) { return read(day)["events"].toArray().at(0).toObject(); };
        QVERIFY(row(second)["recurring"].toBool());
        auto secondToken = row(second)["deleteToken"].toString();
        auto firstToken = row(first)["deleteToken"].toString();
        bool changedDuringAuthorization = false;
        int authorizations = 0;
        const auto concurrentChange = [&] {
            if (++authorizations == 2) {
                g_autoptr(ICalComponent) master = nullptr;
                if (e_cal_client_get_object_sync(cal, "quick-r", nullptr, &master, nullptr, nullptr)) {
                    i_cal_component_set_summary(master, "Rescheduled lunch");
                    changedDuringAuthorization = e_cal_client_modify_object_sync(cal, master, E_CAL_OBJ_MOD_ALL,
                                                                                  E_CAL_OPERATION_FLAG_NONE, nullptr, nullptr);
                }
            }
            return true;
        };
        QVERIFY(!write(remove(second, secondToken, "series"), concurrentChange).isEmpty());
        QVERIFY(changedDuringAuthorization);
        QCOMPARE(row(second)["title"].toString(), "Rescheduled lunch");
        secondToken = row(second)["deleteToken"].toString();
        firstToken = row(first)["deleteToken"].toString();
        QVERIFY(!write(remove(third, secondToken, "series"), allow).isEmpty());
        QVERIFY(!write(remove(second, secondToken, ""), allow).isEmpty());
        QCOMPARE(write(remove(second, secondToken, "occurrence"), allow), QString{});
        QVERIFY(read(second)["events"].toArray().isEmpty());
        QCOMPARE(read(third)["events"].toArray().size(), 1);
        // Any change to the series requires the user to confirm a fresh revision.
        QVERIFY(!write(remove(first, firstToken, "series"), allow).isEmpty());
        QCOMPARE(write(remove(first, row(first)["deleteToken"].toString(), "series"), allow), QString{});
        QVERIFY(read(first)["events"].toArray().isEmpty());
        QVERIFY(read(third)["events"].toArray().isEmpty());
        QVERIFY(insert(cal, "UID:invitation\r\nDTSTART:20260312T100000Z\r\nDTEND:20260312T110000Z\r\nORGANIZER:mailto:owner@invalid.example\r\nATTENDEE:mailto:guest@invalid.example\r\nSUMMARY:Read-only invite\r\n"));
        QVERIFY(!row(second).contains("deleteToken"));

        auto *extension = E_SOURCE_SELECTABLE(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
        e_source_selectable_set_selected(extension, false);
        QVERIFY(e_source_write_sync(source, nullptr, nullptr));
        QVERIFY(!read(day)["writable"].toBool());
        QVERIFY(!write(add("Hidden", true), allow).isEmpty());
        QVERIFY(!write(mailRequest(future), allow).isEmpty());
        e_source_selectable_set_selected(extension, true);
        QVERIFY(e_source_write_sync(source, nullptr, nullptr));
        QCOMPARE(read(day)["events"].toArray().size(), 1);
        automaticMail(future);
    }
    void visibleLocalSource() {
        if (qEnvironmentVariable("HYPRSHELLD_CALENDAR_ISOLATED_TEST") != QStringLiteral("1"))
            QSKIP("Use the disposable EDS fixture.");
        const auto day = QStringLiteral("2026-03-08");
        QVERIFY(readAgenda({day, QStringLiteral("2026-04-19")}, 2).isEmpty());
        QVERIFY(readAgenda(range(QStringLiteral("2026-04-12")), 2).isEmpty());
        const auto failed = readAgenda(range(day), 0, true);
        QCOMPARE(failed["status"].toString(), QStringLiteral("unavailable"));
        QVERIFY(failed["events"].toArray().isEmpty());
        QCOMPARE(readAgenda(range(day))["status"].toString(), QStringLiteral("no-source"));

        g_autoptr(ESourceRegistry) registry = e_source_registry_new_sync(nullptr, nullptr);
        QVERIFY(registry);
        g_autoptr(ESource) existing = e_source_registry_ref_source(registry, LocalSourceUid);
        QVERIFY(!existing);
        g_autoptr(ESource) scratch = e_source_new_with_uid(LocalSourceUid, nullptr, nullptr);
        QVERIFY(scratch);
        e_source_set_parent(scratch, "local-stub");
        e_source_set_display_name(scratch, "Calendard");
        auto *scratchCalendar = E_SOURCE_SELECTABLE(e_source_get_extension(scratch, E_SOURCE_EXTENSION_CALENDAR));
        e_source_backend_set_backend_name(E_SOURCE_BACKEND(scratchCalendar), "local");
        QVERIFY(e_source_selectable_get_selected(scratchCalendar));
        QVERIFY(e_source_registry_commit_source_sync(registry, scratch, nullptr, nullptr));
        g_autoptr(ESource) source = e_source_registry_ref_source(registry, LocalSourceUid);
        QVERIFY(source);
        auto *extension = E_SOURCE_SELECTABLE(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
        g_autoptr(EClient) client = connectCalendar(source, nullptr, nullptr);
        QVERIFY(client);
        auto *cal = E_CAL_CLIENT(client);
        QVERIFY(insert(cal, "UID:overnight\r\nDTSTART:20260308T043000Z\r\nDTEND:20260308T073000Z\r\nSUMMARY:Late shift\r\n"));
        QVERIFY(insert(cal, "UID:allday\r\nDTSTART;VALUE=DATE:20260308\r\nDTEND;VALUE=DATE:20260310\r\nSUMMARY:Away\r\n"));
        QVERIFY(insert(cal, "UID:midnight\r\nDTSTART:20260307T230000Z\r\nDTEND:20260308T050000Z\r\nSUMMARY:Prior only\r\n"));
        QVERIFY(insert(cal, "UID:repeat\r\nDTSTART:20260311T180000Z\r\nDTEND:20260311T183000Z\r\nRRULE:FREQ=DAILY;COUNT=3\r\nEXDATE:20260312T180000Z\r\nSUMMARY:Another day\r\nDESCRIPTION:Private notes\r\n"));

        // A bad shared request must never fall back to the populated local
        // calendar, or accept an editable flag in either argument order.
        const auto shared = range(day) << QStringLiteral("--shared");
        QVERIFY(readAgenda(shared, 2).isEmpty());
        QVERIFY(readAgenda(shared, 2, false, "[]").isEmpty());
        QVERIFY(readAgenda(shared, 2, false, QByteArray(65537, ' ')).isEmpty());
        QVERIFY(readAgenda(shared + QStringList{"--editable"}, 2).isEmpty());
        QVERIFY(readAgenda(range() << "--editable" << "--shared", 2).isEmpty());
        const QJsonObject denied{{"status", "unavailable"}, {"events", QJsonArray{}},
            {"occupiedDays", QJsonArray{}}, {"cached", false}};
        QCOMPARE(readAgenda(shared, 0, false, "{}"), denied);
        QVariantMap descriptor{{"sourceId", QStringLiteral("fb71b530-0736-449f-b370-e254515f5d14")},
            {"accountId", QStringLiteral("21c217fb-e578-4c32-9b20-d5d74027eaac")},
            {"name", "Personal"}, {"accountName", "Synthetic"}, {"color", "#1234ab"},
            {"uri", "https://calendar.invalid/personal/"}, {"loginName", "synthetic"},
            {"syncState", "active:24720ade-3436-49b3-8c60-d71de26ae338"},
            {"status", "online"}, {"error", ""}, {"retained", false}};
        const auto request = [&] {
            return readAgenda(shared, 0, false, QJsonDocument::fromVariant(descriptor).toJson(QJsonDocument::Compact));
        };
        QVERIFY(validSharedAgendaSource(descriptor));
        QCOMPARE(request(), denied); // No source in the isolated registry.
        for (const auto &status : {"locked", "reconnect-required", "source-changed", "unavailable", "pause-unconfirmed", "paused"}) {
            descriptor["status"] = status;
            QVERIFY(!validSharedAgendaSource(descriptor));
        }
        descriptor["status"] = "offline";
        QVERIFY(validSharedAgendaSource(descriptor));
        descriptor["syncState"] = "paused:24720ade-3436-49b3-8c60-d71de26ae338";
        QVERIFY(!validSharedAgendaSource(descriptor));
        descriptor["status"] = "paused";
        QVERIFY(!validSharedAgendaSource(descriptor));
        descriptor["status"] = "online";
        descriptor["syncState"] = "active:24720ade-3436-49b3-8c60-d71de26ae338";
        QVERIFY(validSharedAgendaSource(descriptor));
        descriptor["retained"] = true;
        QVERIFY(!validSharedAgendaSource(descriptor));
        descriptor["retained"] = "false";
        QVERIFY(!validSharedAgendaSource(descriptor));
        descriptor.remove("retained");
        QVERIFY(!validSharedAgendaSource(descriptor));
        descriptor["retained"] = false;
        descriptor["sourceId"] = QString::fromLatin1(LocalSourceUid);
        QVERIFY(!validSharedAgendaSource(descriptor));
        QCOMPARE(request(), denied);

        const QJsonArray expectedDays{"2026-03-07", "2026-03-08", "2026-03-09", "2026-03-11", "2026-03-13"};
        const auto month = readAgenda(range());
        QCOMPARE(month["status"].toString(), QStringLiteral("ready"));
        QCOMPARE(month["occupiedDays"].toArray(), expectedDays);
        QVERIFY(month["events"].toArray().isEmpty());
        auto agenda = readAgenda(range(day));
        QCOMPARE(agenda["status"].toString(), QStringLiteral("ready"));
        QCOMPARE(agenda["occupiedDays"].toArray(), QJsonArray{day});
        const auto rows = agenda["events"].toArray();
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.first().toObject(), (QJsonObject{{"title", "Away"}, {"allDay", true},
            {"start", "2026-03-08"}, {"end", "2026-03-10"}}));
        QCOMPARE(rows.last().toObject(), (QJsonObject{{"title", "Late shift"}, {"allDay", false},
            {"start", "2026-03-08T04:30:00Z"}, {"end", "2026-03-08T07:30:00Z"}}));
        const auto empty = readAgenda(range(QStringLiteral("2026-03-10")));
        QCOMPARE(empty["status"].toString(), QStringLiteral("ready"));
        QVERIFY(empty["events"].toArray().isEmpty());
        const auto recurring = readAgenda(range(QStringLiteral("2026-03-13")));
        QCOMPARE(recurring["events"].toArray().size(), 1);
        QCOMPARE(recurring["events"].toArray().first().toObject()["title"].toString(), QStringLiteral("Another day"));

        QVERIFY(insert(cal, "UID:frequent\r\nDTSTART:20260314T140000Z\r\nDTEND:20260314T140030Z\r\nRRULE:FREQ=MINUTELY;COUNT=130\r\nSUMMARY:Samples\r\n"));
        const auto crowded = readAgenda(range(QStringLiteral("2026-03-14")));
        QCOMPARE(crowded["status"].toString(), QStringLiteral("partial"));
        QCOMPARE(crowded["events"].toArray().size(), 128);
        QCOMPARE(crowded["events"].toArray().first().toObject()["start"].toString(), QStringLiteral("2026-03-14T14:00:00Z"));
        QCOMPARE(crowded["events"].toArray().last().toObject()["start"].toString(), QStringLiteral("2026-03-14T16:07:00Z"));
        QCOMPARE(readAgenda(range(day))["status"].toString(), QStringLiteral("ready"));

        // The helper must never infer permission from the UID alone.
        e_source_selectable_set_selected(extension, false);
        QVERIFY(e_source_write_sync(source, nullptr, nullptr));
        const auto hidden = readAgenda(range(day));
        QCOMPARE(hidden["status"].toString(), QStringLiteral("no-calendars"));
        QVERIFY(hidden["occupiedDays"].toArray().isEmpty());
        e_source_selectable_set_selected(extension, true);
        e_source_set_enabled(source, false);
        QVERIFY(e_source_write_sync(source, nullptr, nullptr));
        QCOMPARE(readAgenda(range(day))["status"].toString(), QStringLiteral("no-calendars"));
        e_source_set_enabled(source, true);
        e_source_backend_set_backend_name(E_SOURCE_BACKEND(extension), "caldav");
        QVERIFY(e_source_write_sync(source, nullptr, nullptr));
        const auto replaced = readAgenda(range(day));
        QCOMPARE(replaced["status"].toString(), QStringLiteral("unavailable"));
        QVERIFY(replaced["events"].toArray().isEmpty());
    }
};

QTEST_GUILESS_MAIN(CalendarAgendaTest)
#include "calendar_agenda_test.moc"
