#pragma once

#include <QDate>
#include <QDateTime>
#include <QTimeZone>
#include <QVariantMap>
#include <QSet>

typedef struct _ICalComponent ICalComponent;
typedef struct _ECalClient ECalClient;
typedef struct _GCancellable GCancellable;

namespace HyprShelld::Calendar {

inline constexpr auto LocalSourceUid = "io.github.coastlinesec.hyprshelld.calendar.local";
inline constexpr qsizetype EventDisplayLimit = 10000;

struct EventResult {
    QVariantMap event;
    QString error;
};
struct OccurrenceResult {
    QVariantList events;
    QString error;
    bool limited = false;
};

// Returned components are owned by the caller (g_object_unref).
ICalComponent *buildEvent(const QVariantMap &draft, ICalComponent *original,
                         const QTimeZone &zone, QString *error);
EventResult projectEvent(ICalComponent *component, const QTimeZone &zone);
QString eventRevision(ICalComponent *component);
QString seriesRevision(const QList<ICalComponent *> &components);
QString recurrenceId(ICalComponent *component);
QVariantMap recurrenceSettings(ICalComponent *component, const QTimeZone &zone);
OccurrenceResult expandSeries(const QList<ICalComponent *> &components, QDate start, QDate end,
                              const QTimeZone &zone, ECalClient *client, GCancellable *cancellable,
                              qsizetype limit = EventDisplayLimit);
ICalComponent *occurrenceComponent(ICalComponent *master, const QString &rid,
                                  ECalClient *client, QString *error, GCancellable *cancellable = nullptr);
bool validRange(QDate start, QDate end);
// Retain failed-source projections without growing the display cache beyond
// its bound. This never alters the events stored by Evolution Data Server.
QVariantList mergeEventProjection(const QVariantList &fresh, const QVariantList &previous,
                                 const QSet<QString> &retainedSources, const QSet<QString> &readSources,
                                 bool *limited);

}
