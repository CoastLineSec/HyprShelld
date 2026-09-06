#pragma once

#include <QDBusArgument>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QtTypes>

namespace HyprShelld::Search1 {

struct ApplicationRow final {
  QString desktopId;
  QString name;
  QString genericName;
  QString comment;
  QString iconName;
  bool hasActions = false;

  friend bool operator==(const ApplicationRow &,
                         const ApplicationRow &) = default;
};

using ApplicationRows = QList<ApplicationRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const ApplicationRow &row) {
  argument.beginStructure();
  argument << row.desktopId << row.name << row.genericName << row.comment
           << row.iconName << row.hasActions;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       ApplicationRow &row) {
  argument.beginStructure();
  argument >> row.desktopId >> row.name >> row.genericName >> row.comment >>
      row.iconName >> row.hasActions;
  argument.endStructure();
  return argument;
}

struct ApplicationQueryRow final {
  QString desktopId;
  QString name;
  QString genericName;
  QString comment;
  QString iconName;
  bool hasActions = false;
  QString matchClass;
  QString matchField;

  friend bool operator==(const ApplicationQueryRow &,
                         const ApplicationQueryRow &) = default;
};

using ApplicationQueryRows = QList<ApplicationQueryRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const ApplicationQueryRow &row) {
  argument.beginStructure();
  argument << row.desktopId << row.name << row.genericName << row.comment
           << row.iconName << row.hasActions << row.matchClass
           << row.matchField;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       ApplicationQueryRow &row) {
  argument.beginStructure();
  argument >> row.desktopId >> row.name >> row.genericName >> row.comment >>
      row.iconName >> row.hasActions >> row.matchClass >> row.matchField;
  argument.endStructure();
  return argument;
}

struct ApplicationActionRow final {
  QString id;
  QString name;
  QString iconName;

  friend bool operator==(const ApplicationActionRow &,
                         const ApplicationActionRow &) = default;
};

using ApplicationActionRows = QList<ApplicationActionRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const ApplicationActionRow &row) {
  argument.beginStructure();
  argument << row.id << row.name << row.iconName;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       ApplicationActionRow &row) {
  argument.beginStructure();
  argument >> row.id >> row.name >> row.iconName;
  argument.endStructure();
  return argument;
}

struct FilesystemSkippedCount final {
  QString code;
  qulonglong count = 0;

  friend bool operator==(const FilesystemSkippedCount &,
                         const FilesystemSkippedCount &) = default;
};

using FilesystemSkippedCounts = QList<FilesystemSkippedCount>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const FilesystemSkippedCount &row) {
  argument.beginStructure();
  argument << row.code << row.count;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       FilesystemSkippedCount &row) {
  argument.beginStructure();
  argument >> row.code >> row.count;
  argument.endStructure();
  return argument;
}

// One bounded, path-free health row for a configured filesystem root. The
// configured index is resolved against Config1 on the client side; Search1
// never exports the configured path as runtime authority.
struct FilesystemRootHealthRow final {
  uint configuredRootIndex = 0;
  QString status;
  qulonglong indexedFiles = 0;
  qulonglong indexedFolders = 0;
  qulonglong watchedDirectories = 0;

  friend bool operator==(const FilesystemRootHealthRow &,
                         const FilesystemRootHealthRow &) = default;
};

using FilesystemRootHealthRows = QList<FilesystemRootHealthRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const FilesystemRootHealthRow &row) {
  argument.beginStructure();
  argument << row.configuredRootIndex << row.status << row.indexedFiles
           << row.indexedFolders << row.watchedDirectories;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       FilesystemRootHealthRow &row) {
  argument.beginStructure();
  argument >> row.configuredRootIndex >> row.status >> row.indexedFiles >>
      row.indexedFolders >> row.watchedDirectories;
  argument.endStructure();
  return argument;
}

struct FilesystemResultRow final {
  QString resultId;
  QString name;
  QString displayLocation;
  QString relativeParent;
  QString kind;
  qlonglong sizeBytes = 0;
  qlonglong modificationTimeNanoseconds = 0;
  QString matchField;
  QString excerpt;

  friend bool operator==(const FilesystemResultRow &,
                         const FilesystemResultRow &) = default;
};

using FilesystemResultRows = QList<FilesystemResultRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const FilesystemResultRow &row) {
  argument.beginStructure();
  argument << row.resultId << row.name << row.displayLocation
           << row.relativeParent << row.kind << row.sizeBytes
           << row.modificationTimeNanoseconds << row.matchField << row.excerpt;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       FilesystemResultRow &row) {
  argument.beginStructure();
  argument >> row.resultId >> row.name >> row.displayLocation >>
      row.relativeParent >> row.kind >> row.sizeBytes >>
      row.modificationTimeNanoseconds >> row.matchField >> row.excerpt;
  argument.endStructure();
  return argument;
}

struct FilesystemActionRow final {
  QString id;
  QString name;

  friend bool operator==(const FilesystemActionRow &,
                         const FilesystemActionRow &) = default;
};

// A Settings result carries only bounded presentation fields plus an opaque
// caller/request-bound capability. Route and anchor identities remain inside
// Searchd and are resolved only by ActivateSettingsResult.
struct SettingsResultRow final {
  QString resultId;
  QString title;
  QString subtitle;
  QString iconName;
  QString matchClass;
  QString matchField;

  friend bool operator==(const SettingsResultRow &,
                         const SettingsResultRow &) = default;
};

using SettingsResultRows = QList<SettingsResultRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const SettingsResultRow &row) {
  argument.beginStructure();
  argument << row.resultId << row.title << row.subtitle << row.iconName
           << row.matchClass << row.matchField;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       SettingsResultRow &row) {
  argument.beginStructure();
  argument >> row.resultId >> row.title >> row.subtitle >> row.iconName >>
      row.matchClass >> row.matchField;
  argument.endStructure();
  return argument;
}

using FilesystemActionRows = QList<FilesystemActionRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const FilesystemActionRow &row) {
  argument.beginStructure();
  argument << row.id << row.name;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       FilesystemActionRow &row) {
  argument.beginStructure();
  argument >> row.id >> row.name;
  argument.endStructure();
  return argument;
}

} // namespace HyprShelld::Search1

Q_DECLARE_METATYPE(HyprShelld::Search1::ApplicationRow)
Q_DECLARE_METATYPE(HyprShelld::Search1::ApplicationRows)
Q_DECLARE_METATYPE(HyprShelld::Search1::ApplicationQueryRow)
Q_DECLARE_METATYPE(HyprShelld::Search1::ApplicationQueryRows)
Q_DECLARE_METATYPE(HyprShelld::Search1::ApplicationActionRow)
Q_DECLARE_METATYPE(HyprShelld::Search1::ApplicationActionRows)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemSkippedCount)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemSkippedCounts)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemRootHealthRow)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemRootHealthRows)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemResultRow)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemResultRows)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemActionRow)
Q_DECLARE_METATYPE(HyprShelld::Search1::FilesystemActionRows)
Q_DECLARE_METATYPE(HyprShelld::Search1::SettingsResultRow)
Q_DECLARE_METATYPE(HyprShelld::Search1::SettingsResultRows)
