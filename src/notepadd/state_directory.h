#pragma once

#include <QDir>
#include <QStandardPaths>

namespace HyprShelld {

inline QString notepaddStateDirectory()
{
    const auto base = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return base.startsWith('/') ? QDir::cleanPath(base + "/hyprshelld/notepadd") : QString{};
}

} // namespace HyprShelld
