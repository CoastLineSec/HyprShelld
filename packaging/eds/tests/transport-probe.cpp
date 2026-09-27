#include <libedataserver/libedataserver.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr auto username = "calendar-test";
constexpr auto password = "synthetic-calendar-password";
constexpr auto requestBody = "synthetic-calendar-request-body";
constexpr auto activeState = "active:fc1d2f3e-3cdd-4fe5-9895-a44779801953";
constexpr auto pausedState = "paused:209fb6db-ff21-43b4-bd3b-77533733811a";
constexpr auto nextActiveState = "active:6634923c-73cb-452c-aa3f-1d7a3b22a8df";

void setState(ESource *source, const char *state) {
    auto *extension = e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND);
    g_object_set(extension, "hyprshelld-sync-state", state, nullptr);
}

bool setSourceUri(ESource *source, const char *text) {
    if (std::strcmp(text, "-") == 0) return true;
    GError *error = nullptr;
    auto *uri = g_uri_parse(text, G_URI_FLAGS_NONE, &error);
    if (!uri) {
        g_clear_error(&error);
        return false;
    }
    auto *extension = E_SOURCE_WEBDAV(e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND));
    e_source_webdav_set_uri(extension, uri);
    g_uri_unref(uri);
    return true;
}

struct Outcome {
    bool success = false;
    unsigned status = 0;
    bool retainedSessionHandler = false;
    GError *error = nullptr;
};

struct AsyncCall {
    GMainLoop *loop = nullptr;
    Outcome *outcome = nullptr;
};

void finished(GObject *object, GAsyncResult *result, gpointer opaque) {
    auto *call = static_cast<AsyncCall *>(opaque);
    auto *stream = e_soup_session_send_message_finish(E_SOUP_SESSION(object), result,
                                                      nullptr, nullptr, &call->outcome->error);
    call->outcome->success = stream != nullptr;
    if (stream) {
        g_input_stream_close(stream, nullptr, nullptr);
        g_object_unref(stream);
    }
    g_main_loop_quit(call->loop);
}

