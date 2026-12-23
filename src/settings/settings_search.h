#pragma once

#include <QObject>
#include <QVariantList>

namespace HyprShelld::Settings {

class SettingsSearch final : public QObject {
    Q_OBJECT

public:
    using QObject::QObject;

    // Pass the active compositor catalog, never its current values.
    Q_INVOKABLE QVariantList query(
        const QString &text,
        const QVariantList &options = {}
    ) const;
};

} // namespace HyprShelld::Settings
