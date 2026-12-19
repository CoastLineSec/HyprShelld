#include <libecal/libecal.h>

#include "calendar_controller.h"
#include "calendar_event.h"
#include "calendar_read.h"
#include "application/mail_event.h"
#include "application/mail_event_history.h"

#include <QSet>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <atomic>
#include <memory>
#include <vector>

namespace HyprShelld {
namespace {
enum Operation { Read, Save, Remove, ReviewMail };
template<typename T> using Object = std::unique_ptr<T, decltype(&g_object_unref)>;
template<typename T> Object<T> owned(T *value) { return {value, g_object_unref}; }
constexpr ECalOperationFlags WriteFlags = static_cast<ECalOperationFlags>(
    E_CAL_OPERATION_FLAG_CONFLICT_FAIL | E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE);

QString operationError(GError *error, bool mutation) {
    if (error && g_error_matches(error, E_CAL_CLIENT_ERROR, E_CAL_CLIENT_ERROR_OBJECT_NOT_FOUND))
        return QStringLiteral("This event was removed. Refresh the calendar before continuing.");
    if (error && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
        return mutation
            ? QStringLiteral("The calendar request timed out. Your draft has been kept. The provider may already have accepted the change; refresh before trying again.")
            : QStringLiteral("The calendar request timed out. Downloaded events have been kept; try refreshing again.");
    return mutation
        ? QStringLiteral("The calendar service could not confirm the change. Your draft has been kept. The provider may already have accepted it; refresh before trying again.")
        : QStringLiteral("The calendar service is unavailable. Downloaded events have been kept. Check that Evolution Data Server is available, then refresh.");
}

QVariantMap localDescriptor() {
    return {{QStringLiteral("sourceId"), QString::fromLatin1(Calendar::LocalSourceUid)},
            {QStringLiteral("name"), QStringLiteral("Calendard")},
            {QStringLiteral("accountId"), QString()}, {QStringLiteral("accountName"), QStringLiteral("On this computer")},
            {QStringLiteral("color"), QStringLiteral("#4c9fa8")}, {QStringLiteral("local"), true}};
}

QVariantMap calendarRow(const QVariantMap &descriptor) {
    return {{QStringLiteral("sourceId"), descriptor.value(QStringLiteral("sourceId"))},
            {QStringLiteral("name"), descriptor.value(QStringLiteral("name"))},
            {QStringLiteral("accountId"), descriptor.value(QStringLiteral("accountId"))},
            {QStringLiteral("accountName"), descriptor.value(QStringLiteral("accountName"))},
            {QStringLiteral("color"), descriptor.value(QStringLiteral("color"))},
            {QStringLiteral("local"), descriptor.value(QStringLiteral("local")).toBool()},
            {QStringLiteral("retained"), descriptor.value(QStringLiteral("retained")).toBool()},
            {QStringLiteral("available"), false}, {QStringLiteral("readOnly"), true},
            {QStringLiteral("online"), false}, {QStringLiteral("writable"), false},
            {QStringLiteral("status"), QStringLiteral("unavailable")},
            {QStringLiteral("error"), QString()}};
}

bool mayWrite(const QVariantMap &descriptor, bool authorityAvailable, ECalClient *client) {
    if (e_client_is_readonly(E_CLIENT(client))) return false;
    if (descriptor.value(QStringLiteral("local")).toBool()) return true;
    const auto status = descriptor.value(QStringLiteral("status")).toString();
    return authorityAvailable && Calendar::backendAdmitted(client, descriptor)
        && status != QStringLiteral("unavailable") && status != QStringLiteral("source-changed")
        && status != QStringLiteral("pause-unconfirmed");
}

QString eventKey(const QString &sourceId, const QString &uid, const QString &rid = {}) {
    // Length-prefix all identity parts; a provider UID may contain punctuation.
    return QString::number(sourceId.size()) + QLatin1Char(':') + sourceId
        + QString::number(uid.size()) + QLatin1Char(':') + uid + rid;
}

QString personalMailUid(const QVariantMap &draft) {
    const auto key = draft.value(QStringLiteral("mailKey")).toString();
    const auto original = draft.value(QStringLiteral("invitationUid")).toString();
    if (!validMailKey(key) || original.size() > 512 || !original.isValidUtf16()
        || std::any_of(original.cbegin(), original.cend(), [](QChar c) { return c.category() == QChar::Other_Control; }))
        return {};
    return QStringLiteral("hs-mail-") + key;
}

using MailCalendars = std::vector<Object<ECalClient>>;

// GetObject can contact a CalDAV server on a cache miss. Search the downloaded
// objects instead, without sending an invitation UID to unrelated providers.
QString findMailEvent(ESourceRegistry *registry, const QVariantList &sources, const QSet<QString> &attached,
                      bool accountsAvailable, const QString &personalUid, const QString &originalUid,
                      const QTimeZone &zone, GCancellable *cancellable, QVariantMap *existing,
                      MailCalendars &calendars) {
    g_autoptr(GString) query = g_string_new("(or (uid?");
    e_sexp_encode_string(query, personalUid.toUtf8().constData());
    g_string_append(query, ")");
    if (!originalUid.isEmpty()) {
        g_string_append(query, "(uid?");
        e_sexp_encode_string(query, originalUid.toUtf8().constData());
        g_string_append(query, ")");
    }
    g_string_append(query, ")");
    for (const auto &entry : sources) {
        const auto source = entry.toMap();
        const auto id = source.value(QStringLiteral("sourceId")).toString();
        if (!attached.contains(id)) continue;
        const auto unavailable = QStringLiteral("Could not check %1 for this event. Refresh Calendard and try again.")
                                     .arg(source.value(QStringLiteral("name")).toString());
        auto native = owned(e_source_registry_ref_source(registry, id.toUtf8().constData()));
        if (!Calendar::sourceMatches(native.get(), source)) return unavailable;
        g_autoptr(GError) error = nullptr;
        auto client = owned(E_CAL_CLIENT(Calendar::connectCalendar(native.get(), cancellable, &error)));
        if (!client) return unavailable;
        GSList *matches = nullptr;
        if (!e_cal_client_get_object_list_sync(client.get(), query->str, &matches, cancellable, &error))
            return unavailable;
        const auto freeObjects = [](GSList *list) { g_slist_free_full(list, g_object_unref); };
        std::unique_ptr<GSList, decltype(freeObjects)> guard(matches, freeObjects);
        for (auto *item = matches; item; item = item->next) {
            auto *component = I_CAL_COMPONENT(item->data);
            const auto uid = QString::fromUtf8(i_cal_component_get_uid(component));
            // EDS backends may compare case-insensitively. Only exact matches
            // identify the original invitation or the user's personal copy.
            if (uid.isEmpty() || (uid != personalUid && uid != originalUid)) continue;
            const auto projected = Calendar::projectEvent(component, zone);
            auto event = projected.event;
            if (!projected.error.isEmpty() || event.value(QStringLiteral("recurring")).toBool()
                || i_cal_component_get_status(component) == I_CAL_STATUS_CANCELLED
                || event.value(QStringLiteral("title")).toString().size() > 1024
                || event.value(QStringLiteral("location")).toString().size() > 4096
                || event.value(QStringLiteral("notes")).toString().size() > 65536)
                return QStringLiteral("A matching event already exists. Open its calendar to review it.");
            event.insert(QStringLiteral("sourceId"), id);
            event.insert(QStringLiteral("sourceName"), source.value(QStringLiteral("name")));
            event.insert(QStringLiteral("color"), source.value(QStringLiteral("color")));
            event.insert(QStringLiteral("revision"), Calendar::seriesRevision({component}));
            event.insert(QStringLiteral("key"), eventKey(id, uid));
            if (uid != personalUid || !mayWrite(source, accountsAvailable, client.get())) {
                event.insert(QStringLiteral("editable"), false);
                event.insert(QStringLiteral("readOnlyReason"), QStringLiteral("This event is already on your calendar. Review it here without changing the original."));
            }
            if (uid == personalUid && existing->value(QStringLiteral("uid")).toString() == personalUid)
                return QStringLiteral("Multiple calendars contain this event. Open Calendard to choose the correct copy.");
            if (uid == personalUid || existing->isEmpty()) *existing = event;
        }
        calendars.push_back(std::move(client));
    }
    return {};
}

void preserveMailDuration(QVariantMap &proposal, const QVariantMap &existing) {
    if (!proposal.value(QStringLiteral("estimatedEnd")).toBool()
        || proposal.value(QStringLiteral("allDay")).toBool() || existing.value(QStringLiteral("allDay")).toBool())
        return;
    const auto duration = existing.value(QStringLiteral("start")).toDateTime()
                              .secsTo(existing.value(QStringLiteral("end")).toDateTime());
    if (duration <= 0 || duration % 60) return;
    const QTimeZone zone(proposal.value(QStringLiteral("timeZone")).toString().toUtf8());
    const auto start = QDateTime(QDate::fromString(proposal.value(QStringLiteral("startDate")).toString(), Qt::ISODate),
                                 QTime::fromString(proposal.value(QStringLiteral("startTime")).toString(), QStringLiteral("HH:mm")),
                                 zone, QDateTime::TransitionResolution::Reject);
    const auto end = start.addSecs(duration);
    if (!start.isValid() || !end.isValid() || end.date().year() > 9999
        || !QDateTime(end.date(), end.time(), zone, QDateTime::TransitionResolution::Reject).isValid()) return;
    proposal.insert(QStringLiteral("endDate"), end.date().toString(Qt::ISODate));
    proposal.insert(QStringLiteral("endTime"), end.time().toString(QStringLiteral("HH:mm")));
    proposal.insert(QStringLiteral("durationPreserved"), true);
}

int mailConflictCount(const MailCalendars &calendars, const QVariantMap &event, const QString &existingUid,
                      const QTimeZone &zone, GCancellable *cancellable) {
    const auto start = event.value(QStringLiteral("start")).toDateTime();
    const auto end = event.value(QStringLiteral("end")).toDateTime();
    // Select every local day touched by the half-open interval, then filter
    // each expanded occurrence by its actual instants, including DST changes.
    const auto first = start.date();
    const auto exclusiveEnd = end.addMSecs(-1).date().addDays(1);
    if (!start.isValid() || !end.isValid() || start >= end || !Calendar::validRange(first, exclusiveEnd))
        return -1;
    qsizetype remaining = Calendar::EventDisplayLimit;
    int conflicts = 0;
    for (const auto &client : calendars) {
        g_autoptr(GError) error = nullptr;
        const auto read = Calendar::readOccurrences(client.get(), first, exclusiveEnd, zone, remaining, cancellable,
            &error, [&](const QString &uid, const QVariantMap &other) {
                --remaining;
                if (uid == existingUid || other.value(QStringLiteral("transparent")).toBool()) return;
                const auto from = other.value(QStringLiteral("start")).toDateTime();
                const auto until = other.value(QStringLiteral("end")).toDateTime();
                if (!from.isValid() || !until.isValid() || until <= from) conflicts = -1;
                else if (conflicts >= 0 && from < end && until > start) ++conflicts;
            });
        if (read.failure != Calendar::ReadFailure::None || read.unsupported || read.limited || conflicts < 0)
            return -1;
    }
    return conflicts;
}

QVariantMap mailFields(QVariantMap draft) {
    // The editor presents the last included day. EDS stores the first excluded day.
    draft.insert(QStringLiteral("notes"), QString());
    if (draft.value(QStringLiteral("allDay")).toBool()) {
        const auto end = QDate::fromString(draft.value(QStringLiteral("endDate")).toString(), Qt::ISODate);
        draft.insert(QStringLiteral("endDate"), end.addDays(1).toString(Qt::ISODate));
    }
    return draft;
}

QString prepareMailReview(QVariantMap &draft, const QVariantMap &existing, const QString &uid,
                          const MailCalendars &calendars, const QTimeZone &zone, GCancellable *cancellable) {
    const auto action = draft.value(QStringLiteral("action")).toString();
    if (!action.isEmpty()) {
        if (action != QStringLiteral("update") && action != QStringLiteral("cancel"))
            return QStringLiteral("Unsupported event change.");
        if (existing.value(QStringLiteral("uid")).toString() != uid)
            return QStringLiteral("No matching personal copy was found. Check the original event in Calendard.");
        if (!existing.value(QStringLiteral("editable")).toBool())
            return QStringLiteral("The matching event is read-only. Check its calendar before applying changes.");
        if (staleMailChange(draft))
            return QStringLiteral("This message is outdated or its change was already applied. Check the latest email.");
        if (action == QStringLiteral("cancel")) {
            draft.insert(QStringLiteral("displayDate"), existing.value(QStringLiteral("startDate")));
            draft.insert(QStringLiteral("conflictCount"), 0);
            return {};
        }
        preserveMailDuration(draft, existing);
    }
    QString error;
    auto candidate = owned(Calendar::buildEvent(mailFields(draft), nullptr, zone, &error));
    if (!candidate) return error;
    const auto projected = Calendar::projectEvent(candidate.get(), zone);
    if (!projected.error.isEmpty()) return projected.error;
    draft.insert(QStringLiteral("displayDate"), projected.event.value(QStringLiteral("startDate")));
    draft.insert(QStringLiteral("conflictCount"), mailConflictCount(calendars, projected.event,
                 existing.value(QStringLiteral("uid")).toString(), zone, cancellable));
    return {};
}

void sortEvents(QVariantList *events) {
    std::sort(events->begin(), events->end(), [](const QVariant &a, const QVariant &b) {
        const auto first = a.toMap(); const auto second = b.toMap();
        const auto startA = first.value(QStringLiteral("start")).toDateTime();
        const auto startB = second.value(QStringLiteral("start")).toDateTime();
        return startA != startB ? startA < startB
            : first.value(QStringLiteral("key")).toString() < second.value(QStringLiteral("key")).toString();
    });
}
}

struct CalendarController::Cancellation {
    GCancellable *value = g_cancellable_new();
    std::atomic<bool> accountAuthorityValid {true};
    std::atomic<bool> mutationAllowed {true};
    ~Cancellation() { g_object_unref(value); }
};
struct CalendarController::Request {
    int operation;
    QVariantMap draft;
    QDate start;
    QDate end;
    QTimeZone zone;
    QVariantList sources;
    quint64 sourcesGeneration;
    bool accountsAvailable;
    std::function<bool()> agendaAuthority = {};
    QString agendaCreateUid = {};
    QSet<QString> attached = {};
    QVariantMap automaticMailEvent = {};
};
struct CalendarController::Result {
    int operation = Read;
    QVariantList events;
    QVariantList calendars;
    QSet<QString> readSources;
    QString error;
    QString notice;
    QString uid;
    QDate start;
    QDate end;
    quint64 sourcesGeneration = 0;
    bool connected = false;
    bool mutated = false;
    bool keepProjection = false;
    QVariantMap mailDraft;
    QVariantMap mailMatch;
    QVariantMap mailChange;
};

struct CalendarController::WorkerState {
    GMainContext *context = g_main_context_new();
    Object<ESourceRegistry> registry = owned<ESourceRegistry>(nullptr);
    WorkerState() { g_main_context_push_thread_default(context); }
    void dispatch() {
        while (g_main_context_pending(context)) g_main_context_iteration(context, false);
    }
    ~WorkerState() {
        registry.reset();
        dispatch();
        g_main_context_pop_thread_default(context);
        g_main_context_unref(context);
    }
};

CalendarController::CalendarController(QObject *parent) : QObject(parent) {
    const auto today = QDate::currentDate();
    m_start = QDate(today.year(), today.month(), 1).addDays(-7);
    m_end = m_start.addDays(49);
    m_calendars = {calendarRow(localDescriptor())};
    m_worker = new QObject;
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_deadline.setSingleShot(true);
    m_deadline.setInterval(20000);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        if (m_cancellation) g_cancellable_cancel(m_cancellation->value);
    });
    m_refresh.setInterval(30000);
    connect(&m_refresh, &QTimer::timeout, this, [this] {
        if (!m_busy && m_initialized) submit(Read);
    });
}

