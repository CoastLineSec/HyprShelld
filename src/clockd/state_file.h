#pragma once

#include "application/private_state_file.h"
#include <algorithm>

namespace HyprShelld::Clock::StateFile {
using PrivateState::read;
using PrivateState::write;

inline bool validLabel(const QString &label)
{
    return label.size() <= 80 && label.isValidUtf16() &&
           std::none_of(label.cbegin(), label.cend(), [](QChar c) {
               return c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
                      c == QChar::ParagraphSeparator;
           });
}

} // namespace HyprShelld::Clock::StateFile
