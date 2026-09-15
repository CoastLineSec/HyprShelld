#include "profile.h"
#include "component/strict_json.h"
#include "config/time_preferences.h"
#include "config/wallpaper_config.h"
#include "configd/appearance_schedule.h"

#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <cmath>

namespace HyprShelld::Login {
namespace {
bool keys(const QJsonObject &o, QStringList expected)
{
    expected.sort();
    return o.keys() == expected;
}
bool integer(const QJsonValue &v, int low, int high, int &out)
{
    if (!v.isDouble() || !std::isfinite(v.toDouble()) || v.toDouble() < low
        || v.toDouble() > high || std::trunc(v.toDouble()) != v.toDouble()) return false;
    out = int(v.toDouble());
    return true;
}
bool name(const QJsonValue &v, QString &out)
{
    if (!v.isString() || !isValidSharedTypographyName(v.toString())
        || v.toString().contains('/') || v.toString().contains(':')) return false;
    out = v.toString();
    return true;
}
}

QByteArray encodeProfile(const Profile &p)
{
    QJsonArray assets, outputs;
    for (const auto &digest : p.assetDigests) assets.append(digest);
    for (auto it = p.outputs.cbegin(); it != p.outputs.cend(); ++it)
        outputs.append(QJsonObject{{"connector", it.key()}, {"lightAsset", it->lightAsset},
            {"darkAsset", it->darkAsset}, {"fit", it->fit}});
    const QJsonObject time{{"hourCycle", p.time.hourCycle}, {"locale", p.time.locale},
        {"leadingZero", p.time.leadingZero}, {"showPeriod", p.time.showPeriod},
        {"showSeconds", p.time.showSeconds}};
    return QJsonDocument(QJsonObject{{"version", 1}, {"configRevision", p.configRevision},
        {"layout", lockLoginConfigToObject(p.layout)}, {"time", time},
        {"palettes", Colors::pairToObject(p.palettes)}, {"fontFamily", p.fontFamily},
        {"iconTheme", p.iconTheme}, {"borderEnabled", p.borderEnabled},
        {"borderWidth", p.borderWidth}, {"cornerRadius", p.cornerRadius},
        {"modePolicy", p.modePolicy}, {"lastPublishedMode", p.lastPublishedMode},
        {"darkStartMinute", p.darkStartMinute}, {"lightStartMinute", p.lightStartMinute},
        {"assets", assets}, {"outputs", outputs}}).toJson(QJsonDocument::Compact);
}

std::optional<Profile> decodeProfile(const QByteArray &bytes, QString &error)
{
    error = QStringLiteral("The public login appearance is invalid or unsupported.");
    const auto parsed = Components::parseStrictJsonObject(bytes,
        {.maximumBytes = maximumProfileBytes, .maximumDepth = 8});
    if (!parsed) return std::nullopt;
    const auto &o = *parsed.value;
    if (!keys(o, {"version", "configRevision", "layout", "time", "palettes", "fontFamily", "iconTheme",
        "borderEnabled", "borderWidth", "cornerRadius", "modePolicy", "lastPublishedMode",
        "darkStartMinute", "lightStartMinute", "assets", "outputs"}) || o.value("version") != 1)
        return std::nullopt;
    Profile p;
    static const QRegularExpression revisionPattern(QStringLiteral("\\A(?:0|[1-9][0-9]{0,19})\\z"));
    const auto revision = o.value("configRevision");
    bool validRevision = false;
    const auto revisionNumber = revision.toString().toULongLong(&validRevision);
    if (!revision.isString() || !revisionPattern.match(revision.toString()).hasMatch()
        || !validRevision || QString::number(revisionNumber) != revision.toString()) return std::nullopt;
    p.configRevision = revision.toString();
    QString ignored;
    if (!o.value("layout").isObject() || o.value("layout").toObject().value("version") != 2) return std::nullopt;
    const auto layout = lockLoginConfigFromJson(QString::fromUtf8(QJsonDocument(o.value("layout").toObject())
        .toJson(QJsonDocument::Compact)), ignored);
    if (!layout || !o.value("palettes").isObject()) return std::nullopt;
    const auto palettes = Colors::pairFromObject(o.value("palettes").toObject());
    if (!palettes) return std::nullopt;
    p.layout = *layout;
    p.palettes = *palettes;
    const auto t = o.value("time").toObject();
    if (!o.value("time").isObject() || !keys(t, {"hourCycle", "locale", "leadingZero", "showPeriod", "showSeconds"})
        || !t.value("hourCycle").isString() || !TimePreferences::isValidHourCycle(t.value("hourCycle").toString())
        || !t.value("locale").isString() || !TimePreferences::isValidLocale(t.value("locale").toString())
        || !t.value("leadingZero").isBool() || !t.value("showPeriod").isBool() || !t.value("showSeconds").isBool())
        return std::nullopt;
    p.time = {t.value("hourCycle").toString(), t.value("locale").toString(),
        t.value("leadingZero").toBool(), t.value("showPeriod").toBool(), t.value("showSeconds").toBool()};
    if (!name(o.value("fontFamily"), p.fontFamily) || !name(o.value("iconTheme"), p.iconTheme)
        || !o.value("borderEnabled").isBool() || !integer(o.value("borderWidth"), 0, 20, p.borderWidth)
        || !integer(o.value("cornerRadius"), 0, 20, p.cornerRadius)
        || !integer(o.value("darkStartMinute"), 0, 1439, p.darkStartMinute)
        || !integer(o.value("lightStartMinute"), 0, 1439, p.lightStartMinute)
        || !QStringList{"fixed", "last-published"}.contains(o.value("modePolicy").toString())
        || !QStringList{"light", "dark"}.contains(o.value("lastPublishedMode").toString())) return std::nullopt;
    p.borderEnabled = o.value("borderEnabled").toBool();
    p.modePolicy = o.value("modePolicy").toString();
    p.lastPublishedMode = o.value("lastPublishedMode").toString();
    if (!LockLogin::layoutError(p.layout, p.borderEnabled ? p.borderWidth : 0).isEmpty()) return std::nullopt;
    const auto a = o.value("assets").toArray();
    if (!o.value("assets").isArray() || a.size() > maximumAssets) return std::nullopt;
    static const QRegularExpression digestPattern(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    QSet<QString> seen;
    for (const auto &v : a) {
        if (!v.isString() || !digestPattern.match(v.toString()).hasMatch() || seen.contains(v.toString())) return std::nullopt;
        seen.insert(v.toString()); p.assetDigests.append(v.toString());
    }
    const auto outputs = o.value("outputs").toArray();
    if (!o.value("outputs").isArray() || outputs.isEmpty() || outputs.size() > 33) return std::nullopt;
    p.outputs.clear();
    QSet<int> used;
    for (const auto &v : outputs) {
        const auto row = v.toObject();
        ImagePair pair;
        const auto connector = row.value("connector").toString();
        if (!v.isObject() || !keys(row, {"connector", "lightAsset", "darkAsset", "fit"})
            || !row.value("connector").isString() || (!connector.isEmpty() && !WallpaperSettings::isValidConnector(connector))
            || p.outputs.contains(connector) || !integer(row.value("lightAsset"), -1, int(a.size()) - 1, pair.lightAsset)
            || !integer(row.value("darkAsset"), -1, int(a.size()) - 1, pair.darkAsset)
            || !QStringList{"cover", "contain", "tile"}.contains(row.value("fit").toString())) return std::nullopt;
        pair.fit = row.value("fit").toString();
        if (pair.lightAsset >= 0) used.insert(pair.lightAsset);
        if (pair.darkAsset >= 0) used.insert(pair.darkAsset);
        p.outputs.insert(connector, pair);
    }
    if (!p.outputs.contains(QString{}) || used.size() != a.size()) return std::nullopt;
    error.clear();
    return p;
}

bool validateAssets(const Profile &p, const QList<QByteArray> &assets, QString &error)
{
    error = QStringLiteral("The public login images are incomplete or exceed their limits.");
    if (assets.size() != p.assetDigests.size() || assets.size() > maximumAssets) return false;
    qsizetype total = 0;
    for (qsizetype i = 0; i < assets.size(); ++i) {
        total += assets[i].size();
        if (assets[i].isEmpty() || assets[i].size() > maximumAssetBytes || total > maximumTotalAssetBytes
            || QString::fromLatin1(QCryptographicHash::hash(assets[i], QCryptographicHash::Sha256).toHex()) != p.assetDigests[i]) return false;
    }
    error.clear(); return true;
}

QString modeFor(const Profile &p, const QDateTime &now)
{
    if (p.modePolicy == "fixed") {
        const auto result = AppearanceSchedule::evaluateTime(now, p.darkStartMinute, p.lightStartMinute);
        if (result.valid) return result.isDark ? QStringLiteral("dark") : QStringLiteral("light");
    }
    return p.lastPublishedMode;
}

void canonicalizeAssets(Profile &p, QList<QByteArray> &assets)
{
    QVector<int> indexes;
    QList<QByteArray> unique;
    p.assetDigests.clear();
    for (const auto &bytes : assets) {
        const auto digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        auto index = p.assetDigests.indexOf(digest);
        if (index < 0) { index = p.assetDigests.size(); p.assetDigests.append(digest); unique.append(bytes); }
        indexes.append(int(index));
    }
    for (auto &pair : p.outputs) {
        if (pair.lightAsset >= 0 && pair.lightAsset < indexes.size()) pair.lightAsset = indexes[pair.lightAsset];
        if (pair.darkAsset >= 0 && pair.darkAsset < indexes.size()) pair.darkAsset = indexes[pair.darkAsset];
    }
    assets = std::move(unique);
}

LockLogin::Presentation presentationFor(const Profile &p, const QString &mode,
    const QString &directory, const QVector<LockLogin::OutputPresentation> &outputs)
{
    LockLogin::Presentation result;
    result.layout = p.layout; result.time = p.time;
    result.palette = mode == "light" ? p.palettes.light : p.palettes.dark;
    result.fontFamily = p.fontFamily.isEmpty() ? QStringLiteral("Sans") : p.fontFamily;
    result.borderEnabled = p.borderEnabled; result.borderWidth = p.borderWidth; result.cornerRadius = p.cornerRadius;
    result.nativeControls = true;
    for (auto output : outputs) {
        const auto pair = p.outputs.value(output.connector, p.outputs.value(QString{}));
        const auto index = mode == "light" ? pair.lightAsset : pair.darkAsset;
        output.wallpaperPath = index >= 0 && index < p.assetDigests.size()
            ? QDir(directory).filePath(p.assetDigests[index] + QStringLiteral(".png")) : QString{};
        result.outputs.append(output);
    }
    return result;
}
} // namespace HyprShelld::Login