CalendarController::~CalendarController() {
    if (m_cancellation) g_cancellable_cancel(m_cancellation->value);
    if (m_initialized)
        QMetaObject::invokeMethod(m_worker, [this] { delete m_workerState; m_workerState = nullptr; }, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
    if (!m_initialized) delete m_worker;
}

QString CalendarController::applyLocalAgendaAction(const QVariantMap &action, const std::function<bool()> &authorized) {
    const bool automatic = action.value(QStringLiteral("action")).toString() == QStringLiteral("addMail");
    const auto proposal = action.value(QStringLiteral("event")).toMap();
    if (action.contains(QStringLiteral("action"))) {
        const auto revision = proposal.value(QStringLiteral("mailRevision"));
        if (!automatic || action.size() != 2 || !validMailEvent(proposal)
            || proposal.contains(QStringLiteral("action")) || !proposal.value(QStringLiteral("invitationUid")).toString().isEmpty()
            || proposal.value(QStringLiteral("estimatedEnd")).toBool()
            || revision.typeId() != QMetaType::QString || revision.toLongLong() <= 0)
            return QStringLiteral("Review this event in Calendard before adding it.");
    }
    const auto dayText = (automatic ? proposal.value(QStringLiteral("startDate")) : action.value(QStringLiteral("day"))).toString();
    const auto day = QDate::fromString(dayText, Qt::ISODate);
    if (!day.isValid() || day.year() < 1900 || day.toString(Qt::ISODate) != dayText)
        return QStringLiteral("Select a valid calendar day.");

    WorkerState state;
    Cancellation cancellation;
    Request request{Read, {}, day, day.addDays(1), QTimeZone::systemTimeZone(), {localDescriptor()}, 0, false, authorized, {}};
    const auto operation = action.value(QStringLiteral("operation")).toString();
    const auto denied = QStringLiteral("Calendard must be enabled and selected as your default calendar to change events here.");
    if (!authorized || !authorized()) return denied;

    if (automatic) {
        const auto key = proposal.value(QStringLiteral("mailKey")).toString();
        if (knownMailEvent(key)) return QStringLiteral("This email event has already been handled.");
        const auto local = QString::fromLatin1(Calendar::LocalSourceUid);
        request.operation = Save;
        request.attached.insert(local);
        request.draft = mailFields(proposal);
        request.draft.insert(QStringLiteral("sourceId"), local);
        QString error;
        auto component = owned(Calendar::buildEvent(request.draft, nullptr, request.zone, &error));
        if (!component) return error;
        request.automaticMailEvent = Calendar::projectEvent(component.get(), request.zone).event;
        const auto first = request.automaticMailEvent.value(QStringLiteral("start")).toDateTime();
        const auto last = request.automaticMailEvent.value(QStringLiteral("end")).toDateTime();
        const bool allDay = proposal.value(QStringLiteral("allDay")).toBool();
        if (!first.isValid() || !last.isValid() || first <= QDateTime::currentDateTimeUtc() || last <= first
            || (allDay ? first.date().daysTo(last.date()) > 31
                || proposal.value(QStringLiteral("startTime")).toString() != QStringLiteral("00:00")
                || proposal.value(QStringLiteral("endTime")).toString() != QStringLiteral("00:00")
                : first.secsTo(last) > 24 * 60 * 60))
            return QStringLiteral("Review these dates and times in Calendard.");
        request.agendaAuthority = [authorized, key, first] {
            return authorized() && first > QDateTime::currentDateTimeUtc() && !knownMailEvent(key);
        };
    } else if (operation == QStringLiteral("add")) {
        const auto id = action.value(QStringLiteral("requestId")).toString();
        const auto uuid = QUuid(id);
        if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id)
            return QStringLiteral("Open a new event draft before saving.");
        const auto allDay = action.value(QStringLiteral("allDay"));
        if (allDay.toBool() && day == QDate(9999, 12, 31))
            return QStringLiteral("An all-day event must end by December 31, 9999. Choose an earlier day or enter start and end times.");
        request.operation = Save;
        request.agendaCreateUid = QStringLiteral("hyprshelld-agenda-") + id;
        request.draft = {{"sourceId", QString::fromLatin1(Calendar::LocalSourceUid)}, {"title", action.value("title")},
            {"location", QString()}, {"notes", QString()}, {"allDay", allDay}, {"startDate", dayText},
            {"endDate", allDay.toBool() ? day.addDays(1).toString(Qt::ISODate) : dayText},
            {"startTime", action.value("startTime")}, {"endTime", action.value("endTime")},
            {"timeZone", QString::fromUtf8(request.zone.id())}};
        QString error;
        // An invalid draft should never provision a first-use source.
        auto validation = owned(Calendar::buildEvent(request.draft, nullptr, request.zone, &error));
        if (!validation) return error;
    } else if (operation == QStringLiteral("delete")) {
        const auto token = action.value(QStringLiteral("token")).toString();
        const auto scope = action.value(QStringLiteral("scope")).toString();
        if (token.size() != 64 || (scope != QStringLiteral("occurrence") && scope != QStringLiteral("series")))
            return QStringLiteral("Choose the event and confirm which occurrences to delete.");
        const auto snapshot = execute(request, &cancellation, &state);
        if (!snapshot.readSources.contains(QString::fromLatin1(Calendar::LocalSourceUid)))
            return snapshot.error.isEmpty() ? QStringLiteral("Refresh the day before deleting.") : snapshot.error;
        for (const auto &row : snapshot.events) {
            const auto event = row.toMap();
            if (Calendar::agendaDeleteToken(day, event) == token) {
                if (!event.value(QStringLiteral("recurring")).toBool() && scope != QStringLiteral("series"))
                    return QStringLiteral("Select the event again before deleting.");
                request.draft = event;
                break;
            }
        }
        if (request.draft.isEmpty()) return QStringLiteral("This event changed or is no longer editable. Refresh the day and select it again.");
        request.draft.insert(QStringLiteral("editScope"), scope);
        request.operation = Remove;
    } else return QStringLiteral("Unknown calendar action.");
    const auto result = execute(request, &cancellation, &state);
    if (!result.mutated)
        return result.error.isEmpty() ? QStringLiteral("The calendar change could not be confirmed.") : result.error;
    if (!result.mailChange.isEmpty() && !recordMailEvent(result.mailChange, request.operation == Remove))
        return QStringLiteral("The calendar changed, but the email link could not be saved. Check Calendard.");
    return {};
}

