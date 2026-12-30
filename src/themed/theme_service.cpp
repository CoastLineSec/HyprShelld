#include "theme_service.h"
#include "ownership.h"

#include <QDBusReply>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
const QString config = "org.hyprshelld.Config1";
const QString configPath = "/org/hyprshelld/Config1";
const QString properties = "org.freedesktop.DBus.Properties";
const QString portal = "org.freedesktop.portal.Desktop";
const QString gtk = "org.freedesktop.impl.portal.desktop.gtk";
const QString portalPath = "/org/freedesktop/portal/desktop";
const QString settings = "org.freedesktop.portal.Settings";
const QString group = "org.freedesktop.appearance";
const QString key = "color-scheme";

QString scheme(const QVariant &value) {
  if (value.metaType().id() != QMetaType::UInt)
    return "unknown";
  switch (value.toUInt()) {
  case 0:
    return "none";
  case 1:
    return "dark";
  case 2:
    return "light";
  default:
    return "unknown";
  }
}

QString eligible(const QVariantMap &state) {
  const auto effective = state.value("EffectiveAppearanceMode").toString();
  if (effective != "light" && effective != "dark")
    return {};
  const auto mode = state.value("AppearanceMode").toString();
  if (mode == effective)
    return effective;
  const auto source = state.value("AppearanceAutomationSource").toString();
  const auto status = state.value("AppearanceAutomationStatus").toString();
  if (mode == "automatic" &&
      (source == "schedule" || source == "night-light") &&
      (status == "ready" || status == "no-transition") &&
      state.value("ScheduledAppearanceMode").toString() == effective)
    return effective;
  return {};
}
} // namespace

ThemeService::ThemeService(QDBusConnection bus) : bus_(std::move(bus)) {
  settle_.setSingleShot(true);
  deadline_.setSingleShot(true);
  connect(&settle_, &QTimer::timeout, this, [this] { refresh(); });
  connect(&deadline_, &QTimer::timeout, this, &ThemeService::queue);
  connect(&preference_, &DesktopPreference::changed, this,
          &ThemeService::queue);
}

void ThemeService::start() {
  auto *watcher = new QDBusServiceWatcher(this);
  watcher->setConnection(bus_);
  watcher->setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
  watcher->setWatchedServices({config, portal, gtk, "ca.desrt.dconf"});
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this](const QString &name, const QString &, const QString &) {
            if (name == portal || name == gtk) {
              awaiting_.clear();
              deadline_.stop();
            }
            queue();
          });
  bus_.connect(config, configPath, properties, "PropertiesChanged", this,
               SLOT(configChanged(QString, QVariantMap, QStringList)));
  bus_.connect(
      portal, portalPath, settings, "SettingChanged", this,
      SLOT(portalChanged(QString, QString, QDBusVariant, QDBusMessage)));
  refresh();
}

void ThemeService::queue() { settle_.start(60); }

void ThemeService::configChanged(const QString &iface,
                                 const QVariantMap &changed,
                                 const QStringList &invalidated) {
  if (iface != config)
    return;
  for (const auto &name :
       {"ApplicationThemesEnabled", "AppearanceMode", "EffectiveAppearanceMode",
        "AppearanceAutomationSource", "ScheduledAppearanceMode",
        "AppearanceAutomationStatus"}) {
    if (changed.contains(name) || invalidated.contains(name)) {
      queue();
      return;
    }
  }
}

void ThemeService::portalChanged(const QString &name, const QString &setting,
                                 const QDBusVariant &value,
                                 const QDBusMessage &message) {
  if (name != group || setting != key || message.service() != portalOwner_)
    return;
  if (scheme(value.variant()) == awaiting_) {
    awaiting_.clear();
    if (!restoring_)
      deadline_.stop();
  }
  queue();
}

// All calls are bounded and run in the independent writer. Resolve well-known
// names without activation and address each observation to its unique owner.
QString ThemeService::owner(const QString &name) const {
  auto call = QDBusMessage::createMethodCall(
      "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
      "GetNameOwner");
  call << name;
  return QDBusReply<QString>(bus_.call(call, QDBus::Block, 500)).value();
}

