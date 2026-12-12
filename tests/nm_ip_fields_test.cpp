#include "network/nm_ip_fields.h"

#include <QJsonArray>
#include <QtTest>
#include <stdexcept>

using namespace HyprShelld::NmIp;

namespace {
Variant profile()
{
    constexpr auto fixture = R"(
        {'connection': {'id': <'Office'>, 'zone': <'work'>},
         'ipv4': {'method': <'manual'>, 'gateway': <'192.0.2.1'>,
                  'addresses': <@aau []>,
                  'address-data': <[{'address': <'192.0.2.9'>, 'prefix': <uint32 24>, 'label': <'eth0:one'>}]>,
                  'dns': <@au []>, 'dns-data': <['192.0.2.53']>,
                  'routes': <@aau []>,
                  'route-data': <[{'dest': <'198.51.100.0'>, 'prefix': <uint32 24>, 'table': <uint32 99>}]>},
         'ipv6': {'method': <'auto'>}}
    )";
    return Variant(g_variant_parse(G_VARIANT_TYPE("a{sa{sv}}"), fixture, nullptr, nullptr, nullptr));
}
}

class NmIpFieldsTest final : public QObject {
    Q_OBJECT

private slots:
    void preserveExtendedProfile()
    {
        auto native = profile();
        QVERIFY(native);
        const auto before = readConfig(native.get());
        auto after = before;
        auto v6 = after["ipv6"].toObject();
        v6["method"] = "manual";
        v6["addresses"] = QJsonArray { "2001:db8::8/64" };
        v6["dns"] = QJsonArray { "2001:db8::53" };
        v6["routes"] = QJsonArray { "2001:db8:7::/64 via 2001:db8::1 metric 0" };
        v6["autoDns"] = false;
        after["ipv6"] = v6;

        auto edited = editConfig(native.get(), before, after);
        QCOMPARE(readConfig(edited.get()), after);
        auto original4 = field(native.get(), "ipv4");
        auto output4 = field(edited.get(), "ipv4");
        for (auto name : { "address-data", "route-data", "dns-data" }) {
            auto a = field(original4.get(), name);
            auto b = field(output4.get(), name);
            QVERIFY(g_variant_equal(a.get(), b.get()));
        }
        for (const char* legacy : { "addresses", "routes", "dns" })
            QVERIFY(!field(output4.get(), legacy));
        auto conn = field(edited.get(), "connection");
        QCOMPARE(text(conn.get(), "zone"), "work");
    }

    void dnsDomainsAndPreferences()
    {
        auto stored = profile();
        const auto before = readConfig(stored.get());
        auto after = before;
        auto family = before.value("ipv4").toObject();
        family["domains"] = QJsonArray{"example.test", "~private.test", "~."};
        after["ipv4"] = family;
        auto edited = editConfig(stored.get(), before, after);
        QCOMPARE(readConfig(edited.get()), after);
        auto prefs = readPreferences(stored.get());
        prefs["name"] = "Work Ethernet";
        prefs["priority"] = 42;
        prefs["metered"] = 1;
        auto updated = editPreferences(edited.get(), prefs);
        QCOMPARE(readPreferences(updated.get()), prefs);
        QCOMPARE(text(field(updated.get(), "connection").get(), "zone"), "work");
        QCOMPARE(readConfig(updated.get()), after);
        prefs["priority"] = 1000;
        QVERIFY_EXCEPTION_THROWN(editPreferences(edited.get(), prefs), std::runtime_error);
        family["domains"] = QJsonArray{"bad domain"};
        after["ipv4"] = family;
        QVERIFY_EXCEPTION_THROWN(editConfig(stored.get(), before, after), std::runtime_error);
    }

    void rollbackKeepsOverlappingExternalFamily()
    {
        auto baseline = readConfig(profile().get());
        auto v6 = baseline.value("ipv6").toObject();
        v6["method"] = "disabled";
        baseline["ipv6"] = v6;
        auto trial = baseline;
        v6["method"] = "manual";
        v6["addresses"] = QJsonArray { "2001:db8::1/64" };
        trial["ipv6"] = v6;
        auto v4 = trial.value("ipv4").toObject();
        v4["dns"] = QJsonArray { "192.0.2.70" };
        trial["ipv4"] = v4;
        auto current = trial;
        v6["addresses"] = QJsonArray { "2001:db8::2/64" };
        current["ipv6"] = v6;
        const auto recovered = restoredConfig(baseline, trial, current, baseline);
        QCOMPARE(recovered["ipv6"], current["ipv6"]);
        QCOMPARE(recovered["ipv4"], baseline["ipv4"]);
        QCOMPARE(restoredConfig(baseline, trial, trial, baseline), baseline);
    }

    void rejectUnrepresentableOrInvalidEdits()
    {
        auto native = profile();
        auto before = readConfig(native.get());
        const auto set = [&](const char* key, QJsonValue val) {
            auto draft = before;
            auto v4 = draft["ipv4"].toObject();
            v4.insert(key, val);
            draft["ipv4"] = v4;
            return draft;
        };
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, editConfig(native.get(), before, set("routes", QJsonArray { })));
        QVERIFY_THROWS_EXCEPTION(
            std::runtime_error, editConfig(native.get(), before, set("gateway", "2001:db8::10")));
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, editConfig(native.get(), before, set("method", "shared")));
        QVERIFY_THROWS_EXCEPTION(std::runtime_error,
            editConfig(native.get(), before, set("dns", QJsonArray { "192.0.2.53", "192.0.2.53" })));
    }
};

QTEST_APPLESS_MAIN(NmIpFieldsTest)
#include "nm_ip_fields_test.moc"
