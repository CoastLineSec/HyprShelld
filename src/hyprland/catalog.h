#pragma once

#include "validation.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtTypes>

#include <optional>

namespace HyprShelld::Hyprland {

inline constexpr quint32 currentCatalogContractVersion = 1;
inline constexpr char reviewedCatalogDigest[] =
    "402c8a8c570dd3760d4d7bea8c358c7f12021a7c51457e62a4771d69a581254b";
inline constexpr char catalog057Digest[] =
    "58bcfa9e18f1b5d89dadc1059106e1880068e8669dc252b632cbb2735d15df2f";
inline constexpr char commit057[] = "11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947";
// Packaged qualification authority only. Production callers continue to use
// parseCatalog(), which accepts contract v1 exclusively.
inline constexpr quint32 dormantCatalogV2ContractVersion = 2;
inline constexpr char dormantReviewedCatalogV2Digest[] =
    "3158d318945aeb03728426412933d737b5cf9cbd1dc384e296c11a9628ff6b88";
inline constexpr char dormantReviewedSourceManifestDigest[] =
    "f67f9214c47770268e66dd43d94b3af68dcbcac701312edcd52eedffb157f60d";
inline constexpr qsizetype maximumCatalogBytes = 4 * 1024 * 1024;
inline constexpr qsizetype maximumCatalogOptions = 1024;
inline constexpr qsizetype maximumComplexSurfaces = 12;

struct SemanticVersion final {
    quint32 major = 0;
    quint32 minor = 0;
    quint32 patch = 0;

    friend auto operator<=>(const SemanticVersion &, const SemanticVersion &)
        = default;
};

struct HyprlandReleaseRange final {
    quint32 major = 0;
    quint32 minor = 0;
    SemanticVersion reviewedVersion;
    QString reviewedTag;
    QString reviewedCommit;
    QString repository;
    quint32 minimumPatch = 0;
    std::optional<quint32> maximumPatch;

    friend bool operator==(
        const HyprlandReleaseRange &,
        const HyprlandReleaseRange &
    ) = default;
};

enum class OptionType {
    Boolean,
    Integer,
    Number,
    String,
    Color,
    Gradient,
    Vector2,
    Enumeration,
    CssGap,
    FontWeight,
};

enum class DefaultPolicy {
    Hyprland,
    HyprShelld,
};

enum class UiTier {
    Common,
    Advanced,
    Expert,
    External,
};

enum class ControlKind {
    Toggle,
    SpinBox,
    Slider,
    Text,
    Color,
    Gradient,
    Vector2,
    Select,
};

enum class ApplyMode {
    Reload,
    Restart,
    Session,
};

enum class RiskLevel {
    Safe,
    Caution,
    Dangerous,
};

struct OptionConstraints final {
    std::optional<QJsonValue> minimum;
    std::optional<QJsonValue> maximum;
    std::optional<double> step;
    QVector<QJsonValue> choices;
    std::optional<quint32> maximumLength;
    std::optional<QString> pattern;

    friend bool operator==(
        const OptionConstraints &,
        const OptionConstraints &
    ) = default;
};

struct OptionDefinition final {
    QString id;
    QString path;
    QStringList luaPath;
    QString module;
    OptionType type = OptionType::String;
    DefaultPolicy defaultPolicy = DefaultPolicy::Hyprland;
    bool writable = true;
    QJsonValue defaultValue;
    std::optional<QString> inheritedDefaultFrom;
    UiTier uiTier = UiTier::Advanced;
    ControlKind control = ControlKind::Text;
    OptionConstraints constraints;
    ApplyMode applyMode = ApplyMode::Reload;
    RiskLevel risk = RiskLevel::Safe;
    SemanticVersion since;
    std::optional<SemanticVersion> until;
    QString description;
    QString documentation;

    friend bool operator==(
        const OptionDefinition &,
        const OptionDefinition &
    ) = default;
};

struct ComplexSurfaceDefinition final {
    QString id;
    QString kind;
    QString module;
    QStringList luaPath;
    bool ordered = true;
    QString identityField;
    ApplyMode applyMode = ApplyMode::Reload;
    RiskLevel risk = RiskLevel::Safe;
    QString description;
    QString schemaReference;
    QString documentation;

    friend bool operator==(
        const ComplexSurfaceDefinition &,
        const ComplexSurfaceDefinition &
    ) = default;
};

enum class OlderMinorPolicy {
    Migration,
    Unsupported,
};

enum class NewerMinorPolicy {
    ReadOnly,
    Unsupported,
};

enum class UnknownMajorPolicy {
    Unsupported,
};

struct CompatibilityPolicy final {
    SemanticVersion minimumSupported;
    QStringList fullyQualified;
    OlderMinorPolicy olderMinor = OlderMinorPolicy::Migration;
    NewerMinorPolicy newerMinor = NewerMinorPolicy::ReadOnly;
    UnknownMajorPolicy unknownMajor = UnknownMajorPolicy::Unsupported;

    friend bool operator==(
        const CompatibilityPolicy &,
        const CompatibilityPolicy &
    ) = default;
};

struct Catalog final {
    quint32 contractVersion = currentCatalogContractVersion;
    QString sourceManifestDigest;
    HyprlandReleaseRange hyprland;
    QVector<OptionDefinition> options;
    QVector<ComplexSurfaceDefinition> complexSurfaces;
    CompatibilityPolicy compatibility;
    QString digest;

    // Retained only to make canonical serialization and digesting independent
    // of input whitespace and object-key order.
    QJsonObject canonicalDocument;
};

enum class CompatibilityDecision {
    Exact,
    SupportedMinor,
    UnsupportedOlder,
    UnsupportedFuture,
    UnsupportedMajor,
};

[[nodiscard]] QString toString(OptionType value);
[[nodiscard]] QString toString(DefaultPolicy value);
[[nodiscard]] QString toString(UiTier value);
[[nodiscard]] QString toString(ControlKind value);
[[nodiscard]] QString toString(ApplyMode value);
[[nodiscard]] QString toString(RiskLevel value);
[[nodiscard]] QString toString(SemanticVersion value);

[[nodiscard]] std::optional<SemanticVersion> semanticVersionFromString(
    const QString &value
);

[[nodiscard]] ValidationResult<Catalog> parseCatalog(QByteArrayView bytes);

[[nodiscard]] ValidationResult<Catalog> parseDormantCatalogV2(
    QByteArrayView bytes
);

[[nodiscard]] QByteArray canonicalCatalogJson(const Catalog &catalog);
[[nodiscard]] QString catalogDigest(const Catalog &catalog);

[[nodiscard]] CompatibilityDecision compatibilityForVersion(
    const Catalog &catalog,
    SemanticVersion version
);

[[nodiscard]] const OptionDefinition *findOption(
    const Catalog &catalog,
    const QString &id
);

[[nodiscard]] ValidationErrors validateOptionValue(
    const OptionDefinition &option,
    const QJsonValue &value,
    const QString &path = QStringLiteral("$")
);

} // namespace HyprShelld::Hyprland
