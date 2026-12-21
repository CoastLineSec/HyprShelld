#pragma once

#include <QStringView>

namespace HyprShelld {

struct TextStatistics {
    int words = 0;
    int characters = 0;
    int lines = 1;
    int paragraphs = 0;

    bool operator==(const TextStatistics &) const = default;
    [[nodiscard]] static TextStatistics count(QStringView text);
};

} // namespace HyprShelld
