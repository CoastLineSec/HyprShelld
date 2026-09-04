#pragma once

#include <QDBusArgument>
#include <QList>
#include <QMetaType>
#include <QString>
#include <QtTypes>

namespace HyprShelld::Launcher1 {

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

struct QueryRow final {
  QString desktopId;
  QString name;
  QString genericName;
  QString comment;
  QString iconName;
  bool hasActions = false;
  QString matchClass;
  QString matchField;

  friend bool operator==(const QueryRow &, const QueryRow &) = default;
};

using QueryRows = QList<QueryRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument, const QueryRow &row) {
  argument.beginStructure();
  argument << row.desktopId << row.name << row.genericName << row.comment
           << row.iconName << row.hasActions << row.matchClass
           << row.matchField;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       QueryRow &row) {
  argument.beginStructure();
  argument >> row.desktopId >> row.name >> row.genericName >> row.comment >>
      row.iconName >> row.hasActions >> row.matchClass >> row.matchField;
  argument.endStructure();
  return argument;
}

struct ActionRow final {
  QString id;
  QString name;
  QString iconName;

  friend bool operator==(const ActionRow &, const ActionRow &) = default;
};

using ActionRows = QList<ActionRow>;

inline QDBusArgument &operator<<(QDBusArgument &argument,
                                 const ActionRow &row) {
  argument.beginStructure();
  argument << row.id << row.name << row.iconName;
  argument.endStructure();
  return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument,
                                       ActionRow &row) {
  argument.beginStructure();
  argument >> row.id >> row.name >> row.iconName;
  argument.endStructure();
  return argument;
}

} // namespace HyprShelld::Launcher1

Q_DECLARE_METATYPE(HyprShelld::Launcher1::ApplicationRow)
Q_DECLARE_METATYPE(HyprShelld::Launcher1::ApplicationRows)
Q_DECLARE_METATYPE(HyprShelld::Launcher1::QueryRow)
Q_DECLARE_METATYPE(HyprShelld::Launcher1::QueryRows)
Q_DECLARE_METATYPE(HyprShelld::Launcher1::ActionRow)
Q_DECLARE_METATYPE(HyprShelld::Launcher1::ActionRows)
