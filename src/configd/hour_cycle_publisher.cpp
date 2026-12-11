#include <gio/gio.h>

#include "hour_cycle_publisher.h"
#include "config/time_preferences.h"

#include <QFileInfo>

#include <utility>

namespace HyprShelld {
namespace {
constexpr auto schemaId = "org.gnome.desktop.interface";
constexpr auto key = "clock-format";
constexpr auto executable = "/usr/bin/gsettings";

GSettings *openSettings() {
  auto *source = g_settings_schema_source_get_default();
  if (!source) return nullptr;
  g_autoptr(GSettingsSchema) schema = g_settings_schema_source_lookup(source, schemaId, true);
  if (!schema || g_strcmp0(g_settings_schema_get_path(schema), "/org/gnome/desktop/interface/") ||
      !g_settings_schema_has_key(schema, key))
    return nullptr;
  g_autoptr(GSettingsSchemaKey) definition = g_settings_schema_get_key(schema, key);
  if (!g_variant_type_equal(g_settings_schema_key_get_value_type(definition), G_VARIANT_TYPE_STRING))
    return nullptr;
  for (const auto *cycle : {"12h", "24h"}) {
    g_autoptr(GVariant) value = g_variant_ref_sink(g_variant_new_string(cycle));
    if (!g_settings_schema_key_range_check(definition, value)) return nullptr;
  }
  return g_settings_new_full(schema, nullptr, nullptr);
}
} // namespace

HourCyclePublisher::HourCyclePublisher(QObject *parent) : QObject(parent) {
  // The writer waits for the backend to flush in a separate process. A blocked
  // or failed session service must never stall a configd preference save.
  writer_.setProgram(QString::fromLatin1(executable));
  writer_.setStandardOutputFile(QProcess::nullDevice());
  writer_.setStandardErrorFile(QProcess::nullDevice());
  deadline_.setSingleShot(true);
  settle_.setSingleShot(true);
  connect(&deadline_, &QTimer::timeout, &writer_, &QProcess::kill);
  connect(&settle_, &QTimer::timeout, this, [this] { finished(observed() == target_); });
  connect(&writer_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error == QProcess::FailedToStart) finished(false);
  });
  connect(&writer_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
    deadline_.stop();
    if (exit != QProcess::NormalExit || code != 0) finished(false);
    else if (observed() == target_) finished(true);
    // File-backed settings may deliver their change notification after exit.
    else settle_.start(1000);
  });
}

HourCyclePublisher::~HourCyclePublisher() {
  writer_.disconnect(this);
  if (writer_.state() != QProcess::NotRunning) {
    writer_.kill();
    writer_.waitForFinished(1000);
  }
  if (settings_) {
    g_signal_handlers_disconnect_by_data(settings_, this);
    g_object_unref(settings_);
  }
}

bool HourCyclePublisher::available() {
  if (!QFileInfo(QString::fromLatin1(executable)).isExecutable()) return false;
  if (settings_) return true;
  settings_ = openSettings();
  if (!settings_) return false;
  const auto notify = +[](GSettings *, const gchar *, gpointer data) {
    static_cast<HourCyclePublisher *>(data)->backendChanged();
  };
  g_signal_connect(settings_, "changed::clock-format", G_CALLBACK(notify), this);
  g_signal_connect(settings_, "writable-changed::clock-format", G_CALLBACK(notify), this);
  return true;
}

QString HourCyclePublisher::observed() const {
  g_autofree gchar *value = g_settings_get_string(settings_, key);
  return QString::fromUtf8(value);
}

bool HourCyclePublisher::writable() {
  return available() && g_settings_is_writable(settings_, key);
}

QString HourCyclePublisher::status(bool enabled, const QString &cycle) {
  if (!available()) return QStringLiteral("unavailable");
  if (!g_settings_is_writable(settings_, key)) return QStringLiteral("read-only");
  if (!enabled) return QStringLiteral("off");
  if (!target_.isEmpty()) return QStringLiteral("sharing");
  if (observed() == cycle) return QStringLiteral("shared");
  return failed_ ? QStringLiteral("failed") : QStringLiteral("different");
}

void HourCyclePublisher::backendChanged() {
  if (settle_.isActive() && observed() == target_) finished(true);
  else emit changed();
}

void HourCyclePublisher::publish(const QString &cycle) {
  if (!TimePreferences::isValidHourCycle(cycle)) return;
  if (!target_.isEmpty()) {
    // Only the last explicitly saved choice can follow an in-flight write.
    pending_ = cycle == target_ ? QString{} : cycle;
    return;
  }
  failed_ = false;
  if (writable() && observed() != cycle) {
    target_ = cycle;
    writer_.setArguments({QStringLiteral("set"), QString::fromLatin1(schemaId),
                          QString::fromLatin1(key), cycle});
    deadline_.start(5000);
    writer_.start(QIODevice::ReadOnly);
  }
  emit changed();
}

void HourCyclePublisher::stop() {
  // A dispatched write may already have reached the desktop. Never issue an
  // inverse write or another queued update after the user opts out.
  pending_.clear();
  failed_ = false;
  emit changed();
}

void HourCyclePublisher::finished(bool success) {
  deadline_.stop();
  settle_.stop();
  target_.clear();
  failed_ = !success;
  if (!pending_.isEmpty()) publish(std::exchange(pending_, {}));
  else emit changed();
}

} // namespace HyprShelld
