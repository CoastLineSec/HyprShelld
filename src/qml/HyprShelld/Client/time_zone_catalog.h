#pragma once

#include <QDateTime>
#include <QLocale>
#include <QTimeZone>
#include <QVariantList>
#include <QVariantMap>

namespace HyprShelld {

// The timedate1 list limits selectable zones. A representative city is useful
// for browsing, but is never a boundary for automatic location decisions.
class TimeZoneCatalog {
public:
    TimeZoneCatalog() = default;
    TimeZoneCatalog(const QStringList &ids, const QLocale &locale);
    [[nodiscard]] bool contains(const QString &id) const;
    [[nodiscard]] bool isEmpty() const { return rows_.isEmpty(); }
    [[nodiscard]] QVariantList search(const QString &text, const QDateTime &now) const;
    [[nodiscard]] QVariantMap preview(const QString &id, const QDateTime &now) const;
    [[nodiscard]] QVariantMap zoneAt(double latitude, double longitude) const;

private:
    struct Entry {
        QTimeZone zone;
        QVariantMap fields;
        QString searchText;
        QVariantMap describe(const QDateTime &now) const;
    };

    QLocale locale_;
    QList<Entry> rows_;
    QHash<QString, qsizetype> index_;
};

} // namespace HyprShelld
