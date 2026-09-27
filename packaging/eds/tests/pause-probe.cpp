#include <libecal/libecal.h>
#include <libedataserver/libedataserver.h>

#include <atomic>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {
constexpr auto sourceUid = "hsd-private-pause-probe";
constexpr auto stateProperty = "hyprshelld-sync-state";
std::atomic<bool> provideCredentials{true};
std::atomic<unsigned> credentialRequests{0};
std::mutex outputMutex;

void emit(const std::string &phase, const std::string &status, const std::string &detail = {})
{
    const std::lock_guard guard(outputMutex);
    std::cout << phase << "|" << status << "|" << detail << std::endl;
}

void outcome(const std::string &phase, bool success, GError **error)
{
    std::string detail;
    if (*error)
        detail = std::string(g_quark_to_string((*error)->domain)) + ":" + std::to_string((*error)->code);
    emit(phase, success ? "ok" : "failed", detail);
    g_clear_error(error);
}

std::string state(ESource *source)
{
    auto *extension = e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND);
    gchar *value = nullptr;
    g_object_get(extension, stateProperty, &value, nullptr);
    std::string result = value ? value : "";
    g_free(value);
    return result;
}

ENamedParameters *credentials(const std::string &token)
{
    auto *result = e_named_parameters_new();
    e_named_parameters_set(result, E_SOURCE_CREDENTIAL_USERNAME, "calendar-test");
    e_named_parameters_set(result, E_SOURCE_CREDENTIAL_PASSWORD, "synthetic-calendar-password");
    if (token != "missing")
        e_named_parameters_set(result, "hsd-sync-state", token.c_str());
    return result;
}

void credentialsRequired(ESourceRegistry *, ESource *source, ESourceCredentialsReason,
                         const gchar *, GTlsCertificateFlags, const GError *, gpointer)
{
    if (g_strcmp0(e_source_get_uid(source), sourceUid))
        return;
    ++credentialRequests;
    if (!provideCredentials)
        return;
    const auto current = state(source);
    if (!current.starts_with("active:"))
        return;
    auto *values = credentials(current);
    e_source_invoke_authenticate(source, values, nullptr, nullptr, nullptr);
    e_named_parameters_free(values);
}

ICalComponent *event(const std::string &uid, const std::string &summary)
{
    auto *result = i_cal_component_new_from_string(
        "BEGIN:VEVENT\r\nDTSTAMP:20260926T120000Z\r\n"
        "DTSTART:20260927T140000Z\r\nDTEND:20260927T150000Z\r\nEND:VEVENT\r\n");
    i_cal_component_set_uid(result, uid.c_str());
    i_cal_component_set_summary(result, summary.c_str());
    return result;
}

void create(ECalClient *client, const std::string &uid, const std::string &summary,
            const std::string &phase)
{
    GError *error = nullptr;
    auto *component = event(uid, summary);
    gchar *createdUid = nullptr;
    const bool success = e_cal_client_create_object_sync(client, component,
        E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE, &createdUid, nullptr, &error);
    outcome(phase, success, &error);
    g_free(createdUid);
    g_object_unref(component);
}
}