Outcome perform(ESoupSession *session, const char *api, const char *target,
                bool raw, const char *retarget, const char *scenario = "-") {
    Outcome outcome;
    if (std::strcmp(api, "prepare") == 0) {
        auto *message = e_webdav_session_new_message(E_WEBDAV_SESSION(session), "OPTIONS",
            std::strcmp(target, "-") == 0 ? nullptr : target, &outcome.error);
        if (!message) return outcome;
        auto *prepared = e_soup_session_prepare_message_send_sync(session, message, nullptr, &outcome.error);
        if (prepared) {
            // Consume the public opaque preparation object without performing I/O.
            auto *cancellable = g_cancellable_new();
            g_cancellable_cancel(cancellable);
            AsyncCall call{g_main_loop_new(nullptr, FALSE), &outcome};
            e_soup_session_send_message(session, message, G_PRIORITY_DEFAULT, prepared, cancellable, finished, &call);
            g_main_loop_run(call.loop);
            g_main_loop_unref(call.loop);
            g_object_unref(cancellable);
            outcome.success = outcome.error && g_error_matches(outcome.error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
            if (outcome.success) g_clear_error(&outcome.error);
        }
        outcome.retainedSessionHandler = g_signal_handler_find(message, G_SIGNAL_MATCH_DATA,
            0, 0, nullptr, nullptr, session) != 0;
        g_object_unref(message);
    } else if (std::strcmp(api, "options") == 0) {
        GHashTable *capabilities = nullptr;
        GHashTable *allows = nullptr;
        outcome.success = e_webdav_session_options_sync(E_WEBDAV_SESSION(session), target,
                                                         &capabilities, &allows, nullptr, &outcome.error);
        if (capabilities) g_hash_table_unref(capabilities);
        if (allows) g_hash_table_unref(allows);
    } else if (std::strcmp(api, "get") == 0) {
        gchar *href = nullptr;
        gchar *etag = nullptr;
        gchar *bytes = nullptr;
        gsize length = 0;
        outcome.success = e_webdav_session_get_data_sync(E_WEBDAV_SESSION(session), target,
            &href, &etag, nullptr, &bytes, &length, nullptr, &outcome.error);
        g_free(href);
        g_free(etag);
        g_free(bytes);
    } else {
        const char *method = std::strncmp(api, "put-", 4) == 0 ? "PUT"
                           : std::strncmp(api, "propfind-", 9) == 0 ? "PROPFIND" : "OPTIONS";
        auto *message = raw ? soup_message_new(method, target)
                            : e_soup_session_new_message(session, method, target, &outcome.error);
        if (!message) return outcome;
        if (std::strcmp(method, "OPTIONS") != 0)
            e_soup_session_util_set_message_request_body_from_data(message, TRUE, "text/plain",
                requestBody, std::strlen(requestBody), nullptr);
        if (std::strstr(api, "async")) {
            auto *prepared = e_soup_session_prepare_message_send_sync(session, message, nullptr, &outcome.error);
            if (prepared) {
                if (std::strcmp(scenario, "pause-after-prepare") == 0)
                    setState(e_soup_session_get_source(session), pausedState);
                if (std::strcmp(scenario, "binding-uri-after-prepare") == 0) {
                    if (!setSourceUri(e_soup_session_get_source(session), retarget)) std::abort();
                } else if (std::strcmp(retarget, "-") != 0) {
                    auto *uri = g_uri_parse(retarget, G_URI_FLAGS_NONE, nullptr);
                    if (!uri) std::abort();
                    soup_message_set_uri(message, uri);
                    g_uri_unref(uri);
                }
                AsyncCall call{g_main_loop_new(nullptr, FALSE), &outcome};
                auto *cancellable = g_cancellable_new();
                if (std::strcmp(api, "async-cancel") == 0) g_cancellable_cancel(cancellable);
                e_soup_session_send_message(session, message, G_PRIORITY_DEFAULT, prepared, cancellable, finished, &call);
                g_main_loop_run(call.loop);
                g_main_loop_unref(call.loop);
                g_object_unref(cancellable);
                outcome.retainedSessionHandler = g_signal_handler_find(message, G_SIGNAL_MATCH_DATA,
                    0, 0, nullptr, nullptr, session) != 0;
            }
        } else {
            auto *bytes = e_soup_session_send_message_simple_sync(session, message, nullptr, &outcome.error);
            outcome.success = bytes != nullptr;
            if (bytes) g_byte_array_unref(bytes);
        }
        outcome.status = soup_message_get_status(message);
        g_object_unref(message);
    }
    return outcome;
}
}