QVariantMap ThemeService::saved(const QString &peer) const {
  if (peer.isEmpty())
    return {};
  auto call =
      QDBusMessage::createMethodCall(peer, configPath, properties, "GetAll");
  call << config;
  const QDBusReply<QVariantMap> reply = bus_.call(call, QDBus::Block, 750);
  if (!reply.isValid())
    return {};
  const auto values = reply.value();
  QVariantMap result;
  for (const auto &key :
       {"ApplicationThemesEnabled", "AppearanceMode", "EffectiveAppearanceMode",
        "AppearanceAutomationSource", "ScheduledAppearanceMode",
        "AppearanceAutomationStatus", "Revision"})
    result.insert(key, values.value(key));
  return result;
}

QString ThemeService::read(const QString &peer, bool implementation) const {
  if (peer.isEmpty())
    return "unknown";
  auto call = QDBusMessage::createMethodCall(
      peer, portalPath,
      implementation ? QString("org.freedesktop.impl.portal.Settings")
                     : settings,
      implementation ? "Read" : "ReadOne");
  call << group << key;
  const QDBusReply<QDBusVariant> reply = bus_.call(call, QDBus::Block, 750);
  return reply.isValid() ? scheme(reply.value().variant()) : QString("unknown");
}

void ThemeService::report(const QString &state, const QString &message,
                          bool retry, bool restore) {
  const QVariantMap next{{"enabled", enabled_}, {"desktop", desktop_},
                         {"status", state},     {"message", message},
                         {"canRetry", retry},   {"canRestore", restore}};
  if (next != status_) {
    status_ = next;
    emit StatusChanged();
  }
}

void ThemeService::Restore() {
  if (status_.value("canRestore").toBool())
    refresh(Action::Restore);
}

void ThemeService::Retry() {
  if (status_.value("canRetry").toBool())
    refresh(Action::Retry);
}

