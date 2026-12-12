#pragma once

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QStringList>

namespace HyprShelld::SystemdTransientTypes {

struct Property final {
    QString name;
    QVariant value;
};

using Properties = QList<Property>;

struct AuxiliaryUnit final {
    QString name;
    Properties properties;
};

using AuxiliaryUnits = QList<AuxiliaryUnit>;

struct ExecCommand final {
    QString path;
    QStringList arguments;
    bool ignoreFailure = false;
};

using ExecCommands = QList<ExecCommand>;

inline QDBusArgument &operator<<(QDBusArgument &argument, const Property &property)
{
    argument.beginStructure();
    argument << property.name << QDBusVariant(property.value);
    argument.endStructure();
    return argument;
}

inline const QDBusArgument &operator>>(
    const QDBusArgument &argument,
    Property &property
)
{
    QDBusVariant value;
    argument.beginStructure();
    argument >> property.name >> value;
    argument.endStructure();
    property.value = value.variant();
    return argument;
}

inline QDBusArgument &operator<<(QDBusArgument &argument, const AuxiliaryUnit &unit)
{
    argument.beginStructure();
    argument << unit.name << unit.properties;
    argument.endStructure();
    return argument;
}

inline const QDBusArgument &operator>>(
    const QDBusArgument &argument,
    AuxiliaryUnit &unit
)
{
    argument.beginStructure();
    argument >> unit.name >> unit.properties;
    argument.endStructure();
    return argument;
}

inline QDBusArgument &operator<<(QDBusArgument &argument, const ExecCommand &command)
{
    argument.beginStructure();
    argument << command.path << command.arguments << command.ignoreFailure;
    argument.endStructure();
    return argument;
}

inline const QDBusArgument &operator>>(
    const QDBusArgument &argument,
    ExecCommand &command
)
{
    argument.beginStructure();
    argument >> command.path >> command.arguments >> command.ignoreFailure;
    argument.endStructure();
    return argument;
}

} // namespace HyprShelld::SystemdTransientTypes

Q_DECLARE_METATYPE(HyprShelld::SystemdTransientTypes::Property)
Q_DECLARE_METATYPE(HyprShelld::SystemdTransientTypes::Properties)
Q_DECLARE_METATYPE(HyprShelld::SystemdTransientTypes::AuxiliaryUnit)
Q_DECLARE_METATYPE(HyprShelld::SystemdTransientTypes::AuxiliaryUnits)
Q_DECLARE_METATYPE(HyprShelld::SystemdTransientTypes::ExecCommand)
Q_DECLARE_METATYPE(HyprShelld::SystemdTransientTypes::ExecCommands)

namespace HyprShelld::SystemdTransientTypes {

inline void registerTypes()
{
    static const bool registered = [] {
        qDBusRegisterMetaType<Property>();
        qDBusRegisterMetaType<Properties>();
        qDBusRegisterMetaType<AuxiliaryUnit>();
        qDBusRegisterMetaType<AuxiliaryUnits>();
        qDBusRegisterMetaType<ExecCommand>();
        qDBusRegisterMetaType<ExecCommands>();
        return true;
    }();
    Q_UNUSED(registered)
}

} // namespace HyprShelld::SystemdTransientTypes
