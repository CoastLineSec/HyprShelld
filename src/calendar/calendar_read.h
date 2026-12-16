#pragma once

#include <libecal/libecal.h>

#include <QDate>
#include <QTimeZone>
#include <QVariantMap>

#include <functional>

namespace HyprShelld::Calendar {

// Calendard and the agenda must agree on source identity and the current
// managed backend receipt. The agenda admits only actively shared sources.
bool validAccountSources(const QVariantList &sources);
bool validSharedAgendaSource(const QVariantMap &descriptor);
bool sourceMatches(ESource *source, const QVariantMap &descriptor);
EClient *connectCalendar(ESource *source, GCancellable *cancellable, GError **error);
bool backendAdmitted(ECalClient *client, const QVariantMap &descriptor);
QString sourceColor(ESource *source, const QVariantMap &descriptor);
bool isSelectedCalendar(ESourceRegistry *registry, ESource *source);

bool matchesLocalSource(ESource *source);
bool isPrivateLocalCalendar(ESource *source);
bool canCreateLocalCalendar(ESourceRegistry *registry);
bool isSelectedLocalCalendar(ESourceRegistry *registry, ESource *source);
QString agendaDeleteToken(QDate day, const QVariantMap &event);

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
