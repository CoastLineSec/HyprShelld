#pragma once

#include <QList>
#include <QPoint>
#include <QString>

#include <atomic>

namespace HyprShelld::FindPattern {

struct Query {
    QString text, pattern;
    int start = 0, end = -1;
    bool caseSensitive = false, wholeWord = false, regex = false;
};

struct Result {
    QList<QPoint> matches;
    QString error;
};

struct Replacement {
    QString text, error;
    int count = 0, next = 0;
};

// All offsets refer to UTF-16 code units in the full document. A match
// covers [x, y). For replacement, -1 selects all matches.
[[nodiscard]] Result search(const Query &query, const std::atomic_bool &cancel);
[[nodiscard]] Replacement replace(const Query &query, const QString &replacement, int index,
                                  const std::atomic_bool &cancel);

} // namespace HyprShelld::FindPattern
