#include <gio/gio.h>

#include "desktop_preference.h"

#include <QDir>
#include <QStandardPaths>

namespace HyprShelld {
namespace {
constexpr auto key = "color-scheme";
constexpr auto settingsInterface = "org.freedesktop.impl.portal.Settings";

QStringList entries(GKeyFile *file, const char *group, const char *name) {
  g_auto(GStrv) strings =
      g_key_file_get_string_list(file, group, name, nullptr, nullptr);
  QStringList result;
  for (int i = 0; strings && strings[i]; ++i)
    result.append(QString::fromUtf8(strings[i]).trimmed());
  return result;
}

// Only accept a route we can positively identify. Matching color values alone
// are not evidence that GTK is the provider for this desktop.
bool selectsGtk(const QString &file) {
  g_autoptr(GKeyFile) routes = g_key_file_new();
  if (!g_key_file_load_from_file(routes, QFile::encodeName(file).constData(),
                                 G_KEY_FILE_NONE, nullptr))
    return false;
  const auto *entry =
      g_key_file_has_key(routes, "preferred", settingsInterface, nullptr)
          ? settingsInterface
          : "default";
  for (const auto &id : entries(routes, "preferred", entry)) {
    if (id == "none" || id == "*" || id.contains('/') || id.isEmpty())
      return false;
    const auto path = "/usr/share/xdg-desktop-portal/portals/" + id + ".portal";
    g_autoptr(GKeyFile) backend = g_key_file_new();
    if (!g_key_file_load_from_file(backend, QFile::encodeName(path).constData(),
                                   G_KEY_FILE_NONE, nullptr))
      return false;
    if (entries(backend, "portal", "Interfaces").contains(settingsInterface))
      return id == "gtk" &&
             entries(backend, "portal", "DBusName") ==
                 QStringList{"org.freedesktop.impl.portal.desktop.gtk"};
  }
  return false;
}
} // namespace

bool DesktopPreference::gtkRoute() {
  if (qEnvironmentVariable("XDG_CURRENT_DESKTOP")
          .compare("Hyprland", Qt::CaseInsensitive) != 0)
    return false;
  auto directories =
      QStandardPaths::standardLocations(QStandardPaths::GenericConfigLocation);
  directories << "/etc/xdg" << "/etc";
  directories.append(
      QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation));
  directories << "/usr/share";
  directories.removeDuplicates();
  for (const auto &base : directories) {
    for (const auto *name : {"hyprland-portals.conf", "portals.conf"}) {
      const auto path = base + "/xdg-desktop-portal/" + name;
      if (QFileInfo::exists(path))
        return selectsGtk(path);
    }
  }
  return false;
}

DesktopPreference::~DesktopPreference() {
  if (settings_) {
    g_signal_handlers_disconnect_by_data(settings_, this);
    g_object_unref(settings_);
  }
}

bool DesktopPreference::open() {
  if (settings_)
    return true;
  auto *source = g_settings_schema_source_get_default();
  if (!source)
    return false;
  g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(
      source, "org.gnome.desktop.interface", true);
  if (!schema ||
      g_strcmp0(g_settings_schema_get_path(schema),
                "/org/gnome/desktop/interface/") ||
      !g_settings_schema_has_key(schema, key))
    return false;
  g_autoptr(GSettingsSchemaKey) definition =
      g_settings_schema_get_key(schema, key);
  if (!g_variant_type_equal(g_settings_schema_key_get_value_type(definition),
                            G_VARIANT_TYPE_STRING))
    return false;
  for (auto *choice : {"default", "prefer-dark", "prefer-light"}) {
    g_autoptr(GVariant) v = g_variant_ref_sink(g_variant_new_string(choice));
    if (!g_settings_schema_key_range_check(definition, v))
      return false;
  }
  settings_ = g_settings_new_full(schema, nullptr, nullptr);
  auto notify = +[](GSettings *, const gchar *, gpointer data) {
    emit static_cast<DesktopPreference *>(data)->changed();
  };
  g_signal_connect(settings_, "changed::color-scheme", G_CALLBACK(notify),
                   this);
  g_signal_connect(settings_, "writable-changed::color-scheme",
                   G_CALLBACK(notify), this);
  return true;
}

QString DesktopPreference::backend() const {
  g_autoptr(GObject) backend = nullptr;
  g_object_get(settings_, "backend", &backend, nullptr);
  return backend ? QString::fromUtf8(G_OBJECT_TYPE_NAME(backend)) : QString();
}

bool DesktopPreference::writable() const {
  return g_settings_is_writable(settings_, key);
}

QString DesktopPreference::value() const {
  g_autofree gchar *v = g_settings_get_string(settings_, key);
  return QString::fromUtf8(v);
}

QString DesktopPreference::userValue() const {
  g_autoptr(GVariant) v = g_settings_get_user_value(settings_, key);
  return v ? QString::fromUtf8(g_variant_get_string(v, nullptr)) : QString();
}

bool DesktopPreference::write(const QString &target) {
  if (target.isEmpty())
    g_settings_reset(settings_, key);
  else if (!g_settings_set_string(settings_, key, target.toUtf8().constData()))
    return false;
  g_settings_sync();
  return userValue() == target;
}
} // namespace HyprShelld