void CalendarController::initialize() {
    if (m_initialized) {
        if (!m_busy) submit(Read);
        return;
    }
    m_initialized = true;
    m_thread.start();
    QMetaObject::invokeMethod(m_worker, [this] {
        m_workerState = new WorkerState;
        auto *pump = new QTimer(m_worker);
        connect(pump, &QTimer::timeout, m_worker, [this] { if (m_workerState) m_workerState->dispatch(); });
        pump->start(50);
    }, Qt::QueuedConnection);
    m_refresh.start();
    submit(Read);
}

void CalendarController::refreshRange(QDate start, QDate exclusiveEnd) {
    if (!Calendar::validRange(start, exclusiveEnd)) {
        setError(QStringLiteral("Choose a calendar range of at most 93 days within the years 1900 through 9999."));
        return;
    }
    m_start = start;
    m_end = exclusiveEnd;
    if (!m_initialized) return;
    if (m_busy) { m_refreshPending = true; return; }
    submit(Read);
}

bool CalendarController::writableSource(const QString &sourceId) const {
    return std::any_of(m_calendars.cbegin(), m_calendars.cend(), [&](const QVariant &entry) {
        const auto row = entry.toMap();
        return row.value(QStringLiteral("sourceId")).toString() == sourceId && row.value(QStringLiteral("writable")).toBool();
    });
}

