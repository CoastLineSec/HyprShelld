#include <libecal/libecal.h>
#include <libedataserver/libedataserver.h>

#include "calendar_bridge.h"
#include <QTimer>
#include <QUrl>
#include <QSet>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <map>
#include <optional>

namespace HyprShelld {
using namespace Accounts;
namespace {
constexpr auto stateProperty = "hyprshelld-sync-state";
template<typename T> using Object = std::unique_ptr<T, decltype(&g_object_unref)>;
template<typename T> Object<T> owned(T *value) { return {value, g_object_unref}; }
struct Error { GError *value = nullptr; ~Error() { g_clear_error(&value); } };
QString text(const char *value) { return QString::fromUtf8(value ? value : ""); }
QString state(ESource *source) {
    auto *extension = e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND);
    if (!g_object_class_find_property(G_OBJECT_GET_CLASS(extension), stateProperty)) return {};
    gchar *value = nullptr;
    g_object_get(extension, stateProperty, &value, nullptr);
    const auto result = text(value); g_free(value); return result;
}
bool matches(ESource *source, const CalendarSourceBinding &binding, bool generation) {
    if (!source || text(e_source_get_uid(source)) != binding.sourceUid
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_CALENDAR)
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION)
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND)
        || text(e_source_get_parent(source)) != "local-stub") return false;
    auto *backend = E_SOURCE_BACKEND(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
    auto *auth = E_SOURCE_AUTHENTICATION(e_source_get_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION));
    auto *dav = E_SOURCE_WEBDAV(e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND));
    if (text(e_source_backend_get_backend_name(backend)) != "caldav"
        || text(e_source_authentication_get_method(auth)) != "HyprShelld"
        || text(e_source_authentication_get_user(auth)) != binding.loginName) return false;
    auto *uri = e_source_webdav_dup_uri(dav);
    if (!uri) return false;
    // EDS includes its separately stored login in the URI and resolves the
    // implicit HTTPS port. Compare the resource without credential user-info.
    auto *encoded = g_uri_to_string_partial(uri, G_URI_HIDE_USERINFO);
    QUrl actual(text(encoded), QUrl::StrictMode), expected(binding.url, QUrl::StrictMode);
    g_free(encoded); g_uri_unref(uri);
    actual.setPort(actual.port(443)); expected.setPort(expected.port(443));
    return actual == expected && (!generation || state(source) == binding.syncState);
}

QList<CalendarSourceBinding> calendarSources(const AccountSnapshot &snapshot) {
    QList<CalendarSourceBinding> result;
    for (const auto &binding : snapshot.consumerBindings)
        if (binding.consumer == "eds-calendar") result.append(binding.sources);
    return result;
}

const ConsumerBinding *consumerForSource(const AccountSnapshot &snapshot,
                                         const CalendarSourceBinding &source) {
    for (const auto &binding : snapshot.consumerBindings) {
        if (binding.consumer != "eds-calendar" || binding.accountId != source.accountId) continue;
        for (const auto &candidate : binding.sources)
            if (candidate == source) return &binding;
    }
    return nullptr;
}

struct CalendarGrant {
    CredentialReference credential;
    QString issuer;
    bool operator==(const CalendarGrant &) const = default;
};

std::optional<CalendarGrant> resolveCalendarGrant(const AccountSnapshot &snapshot,
                                                  const CalendarSourceBinding &source) {
    if (!calendarBindingAuthorized(snapshot, source)) return std::nullopt;
    const auto *binding = consumerForSource(snapshot, source);
    if (!binding) return std::nullopt;
    const auto *connection = findServiceConnection(snapshot, binding->serviceConnectionId);
    if (!connection || connection->kind != "calendar" || connection->adapter != "caldav"
        || connection->grantIds.size() != 1) return std::nullopt;
    const auto *grant = findGrant(snapshot, connection->grantIds.front());
    if (!grant || grant->authType != "caldav-password" || grant->accountId != source.accountId
        || grant->credential.accountId != source.accountId
        || grant->credential.generation != source.credentialGeneration) return std::nullopt;
    return CalendarGrant{grant->credential, connection->calendar->server};
}
}

