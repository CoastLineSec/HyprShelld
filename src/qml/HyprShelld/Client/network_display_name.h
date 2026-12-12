#pragma once

#include <QString>

namespace HyprShelld {

inline QString networkDisplayName(QString text)
{
    text.truncate(128);
    for (auto &character : text)
        if (character.category() == QChar::Other_Control || character.category() == QChar::Other_Format)
            character = QChar::Space;
    return text.simplified();
}

} // namespace HyprShelld