void CalendarController::reviewMailEvent(const QVariantMap &draft) {
    if (!m_initialized || !m_ready || m_busy || !m_mutationsAllowed) {
        setError(QStringLiteral("Calendard is unavailable or busy. Reopen the event from Emaild."));
        emit mailEventReviewed({}, {});
        return;
    }
    submit(ReviewMail, draft);
}

void CalendarController::viewOriginalEmail(const QString &uid) {
    if (!m_ready || !m_mutationsAllowed || !uid.startsWith(QStringLiteral("hs-mail-")) || !validMailKey(uid.mid(8)))
        return;
    if (!savedMailEvent(uid.mid(8))) {
        setError(QStringLiteral("The original message link is unavailable on this computer."));
        return;
    }
    emit originalEmailRequested(uid.mid(8));
}

void CalendarController::saveEvent(const QVariantMap &draft) {
    if (!m_mutationsAllowed) {
        setError(QStringLiteral("Calendard is disabled or its application settings are unavailable. Your draft has been kept."));
        return;
    }
    const auto sourceId = draft.value(QStringLiteral("sourceId"), QString::fromLatin1(Calendar::LocalSourceUid)).toString();
    if (!m_initialized || m_busy || !writableSource(sourceId)) {
        setError(QStringLiteral("This calendar is unavailable or read-only. Your draft has been kept; refresh before saving."));
        return;
    }
    auto candidate = draft;
    candidate.insert(QStringLiteral("sourceId"), sourceId);
    submit(Save, candidate);
}

void CalendarController::deleteEvent(const QString &uid, const QString &expectedRevision) {
    deleteEvent(QString::fromLatin1(Calendar::LocalSourceUid), uid, expectedRevision);
}

void CalendarController::deleteEvent(const QString &sourceId, const QString &uid, const QString &expectedRevision) {
    deleteEvent({{QStringLiteral("sourceId"), sourceId}, {QStringLiteral("uid"), uid},
                 {QStringLiteral("revision"), expectedRevision}, {QStringLiteral("editScope"), QStringLiteral("series")}});
}

void CalendarController::deleteEvent(const QVariantMap &event) {
    if (!m_mutationsAllowed) {
        setError(QStringLiteral("Calendard is disabled or its application settings are unavailable. The event has not been deleted."));
        return;
    }
    const auto sourceId = event.value(QStringLiteral("sourceId"), QString::fromLatin1(Calendar::LocalSourceUid)).toString();
    const auto uid = event.value(QStringLiteral("uid")).toString();
    const auto expectedRevision = event.value(QStringLiteral("revision")).toString();
    if (!m_initialized || m_busy || !writableSource(sourceId)) {
        setError(QStringLiteral("This calendar is unavailable or read-only. Refresh before deleting."));
        return;
    }
    if (uid.isEmpty() || uid.size() > 1024 || uid.contains(QChar::Null) || expectedRevision.size() != 64) {
        setError(QStringLiteral("Refresh and select the event again before deleting."));
        return;
    }
    auto draft = event;
    draft[QStringLiteral("sourceId")] = sourceId;
    submit(Remove, draft);
}

QStringList CalendarController::timeZones() const {
    QStringList result;
    for (const auto &id : QTimeZone::availableTimeZoneIds()) {
        // Qt also lists synthetic UTC+HH:MM IDs which have no matching
        // libical time zone definition and cannot be authored as TZID values.
        if (id == "UTC" || i_cal_timezone_get_builtin_timezone(id.constData())
            || i_cal_timezone_get_builtin_timezone_from_tzid(id.constData()))
            result.append(QString::fromUtf8(id));
    }
    if (!result.contains(QStringLiteral("UTC"))) result.prepend(QStringLiteral("UTC"));
    return result;
}

QString CalendarController::systemTimeZone() const { return QString::fromUtf8(QTimeZone::systemTimeZoneId()); }

QVariantMap CalendarController::draftForTimes(const QVariantMap &event, QDateTime start, QDateTime end) const {
    if (!start.isValid() || !end.isValid() || start >= end || !event.value(QStringLiteral("editable")).toBool()
        || event.value(QStringLiteral("allDay")).toBool()) return {};
    const auto key = event.value(QStringLiteral("key")).toString();
    const auto found = std::find_if(m_events.cbegin(), m_events.cend(), [&](const QVariant &value) {
        const auto current = value.toMap();
        return current.value(QStringLiteral("key")) == key && current.value(QStringLiteral("revision")) == event.value(QStringLiteral("revision"));
    });
    if (key.isEmpty() || found == m_events.cend() || !writableSource(event.value(QStringLiteral("sourceId")).toString())) return {};
    const auto id = event.value(QStringLiteral("timeZone")).toString();
    const auto zone = id == QStringLiteral("floating") ? QTimeZone::systemTimeZone() : QTimeZone(id.toUtf8());
    if (!zone.isValid()) return {};
    start = start.toTimeZone(zone); end = end.toTimeZone(zone);
    auto draft = event;
    draft[QStringLiteral("eventStartDate")] = start.date().toString(Qt::ISODate);
    draft[QStringLiteral("eventEndDate")] = end.date().toString(Qt::ISODate);
    draft[QStringLiteral("eventStartTime")] = start.time().toString(QStringLiteral("HH:mm"));
    draft[QStringLiteral("eventEndTime")] = end.time().toString(QStringLiteral("HH:mm"));
    draft[QStringLiteral("exactStart")] = start;
    draft[QStringLiteral("exactEnd")] = end;
    return draft;
}

void CalendarController::setAccountSources(const QVariantList &sources) {
    if (!Calendar::validAccountSources(sources)) {
        setAccountSourcesAvailable(false);
        setError(QStringLiteral("The account calendar list could not be verified. Downloaded events have been kept."));
        return;
    }
    if (m_accountSources == sources) return;
    m_accountSources = sources;
    ++m_sourcesGeneration;
    invalidateAccountRows();
    if (m_initialized) { if (m_busy) m_refreshPending = true; else submit(Read); }
}

void CalendarController::setAccountSourcesAvailable(bool available) {
    if (m_accountSourcesAvailable == available) return;
    m_accountSourcesAvailable = available;
    ++m_sourcesGeneration;
    invalidateAccountRows();
    if (m_initialized) { if (m_busy) m_refreshPending = true; else submit(Read); }
}

void CalendarController::invalidateAccountRows() {
    if (m_cancellation) m_cancellation->accountAuthorityValid = false;
    QVariantList rows;
    for (const auto &entry : m_calendars) {
        if (entry.toMap().value(QStringLiteral("local")).toBool()) { rows.append(entry); break; }
    }
    for (const auto &descriptor : m_accountSources) rows.append(calendarRow(descriptor.toMap()));
    m_calendars = rows;
    emit calendarsChanged();
}