struct CalendarBridge::Worker {
    CalendarBridge *owner;
    std::shared_ptr<CredentialVault> vault;
    std::mutex mutex;
    std::condition_variable wake;
    AccountSnapshot desired;
    quint64 serial = 0;
    bool stopping = false;
    bool permitted = true;
    std::shared_ptr<GCancellable> cancellation;
    std::chrono::steady_clock::time_point deadline;
    std::thread thread;
    GMainContext *context = nullptr;
    Object<ESourceRegistry> registry = owned<ESourceRegistry>(nullptr);
    std::map<QString, Object<EClient>> clients;
    QSet<EClient *> deadClients;
    QSet<QString> reopenSources;
    std::map<QString, Object<ESource>> watchedSources;
    QSet<QString> authenticate;
    QSet<QString> requestedAuthentication;
    QSet<QString> rejected;
    QSet<QString> awaitingFirstConnection;
    QHash<QString, QString> reported;
    QHash<QString, QString> writtenStates;
    QHash<QString, QString> suppliedStates;

    Worker(CalendarBridge *parent, std::shared_ptr<CredentialVault> value) : owner(parent), vault(std::move(value)) {}
    ~Worker() {
        { const std::lock_guard lock(mutex); stopping = true; cancelVaultOperation(cancellation); }
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }
    void report(const CalendarSourceBinding &binding, const QString &status, bool published = true) {
        const QString code = status == "active" || status == "paused" ? QString() : status;
        const auto key = binding.syncState + u'/' + status + (published ? "/yes" : "/no");
        if (reported.value(binding.sourceUid) == key) return;
        reported[binding.sourceUid] = key;
        QMetaObject::invokeMethod(owner, [parent = owner, binding, status, code, published] {
            emit parent->sourceChanged(binding.sourceUid, binding.syncState, status, code, published);
        }, Qt::QueuedConnection);
    }
    bool current(const CalendarSourceBinding &binding, bool grant) {
        const std::lock_guard lock(mutex);
        if (stopping || !permitted) return false;
        for (const auto &source : calendarSources(desired))
            if (source.sourceUid == binding.sourceUid && source == binding)
                return !grant || resolveCalendarGrant(desired, source).has_value();
        return false;
    }
    void pump() {
        while (g_main_context_pending(context)) g_main_context_iteration(context, false);
    }
    bool receipt(EClient *client, const CalendarSourceBinding &binding, GCancellable *cancel) {
        const auto capability = (binding.syncState.startsWith("active:") ? "hsd-active-" : "hsd-paused-")
            + binding.syncState.mid(7);
        while (!g_cancellable_is_cancelled(cancel) && current(binding, false)) {
            pump();
            // ECalClient keeps cached capabilities after its D-Bus owner dies.
            // They are not evidence from a live backend and cannot admit auth.
            if (deadClients.contains(client)) return false;
            Error error;
            gchar *caps = nullptr;
            if (!e_client_get_backend_property_sync(client, CLIENT_BACKEND_PROPERTY_CAPABILITIES, &caps, cancel, &error.value)) {
                g_free(caps); return false;
            }
            const auto list = text(caps).split(u','); g_free(caps);
            if (!list.contains("hsd-calendar-policy-v1")) return false;
            if (list.contains(capability)) return true;
            std::unique_lock lock(mutex);
            wake.wait_for(lock, std::chrono::milliseconds(20));
        }
        return false;
    }
    static void backendDied(EClient *client, gpointer data) {
        auto &worker = *static_cast<Worker *>(data);
        worker.deadClients.insert(client);
        const auto uid = text(e_source_get_uid(e_client_get_source(client)));
        worker.suppliedStates.remove(uid);
        worker.awaitingFirstConnection.remove(uid);
        worker.reopenSources.insert(uid);
        CalendarSourceBinding binding;
        bool found = false;
        {
            const std::lock_guard lock(worker.mutex);
            for (const auto &candidate : calendarSources(worker.desired))
                if (candidate.sourceUid == uid) { binding = candidate; found = true; break; }
        }
        if (found) worker.report(binding, binding.syncState.startsWith("active:") ? "backend-unavailable" : "pause-unconfirmed");
    }
    bool authorizedReceipt(ESource *source, EClient *client, const CalendarSourceBinding &binding, GCancellable *cancel) {
        if (!current(binding, true) || !matches(source, binding, true)) {
            report(binding, "binding-changed"); return false;
        }
        if (!receipt(client, binding, cancel)) { report(binding, "backend-unavailable"); return false; }
        // receipt() dispatches GLib callbacks. Recheck the tuple after that
        // dispatch boundary, not merely before entering it.
        if (!current(binding, true) || !matches(source, binding, true)) {
            report(binding, "binding-changed"); return false;
        }
        return true;
    }
    void authorize(ESource *source, EClient *client, const CalendarSourceBinding &binding, GCancellable *cancel) {
        if (!authorizedReceipt(source, client, binding, cancel)) return;
        if (rejected.contains(binding.sourceUid)) { report(binding, "reconnect-required"); return; }
        std::optional<CalendarGrant> resolved;
        {
            const std::lock_guard lock(mutex);
            resolved = resolveCalendarGrant(desired, binding);
        }
        if (!resolved) { report(binding, "binding-changed"); return; }
        auto value = vault->read(resolved->credential, false, cancel);
        if (value.status != VaultStatus::Ready) {
            report(binding, value.status == VaultStatus::Locked ? "vault-locked"
                : value.status == VaultStatus::NotFound || value.status == VaultStatus::Invalid ? "reconnect-required" : "offline");
        } else if (value.credential.providerId != "caldav" || value.credential.issuer != resolved->issuer
                   || value.credential.loginName != binding.loginName || value.credential.password.isEmpty()) {
            report(binding, "binding-changed");
        } else {
            std::optional<CalendarGrant> confirmed;
            {
                const std::lock_guard lock(mutex);
                confirmed = resolveCalendarGrant(desired, binding);
            }
            if (!confirmed || *confirmed != *resolved) {
                report(binding, "binding-changed");
                value.credential.password.fill('\0');
                return;
            }
            if (!authorizedReceipt(source, client, binding, cancel)) {
                value.credential.password.fill('\0');
                return;
            }
            auto *credentials = e_named_parameters_new();
            e_named_parameters_set(credentials, E_SOURCE_CREDENTIAL_USERNAME, binding.loginName.toUtf8().constData());
            e_named_parameters_set(credentials, E_SOURCE_CREDENTIAL_PASSWORD, value.credential.password.constData());
            e_named_parameters_set(credentials, "hsd-sync-state", binding.syncState.toUtf8().constData());
            Error error;
            // Admission is checked again after the blocking vault read. No
            // credential is exported to client applications or persisted in EDS.
            suppliedStates[binding.sourceUid] = binding.syncState;
            const bool accepted = e_source_invoke_authenticate_sync(source, credentials, cancel, &error.value);
            if (!accepted) suppliedStates.remove(binding.sourceUid);
            e_named_parameters_free(credentials);
            report(binding, accepted ? "active" : "offline");
        }
        value.credential.password.fill('\0');
    }
    static void credentialsRequired(ESourceRegistry *, ESource *source, ESourceCredentialsReason reason,
                                    const gchar *, GTlsCertificateFlags, const GError *error, gpointer data) {
        auto &worker = *static_cast<Worker *>(data);
        const auto uid = text(e_source_get_uid(source));
        bool admitted = false;
        {
            const std::lock_guard lock(worker.mutex);
            for (const auto &binding : calendarSources(worker.desired))
                if (binding.sourceUid == uid && resolveCalendarGrant(worker.desired, binding)
                    && matches(source, binding, true)) { admitted = true; break; }
        }
        if (!admitted) return;
        // Registry/provider lookup failures can be reported as REJECTED before
        // Accountsd supplied any credential. They do not prove a bad password.
        if (reason == E_SOURCE_CREDENTIALS_REASON_REJECTED
            && worker.suppliedStates.contains(uid)
            && worker.suppliedStates.value(uid) == state(source)) {
            worker.rejected.insert(uid);
            // A newly opened CalDAV backend can deliver the anonymous HTTP
            // challenge after accepting our credentials. Keep blocking reads
            // unless that same connection subsequently succeeds.
            if (!g_error_matches(error, E_SOUP_SESSION_ERROR, SOUP_STATUS_UNAUTHORIZED))
                worker.awaitingFirstConnection.remove(uid);
        }
        worker.authenticate.insert(uid);
    }
    static void connectionStatusChanged(ESource *source, GParamSpec *, gpointer data) {
        auto &worker = *static_cast<Worker *>(data);
        const auto uid = text(e_source_get_uid(source));
        CalendarSourceBinding binding;
        bool admitted = false;
        {
            const std::lock_guard lock(worker.mutex);
            for (const auto &candidate : calendarSources(worker.desired))
                if (candidate.sourceUid == uid && resolveCalendarGrant(worker.desired, candidate)
                    && matches(source, candidate, true)
                    && worker.suppliedStates.value(uid) == candidate.syncState) {
                    binding = candidate; admitted = true; break;
                }
        }
        if (!admitted) return;
        const auto status = e_source_get_connection_status(source);
        if (status == E_SOURCE_CONNECTION_STATUS_CONNECTED && worker.awaitingFirstConnection.remove(uid)
            && worker.rejected.remove(uid))
            worker.authenticate.remove(uid);
        if (worker.rejected.contains(uid)) return;
        if (status == E_SOURCE_CONNECTION_STATUS_CONNECTED) worker.report(binding, "active");
        else if (status == E_SOURCE_CONNECTION_STATUS_DISCONNECTED || status == E_SOURCE_CONNECTION_STATUS_SSL_FAILED
                 || status == E_SOURCE_CONNECTION_STATUS_AWAITING_CREDENTIALS) worker.report(binding, "offline");
    }
    void apply(const CalendarSourceBinding &binding, GCancellable *cancel) {
        auto source = owned(e_source_registry_ref_source(registry.get(), binding.sourceUid.toUtf8().constData()));
        if (!source && binding.published) { report(binding, "binding-changed"); return; }
        if (!source) {
            if (!current(binding, true)) { report(binding, "paused", false); return; }
            Error error;
            source = owned(e_source_new_with_uid(binding.sourceUid.toUtf8().constData(), context, &error.value));
            if (!source) { report(binding, "backend-unavailable", false); return; }
            e_source_set_parent(source.get(), "local-stub");
            e_source_set_display_name(source.get(), binding.displayName.toUtf8().constData());
            auto *backend = E_SOURCE_BACKEND(e_source_get_extension(source.get(), E_SOURCE_EXTENSION_CALENDAR));
            e_source_backend_set_backend_name(backend, "caldav");
            auto *dav = E_SOURCE_WEBDAV(e_source_get_extension(source.get(), E_SOURCE_EXTENSION_WEBDAV_BACKEND));
            if (!g_object_class_find_property(G_OBJECT_GET_CLASS(dav), stateProperty)) {
                report(binding, "backend-unavailable", false); return;
            }
            auto *uri = g_uri_parse(binding.url.toUtf8().constData(), G_URI_FLAGS_ENCODED, &error.value);
            if (!uri) { report(binding, "binding-changed", false); return; }
            e_source_webdav_set_uri(dav, uri); g_uri_unref(uri);
            e_source_webdav_set_timeout(dav, 20);
            auto *auth = E_SOURCE_AUTHENTICATION(e_source_get_extension(source.get(), E_SOURCE_EXTENSION_AUTHENTICATION));
            e_source_authentication_set_method(auth, "HyprShelld");
            e_source_authentication_set_user(auth, binding.loginName.toUtf8().constData());
            e_source_authentication_set_remember_password(auth, false);
            auto *offline = E_SOURCE_OFFLINE(e_source_get_extension(source.get(), E_SOURCE_EXTENSION_OFFLINE));
            e_source_offline_set_stay_synchronized(offline, true);
            auto *refresh = E_SOURCE_REFRESH(e_source_get_extension(source.get(), E_SOURCE_EXTENSION_REFRESH));
            e_source_refresh_set_enabled(refresh, true);
            e_source_refresh_set_interval_minutes(refresh, 5);
            g_object_set(dav, stateProperty, binding.syncState.toUtf8().constData(), nullptr);
            if (!current(binding, true)
                || !e_source_registry_commit_source_sync(registry.get(), source.get(), cancel, &error.value)) {
                report(binding, "backend-unavailable", false); return;
            }
            // Registry publication is signalled asynchronously. A successful
            // commit does not guarantee the creating client's cache is updated.
            source.reset();
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            do {
                pump();
                source = owned(e_source_registry_ref_source(registry.get(), binding.sourceUid.toUtf8().constData()));
                if (!source) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            } while (!source && !g_cancellable_is_cancelled(cancel) && current(binding, false)
                     && std::chrono::steady_clock::now() < until);
        }
        if (!source || !matches(source.get(), binding, false)) { report(binding, "binding-changed", bool(source)); return; }
        auto watched = watchedSources.find(binding.sourceUid);
        if (watched == watchedSources.end() || watched->second.get() != source.get()) {
            if (watched != watchedSources.end()) g_signal_handlers_disconnect_by_data(watched->second.get(), this);
            g_signal_connect(source.get(), "notify::connection-status", G_CALLBACK(connectionStatusChanged), this);
            watchedSources.insert_or_assign(binding.sourceUid, owned(E_SOURCE(g_object_ref(source.get()))));
        }
        auto *dav = e_source_get_extension(source.get(), E_SOURCE_EXTENSION_WEBDAV_BACKEND);
        if (!g_object_class_find_property(G_OBJECT_GET_CLASS(dav), stateProperty)) {
            report(binding, "backend-unavailable"); return;
        }
        const bool active = binding.syncState.startsWith("active:");
        if (!current(binding, active)) return;
        if (state(source.get()) != binding.syncState) {
            // Reconcile a new persisted request, not arbitrary native token
            // changes during periodic retries of an already written request.
            if (writtenStates.value(binding.sourceUid) == binding.syncState) {
                report(binding, "binding-changed"); return;
            }
            g_object_set(dav, stateProperty, binding.syncState.toUtf8().constData(), nullptr);
            Error error;
            if (!e_source_write_sync(source.get(), cancel, &error.value)) {
                report(binding, active ? "offline" : "pause-unconfirmed"); return;
            }
            rejected.remove(binding.sourceUid);
            awaitingFirstConnection.remove(binding.sourceUid);
        }
        writtenStates[binding.sourceUid] = binding.syncState;
        auto client = clients.find(binding.sourceUid);
        if (client != clients.end() && deadClients.contains(client->second.get())) {
            g_signal_handlers_disconnect_by_data(client->second.get(), this);
            deadClients.remove(client->second.get());
            clients.erase(client);
            client = clients.end();
        }
        if (client == clients.end()) {
            Error error;
            auto opened = owned(e_cal_client_connect_sync(source.get(), E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                static_cast<guint32>(-1), cancel, &error.value));
            if (!opened) { report(binding, active ? "backend-unavailable" : "pause-unconfirmed"); return; }
            g_signal_connect(opened.get(), "backend-died", G_CALLBACK(backendDied), this);
            client = clients.emplace(binding.sourceUid, std::move(opened)).first;
            if (active && !rejected.contains(binding.sourceUid)) awaitingFirstConnection.insert(binding.sourceUid);
        }
        if (!receipt(client->second.get(), binding, cancel)) {
            report(binding, active ? "backend-unavailable" : "pause-unconfirmed"); return;
        }
        if (active) authorize(source.get(), client->second.get(), binding, cancel);
        else report(binding, "paused");
    }
    void run() {
        context = g_main_context_new();
        g_main_context_push_thread_default(context);
        quint64 processed = 0;
        auto retryAt = std::chrono::steady_clock::now();
        for (;;) {
            AccountSnapshot snapshot;
            quint64 next;
            {
                std::unique_lock lock(mutex);
                if (stopping) break;
                next = serial; snapshot = desired;
                authenticate.unite(requestedAuthentication);
                requestedAuthentication.clear();
                if (!permitted) { wake.wait_for(lock, std::chrono::milliseconds(100)); continue; }
            }
            pump();
            const bool retry = std::chrono::steady_clock::now() >= retryAt;
            if (next != processed || retry || !authenticate.isEmpty() || !reopenSources.isEmpty()) {
                auto cancel = makeVaultCancellation();
                {
                    const std::lock_guard lock(mutex);
                    // Destruction or a new desired snapshot may race the copy
                    // above. Never install a fresh uncancelled operation after
                    // shutdown has cancelled the previous token and begun join.
                    if (stopping) break;
                    if (!permitted || serial != next) continue;
                    cancellation = cancel;
                    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
                }
                const auto sources = calendarSources(snapshot);
                if (!registry && !sources.isEmpty()) {
                    Error error;
                    registry = owned(e_source_registry_new_sync(cancel.get(), &error.value));
                    if (registry) g_signal_connect(registry.get(), "credentials-required", G_CALLBACK(credentialsRequired), this);
                }
                const auto requested = std::move(authenticate); authenticate.clear();
                const auto reopen = std::move(reopenSources); reopenSources.clear();
                for (const auto &binding : sources) {
                    if (g_cancellable_is_cancelled(cancel.get())) {
                        report(binding, binding.syncState.startsWith("paused:") ? "pause-unconfirmed" : "offline", binding.published);
                        continue;
                    }
                    if (!registry) { report(binding, "backend-unavailable", binding.published); continue; }
                    if (next != processed || retry || reopen.contains(binding.sourceUid)) apply(binding, cancel.get());
                    else if (binding.syncState.startsWith("active:") && requested.contains(binding.sourceUid)) {
                        auto source = owned(e_source_registry_ref_source(registry.get(), binding.sourceUid.toUtf8().constData()));
                        auto found = clients.find(binding.sourceUid);
                        if (found == clients.end() || deadClients.contains(found->second.get())) apply(binding, cancel.get());
                        else if (source) authorize(source.get(), found->second.get(), binding, cancel.get());
                    }
                }
                processed = next;
                retryAt = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                { const std::lock_guard lock(mutex); cancellation.reset(); }
            }
            std::unique_lock lock(mutex);
            wake.wait_for(lock, std::chrono::milliseconds(100), [&] { return stopping || serial != processed; });
        }
        for (auto &[uid, source] : watchedSources) g_signal_handlers_disconnect_by_data(source.get(), this);
        for (auto &[uid, client] : clients) g_signal_handlers_disconnect_by_data(client.get(), this);
        watchedSources.clear(); clients.clear(); registry.reset(); pump();
        g_main_context_pop_thread_default(context); g_main_context_unref(context);
    }
};

