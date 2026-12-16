#include "hyprtoolkit_sync.h"

#include "config_service.h"

#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

namespace HyprShelld {
namespace {
const QString service = QStringLiteral("org.hyprshelld.Color1");
const QString objectPath = QStringLiteral("/org/hyprshelld/Color1");
}

HyprtoolkitSync::HyprtoolkitSync(ConfigService &config, QDBusConnection bus, const QString &path)
    : QObject(&config), config_(config), bus_(std::move(bus)), file_(path) {
  connect(&config_, &ConfigService::publicationInputsChanged, this, &HyprtoolkitSync::invalidate);
  auto *watcher = new QDBusServiceWatcher(service, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
          [this](const QString &, const QString &, const QString &owner) {
            owner_ = owner;
            invalidate();
            if (!owner.isEmpty()) observe();
          });
  bus_.connect(service, objectPath, service, QStringLiteral("SnapshotChanged"),
               this, SLOT(paletteChanged(QString,QDBusMessage)));
  observe();
}

void HyprtoolkitSync::invalidate() {
  ++observation_;
  preview_.clear();
  writeError_.clear();
  emit changed();
}

void HyprtoolkitSync::observe() {
  const auto serial = ++observation_;
  auto request = QDBusMessage::createMethodCall(owner_.isEmpty() ? service : owner_,
                                               objectPath, service, QStringLiteral("GetSnapshot"));
  request.setAutoStartService(false);
  auto *call = new QDBusPendingCallWatcher(bus_.asyncCall(request, 3000), this);
  connect(call, &QDBusPendingCallWatcher::finished, this, [this, call, serial] {
    const QDBusPendingReply<QString> reply = *call;
    call->deleteLater();
    if (serial != observation_ || reply.isError()) return;
    owner_ = reply.reply().service();
    accept(reply.value());
  });
}

void HyprtoolkitSync::paletteChanged(const QString &json, const QDBusMessage &message) {
  if (!owner_.isEmpty() && owner_ != message.service()) return;
  ++observation_;
  owner_ = message.service();
  accept(json);
}

void HyprtoolkitSync::accept(const QString &json) {
  // A wallpaper extraction may finish after the user changed mode or style.
  // Only publish an accepted, saved palette for the same Config1 revision.
  const auto data = ColorSettings::parseObject(json, 512 * 1024);
  const auto mode = config_.effectiveAppearanceMode();
  if (!data || data->value("schemaVersion").toInt() != 1 ||
      data->value("algorithmVersion").toInt() != Colors::AlgorithmVersion ||
      data->value("inputRevision").toString() != QString::number(config_.revision()) ||
      data->value("mode").toString() != mode || data->value("status").toString() != "ready") {
    invalidate();
    return;
  }
  const auto palettes = Colors::pairFromObject(data->value("palettes").toObject());
  if (!palettes) {
    invalidate();
    return;
  }
  preview_ = hyprtoolkitTheme(mode == "light" ? palettes->light : palettes->dark,
                              config_.controlStyle(), config_.fontFamily(), config_.iconTheme());
  writeError_ = file_.synchronize(preview_);
  emit changed();
}

QVariantMap HyprtoolkitSync::status() const {
  auto result = file_.status(preview_);
  if (result.value("error").toString().isEmpty() && result.value("enabled").toBool()
      && !result.value("current").toBool())
    result["error"] = writeError_;
  return result;
}

QString HyprtoolkitSync::setEnabled(bool enabled, const QString &token) {
  writeError_ = file_.setEnabled(enabled, preview_, token);
  emit changed();
  return writeError_;
}

} // namespace HyprShelld
