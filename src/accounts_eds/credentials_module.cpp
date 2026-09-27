#include <libedataserver/libedataserver.h>

// This module is a wake-up adapter, not a password provider. Accountsd retains
// the grant/vault authority and authenticates the exact qualified EDS backend.
// Compatible EDS clients must never fall back to prompting for or storing an
// independent copy of a HyprShelld account password.
struct HsdCredentials { ESourceCredentialsProviderImpl parent; };
struct HsdCredentialsClass { ESourceCredentialsProviderImplClass parent; };
G_DEFINE_DYNAMIC_TYPE(HsdCredentials, hsd_credentials, E_TYPE_SOURCE_CREDENTIALS_PROVIDER_IMPL)

static gboolean canProcess(ESourceCredentialsProviderImpl *, ESource *source)
{
    if (!e_source_has_extension(source, E_SOURCE_EXTENSION_CALENDAR)
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION)
        || !e_source_has_extension(source, E_SOURCE_EXTENSION_WEBDAV_BACKEND)) return FALSE;
    auto *calendar = E_SOURCE_BACKEND(e_source_get_extension(source, E_SOURCE_EXTENSION_CALENDAR));
    auto *authentication = E_SOURCE_AUTHENTICATION(e_source_get_extension(source, E_SOURCE_EXTENSION_AUTHENTICATION));
    return g_strcmp0(e_source_backend_get_backend_name(calendar), "caldav") == 0
        && g_strcmp0(e_source_authentication_get_method(authentication), "HyprShelld") == 0;
}

static gboolean unsupported(ESourceCredentialsProviderImpl *) { return FALSE; }

static gboolean lookup(ESourceCredentialsProviderImpl *provider, ESource *source,
    GCancellable *cancellable, ENamedParameters **credentials, GError **error)
{
    *credentials = nullptr;
    if (!canProcess(provider, source)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "Not a HyprShelld calendar source");
        return FALSE;
    }
    if (g_cancellable_set_error_if_cancelled(cancellable, error)) return FALSE;
    const char *uid = e_source_get_uid(source);
    if (!uid || !g_uuid_string_is_valid(uid)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid HyprShelld calendar source");
        return FALSE;
    }
    GError *failure = nullptr;
    auto *connection = g_bus_get_sync(G_BUS_TYPE_SESSION, cancellable, &failure);
    GVariant *reply = nullptr;
    if (connection) {
        reply = g_dbus_connection_call_sync(connection, "org.hyprshelld.Accounts1",
            "/org/hyprshelld/Accounts1", "org.hyprshelld.Accounts1", "RequestCalendarAuthentication",
            g_variant_new("(s)", uid), G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE,
            5000, cancellable, &failure);
        g_object_unref(connection);
    }
    gboolean accepted = FALSE;
    if (reply) { g_variant_get(reply, "(b)", &accepted); g_variant_unref(reply); }
    const bool cancelled = failure && g_error_matches(failure, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&failure);
    // EDS treats cancellation as a terminated lookup without emitting another
    // credential challenge. Authentication proceeds independently in Accountsd.
    // Returning an empty successful credential set would overwrite real auth.
    g_set_error_literal(error, G_IO_ERROR,
        accepted || cancelled ? G_IO_ERROR_CANCELLED : G_IO_ERROR_PERMISSION_DENIED,
        accepted ? "Calendar authentication delegated to HyprShelld"
                 : cancelled ? "Calendar authentication request cancelled"
                             : "Calendar authentication is unavailable; review Online Accounts");
    return FALSE;
}

static void hsd_credentials_class_init(HsdCredentialsClass *klass)
{
    auto *provider = E_SOURCE_CREDENTIALS_PROVIDER_IMPL_CLASS(klass);
    provider->can_process = canProcess;
    provider->can_store = unsupported;
    provider->can_prompt = unsupported;
    provider->lookup_sync = lookup;
}
static void hsd_credentials_class_finalize(HsdCredentialsClass *) {}
static void hsd_credentials_init(HsdCredentials *) {}

extern "C" G_MODULE_EXPORT void e_module_load(GTypeModule *module)
{ hsd_credentials_register_type(module); }
extern "C" G_MODULE_EXPORT void e_module_unload(GTypeModule *) {}
