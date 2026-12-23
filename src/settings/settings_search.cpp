#include "settings_search.h"

#include "hyprland/catalog.h"
#include "settings_route_intent.h"

#include <QHash>
#include <QVariantMap>

namespace HyprShelld::Settings {
namespace {

using Searchd::SettingsRouteEntry;

QVariantMap resultForRoute(const SettingsRouteEntry &entry)
{
    const auto intent = resolveSettingsRouteIntent(entry.routeId, entry.anchorId);
    if (!intent)
        return {};
    return {
        {QStringLiteral("routeId"), entry.routeId},
        {QStringLiteral("anchorId"), entry.anchorId},
        {QStringLiteral("destination"), intent->destinationToken},
        {QStringLiteral("anchor"), intent->anchorToken},
        {QStringLiteral("title"), entry.title},
        {QStringLiteral("subtitle"), entry.subtitle},
        {QStringLiteral("iconName"), entry.iconName},
        {QStringLiteral("optionKey"), QString{}},
    };
}

bool containsWordPrefix(QStringView field, QStringView query)
{
    for (auto index = field.indexOf(query, 0, Qt::CaseInsensitive); index >= 0;
         index = field.indexOf(query, index + 1, Qt::CaseInsensitive)) {
        if (index == 0 || !field.at(index - 1).isLetterOrNumber())
            return true;
    }
    return false;
}

} // namespace

QVariantList SettingsSearch::query(const QString &text, const QVariantList &options) const
{
    const auto &catalog = Searchd::SettingsRouteCatalog::builtIn();
    const auto matches = catalog.query(text, Searchd::maximumSettingsRouteResults);
    if (matches.status != Searchd::SettingsRouteQueryStatus::Ready)
        return {};

    QVariantList results;
    results.reserve(matches.matches.size());
    for (const auto &match : matches.matches) {
        const auto row = resultForRoute(match.route);
        if (!row.isEmpty())
            results.append(row);
    }

    // Only Settings sees the active version's options. Route each one
    // through its existing, trusted module and filter by the catalog ID.
    const auto term = Searchd::normalizeSettingsRouteQuery(text);
    if (term.isEmpty() || options.isEmpty() || options.size() > Hyprland::maximumCatalogOptions)
        return results;

    QHash<QString, QVariantMap> modules;
    for (const auto &entry : catalog.entries()) {
        if (!entry.hyprlandModule.isEmpty())
            modules.insert(entry.hyprlandModule, resultForRoute(entry));
    }

    QVariantList related;
    const auto key = QString(term).replace(u':', u'.').replace(u'-', u'_');
    const auto words = QString(term).replace(u' ', u'_');
    for (const auto &value : options) {
        const auto option = value.toMap();
        const auto id = option.value(QStringLiteral("id")).toString();
        if (!id.startsWith(u"hyprland.") || id == u"hyprland.debug.manual_crash")
            continue;
        const auto module = option.value(QStringLiteral("module")).toString();
        auto row = modules.value(module);
        if (row.isEmpty())
            continue;

        const auto path = QString(id.sliced(9)).replace(u'-', u'_');
        const auto description = option.value(QStringLiteral("description")).toString();
        const bool exact = path == key || id == term;
        const bool named = exact || containsWordPrefix(path, key) ||
            containsWordPrefix(path, words);
        if (!named && (term.size() < 3 || !containsWordPrefix(description, term)))
            continue;
        row.insert(QStringLiteral("optionKey"), id);
        row.insert(QStringLiteral("title"), path);
        row.insert(QStringLiteral("subtitle"), description.simplified());
        if (exact)
            results.prepend(row);
        else if (named)
            results.append(row);
        else
            related.append(row);
    }
    results.append(related);
    return results;
}

} // namespace HyprShelld::Settings