CalendarBridge::CalendarBridge(std::shared_ptr<CredentialVault> vault, QObject *parent)
    : QObject(parent), worker_(std::make_unique<Worker>(this, std::move(vault))) {
    auto *timer = new QTimer(this); timer->setInterval(100);
    connect(timer, &QTimer::timeout, this, [this] {
        const std::lock_guard lock(worker_->mutex);
        if (worker_->cancellation && std::chrono::steady_clock::now() >= worker_->deadline)
            cancelVaultOperation(worker_->cancellation);
    });
    timer->start();
}
CalendarBridge::~CalendarBridge() = default;
void CalendarBridge::update(const AccountSnapshot &snapshot) {
    {
        const std::lock_guard lock(worker_->mutex);
        if (worker_->desired == snapshot && worker_->permitted) return;
        worker_->desired = snapshot; worker_->permitted = true; ++worker_->serial;
        cancelVaultOperation(worker_->cancellation);
    }
    if (!worker_->thread.joinable() && !calendarSources(snapshot).isEmpty())
        worker_->thread = std::thread([this] { worker_->run(); });
    worker_->wake.notify_all();
}
void CalendarBridge::deny() {
    const std::lock_guard lock(worker_->mutex);
    worker_->permitted = false; cancelVaultOperation(worker_->cancellation); worker_->wake.notify_all();
}
void CalendarBridge::requestAuthentication(const QString &sourceUid) {
    const std::lock_guard lock(worker_->mutex);
    worker_->requestedAuthentication.insert(sourceUid);
    worker_->wake.notify_all();
}
}
