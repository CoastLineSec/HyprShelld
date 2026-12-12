#pragma once

#include <gio/gio.h>
#include <QJsonObject>

#include <memory>

namespace HyprShelld::NmIp {
struct VariantRelease {
    void operator()(GVariant* v) const
    {
        g_variant_unref(v);
    }
};
using Variant = std::unique_ptr<GVariant, VariantRelease>;

Variant field(GVariant* dict, const char* key);
QString text(GVariant* dict, const char* key);
QJsonObject readConfig(GVariant* settings);
QJsonObject readPreferences(GVariant* settings);
Variant editPreferences(GVariant* settings, const QJsonObject& next);
QJsonObject restoredConfig(
    const QJsonObject& before, const QJsonObject& trial, const QJsonObject& current, const QJsonObject& desired);
Variant editConfig(GVariant* settings, const QJsonObject& before, const QJsonObject& after);
}
