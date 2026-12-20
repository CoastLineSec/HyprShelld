#include "application_scope.h"

#include <gio/gio.h>
#include <sys/pidfd.h>
#include <systemd/sd-login.h>
#include <unistd.h>

namespace HyprShelld::Searchd {
namespace {

void launched(GAppLaunchContext *, GAppInfo *, GVariant *data, gpointer) {
  gint32 pid = 0;
  if (data && g_variant_lookup(data, "pid", "i", &pid))
    separateLaunchedApplication(pid);
}

} // namespace

void watchApplicationLaunches(GAppLaunchContext *context) {
  g_signal_connect(context, "launched", G_CALLBACK(launched), nullptr);
}

void separateLaunchedApplication(pid_t pid) {
  if (pid <= 0 || pid == getpid())
    return;

  // Only move a process which still belongs to Search. In particular, leave
  // D-Bus activation and applications managed by other services alone.
  const int fd = pidfd_open(pid, 0);
  if (fd < 0)
    return;
  g_autoptr(GUnixFDList) descriptors = g_unix_fd_list_new_from_array(&fd, 1);
  g_autofree char *unit = nullptr;
  if (sd_pidfd_get_user_unit(fd, &unit) < 0 ||
      g_strcmp0(unit, "hyprshelld-searchd.service") != 0)
    return;

  g_autoptr(GDBusConnection) bus =
      g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  if (!bus || !(g_dbus_connection_get_capabilities(bus) &
                G_DBUS_CAPABILITY_FLAGS_UNIX_FD_PASSING))
    return;

  // Pass the same process handle to systemd. The child may exit before the
  // manager sees the request, so never retry by numeric PID or relaunch it.
  g_autofree char *id = g_uuid_string_random();
  g_autofree char *name = g_strdup_printf("app-hyprshelld-%s.scope", id);
  GVariantBuilder properties;
  g_variant_builder_init(&properties, G_VARIANT_TYPE("a(sv)"));
  g_variant_builder_add(&properties, "(sv)", "Slice",
                        g_variant_new_string("app.slice"));
  g_variant_builder_add(&properties, "(sv)", "CollectMode",
                        g_variant_new_string("inactive-or-failed"));
  GVariant *handle = g_variant_new_handle(0);
  g_variant_builder_add(&properties, "(sv)", "PIDFDs",
                        g_variant_new_array(G_VARIANT_TYPE_HANDLE, &handle, 1));
  g_autoptr(GVariant) reply = g_dbus_connection_call_with_unix_fd_list_sync(
      bus, "org.freedesktop.systemd1", "/org/freedesktop/systemd1",
      "org.freedesktop.systemd1.Manager", "StartTransientUnit",
      g_variant_new("(ssa(sv)a(sa(sv)))", name, "fail", &properties, nullptr),
      G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NO_AUTO_START, 1000, descriptors,
      nullptr, nullptr, nullptr);
  if (!reply)
    g_warning("Could not assign a launched application to its own user scope");
}

} // namespace HyprShelld::Searchd