int main(int argc, char **argv)
{
    if (argc != 5 && argc != 6)
        return 2;
    const bool existing = std::string(argv[3]) == "existing";
    provideCredentials = !existing;
    GError *error = nullptr;
    auto *loop = g_main_loop_new(nullptr, false);
    std::thread dispatch([loop] { g_main_loop_run(loop); });
    auto *registry = e_source_registry_new_sync(nullptr, &error);
    if (!registry) {
        outcome("registry", false, &error);
        g_main_loop_quit(loop); dispatch.join(); g_main_loop_unref(loop);
        return 3;
    }
    g_signal_connect(registry, "credentials-required", G_CALLBACK(credentialsRequired), nullptr);
    ESource *source = nullptr;
    if (!existing) {
        source = e_source_new_with_uid(sourceUid, nullptr, &error);
        e_source_set_parent(source, "local-stub");
        e_source_set_display_name(source, "Synthetic paused calendar");
        auto *backend = E_SOURCE_BACKEND(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
        e_source_backend_set_backend_name(backend, "caldav");
        auto *authentication = E_SOURCE_AUTHENTICATION(
            e_source_get_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION));
        e_source_authentication_set_method(authentication, argc == 6 ? argv[5] : "HyprShelld");
        e_source_authentication_set_user(authentication, "calendar-test");
        auto *webdav = E_SOURCE_WEBDAV(e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND));
        if (!g_object_class_find_property(G_OBJECT_GET_CLASS(webdav), stateProperty)) {
            emit("policy", "missing");
            g_object_unref(source); g_object_unref(registry);
            g_main_loop_quit(loop); dispatch.join(); g_main_loop_unref(loop);
            return 5;
        }
        auto *uri = g_uri_parse(argv[1], G_URI_FLAGS_PARSE_RELAXED, &error);
        auto *certificate = g_tls_certificate_new_from_file(argv[2], &error);
        if (!uri || !certificate)
            std::abort();
        e_source_webdav_set_uri(webdav, uri);
        e_source_webdav_set_timeout(webdav, 5);
        e_source_webdav_update_ssl_trust(webdav, g_uri_get_host(uri), certificate, E_TRUST_PROMPT_RESPONSE_ACCEPT);
        g_object_set(webdav, stateProperty, argv[4], nullptr);
        g_object_unref(certificate); g_uri_unref(uri);
        auto *offline = E_SOURCE_OFFLINE(e_source_get_extension(source, E_SOURCE_EXTENSION_OFFLINE));
        e_source_offline_set_stay_synchronized(offline, true);
        auto *refresh = E_SOURCE_REFRESH(e_source_get_extension(source, E_SOURCE_EXTENSION_REFRESH));
        e_source_refresh_set_enabled(refresh, false);
        outcome("commit", e_source_registry_commit_source_sync(registry, source, nullptr, &error), &error);
        g_object_unref(source);
    }
    source = e_source_registry_ref_source(registry, sourceUid);
    if (!source)
        std::abort();
    std::vector<EClient *> clients;
    for (int index = 0; index < 2; ++index) {
        // Open the cache/backend without waiting for remote connectivity. The
        // driver independently waits for exact policy acknowledgement and data.
        auto *client = e_cal_client_connect_sync(source, E_CAL_CLIENT_SOURCE_TYPE_EVENTS,
                                                static_cast<guint32>(-1), nullptr, &error);
        outcome("connect " + std::to_string(index), client != nullptr, &error);
        if (!client)
            std::abort();
        clients.push_back(client);
    }
    emit("ready", "ok", state(source));
    std::thread pending;
    std::string command;
    while (std::getline(std::cin, command) && command != "quit") {
        std::istringstream args(command);
        std::string action;
        args >> action;
        if (action == "state") {
            std::string value;
            args >> value;
            if (value == "empty") value.clear();
            g_object_set(e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND),
                         stateProperty, value.c_str(), nullptr);
            outcome(command, e_source_write_sync(source, nullptr, &error), &error);
        } else if (action == "method") {
            std::string value;
            args >> value;
            e_source_authentication_set_method(E_SOURCE_AUTHENTICATION(e_source_get_extension(
                source, E_SOURCE_EXTENSION_AUTHENTICATION)), value.c_str());
            outcome(command, e_source_write_sync(source, nullptr, &error), &error);
        } else if (action == "uri") {
            std::string value;
            args >> value;
            auto *uri = g_uri_parse(value.c_str(), G_URI_FLAGS_PARSE_RELAXED, &error);
            if (!uri) {
                outcome(command, false, &error);
            } else {
                e_source_webdav_set_uri(E_SOURCE_WEBDAV(e_source_get_extension(
                    source, E_SOURCE_EXTENSION_WEBDAV_BACKEND)), uri);
                g_uri_unref(uri);
                outcome(command, e_source_write_sync(source, nullptr, &error), &error);
            }
        } else if (action == "deny-lookup" || action == "allow-lookup") {
            provideCredentials = action == "allow-lookup";
            emit(command, "ok");
        } else if (action == "stats") {
            emit(command, "ok", std::to_string(credentialRequests));
        } else if (action == "auth") {
            std::string token;
            args >> token;
            auto *values = credentials(token);
            outcome(command, e_source_invoke_authenticate_sync(source, values, nullptr, &error), &error);
            e_named_parameters_free(values);
        } else if (action == "remove-source") {
            outcome(command, e_source_remove_sync(source, nullptr, &error), &error);
        } else if (action == "disable") {
            e_source_set_enabled(source, false);
            outcome(command, e_source_write_sync(source, nullptr, &error), &error);
        } else if (action == "join") {
            if (pending.joinable()) pending.join();
            emit(command, "ok");
        } else {
            unsigned index = 99;
            args >> index;
            if (index >= clients.size()) {
                emit(command, "invalid");
                continue;
            }
            auto *client = clients[index];
            if (action == "cap") {
                std::string capability;
                args >> capability;
                emit(command, e_client_check_capability(client, capability.c_str()) ? "yes" : "no");
            } else if (action == "refresh") {
                outcome(command, e_client_refresh_sync(client, nullptr, &error), &error);
            } else if (action == "read") {
                std::string uid;
                args >> uid;
                ICalComponent *component = nullptr;
                const bool found = e_cal_client_get_object_sync(E_CAL_CLIENT(client), uid.c_str(), nullptr,
                                                                &component, nullptr, &error);
                if (found)
                    emit(command, "ok", i_cal_component_get_summary(component));
                else
                    outcome(command, false, &error);
                g_clear_object(&component);
            } else if (action == "query") {
                std::string uid;
                args >> uid;
                GSList *components = nullptr;
                const bool success = e_cal_client_get_object_list_sync(E_CAL_CLIENT(client), "#t",
                    &components, nullptr, &error);
                bool found = false;
                for (auto *item = components; item; item = item->next)
                    found |= g_strcmp0(i_cal_component_get_uid(I_CAL_COMPONENT(item->data)), uid.c_str()) == 0;
                if (success)
                    emit(command, found ? "present" : "absent");
                else
                    outcome(command, false, &error);
                g_slist_free_full(components, g_object_unref);
            } else if (action == "create" || action == "begin-create") {
                std::string uid, summary;
                args >> uid >> summary;
                if (action == "create") {
                    create(E_CAL_CLIENT(client), uid, summary, command);
                } else if (pending.joinable()) {
                    emit(command, "busy");
                } else {
                    pending = std::thread([client, uid, summary] {
                        create(E_CAL_CLIENT(client), uid, summary, "write-finished " + uid);
                    });
                    emit(command, "started");
                }
            } else if (action == "modify") {
                std::string uid, summary;
                args >> uid >> summary;
                ICalComponent *component = nullptr;
                bool success = e_cal_client_get_object_sync(E_CAL_CLIENT(client), uid.c_str(), nullptr,
                                                            &component, nullptr, &error);
                if (success) {
                    i_cal_component_set_summary(component, summary.c_str());
                    success = e_cal_client_modify_object_sync(E_CAL_CLIENT(client), component, E_CAL_OBJ_MOD_ALL,
                        E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE, nullptr, &error);
                }
                outcome(command, success, &error);
                g_clear_object(&component);
            } else if (action == "delete") {
                std::string uid;
                args >> uid;
                outcome(command, e_cal_client_remove_object_sync(E_CAL_CLIENT(client), uid.c_str(), nullptr,
                    E_CAL_OBJ_MOD_ALL, E_CAL_OPERATION_FLAG_DISABLE_ITIP_MESSAGE, nullptr, &error), &error);
            } else {
                emit(command, "invalid");
            }
        }
    }
    if (pending.joinable()) pending.join();
    for (auto *client : clients) g_object_unref(client);
    g_object_unref(source); g_object_unref(registry);
    g_main_loop_quit(loop); dispatch.join(); g_main_loop_unref(loop);
    return 0;
}