void ThemeService::refresh(Action action) {
  const auto peer = owner(config);
  const auto state = saved(peer);
  portalOwner_ = owner(portal);
  desktop_ = read(portalOwner_, false);
  enabled_ = state.value("ApplicationThemesEnabled").toBool();
  if (state.value("ApplicationThemesEnabled").metaType().id() !=
          QMetaType::Bool ||
      state.value("Revision").metaType().id() != QMetaType::ULongLong)
    return report("waiting", tr("Waiting for saved appearance settings."));

  const bool follows = state.value("AppearanceMode") == "automatic" &&
                       state.value("AppearanceAutomationSource") == "desktop";
  const auto desired = eligible(state);
  const bool restoring = action == Action::Restore && !enabled_;
  if (enabled_ && restoring_) {
    restoring_ = false;
    awaiting_.clear();
    deadline_.stop();
  }
  const auto gtkOwner = owner(gtk);
  const auto unavailable = [this](const QString &message) {
    report(enabled_ ? "unavailable" : "disabled", message, enabled_);
  };
  if (enabled_ && follows)
    return report(
        desktop_ == "unknown" ? "unavailable" : "following",
        desktop_ == "unknown"
            ? tr("Waiting for the desktop preference. Nothing is shared.")
        : desktop_ == "none"
            ? tr("The desktop has no preference. The shell uses Dark as a "
                 "fallback.")
            : tr("Automatic follows the desktop without changing it."));
  if (enabled_ && desired.isEmpty())
    return report("waiting", tr("Waiting for a valid saved schedule. Fallback "
                                "colors are not shared."));
  if (desktop_ == "unknown" || gtkOwner.isEmpty() ||
      !DesktopPreference::gtkRoute())
    return unavailable(
        tr("The GTK Settings portal could not be verified on Hyprland."));
  if (!preference_.open())
    return unavailable(
        tr("The desktop color scheme needs a compatible settings schema."));
  if (!preference_.writable())
    return unavailable(tr("The desktop color scheme is read-only."));
  const auto backend = preference_.backend();
  if (backend != "DConfSettingsBackend" && backend != "GKeyfileSettingsBackend")
    return unavailable(
        tr("A persistent desktop settings backend is required."));
  const auto user = preference_.userValue();
  const auto value = preference_.value();
  const auto current = value == "default"        ? QString("none")
                       : value == "prefer-light" ? QString("light")
                       : value == "prefer-dark"  ? QString("dark")
                                                 : QString("unknown");
  const auto failure =
      tr("Could not verify the saved recovery record. No changes were made.");
  Ownership record;
  if (!record.load(backend) || !record.settle(user))
    return report("error", failure);
  if (action == Action::Retry) {
    awaiting_.clear();
    deadline_.stop();
    writeFailed_ = false;
  }
  if (!enabled_ && !restoring) {
    observed_.clear();
    if (restoring_ && !writeFailed_) {
      if (current != desktop_ || read(gtkOwner, true) != desktop_ ||
          !awaiting_.isEmpty()) {
        if (deadline_.isActive())
          return report("verifying",
                        tr("Checking the restored desktop preference."));
        return report("error",
                      tr("The previous value was restored, but the desktop "
                         "portal did not confirm the change."));
      }
      restoring_ = false;
      deadline_.stop();
    }
    return report("disabled",
                  (writeFailed_ && restoring_)
                      ? tr("Restoration failed. Check the desktop preference.")
                      : tr("Application preferences are left unchanged."),
                  false, record.owns(user));
  }
  if (restoring && !record.owns(user))
    return report("disabled",
                  tr("The desktop preference changed. It was left untouched."));
  if (enabled_ && action != Action::Retry && !record.overridden &&
      !observed_.isEmpty() && observed_ != value) {
    // Even when opting in required no write, a later manual choice must
    // survive a writer restart. It does not grant us restoration rights.
    record.overridden = true;
    if (!record.save())
      return report("error", failure);
  }
  if (enabled_ && action != Action::Retry && record.overridden)
    return report("overridden",
                  tr("The desktop preference changed outside HyprShelld. "
                     "Resume sharing to use the saved shell mode."),
                  true);
  if (writeFailed_ && !restoring)
    return report("error",
                  tr("The desktop rejected the change. Check the preference "
                     "and try again."),
                  true);

  if (current != desktop_ || read(gtkOwner, true) != desktop_)
    return unavailable(
        tr("The desktop and GTK portal disagree. No further change was made."));
  if (enabled_ && current == desired) {
    if (record.overridden && action == Action::Retry) {
      record = Ownership{backend};
      if (!record.save())
        return report("error", failure);
    }
    observed_ = value;
    if (awaiting_ == desired) {
      if (deadline_.isActive())
        return report("verifying",
                      tr("Waiting for the portal to announce the change."));
      return report(
          "error",
          tr("The portal read matches, but it did not announce the change."),
          true);
    }
    return report("synced",
                  tr("The desktop portal confirms the saved appearance."));
  }

  if (enabled_ && (record.last.isEmpty() || record.overridden)) {
    record = Ownership{backend};
    record.previous = user;
  }
  const auto target = restoring ? record.previous : "prefer-" + desired;
  record.pending = restoring ? QString() : target;
  record.restoring = restoring;
  // Recheck after provider calls and before using a cached decision. In
  // particular, a schedule transition need not advance the saved revision.
  if (owner(gtk) != gtkOwner || owner(portal) != portalOwner_ ||
      saved(peer) != state || owner(config) != peer ||
      preference_.userValue() != user) {
    queue();
    return report("waiting",
                  tr("The desktop changed. Checking the latest settings."));
  }
  if (!record.save())
    return report("error", failure);
  restoring_ = restoring;
  if (preference_.userValue() != user || !preference_.writable() ||
      !preference_.write(target)) {
    writeFailed_ = true;
    return report("error", tr("Could not change the desktop preference."),
                  enabled_, restoring);
  }
  writeFailed_ = false;
  observed_ = preference_.value();
  if (!record.settle(preference_.userValue()))
    return report(
        "error",
        tr("The desktop changed. Recovery information needs verification."));
  const auto written = observed_ == "prefer-light"  ? QString("light")
                       : observed_ == "prefer-dark" ? QString("dark")
                                                    : QString("none");
  awaiting_ = desktop_ == written ? QString() : written;
  deadline_.start(1800);
  report("verifying", tr("Checking the desktop portal."));
  queue();
}
} // namespace HyprShelld
