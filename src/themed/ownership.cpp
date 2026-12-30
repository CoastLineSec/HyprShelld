#include "ownership.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace HyprShelld {
namespace {
QString record() {
  return QStandardPaths::writableLocation(
             QStandardPaths::GenericStateLocation) +
         "/hyprshelld/application-themes.json";
}

bool valid(const QString &value) {
  return value.isEmpty() || value == "default" || value == "prefer-light" ||
         value == "prefer-dark";
}
} // namespace

bool Ownership::load(const QString &identity) {
  backend = identity;
  QFile file(record());
  if (!file.exists())
    return true;
  if (!file.open(QIODevice::ReadOnly) || file.size() > 2048)
    return false;
  const auto data = QJsonDocument::fromJson(file.readAll()).object();
  if (data.value("version").toInt() != 1 ||
      data.value("backend").toString() != backend ||
      !data.value("previous").isString() || !data.value("last").isString() ||
      !data.value("pending").isString() || !data.value("restoring").isBool() ||
      !data.value("overridden").isBool())
    return false;
  previous = data.value("previous").toString();
  last = data.value("last").toString();
  pending = data.value("pending").toString();
  restoring = data.value("restoring").toBool();
  overridden = data.value("overridden").toBool();
  return valid(previous) && valid(last) && valid(pending) &&
         last != "default" && pending != "default" &&
         (!restoring || (!last.isEmpty() && pending.isEmpty()));
}

bool Ownership::save() const {
  const auto path = record();
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    return false;
  const QJsonObject data{{"version", 1},          {"backend", backend},
                         {"last", last},          {"previous", previous},
                         {"pending", pending},    {"overridden", overridden},
                         {"restoring", restoring}};
  QSaveFile file(path);
  const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
  return file.open(QIODevice::WriteOnly) &&
         file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
         file.write(bytes) == bytes.size() && file.commit();
}

bool Ownership::owns(const QString &current) const {
  return !overridden && !last.isEmpty() && current == last;
}

bool Ownership::settle(const QString &current) {
  if (overridden)
    return true;
  const bool interrupted = restoring || !pending.isEmpty();
  if (restoring && current == previous)
    last.clear();
  if (!pending.isEmpty() && current == pending)
    last = pending;
  pending.clear();
  restoring = false;
  if ((!last.isEmpty() && current != last) ||
      (interrupted && last.isEmpty() && current != previous))
    overridden = true;
  return (!interrupted && !overridden) || save();
}
} // namespace HyprShelld
