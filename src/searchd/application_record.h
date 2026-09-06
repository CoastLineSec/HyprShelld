#pragma once

#include <QString>
#include <QStringList>
#include <QStringView>
#include <QVector>

namespace HyprShelld::Searchd {

// Search text uses Qt's deterministic Unicode compatibility normalization and
// case folding. Whitespace is collapsed so equivalent user input shares one
// query representation.
[[nodiscard]] QString normalizeApplicationSearchText(QStringView text);

class ApplicationAction final {
public:
  ApplicationAction(QString id, QString name, QString iconName = {});

  [[nodiscard]] const QString &id() const;
  [[nodiscard]] const QString &name() const;
  [[nodiscard]] const QString &iconName() const;

  friend bool operator==(const ApplicationAction &,
                         const ApplicationAction &) = default;

private:
  QString id_;
  QString name_;
  QString iconName_;
};

struct ApplicationRecordData final {
  QString desktopId;
  QString name;
  QString genericName;
  QString comment;
  QStringList keywords;
  QString iconName;
  QStringList freedesktopCategories;
  QVector<ApplicationAction> actions;
  bool terminal = false;
  bool dbusActivatable = false;
};

// The adapter constructs a complete record once. Consumers receive only
// const accessors, and all searchable fields are normalized at construction.
class ApplicationRecord final {
public:
  explicit ApplicationRecord(ApplicationRecordData data);

  [[nodiscard]] const QString &desktopId() const;
  [[nodiscard]] const QString &name() const;
  [[nodiscard]] const QString &genericName() const;
  [[nodiscard]] const QString &comment() const;
  [[nodiscard]] const QStringList &keywords() const;
  [[nodiscard]] const QString &iconName() const;
  [[nodiscard]] const QStringList &freedesktopCategories() const;
  [[nodiscard]] const QVector<ApplicationAction> &actions() const;
  [[nodiscard]] bool terminal() const;
  [[nodiscard]] bool dbusActivatable() const;

  [[nodiscard]] const QString &normalizedName() const;
  [[nodiscard]] const QString &normalizedGenericName() const;
  [[nodiscard]] const QStringList &normalizedKeywords() const;

  [[nodiscard]] const ApplicationAction *action(QStringView id) const;

  friend bool operator==(const ApplicationRecord &,
                         const ApplicationRecord &) = default;

private:
  QString desktopId_;
  QString name_;
  QString genericName_;
  QString comment_;
  QStringList keywords_;
  QString iconName_;
  QStringList freedesktopCategories_;
  QVector<ApplicationAction> actions_;
  bool terminal_ = false;
  bool dbusActivatable_ = false;
  QString normalizedName_;
  QString normalizedGenericName_;
  QStringList normalizedKeywords_;
};

} // namespace HyprShelld::Searchd
