#include "desktop_appearance_observer.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <utility>

namespace HyprShelld {
namespace {
const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
const QString path = QStringLiteral("/org/freedesktop/portal/desktop");
const QString settings = QStringLiteral("org.freedesktop.portal.Settings");
const QString appearance = QStringLiteral("org.freedesktop.appearance");
const QString colorScheme = QStringLiteral("color-scheme");
constexpr int timeoutMs = 2000;
} // namespace

DesktopAppearanceObserver::Source
DesktopAppearanceObserver::sourceForEnvironment(const QString &theme,
                                                const QString &desktop) {
  // Qt's generic Unix theme and qt6ct 0.11 inherit Unknown. Only the explicit
  // portal theme has a qualified portal -> colorScheme mapping on Hyprland;
  // its unknown-value base theme is generic. Other platform themes may derive
  // colors from different inputs and must not be approximated by this portal.
  if (desktop.compare(QStringLiteral("Hyprland"), Qt::CaseInsensitive) != 0)
    return Source::Unknown;
  if (theme.compare(QStringLiteral("xdgdesktopportal"), Qt::CaseInsensitive) ==
          0 ||
      theme.compare(QStringLiteral("flatpak"), Qt::CaseInsensitive) == 0 ||
      theme.compare(QStringLiteral("snap"), Qt::CaseInsensitive) == 0)
    return Source::Portal;
  return Source::Unknown;
}

DesktopAppearanceObserver::DesktopAppearanceObserver(QDBusConnection connection,
                                                     Source source,
                                                     QObject *parent)
    : QObject(parent), connection_(std::move(connection)), source_(source) {}

DesktopAppearanceObserver::~DesktopAppearanceObserver() {
  if (!owner_.isEmpty())
    connection_.disconnect(
        owner_, path, settings, QStringLiteral("SettingChanged"), this,
        SLOT(settingChanged(QString, QString, QDBusVariant, QDBusMessage)));
}

void DesktopAppearanceObserver::start() {
  if (started_ || source_ != Source::Portal)
    return;
  started_ = true;
  watcher_ = new QDBusServiceWatcher(
      portal, connection_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher_, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this](const QString &, const QString &, const QString &owner) {
            changeOwner(owner);
          });
  auto request = QDBusMessage::createMethodCall(
      QStringLiteral("org.freedesktop.DBus"),
      QStringLiteral("/org/freedesktop/DBus"),
      QStringLiteral("org.freedesktop.DBus"), QStringLiteral("GetNameOwner"));
  request.setArguments({portal});
  request.setAutoStartService(false);
  const auto generation = generation_;
  auto *pending = new QDBusPendingCallWatcher(
      connection_.asyncCall(request, timeoutMs), this);
  pending_ = pending;
  connect(pending, &QDBusPendingCallWatcher::finished, this,
          [this, generation](QDBusPendingCallWatcher *call) {
            const QDBusPendingReply<QString> reply = *call;
            if (pending_ == call)
              pending_.clear();
            call->deleteLater();
            if (generation != generation_)
              return;
            if (!reply.isError() &&
                reply.value().startsWith(QLatin1Char(':')) &&
                reply.value().size() <= 255)
              changeOwner(reply.value());
          });
}

void DesktopAppearanceObserver::changeOwner(const QString &owner) {
  ++generation_;
  if (pending_) {
    delete pending_.data();
    pending_.clear();
  }
  if (!owner_.isEmpty())
    connection_.disconnect(
        owner_, path, settings, QStringLiteral("SettingChanged"), this,
        SLOT(settingChanged(QString, QString, QDBusVariant, QDBusMessage)));
  owner_ = owner;
  setUnknown();
  if (owner_.isEmpty())
    return;
  connection_.connect(
      owner_, path, settings, QStringLiteral("SettingChanged"), this,
      SLOT(settingChanged(QString, QString, QDBusVariant, QDBusMessage)));
  readPreference();
}

void DesktopAppearanceObserver::readPreference() {
  auto request = QDBusMessage::createMethodCall(owner_, path, settings,
                                                QStringLiteral("ReadOne"));
  request.setArguments({appearance, colorScheme});
  request.setAutoStartService(false);
  const auto generation = generation_;
  auto *pending = new QDBusPendingCallWatcher(
      connection_.asyncCall(request, timeoutMs), this);
  pending_ = pending;
  connect(pending, &QDBusPendingCallWatcher::finished, this,
          [this, generation](QDBusPendingCallWatcher *call) {
            const QDBusPendingReply<QDBusVariant> reply = *call;
            if (pending_ == call)
              pending_.clear();
            call->deleteLater();
            if (generation != generation_)
              return;
            if (reply.isError())
              setUnknown();
            else
              setValue(reply.value().variant());
          });
}

void DesktopAppearanceObserver::settingChanged(const QString &group,
                                               const QString &key,
                                               const QDBusVariant &value,
                                               const QDBusMessage &message) {
  if (message.service() != owner_ || owner_.isEmpty() || group != appearance ||
      key != colorScheme)
    return;
  ++generation_;
  if (pending_) {
    delete pending_.data();
    pending_.clear();
  }
  setValue(value.variant());
}

void DesktopAppearanceObserver::setValue(const QVariant &value) {
  QString next;
  if (value.metaType().id() == QMetaType::UInt) {
    if (value.toUInt() == 1)
      next = QStringLiteral("dark");
    else if (value.toUInt() == 2)
      next = QStringLiteral("light");
  }
  if (mode_ == next)
    return;
  mode_ = next;
  emit modeChanged();
}

void DesktopAppearanceObserver::setUnknown() { setValue(QVariant{}); }

} // namespace HyprShelld
