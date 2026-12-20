#include "gio_search_uri_opener.h"
#include "application_scope.h"

// Qt's signal access-specifier macro conflicts with GDBusSignalInfo::signals.
#ifdef signals
#undef signals
#endif
#include <gio/gio.h>

namespace HyprShelld::Searchd {
namespace {

[[nodiscard]] bool supportedUri(const QUrl &uri) {
  return uri.isValid() && !uri.isRelative() &&
         (uri.scheme() == QStringLiteral("https") ||
          uri.scheme() == QStringLiteral("file"));
}

[[nodiscard]] SearchUriOpenStatus statusForError(const GError *error) {
  if (error && (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND) ||
                g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED))) {
    return SearchUriOpenStatus::HandlerUnavailable;
  }
  return SearchUriOpenStatus::Rejected;
}

} // namespace

SearchUriOpenStatus GioSearchUriOpener::open(const QUrl &uri) {
  if (!supportedUri(uri))
    return SearchUriOpenStatus::Rejected;
  const auto encoded = uri.toEncoded(QUrl::FullyEncoded);
  GError *error = nullptr;
  g_autoptr(GAppLaunchContext) context = g_app_launch_context_new();
  watchApplicationLaunches(context);
  const auto accepted =
      g_app_info_launch_default_for_uri(encoded.constData(), context, &error);
  const auto result =
      accepted ? SearchUriOpenStatus::Accepted : statusForError(error);
  g_clear_error(&error);
  return result;
}

SearchUriOpenStatus GioSearchUriOpener::reveal(const QUrl &uri) {
  if (!supportedUri(uri) || uri.scheme() != QStringLiteral("file"))
    return SearchUriOpenStatus::Rejected;

  GError *error = nullptr;
  GDBusConnection *connection =
      g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
  if (!connection) {
    const auto result = statusForError(error);
    g_clear_error(&error);
    return result;
  }

  const auto encoded = uri.toEncoded(QUrl::FullyEncoded);
  const char *uris[] = {encoded.constData(), nullptr};
  GVariant *reply = g_dbus_connection_call_sync(
      connection, "org.freedesktop.FileManager1",
      "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1",
      "ShowItems", g_variant_new("(^ass)", uris, ""), nullptr,
      G_DBUS_CALL_FLAGS_NONE, 3000, nullptr, &error);
  g_object_unref(connection);
  if (!reply) {
    const auto result = statusForError(error);
    g_clear_error(&error);
    return result;
  }
  g_variant_unref(reply);
  return SearchUriOpenStatus::Accepted;
}

} // namespace HyprShelld::Searchd
