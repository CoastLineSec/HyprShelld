#pragma once

#include <libecal/libecal.h>

#include <QDate>
#include <QTimeZone>
#include <QVariantMap>

#include <functional>

namespace HyprShelld::Calendar {

bool matchesLocalSource(ESource *source);

enum class ReadFailure { None, Query, Series };
struct RangeRead {
    ReadFailure failure = ReadFailure::None;
    int unsupported = 0;
    bool limited = false;
};

// The end date is exclusive. A failed series invalidates this source's result.
RangeRead readOccurrences(ECalClient *client, QDate start, QDate end, const QTimeZone &zone,
                          qsizetype limit, GCancellable *cancellable, GError **error,
                          const std::function<void(const QString &, const QVariantMap &)> &visit);

}
