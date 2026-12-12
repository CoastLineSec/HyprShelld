#include "nm_ip_fields.h"
#include "dns_domain.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QMap>
#include <vector>
#include <algorithm>
#include <stdexcept>

namespace HyprShelld::NmIp {
namespace {
    void require(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    QString ip(const QString& s, bool v6)
    {
        if (!v6) {
            const auto octets = s.split('.');
            require(octets.size() == 4, "Enter a dotted IPv4 address.");
            for (const auto& octet : octets) {
                bool ok = false;
                const auto n = octet.toUInt(&ok);
                require(ok && n <= 255 && QString::number(n) == octet, "Invalid IPv4 address.");
            }
        }
        const QHostAddress addr(s);
        require(!s.isEmpty() && !s.contains('%') && !s.contains(QChar::Null)
                && addr.protocol() == (v6 ? QAbstractSocket::IPv6Protocol : QAbstractSocket::IPv4Protocol),
            "Enter an IP address from the correct address family.");
        return addr.toString();
    }

    struct Prefix {
        QString address;
        guint32 bits;
    };
    Prefix cidr(const QString& s, bool v6, bool destination)
    {
        const auto parts = s.split('/');
        require(parts.size() == 2, "An address or destination needs a prefix length.");
        const QString address = ip(parts[0], v6);
        bool ok = false;
        uint prefix = parts[1].toUInt(&ok);
        require(
            ok && QString::number(prefix) == parts[1] && prefix <= (v6 ? 128u : 32u) && (destination || prefix > 0),
            "Invalid IP prefix length.");
        if (destination)
            require(QHostAddress::parseSubnet(s).first == QHostAddress(address),
                "Enter a route destination with the host bits cleared.");
        return { address, prefix };
    }

    guint32 number(GVariant* map, const char* name)
    {
        auto n = field(map, name);
        require(n && g_variant_is_of_type(n.get(), G_VARIANT_TYPE_UINT32),
            "NetworkManager returned an invalid prefix or metric.");
        return g_variant_get_uint32(n.get());
    }

    QString rowText(GVariant* row, bool route)
    {
        QString value = text(row, route ? "dest" : "address") + '/' + QString::number(number(row, "prefix"));
        if (route) {
            const QString via = text(row, "next-hop");
            if (!via.isEmpty())
                value += " via " + via;
            if (field(row, "metric"))
                value += " metric " + QString::number(number(row, "metric"));
        }
        return value;
    }

    QJsonArray rows(GVariant* dict, bool route)
    {
        QJsonArray result;
        auto entries = field(dict, route ? "route-data" : "address-data");
        if (entries) {
            for (gsize i = 0; i < g_variant_n_children(entries.get()); ++i) {
                Variant row(g_variant_get_child_value(entries.get(), i));
                result.append(rowText(row.get(), route));
            }
        }
        return result;
    }

    QJsonArray dns(GVariant* dict)
    {
        QJsonArray result;
        auto entries = field(dict, "dns-data");
        if (entries) {
            for (gsize i = 0; i < g_variant_n_children(entries.get()); ++i) {
                Variant server(g_variant_get_child_value(entries.get(), i));
                result.append(QString::fromUtf8(g_variant_get_string(server.get(), nullptr)));
            }
        } else {
            auto old = field(dict, "dns");
            require(!old || !g_variant_n_children(old.get()),
                "This NetworkManager DNS representation needs its native editor.");
        }
        return result;
    }

    QJsonArray stringArray(GVariant* dict, const char* key)
    {
        QJsonArray result;
        auto list = field(dict, key);
        if (list) {
            GVariantIter iterator;
            g_variant_iter_init(&iterator, list.get());
            const char* value;
            while (g_variant_iter_next(&iterator, "&s", &value))
                result.append(QString::fromUtf8(value));
        }
        return result;
    }

    QStringList checkedStrings(const QJsonValue& value)
    {
        require(value.isArray() && value.toArray().size() <= 128, "Invalid address, DNS or route list.");
        QStringList out;
        for (const auto& item : value.toArray()) {
            require(item.isString() && item.toString().size() <= 512 && !item.toString().contains(QChar::Null)
                    && !out.contains(item.toString()),
                "Entries must be unique, nonempty network values.");
            out.append(item.toString());
        }
        return out;
    }

    GVariant* newRow(const QString& entry, bool v6, bool route)
    {
        const auto parts = entry.split(' ', Qt::SkipEmptyParts);
        require(!parts.isEmpty(), "Enter an address or route.");
        const Prefix prefix = cidr(parts[0], v6, route);
        QString via;
        guint32 metric = 0;
        bool hasMetric = false;
        int i = 1;
        if (route && parts.value(i) == "via") {
            via = ip(parts.value(i + 1), v6);
            i += 2;
        }
        if (route && parts.value(i) == "metric") {
            metric = parts.value(i + 1).toUInt(&hasMetric);
            require(hasMetric && QString::number(metric) == parts.value(i + 1), "Invalid route metric.");
            i += 2;
        }
        require(i == parts.size(), "Use a route destination followed by an optional via address and metric.");
        GVariantDict dict;
        g_variant_dict_init(&dict, nullptr);
        g_variant_dict_insert(&dict, route ? "dest" : "address", "s", prefix.address.toUtf8().constData());
        g_variant_dict_insert(&dict, "prefix", "u", prefix.bits);
        if (!via.isEmpty())
            g_variant_dict_insert(&dict, "next-hop", "s", via.toUtf8().constData());
        if (hasMetric)
            g_variant_dict_insert(&dict, "metric", "u", metric);
        return g_variant_dict_end(&dict);
    }

    // Keep the original dictionaries of unchanged entries. They can contain route
    // table, source, scope or label attributes that the simple editor does not show.
    Variant editedRows(GVariant* dict, const QStringList& entries, bool v6, bool route)
    {
        const char* key = route ? "route-data" : "address-data";
        auto original = field(dict, key);
        QMap<QString, GVariant*> keep;
        std::vector<Variant> source;
        if (original) {
            for (gsize i = 0; i < g_variant_n_children(original.get()); ++i) {
                source.emplace_back(g_variant_get_child_value(original.get(), i));
                auto* row = source.back().get();
                const QString name = rowText(row, route);
                require(!keep.contains(name),
                    "This profile has overlapping advanced entries. Use its NetworkManager editor.");
                const int simple
                    = 2 + int(route && bool(field(row, "next-hop"))) + int(route && bool(field(row, "metric")));
                require(entries.contains(name) || int(g_variant_n_children(row)) == simple,
                    "This entry has additional NetworkManager attributes. Edit it with its native editor.");
                keep.insert(name, row);
            }
        }
        g_autoptr(GVariantBuilder) builder = g_variant_builder_new(G_VARIANT_TYPE("aa{sv}"));
        for (const QString& entry : entries)
            g_variant_builder_add_value(builder, keep.contains(entry) ? keep.value(entry) : newRow(entry, v6, route));
        return Variant(g_variant_ref_sink(g_variant_builder_end(builder)));
    }

    Variant editFamily(GVariant* original, const QJsonObject& before, const QJsonObject& next, bool v6)
    {
        const QString method = next.value("method").toString();
        require(method == "manual" || method == "auto" || method == "disabled",
            "Unsupported address configuration method.");
        const auto addresses = checkedStrings(next.value("addresses"));
        const auto routes = checkedStrings(next.value("routes"));
        const auto servers = checkedStrings(next.value("dns"));
        require(next.value("gateway").isString() && next.value("autoDns").isBool(),
            "Invalid gateway or automatic DNS preference.");
        const QString gateway = next.value("gateway").toString();
        require(method != "manual" || !addresses.isEmpty(), "A manual family needs at least one address.");
        require(method != "disabled"
                || (addresses.isEmpty() && routes.isEmpty() && servers.isEmpty() && gateway.isEmpty()),
            "Remove the addresses, routes and DNS servers for a disabled family.");
        if (!gateway.isEmpty())
            ip(gateway, v6);
        g_autoptr(GVariantDict) dict = g_variant_dict_new(original);
        g_variant_dict_insert(dict, "method", "s", method.toUtf8().constData());
        g_variant_dict_insert(dict, "ignore-auto-dns", "b", !next.value("autoDns").toBool());
        g_variant_dict_remove(dict, "gateway");
        if (!gateway.isEmpty())
            g_variant_dict_insert(dict, "gateway", "s", gateway.toUtf8().constData());

        for (const bool route : { false, true }) {
            const char* name = route ? "routes" : "addresses";
            const char* modern = route ? "route-data" : "address-data";
            if (field(original, modern) || before.value(name) != next.value(name))
                g_variant_dict_remove(dict, name);
            if (before.value(name) != next.value(name)) {
                auto items = editedRows(original, route ? routes : addresses, v6, route);
                g_variant_dict_insert_value(dict, modern, items.get());
            }
        }
        if (field(original, "dns-data") || before.value("dns") != next.value("dns"))
            g_variant_dict_remove(dict, "dns");
        if (before.value("dns") != next.value("dns")) {
            g_autoptr(GVariantBuilder) builder = g_variant_builder_new(G_VARIANT_TYPE_STRING_ARRAY);
            for (const QString& server : servers)
                g_variant_builder_add(builder, "s", ip(server, v6).toUtf8().constData());
            g_variant_dict_insert_value(dict, "dns-data", g_variant_builder_end(builder));
        }
        // Older clients omitted domains. Preserve them unless explicitly edited.
        if (next.contains("domains") && before.value("domains") != next.value("domains")) {
            const auto domains = checkedStrings(next.value("domains"));
            require(method != "disabled" || domains.isEmpty(), "Disabled families cannot configure DNS domains.");
            g_autoptr(GVariantBuilder) builder = g_variant_builder_new(G_VARIANT_TYPE_STRING_ARRAY);
            for (const auto& domain : domains) {
                require(validDnsDomain(domain), "Invalid DNS search or routing domain.");
                g_variant_builder_add(builder, "s", domain.toUtf8().constData());
            }
            g_variant_dict_insert_value(dict, "dns-search", g_variant_builder_end(builder));
        }
        return Variant(g_variant_ref_sink(g_variant_dict_end(dict)));
    }
}

Variant field(GVariant* dict, const char* key)
{
    return Variant(g_variant_lookup_value(dict, key, nullptr));
}
QString text(GVariant* dict, const char* key)
{
    auto value = field(dict, key);
    if (!value)
        return { };
    return QString::fromUtf8(g_variant_get_string(value.get(), nullptr));
}

QJsonObject readConfig(GVariant* settings)
{
    QJsonObject result;
    for (const char* family : { "ipv4", "ipv6" }) {
        auto properties = field(settings, family);
        require(bool(properties), "The connection has no editable IPv4 or IPv6 settings.");
        auto* dict = properties.get();
        const QString method = text(dict, "method");
        require(method == "manual" || method == "auto" || method == "disabled",
            "This connection uses an advanced addressing method. Edit it with NetworkManager.");
        auto ignore = field(dict, "ignore-auto-dns");
        result.insert(family,
            QJsonObject { { "method", method }, { "addresses", rows(dict, false) }, { "routes", rows(dict, true) },
                { "gateway", text(dict, "gateway") }, { "dns", dns(dict) }, { "domains", stringArray(dict, "dns-search") },
                { "autoDns", !ignore || !g_variant_get_boolean(ignore.get()) } });
    }
    return result;
}

QJsonObject readPreferences(GVariant* settings)
{
    auto connection = field(settings, "connection");
    require(bool(connection), "Missing NetworkManager connection settings.");
    auto metered = field(connection.get(), "metered");
    auto priority = field(connection.get(), "autoconnect-priority");
    return {{"name", text(connection.get(), "id")}, {"metered", metered ? int(g_variant_get_int32(metered.get())) : 0},
            {"priority", priority ? int(g_variant_get_int32(priority.get())) : 0}};
}

Variant editPreferences(GVariant* settings, const QJsonObject& next)
{
    const auto id = next.value("name").toString();
    const auto metered = next.value("metered").toInt(-1);
    const auto priority = next.value("priority").toInt(-1000);
    require(next.size() == 3 && !id.trimmed().isEmpty() && id.toUtf8().size() <= 255
            && std::none_of(id.cbegin(), id.cend(), [](QChar c){ return c.category() == QChar::Other_Control; })
            && metered >= 0 && metered <= 2 && priority >= -999 && priority <= 999,
            "Invalid NetworkManager profile name, metering or connection priority.");
    g_autoptr(GVariantBuilder) result = g_variant_builder_new(G_VARIANT_TYPE("a{sa{sv}}"));
    GVariantIter iter;
    g_variant_iter_init(&iter, settings);
    const char* name;
    GVariant* props;
    while (g_variant_iter_next(&iter, "{&s@a{sv}}", &name, &props)) {
        Variant row(props);
        if (!strcmp(name, "connection")) {
            g_autoptr(GVariantDict) dict = g_variant_dict_new(row.get());
            g_variant_dict_insert(dict, "id", "s", id.toUtf8().constData());
            g_variant_dict_insert(dict, "metered", "i", gint32(metered));
            g_variant_dict_insert(dict, "autoconnect-priority", "i", gint32(priority));
            row.reset(g_variant_ref_sink(g_variant_dict_end(dict)));
        }
        g_variant_builder_add(result, "{s@a{sv}}", name, row.release());
    }
    return Variant(g_variant_ref_sink(g_variant_builder_end(result)));
}

QJsonObject restoredConfig(
    const QJsonObject& before, const QJsonObject& trial, const QJsonObject& current, const QJsonObject& desired)
{
    QJsonObject merged = current;
    for (const char* family : { "ipv4", "ipv6" }) {
        auto fields = current.value(family).toObject();
        const auto proposed = trial.value(family).toObject();
        const auto previous = before.value(family).toObject();
        const auto target = desired.value(family).toObject();
        if (fields == proposed && fields.value("method") != target.value("method")) {
            merged.insert(family, target);
            continue;
        }
        // Method, addresses, gateway, routes and DNS must together form a
        // valid family. Keep a newer externally edited family intact when a
        // method change would reinterpret or invalidate another live field.
        if (fields.value("method") != proposed.value("method")
            || (fields != proposed && fields.value("method") != target.value("method")))
            continue;
        for (auto i = proposed.begin(); i != proposed.end(); ++i)
            if (i.value() != previous.value(i.key()) && fields.value(i.key()) == i.value())
                fields.insert(i.key(), target.value(i.key()));
        merged.insert(family, fields);
    }
    return merged;
}

Variant editConfig(GVariant* settings, const QJsonObject& before, const QJsonObject& after)
{
    g_autoptr(GVariantBuilder) result = g_variant_builder_new(G_VARIANT_TYPE("a{sa{sv}}"));
    GVariantIter iter;
    g_variant_iter_init(&iter, settings);
    const char* name;
    GVariant* properties;
    while (g_variant_iter_next(&iter, "{&s@a{sv}}", &name, &properties)) {
        Variant dict(properties);
        if (!strcmp(name, "ipv4") || !strcmp(name, "ipv6"))
            dict = editFamily(
                dict.get(), before.value(name).toObject(), after.value(name).toObject(), !strcmp(name, "ipv6"));
        g_variant_builder_add(result, "{s@a{sv}}", name, dict.release());
    }
    return Variant(g_variant_ref_sink(g_variant_builder_end(result)));
}
}
