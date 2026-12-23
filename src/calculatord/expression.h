#pragma once

#include <QString>

namespace HyprShelld::Calculator {

struct Result {
    QString value;
    QString error;
    bool approximate = false;
};

// Returns a locale-independent decimal that can be used as input again.
Result evaluate(const QString &expression, int precision = 16, bool degrees = true);

} // namespace HyprShelld::Calculator