void CalendarController::setMutationsAllowed(bool allowed) {
    m_mutationsAllowed = allowed;
    // Re-enabling the application must not revive a revoked request.
    if (!allowed && m_cancellation) m_cancellation->mutationAllowed = false;
}
void CalendarController::clearError() { m_mutationError = false; setError({}); }
void CalendarController::setError(const QString &message) {
    if (m_error == message) return;
    m_error = message;
    emit errorMessageChanged();
}
void CalendarController::setNotice(const QString &message) {
    if (m_notice == message) return;
    m_notice = message;
    emit noticeChanged();
}

void CalendarController::submit(int operation, const QVariantMap &draft) {
    if (m_busy) { if (operation == Read) m_refreshPending = true; return; }
    if (operation == Read) m_refreshPending = false;
    m_cancellation = std::make_shared<Cancellation>();
    m_busy = true;
    emit busyChanged();
    if (operation != Read) { clearError(); setNotice({}); }
    m_deadline.start();
    QVariantList sources {localDescriptor()};
    sources.append(m_accountSources);
    Request request {operation, draft, m_start, m_end, QTimeZone::systemTimeZone(),
                     sources, m_sourcesGeneration, m_accountSourcesAvailable};
    if (operation == ReviewMail || (operation == Save && draft.contains(QStringLiteral("mailKey")))) {
        for (const auto &entry : m_calendars) {
            const auto row = entry.toMap();
            if (row.value(QStringLiteral("available")).toBool())
                request.attached.insert(row.value(QStringLiteral("sourceId")).toString());
        }
    }
    const auto cancellation = m_cancellation;
    QMetaObject::invokeMethod(m_worker, [this, request, cancellation] {
        const auto result = execute(request, cancellation.get(), m_workerState);
        QMetaObject::invokeMethod(this, [this, result] { complete(result); }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

void CalendarController::complete(const Result &result) {
    m_deadline.stop();
    const bool reviewCurrent = m_mutationsAllowed && m_cancellation->mutationAllowed.load()
        && result.sourcesGeneration == m_sourcesGeneration;
    m_cancellation.reset();
    // Publish one settled result while busy. In particular, an idle handler
    // must never submit a new mutation against rows from the previous request.
    if (result.operation != Read) m_mutationError = !result.mutated && result.operation != ReviewMail;
    auto message = (!m_mutationError || !result.error.isEmpty()) ? result.error : m_error;
    if (result.operation == ReviewMail && !reviewCurrent)
        message = QStringLiteral("Calendars changed while checking this event. Refresh and reopen it from Emaild.");
    const bool noticeChangedValue = !result.notice.isEmpty() && m_notice != result.notice;
    if (noticeChangedValue) m_notice = result.notice;
    bool readyChangedValue = false;
    bool calendarsChangedValue = false;
    bool eventsChangedValue = false;
    if (!result.keepProjection && result.sourcesGeneration == m_sourcesGeneration) {
        readyChangedValue = m_ready != result.connected;
        m_ready = result.connected;
        m_calendars = result.calendars;
        calendarsChangedValue = true;
        if (result.start == m_start && result.end == m_end) {
            QSet<QString> retained;
            for (const auto &row : m_calendars) retained.insert(row.toMap().value(QStringLiteral("sourceId")).toString());
            bool limited = false;
            auto events = Calendar::mergeEventProjection(result.events, m_events, retained, result.readSources, &limited);
            if (limited) {
                if (!message.isEmpty()) message += QLatin1Char(' ');
                message += QStringLiteral("The calendar view reached its 10,000-event display limit. Some retained events are hidden; their saved data has not been changed. Choose a shorter date range.");
            }
            sortEvents(&events);
            m_events = events;
            eventsChangedValue = true;
        }
    }
    const bool errorChangedValue = m_error != message;
    m_error = message;
    // No result fields are changed after observers can reenter. An observer
    // may revoke account authority or choose a range without an old completion
    // overwriting that newer state during a later property notification.
    if (readyChangedValue) emit readyChanged();
    if (calendarsChangedValue) emit calendarsChanged();
    if (eventsChangedValue) emit eventsChanged();
    if (errorChangedValue) emit errorMessageChanged();
    if (noticeChangedValue) emit noticeChanged();
    if (result.operation == ReviewMail) {
        if (message.isEmpty() && reviewCurrent) emit mailEventReviewed(result.mailDraft, result.mailMatch);
        else emit mailEventReviewed({}, {});
    }
    if (result.mutated) {
        if (!result.mailChange.isEmpty()) emit mailChangeCommitted(result.mailChange, result.operation == Remove);
        if (result.operation == Save) emit eventSaved(result.uid);
        else emit eventDeleted(result.uid);
    }
    m_busy = false;
    emit busyChanged();
    // A result observer may have selected a new range or begun a mutation.
    // Reconcile pending reads on the next turn, after all observers settle.
    QMetaObject::invokeMethod(this, [this] {
        if (m_refreshPending && !m_busy) { m_refreshPending = false; submit(Read); }
    }, Qt::QueuedConnection);
}

CalendarController::Result CalendarController::execute(const Request &request, Cancellation *cancellation, WorkerState *state) {
    state->dispatch();
    Result result;
    result.operation = request.operation;
    result.start = request.start;
    result.end = request.end;
    result.sourcesGeneration = request.sourcesGeneration;
    const bool review = request.operation == ReviewMail;
    const bool automaticMail = !request.automaticMailEvent.isEmpty();
    result.keepProjection = review;
    GError *error = nullptr;
    if (!state->registry) state->registry = owned(e_source_registry_new_sync(cancellation->value, &error));
    if (!state->registry) {
        result.error = operationError(error, request.operation != Read && !review);
        g_clear_error(&error);
        for (const auto &descriptor : request.sources) result.calendars.append(calendarRow(descriptor.toMap()));
        return result;
    }
    const bool change = request.draft.contains(QStringLiteral("mailChange"));
    if (change) {
        const auto proposal = request.draft.value(QStringLiteral("mailChange")).toMap();
        const auto uid = personalMailUid(proposal);
        const auto expected = request.operation == Save ? QStringLiteral("update") : QStringLiteral("cancel");
        if (review || request.draft.contains(QStringLiteral("mailKey")) || uid.isEmpty()
            || uid != request.draft.value(QStringLiteral("uid")).toString()
            || proposal.value(QStringLiteral("action")).toString() != expected) {
            result.keepProjection = true;
            result.error = QStringLiteral("The requested change does not match this event. Reopen it from Emaild.");
            return result;
        }
        result.mailChange = proposal;
    }
    QString mailUid;
    if (review || (request.operation == Save && request.draft.contains(QStringLiteral("mailKey")))) {
        result.keepProjection = true;
        mailUid = personalMailUid(request.draft);
        if (mailUid.isEmpty() || !request.draft.value(QStringLiteral("uid")).toString().isEmpty()) {
            result.error = QStringLiteral("This event could not be identified. Reopen it from Emaild.");
            return result;
        }
        if (automaticMail) {
            // An absent source might have been deliberately removed. Never
            // provision it or open a hidden or redirected calendar for mail.
            auto local = owned(e_source_registry_ref_source(state->registry.get(), Calendar::LocalSourceUid));
            if (!Calendar::isSelectedLocalCalendar(state->registry.get(), local.get())) {
                result.error = QStringLiteral("Select your local calendar in Calendard before adding events automatically.");
                return result;
            }
        }
        MailCalendars calendars;
        result.error = findMailEvent(state->registry.get(), request.sources, request.attached, request.accountsAvailable,
                                     mailUid, request.draft.value(QStringLiteral("invitationUid")).toString(),
                                     request.zone, cancellation->value, &result.mailMatch, calendars);
        if (review && result.error.isEmpty()) {
            result.mailDraft = request.draft;
            result.error = prepareMailReview(result.mailDraft, result.mailMatch, mailUid, calendars,
                                             request.zone, cancellation->value);
        }
        if (result.error.isEmpty() && (request.attached.isEmpty() || !cancellation->accountAuthorityValid.load()
            || g_cancellable_is_cancelled(cancellation->value)))
            result.error = QStringLiteral("Could not check all calendars. Refresh Calendard before trying again.");
        if (review || !result.error.isEmpty()) return result;
        if (!result.mailMatch.isEmpty()) {
            result.error = QStringLiteral("This event is already on your calendar. Reopen it from Emaild to view it.");
            return result;
        }
        if (!request.draft.value(QStringLiteral("action")).toString().isEmpty()) {
            result.error = QStringLiteral("Changes require a matching saved event. Reopen the message in Emaild.");
            return result;
        }
        if (automaticMail && (calendars.size() != 1
            || mailConflictCount(calendars, request.automaticMailEvent, {}, request.zone, cancellation->value) != 0)) {
            result.error = QStringLiteral("Calendard could not confirm that this time is free. Review the event first.");
            return result;
        }
        for (const auto &key : {QStringLiteral("mailKey"), QStringLiteral("sequence"), QStringLiteral("mailRevision")}) {
            if (request.draft.contains(key)) result.mailChange.insert(key, request.draft.value(key));
        }
        result.keepProjection = false;
    }
    // Mutate the explicitly selected source first. A successful mutation is not
    // undone by a later range-query failure or another calendar being unavailable.
    auto sources = request.sources;
    if (request.operation != Read) {
        const auto target = request.draft.value(QStringLiteral("sourceId")).toString();
        const auto selected = std::find_if(sources.begin(), sources.end(), [&](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("sourceId")).toString() == target;
        });
        if (selected == sources.end()) {
            result.error = QStringLiteral("The selected calendar is no longer available. Your draft has been kept.");
            for (const auto &descriptor : sources) result.calendars.append(calendarRow(descriptor.toMap()));
            return result;
        }
        std::rotate(sources.begin(), selected, selected + 1);
    }
    for (const auto &entry : sources) {
        const auto descriptor = entry.toMap();
        const auto sourceId = descriptor.value(QStringLiteral("sourceId")).toString();
        const auto local = descriptor.value(QStringLiteral("local")).toBool();
        const auto mutation = request.operation != Read && sourceId == request.draft.value(QStringLiteral("sourceId")).toString();
        auto row = calendarRow(descriptor);
        const auto fail = [&](const QString &message) {
            row.insert(QStringLiteral("error"), message);
            if (mutation || (local && result.error.isEmpty())) result.error = message;
            result.calendars.append(row);
            g_clear_error(&error);
        };
        state->dispatch();
        auto source = owned(e_source_registry_ref_source(state->registry.get(), sourceId.toUtf8().constData()));
        if (automaticMail && !source) {
            fail(QStringLiteral("Your local calendar is no longer available.")); continue;
        }
        if (!source && local && request.agendaAuthority && request.operation == Save) {
            if (!request.agendaAuthority()) {
                fail(QStringLiteral("The default calendar changed. Refresh before adding the event.")); continue;
            }
            state->dispatch();
            source = owned(e_source_registry_ref_source(state->registry.get(), Calendar::LocalSourceUid));
            if (!source && !Calendar::canCreateLocalCalendar(state->registry.get())) {
                fail(QStringLiteral("The local calendar is unavailable. Refresh before adding the event.")); continue;
            }
        }
        const bool creatingLocal = !source && local && (!request.agendaAuthority || request.operation == Save);
        if (creatingLocal) {
            source = owned(e_source_new_with_uid(Calendar::LocalSourceUid, state->context, &error));
            if (!source) { fail(operationError(error, mutation)); continue; }
            e_source_set_parent(source.get(), "local-stub");
            e_source_set_display_name(source.get(), "Calendard");
            e_source_set_enabled(source.get(), true);
            auto *calendar = E_SOURCE_BACKEND(e_source_get_extension(source.get(), E_SOURCE_EXTENSION_CALENDAR));
            e_source_backend_set_backend_name(calendar, "local");
            e_source_selectable_set_color(E_SOURCE_SELECTABLE(calendar), "#4c9fa8");
            e_source_alarms_set_include_me(E_SOURCE_ALARMS(e_source_get_extension(source.get(), E_SOURCE_EXTENSION_ALARMS)), false);
            if (!e_source_registry_commit_source_sync(state->registry.get(), source.get(), cancellation->value, &error)) {
                fail(operationError(error, mutation)); continue;
            }
            state->dispatch();
            source = owned(e_source_registry_ref_source(state->registry.get(), Calendar::LocalSourceUid));
        }
        if (!source) { fail(QStringLiteral("This calendar is unavailable. Its downloaded events have been kept.")); continue; }
        if (request.agendaAuthority && !Calendar::isSelectedLocalCalendar(state->registry.get(), source.get())) {
            fail(QStringLiteral("The local calendar is hidden, disabled or unavailable. Refresh before changing events."));
            continue;
        }
        if (!Calendar::sourceMatches(source.get(), descriptor)) {
            row.insert(QStringLiteral("status"), QStringLiteral("source-changed"));
            fail(QStringLiteral("This calendar no longer matches its saved source or the managed backend is unavailable. It was not changed."));
            continue;
        }
        if (!local) row.insert(QStringLiteral("color"), Calendar::sourceColor(source.get(), descriptor));
        auto client = owned(E_CAL_CLIENT(Calendar::connectCalendar(source.get(), cancellation->value, &error)));
        // The EDS calendar factory can receive a new source just after the
        // registry confirms it. Retry only this initial open, never a write.
        if (!client && creatingLocal && g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND)
            && !g_cancellable_is_cancelled(cancellation->value)) {
            g_clear_error(&error);
            client = owned(E_CAL_CLIENT(Calendar::connectCalendar(source.get(), cancellation->value, &error)));
        }
        if (!client) { fail(operationError(error, mutation)); continue; }
        state->dispatch();
        const bool admitted = Calendar::backendAdmitted(client.get(), descriptor);
        const auto accountStatus = descriptor.value(QStringLiteral("status")).toString();
        row.insert(QStringLiteral("available"), true);
        row.insert(QStringLiteral("readOnly"), static_cast<bool>(e_client_is_readonly(E_CLIENT(client.get()))));
        row.insert(QStringLiteral("writable"), admitted && mayWrite(descriptor, request.accountsAvailable, client.get()));
        const bool online = !local && request.accountsAvailable && admitted
            && accountStatus == QStringLiteral("online") && e_client_is_online(E_CLIENT(client.get()));
        row.insert(QStringLiteral("online"), online);
        row.insert(QStringLiteral("status"), local ? QStringLiteral("local")
            : !admitted || !request.accountsAvailable ? QStringLiteral("unavailable")
            : accountStatus == QStringLiteral("online") ? (online ? QStringLiteral("online") : QStringLiteral("offline")) : accountStatus);
        row.insert(QStringLiteral("error"), !local && !admitted
            ? QStringLiteral("The calendar service has not confirmed the current sharing policy. Editing is unavailable; downloaded data is retained.")
            : !local && !request.accountsAvailable ? QStringLiteral("Online Accounts is unavailable. Downloaded calendars remain visible; editing is paused.")
            : descriptor.value(QStringLiteral("error")).toString());
        result.connected = true;
        if (mutation) {
            const auto deny = [&] {
                return !cancellation->mutationAllowed.load()
                    || !Calendar::sourceMatches(source.get(), descriptor) || !Calendar::backendAdmitted(client.get(), descriptor)
                    || !mayWrite(descriptor, request.accountsAvailable, client.get())
                    || ((!local || !mailUid.isEmpty() || change) && !cancellation->accountAuthorityValid.load());
            };
            if (deny()) {
                row.insert(QStringLiteral("writable"), false);
                fail(QStringLiteral("This calendar is unavailable or read-only. Your draft has been kept; refresh before saving."));
                continue;
            }
            const auto uid = request.draft.value(QStringLiteral("uid")).toString();
            if (uid.size() > 1024 || uid.contains(QChar::Null)) { fail(QStringLiteral("The event identifier is invalid.")); continue; }
            const auto rid = request.draft.value(QStringLiteral("recurrenceId")).toString();
            const auto scope = request.draft.value(QStringLiteral("editScope"), QStringLiteral("series")).toString();
            if (rid.size() > 64 || rid.contains(QChar::Null)
                || (scope != QStringLiteral("series") && scope != QStringLiteral("occurrence"))) {
                fail(QStringLiteral("Choose this occurrence or the complete series before saving.")); continue;
            }
            const auto suppliedKey = request.draft.value(QStringLiteral("key")).toString();
            if (!suppliedKey.isEmpty() && suppliedKey != eventKey(sourceId, uid, rid)) {
                fail(QStringLiteral("The event's calendar cannot be changed. Your draft has been kept.")); continue;
            }
            auto original = owned<ICalComponent>(nullptr);
            GSList *seriesObjects = nullptr;
            const auto freeSeries = [](GSList *list) { g_slist_free_full(list, g_object_unref); };
            std::unique_ptr<GSList, decltype(freeSeries)> seriesGuard(nullptr, freeSeries);
            QList<ICalComponent *> series;
            ICalComponent *master = nullptr;
            bool recurring = false;
            if (!uid.isEmpty()) {
                if (!e_cal_client_get_objects_for_uid_sync(client.get(), uid.toUtf8().constData(), &seriesObjects, cancellation->value, &error)) {
                    fail(operationError(error, true)); continue;
                }
                seriesGuard.reset(seriesObjects);
                ICalComponent *detached = nullptr;
                for (auto *item = seriesObjects; item; item = item->next) {
                    auto *component = e_cal_component_get_icalcomponent(E_CAL_COMPONENT(item->data));
                    series.append(component);
                    const auto componentRid = Calendar::recurrenceId(component);
                    if (componentRid.isEmpty()) master = component;
                    else if (componentRid == rid) detached = component;
                    recurring = recurring || !componentRid.isEmpty() || e_cal_util_component_has_recurrences(component);
                }
                if (Calendar::seriesRevision(series) != request.draft.value(QStringLiteral("revision")).toString()) {
                    fail(QStringLiteral("This event changed. Reload it before saving or deleting.")); continue;
                }
                if (!master || (recurring && scope == QStringLiteral("occurrence") && rid.isEmpty())) {
                    fail(QStringLiteral("The original recurring series is unavailable. Refresh before editing.")); continue;
                }
                if (change && (recurring || i_cal_component_get_status(master) == I_CAL_STATUS_CANCELLED
                    || staleMailChange(result.mailChange))) {
                    fail(QStringLiteral("This change is out of date or no longer applies. Review the latest message and calendar.")); continue;
                }
                if (recurring && !Calendar::projectEvent(master, request.zone).event.value(QStringLiteral("editable")).toBool()) {
                    fail(QStringLiteral("This recurrence pattern or invitation is read-only. Its saved data is unchanged.")); continue;
                }
                if (recurring && scope == QStringLiteral("occurrence")) {
                    QString validationError;
                    original = owned(detached ? i_cal_component_clone(detached)
                        : Calendar::occurrenceComponent(master, rid, client.get(), &validationError, cancellation->value));
                    if (!original) { fail(validationError); continue; }
                    if (request.operation == Save && request.draft.value(QStringLiteral("recurrence")).toMap()
                        != Calendar::recurrenceSettings(master, request.zone)) {
                        fail(QStringLiteral("A repeat pattern can only be changed for the series, not one occurrence.")); continue;
                    }
                } else original = owned(i_cal_component_clone(master));
            }
            state->dispatch();
            if (deny()) {
                row.insert(QStringLiteral("writable"), false);
                row.insert(QStringLiteral("online"), false);
                fail(QStringLiteral("The calendar changed while saving. Your draft has been kept; refresh before trying again."));
                continue;
            }
            const auto agendaWriteAllowed = [&] {
                if (!request.agendaAuthority) return true;
                // The user can change the default or hide this source while we are
                // reading the series. Use the current registry object for the write.
                if (!request.agendaAuthority()) return false;
                state->dispatch();
                auto current = owned(e_source_registry_ref_source(state->registry.get(), Calendar::LocalSourceUid));
                return current.get() == source.get() && Calendar::isSelectedLocalCalendar(state->registry.get(), current.get())
                    && !e_client_is_readonly(E_CLIENT(client.get()));
            };
            if (request.operation == Remove) {
                const auto projected = Calendar::projectEvent(original.get(), request.zone);
                if (!projected.error.isEmpty() || !projected.event.value(QStringLiteral("editable")).toBool()) {
                    fail(QStringLiteral("This event cannot be deleted in this version.")); continue;
                }
                if (deny() || !agendaWriteAllowed()) {
                    fail(QStringLiteral("The local calendar or default application changed. Refresh before deleting.")); continue;
                }
                if (request.agendaAuthority) {
                    // Checking the current application preference can require several
                    // bus round trips. Re-read the complete series after that check.
                    GSList *latest = nullptr;
                    if (!e_cal_client_get_objects_for_uid_sync(client.get(), uid.toUtf8().constData(), &latest, cancellation->value, &error)) {
                        fail(operationError(error, true)); continue;
                    }
                    std::unique_ptr<GSList, decltype(freeSeries)> latestGuard(latest, freeSeries);
                    QList<ICalComponent *> components;
                    for (auto *item = latest; item; item = item->next)
                        components.append(e_cal_component_get_icalcomponent(E_CAL_COMPONENT(item->data)));
                    if (Calendar::seriesRevision(components) != request.draft.value(QStringLiteral("revision")).toString()) {
                        fail(QStringLiteral("This event changed. Refresh the day and confirm deletion again.")); continue;
                    }
                }
                const auto occurrence = recurring && scope == QStringLiteral("occurrence");
                if (!e_cal_client_remove_object_sync(client.get(), uid.toUtf8().constData(), occurrence ? rid.toUtf8().constData() : nullptr,
                                                      occurrence ? E_CAL_OBJ_MOD_THIS : E_CAL_OBJ_MOD_ALL,
                                                      WriteFlags, cancellation->value, &error)) { fail(operationError(error, true)); continue; }
                result.uid = uid;
                if (!change && !occurrence && uid.startsWith(QStringLiteral("hs-mail-"))) {
                    const QVariantMap link{{QStringLiteral("mailKey"), uid.mid(8)}};
                    if (personalMailUid(link) == uid) result.mailChange = link;
                }
            } else {
                QString validationError;
                auto draft = request.draft;
                if (original) draft[QStringLiteral("revision")] = Calendar::eventRevision(original.get());
                auto component = owned(Calendar::buildEvent(draft, original.get(), request.zone, &validationError));
                if (!component) { fail(validationError); continue; }
                if (recurring && scope == QStringLiteral("series")
                    && (series.size() > 1 || i_cal_component_count_properties(master, I_CAL_EXDATE_PROPERTY))) {
                    // Existing exceptions bind to the original schedule. A series
                    // metadata edit preserves them; rescheduling must not orphan them.
                    bool scheduleChanged = false;
                    for (const auto kind : {I_CAL_DTSTART_PROPERTY, I_CAL_DTEND_PROPERTY, I_CAL_RRULE_PROPERTY}) {
                        const auto serialized = [&](ICalComponent *value) {
                            auto property = owned(i_cal_component_get_first_property(value, kind));
                            gchar *text = property ? i_cal_property_as_ical_string(property.get()) : nullptr;
                            const QByteArray bytes(text ? text : ""); g_free(text); return bytes;
                        };
                        scheduleChanged = scheduleChanged || serialized(original.get()) != serialized(component.get());
                    }
                    if (scheduleChanged) { fail(QStringLiteral("This series has exceptions. Edit an individual occurrence or keep the original dates, time zone and repeat pattern.")); continue; }
                }
                const auto tzid = draft.value(QStringLiteral("timeZone")).toString();
                if (!draft.value(QStringLiteral("allDay")).toBool() && !tzid.isEmpty()
                    && tzid != QStringLiteral("UTC") && tzid != QStringLiteral("floating")) {
                    if (automaticMail && !agendaWriteAllowed()) {
                        fail(QStringLiteral("Calendar access changed. Review the event before adding it.")); continue;
                    }
                    auto *timezone = i_cal_timezone_get_builtin_timezone(tzid.toUtf8().constData());
                    if (!timezone || !e_cal_client_add_timezone_sync(client.get(), timezone, cancellation->value, &error)) {
                        fail(QStringLiteral("The calendar could not retain the event's time-zone definition. Your draft has been kept.")); continue;
                    }
                }
                state->dispatch();
                if (deny() || g_cancellable_is_cancelled(cancellation->value) || !agendaWriteAllowed()) {
                    row.insert(QStringLiteral("writable"), false);
                    fail(QStringLiteral("The calendar changed while preparing the event. Your draft has been kept; refresh before trying again.")); continue;
                }
                if (original) {
                    if (!e_cal_client_modify_object_sync(client.get(), component.get(), recurring && scope == QStringLiteral("occurrence")
                                                         ? E_CAL_OBJ_MOD_THIS : E_CAL_OBJ_MOD_ALL, WriteFlags,
                                                         cancellation->value, &error)) { fail(operationError(error, true)); continue; }
                    result.uid = uid;
                } else {
                    const auto createUid = mailUid.isEmpty() ? request.agendaCreateUid : mailUid;
                    if (!createUid.isEmpty())
                        i_cal_component_set_uid(component.get(), createUid.toUtf8().constData());
                    gchar *createdUid = nullptr;
                    if (!e_cal_client_create_object_sync(client.get(), component.get(), WriteFlags, &createdUid,
                                                         cancellation->value, &error)) {
                        if (!mailUid.isEmpty() && g_error_matches(error, E_CAL_CLIENT_ERROR, E_CAL_CLIENT_ERROR_OBJECT_ID_ALREADY_EXISTS)) {
                            fail(QStringLiteral("This event was already added. Reopen it from Emaild to view it."));
                            continue;
                        }
                        if (request.agendaCreateUid.isEmpty()
                            || !g_error_matches(error, E_CAL_CLIENT_ERROR, E_CAL_CLIENT_ERROR_OBJECT_ID_ALREADY_EXISTS)) {
                            fail(operationError(error, true)); continue;
                        }
                        // A timeout may have hidden a successful earlier create. The
                        // same draft reuses its UID; a changed event is never overwritten.
                        g_clear_error(&error);
                        g_autoptr(ICalComponent) saved = nullptr;
                        if (!e_cal_client_get_object_sync(client.get(), request.agendaCreateUid.toUtf8().constData(), nullptr,
                                                          &saved, cancellation->value, &error)) {
                            fail(operationError(error, true)); continue;
                        }
                        const auto prior = Calendar::projectEvent(saved, request.zone).event;
                        const auto intended = Calendar::projectEvent(component.get(), request.zone).event;
                        bool same = !prior.isEmpty() && !intended.isEmpty();
                        for (const auto *key : {"title", "allDay", "start", "end"})
                            same = same && prior.value(QLatin1String(key)) == intended.value(QLatin1String(key));
                        if (!same) {
                            fail(QStringLiteral("This draft was already saved with different details. Refresh the day before continuing.")); continue;
                        }
                    }
                    result.uid = createdUid ? QString::fromUtf8(createdUid) : createUid;
                    g_free(createdUid);
                }
            }
            result.mutated = true;
            if (request.agendaAuthority) return result; // Bard refreshes its own range after success.
            if (!local) result.notice = QStringLiteral("The calendar service accepted the change. Upload to the provider is not confirmed; offline changes remain cached until sharing resumes.");
        }
        QVariantList sourceEvents;
        const auto read = Calendar::readOccurrences(client.get(), request.start, request.end, request.zone,
            Calendar::EventDisplayLimit - result.events.size(), cancellation->value, &error,
            [&](const QString &uid, QVariantMap event) {
                const auto qualify = [&](QVariantMap *candidate) {
                    candidate->insert(QStringLiteral("sourceId"), sourceId);
                    candidate->insert(QStringLiteral("sourceName"), descriptor.value(QStringLiteral("name")));
                    candidate->insert(QStringLiteral("color"), row.value(QStringLiteral("color")));
                    candidate->insert(QStringLiteral("key"), eventKey(sourceId, uid, candidate->value(QStringLiteral("recurrenceId")).toString()));
                    candidate->insert(QStringLiteral("stale"), false);
                    if (!row.value(QStringLiteral("writable")).toBool()) {
                        candidate->insert(QStringLiteral("editable"), false);
                        candidate->insert(QStringLiteral("readOnlyReason"), QStringLiteral("This calendar is currently read-only or unavailable for editing."));
                    }
                };
                qualify(&event);
                if (event.contains(QStringLiteral("seriesDraft"))) {
                    auto master = event.value(QStringLiteral("seriesDraft")).toMap();
                    qualify(&master);
                    event[QStringLiteral("seriesDraft")] = master;
                }
                sourceEvents.append(event);
            });
        if (read.failure != Calendar::ReadFailure::None) {
            row.insert(QStringLiteral("writable"), false);
            if (read.failure == Calendar::ReadFailure::Query) {
                row.insert(QStringLiteral("available"), false);
                row.insert(QStringLiteral("online"), false);
                row.insert(QStringLiteral("status"), QStringLiteral("unavailable"));
            }
            fail(operationError(error, false)); continue;
        }
        result.events.append(sourceEvents);
        result.readSources.insert(sourceId);
        QString warning;
        if (read.limited) warning = QStringLiteral("The calendar view reached its 10,000-occurrence display limit. Choose a shorter range; saved data is unchanged.");
        if (read.unsupported) {
            if (!warning.isEmpty()) warning += QLatin1Char(' ');
            warning += QStringLiteral("%1 event(s) exceeded the supported display limits or could not be read. Their saved data has not been changed.").arg(read.unsupported);
        }
        if (!warning.isEmpty()) {
            row.insert(QStringLiteral("error"), warning);
            if (result.error.isEmpty()) result.error = warning;
        }
        result.calendars.append(row);
    }
    // Stable account ordering does not depend on which source was edited.
    std::sort(result.calendars.begin(), result.calendars.end(), [&](const QVariant &first, const QVariant &second) {
        const auto index = [&](const QVariant &row) {
            const auto id = row.toMap().value(QStringLiteral("sourceId"));
            for (qsizetype i = 0; i < request.sources.size(); ++i)
                if (request.sources.at(i).toMap().value(QStringLiteral("sourceId")) == id) return i;
            return request.sources.size();
        };
        return index(first) < index(second);
    });
    sortEvents(&result.events);
    return result;
}
}
