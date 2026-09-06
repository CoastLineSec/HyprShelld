#include "application_record.h"

#include <utility>

namespace HyprShelld::Searchd {

QString normalizeApplicationSearchText(const QStringView text) {
  return text.toString()
      .normalized(QString::NormalizationForm_KC)
      .toCaseFolded()
      .normalized(QString::NormalizationForm_KC)
      .simplified();
}

ApplicationAction::ApplicationAction(QString id, QString name, QString iconName)
    : id_(std::move(id)), name_(std::move(name)),
      iconName_(std::move(iconName)) {}

const QString &ApplicationAction::id() const { return id_; }

const QString &ApplicationAction::name() const { return name_; }

const QString &ApplicationAction::iconName() const { return iconName_; }

ApplicationRecord::ApplicationRecord(ApplicationRecordData data)
    : desktopId_(std::move(data.desktopId)), name_(std::move(data.name)),
      genericName_(std::move(data.genericName)),
      comment_(std::move(data.comment)), keywords_(std::move(data.keywords)),
      iconName_(std::move(data.iconName)),
      freedesktopCategories_(std::move(data.freedesktopCategories)),
      actions_(std::move(data.actions)), terminal_(data.terminal),
      dbusActivatable_(data.dbusActivatable),
      normalizedName_(normalizeApplicationSearchText(name_)),
      normalizedGenericName_(normalizeApplicationSearchText(genericName_)) {
  normalizedKeywords_.reserve(keywords_.size());
  for (const auto &keyword : keywords_) {
    normalizedKeywords_.append(normalizeApplicationSearchText(keyword));
  }
}

const QString &ApplicationRecord::desktopId() const { return desktopId_; }

const QString &ApplicationRecord::name() const { return name_; }

const QString &ApplicationRecord::genericName() const { return genericName_; }

const QString &ApplicationRecord::comment() const { return comment_; }

const QStringList &ApplicationRecord::keywords() const { return keywords_; }

const QString &ApplicationRecord::iconName() const { return iconName_; }

const QStringList &ApplicationRecord::freedesktopCategories() const {
  return freedesktopCategories_;
}

const QVector<ApplicationAction> &ApplicationRecord::actions() const {
  return actions_;
}

bool ApplicationRecord::terminal() const { return terminal_; }

bool ApplicationRecord::dbusActivatable() const { return dbusActivatable_; }

const QString &ApplicationRecord::normalizedName() const {
  return normalizedName_;
}

const QString &ApplicationRecord::normalizedGenericName() const {
  return normalizedGenericName_;
}

const QStringList &ApplicationRecord::normalizedKeywords() const {
  return normalizedKeywords_;
}

const ApplicationAction *ApplicationRecord::action(const QStringView id) const {
  for (const auto &candidate : actions_) {
    if (candidate.id() == id)
      return &candidate;
  }
  return nullptr;
}

} // namespace HyprShelld::Searchd
