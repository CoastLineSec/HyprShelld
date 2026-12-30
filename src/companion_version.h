#pragma once

#include <QRegularExpression>
#include <QString>

namespace HyprShelld {

// Stored observations remain readable even if that release cannot be
// qualified for a new connection. Keep the registry's numeric bounds.
inline bool validCompanionVersion(const QString &version)
{
    static const QRegularExpression versionPattern(QStringLiteral(
        "\\A(?:0|[1-9][0-9]{0,5})\\.(?:0|[1-9][0-9]{0,5})"
        "\\.(?:0|[1-9][0-9]{0,5})\\z"));
    return versionPattern.match(version).hasMatch();
}

} // namespace HyprShelld