int main(int argc, char **argv) {
    // session, API, auth method, source URI, target URI, trust, warm URI,
    // later source URI, later auth method, raw message, post-prepare target URI,
    // optional lifecycle scenario (requires the downstream property).
    if (argc != 12 && argc != 13) return 2;
    const char *scenario = argc == 13 ? argv[12] : "-";
    GError *error = nullptr;
    auto *database = g_tls_file_database_new(argv[6], &error);
    if (!database) {
        g_clear_error(&error);
        return 2;
    }
    auto *source = e_source_new_with_uid("hyprshelld-isolated-confinement-probe", nullptr, &error);
    if (!source || !setSourceUri(source, argv[4])) return 2;
    auto *authentication = E_SOURCE_AUTHENTICATION(e_source_get_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION));
    e_source_authentication_set_method(authentication, argv[3]);
    e_source_authentication_set_user(authentication, username);
    auto *webdavSource = G_OBJECT(e_source_get_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND));
    const bool supportsState = g_object_class_find_property(G_OBJECT_GET_CLASS(webdavSource),
                                                            "hyprshelld-sync-state") != nullptr;
    if (!supportsState && std::strcmp(scenario, "-") != 0) return 2;
    if (supportsState) {
        const char *initial = std::strcmp(scenario, "missing-state") == 0 ? ""
                            : std::strcmp(scenario, "malformed-state") == 0 ? "active:not-a-uuid"
                            : std::strcmp(scenario, "initially-paused") == 0 ? pausedState : activeState;
        setState(source, initial);
    }
    auto *session = std::strcmp(argv[1], "webdav") == 0
        ? E_SOUP_SESSION(e_webdav_session_new(source)) : e_soup_session_new(source);
    soup_session_set_tls_database(SOUP_SESSION(session), database);
    soup_session_set_timeout(SOUP_SESSION(session), 5);
    if (const auto *proxy = g_getenv("PROBE_TEST_PROXY")) {
        auto *resolver = g_simple_proxy_resolver_new(proxy, nullptr);
        soup_session_set_proxy_resolver(SOUP_SESSION(session), resolver);
        g_object_unref(resolver);
    }
    auto *credentials = e_named_parameters_new();
    e_named_parameters_set(credentials, E_SOURCE_CREDENTIAL_USERNAME, username);
    e_named_parameters_set(credentials, E_SOURCE_CREDENTIAL_PASSWORD, password);
    if (std::strncmp(scenario, "binding-", 8) == 0) {
        // Match the backend's canonical source URI (including projected login),
        // not the input URL supplied to setSourceUri().
        auto *canonicalUri = e_source_webdav_dup_uri(E_SOURCE_WEBDAV(webdavSource));
        auto *canonicalText = g_uri_to_string(canonicalUri);
        auto *boundUri = std::strcmp(scenario, "binding-bad-uri") == 0
            ? g_strconcat(canonicalText, "different/", nullptr) : g_strdup(canonicalText);
        e_named_parameters_set(credentials, "hsd-source-uri", boundUri);
        e_named_parameters_set(credentials, "hsd-sync-state",
            std::strcmp(scenario, "binding-bad-state") == 0 ? nextActiveState : activeState);
        g_free(boundUri);
        g_free(canonicalText);
        g_uri_unref(canonicalUri);
    }
    e_soup_session_set_credentials(session, credentials);
    e_named_parameters_free(credentials);

    bool warmSuccess = true;
    if (std::strcmp(argv[7], "-") != 0) {
        auto warm = perform(session, "sync", argv[7], false, "-");
        warmSuccess = warm.success;
        g_clear_error(&warm.error);
    }
    auto *originalUri = e_source_webdav_dup_uri(E_SOURCE_WEBDAV(webdavSource));
    if (!setSourceUri(source, argv[8])) return 2;
    if (std::strcmp(argv[9], "-") != 0) e_source_authentication_set_method(authentication, argv[9]);
    if (std::strcmp(scenario, "binding-restore-uri") == 0)
        e_source_webdav_set_uri(E_SOURCE_WEBDAV(webdavSource), originalUri);
    if (std::strcmp(scenario, "binding-restore-uri") == 0 || std::strcmp(scenario, "binding-restore-method") == 0)
        e_source_authentication_set_method(authentication, argv[3]);
    g_clear_pointer(&originalUri, g_uri_unref);
    if (std::strcmp(scenario, "pause-after-warm") == 0 || std::strcmp(scenario, "restore-retired") == 0)
        setState(source, pausedState);
    if (std::strcmp(scenario, "restore-retired") == 0) setState(source, activeState);
    if (std::strcmp(scenario, "change-active") == 0) setState(source, nextActiveState);
    auto result = perform(session, argv[2], argv[5], std::strcmp(argv[10], "raw") == 0, argv[11], scenario);
    std::printf("{\"success\":%s,\"warmSuccess\":%s,\"status\":%u,\"denied\":%s,\"tlsError\":%s,\"cancelled\":%s,\"retainedSessionHandler\":%s,\"errorDomain\":\"%s\",\"errorCode\":%d}\n",
                result.success ? "true" : "false", warmSuccess ? "true" : "false", result.status,
                result.error && g_error_matches(result.error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED) ? "true" : "false",
                result.error && g_error_matches(result.error, G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE) ? "true" : "false",
                result.error && g_error_matches(result.error, G_IO_ERROR, G_IO_ERROR_CANCELLED) ? "true" : "false",
                result.retainedSessionHandler ? "true" : "false",
                result.error ? g_quark_to_string(result.error->domain) : "", result.error ? result.error->code : 0);
    g_clear_error(&result.error);
    g_object_unref(session);
    g_object_unref(source);
    g_object_unref(database);
    return result.success && warmSuccess ? 0 : 1;
}
