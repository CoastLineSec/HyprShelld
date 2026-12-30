#include "transaction.h"

#include "activation_requirement.h"

#include "hyprland/default_keybindings.h"
#include "hyprland/json_support.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QFile>
#include <QScopeGuard>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <limits>
#include <utility>

#include <fcntl.h>

namespace HyprShelld::Compositor {
namespace {

using Hyprland::DesiredState;

constexpr char preSharedSpacingActionCatalogDigest[] =
    "72e063a5476308cefdd2771367ffeed9a8e553b3a2d7141f4e08c3e105a5deb2";
constexpr char sharedSpacingActionCatalogDigest[] =
    "1438f04a169b4ecfc945078403d6286154bc89a0e32cb3a1a5073d209e0c358b";
constexpr char sharedSpacingConfigSchemaDigest[] =
    "75e299cc9f5d3a3289450df089cad4aa22efd26ba2f11fbbf27d46f78b898202";
constexpr char preDeviceQuarantineCatalogDigest[] =
    "0232f9b036849e2b9423d5960dd32f22001c79b5b6b6696330f481d1d0c657e0";
constexpr char deviceQuarantineCatalogDigest[] =
    "10d6c8bfd757407e93ebb379afb7f29df89dacd2a75936ab3d2cbe873d539388";
constexpr char bindingsQuarantineCatalogDigest[] =
    "402c8a8c570dd3760d4d7bea8c358c7f12021a7c51457e62a4771d69a581254b";

[[nodiscard]] bool acceptsPreSharedSpacingAuthority(
    const Hyprland::ActionCatalog &actions
) {
  return Hyprland::actionCatalogDigest(actions)
          == QLatin1String(sharedSpacingActionCatalogDigest)
      && actions.configSchemaDigest
          == QLatin1String(sharedSpacingConfigSchemaDigest);
}

[[nodiscard]] bool acceptsBindingsQuarantineAuthority(
    const Hyprland::Catalog &catalog
) {
  return Hyprland::catalogDigest(catalog)
      == QLatin1String(bindingsQuarantineCatalogDigest);
}

[[nodiscard]] int duplicateDescriptor(const int descriptor)
{
  int duplicate = -1;
  do {
    duplicate = ::fcntl(descriptor, F_DUPFD_CLOEXEC, 3);
  } while (duplicate < 0 && errno == EINTR);
  return duplicate;
}

[[nodiscard]] QString hashBytes(const QByteArrayView bytes) {
  return QString::fromLatin1(
      QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

[[nodiscard]] bool validSha256(const QStringView value) {
  if (value.size() != 64)
    return false;
  for (const auto character : value) {
    if (!((character >= u'0' && character <= u'9') ||
          (character >= u'a' && character <= u'f')))
      return false;
  }
  return true;
}

[[nodiscard]] QJsonObject
compatibleHyprlandObject(const Hyprland::Catalog &catalog) {
  QJsonObject result{
      {QStringLiteral("major"), static_cast<qint64>(catalog.hyprland.major)},
      {QStringLiteral("minor"), static_cast<qint64>(catalog.hyprland.minor)},
      {QStringLiteral("reviewedVersion"),
       Hyprland::toString(catalog.hyprland.reviewedVersion)},
      {QStringLiteral("minimumPatch"),
       static_cast<qint64>(catalog.hyprland.minimumPatch)},
  };
  result.insert(
      QStringLiteral("maximumPatch"),
      catalog.hyprland.maximumPatch
          ? QJsonValue(static_cast<qint64>(*catalog.hyprland.maximumPatch))
          : QJsonValue::Null);
  return result;
}

[[nodiscard]] QString describeErrors(const Hyprland::ValidationErrors &errors) {
  QStringList result;
  for (const auto &error : errors) {
    result.append(QStringLiteral("%1: %2").arg(error.code, error.message));
    if (result.size() == 4)
      break;
  }
  return result.join(QStringLiteral("; "));
}

[[nodiscard]] bool parseRevision(const QString &text, quint64 &revision) {
  if (text.isEmpty() || (text.size() > 1 && text.front() == u'0'))
    return false;
  for (const auto character : text) {
    if (character < u'0' || character > u'9')
      return false;
  }
  bool converted = false;
  revision = text.toULongLong(&converted, 10);
  return converted;
}

[[nodiscard]] QSet<QString> keysOf(const QJsonObject &object) {
  QSet<QString> result;
  for (auto iterator = object.constBegin(); iterator != object.constEnd();
       ++iterator)
    result.insert(iterator.key());
  return result;
}

// Decode the old snapshot against its original, independently pinned
// schemas. Never reinterpret unverified bytes using the newer definitions.
struct PreviousRelease {
  Hyprland::ValidationResult<Hyprland::Catalog> catalog;
  Hyprland::ValidationResult<Hyprland::ActionCatalog> actions;
};

const PreviousRelease &previousRelease() {
  const auto read = [](const QString &name) {
    QFile file(QStringLiteral(":/hyprshelld/previous/") + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
  };
  static const PreviousRelease release{
      Hyprland::parseCatalog(read(QStringLiteral("data/hyprland/config-catalog-v1.json"))),
      Hyprland::parseActionCatalog(
          read(QStringLiteral("data/hyprland/action-catalog-v1.json")),
          read(QStringLiteral("interfaces/hyprland/v1/config.schema.json")))};
  return release;
}

struct CompatibleDesiredState final {
  bool previousRelease = false;
  DesiredState state;
  bool preSharedSpacingAuthority = false;
  bool preDeviceQuarantineAuthority = false;
  bool preBindingsQuarantineAuthority = false;
};

[[nodiscard]] std::optional<CompatibleDesiredState>
parseCompatibleDesiredState(
    const QByteArrayView bytes,
    const Hyprland::Catalog &catalog,
    const Hyprland::ActionCatalog &actions
) {
  const auto current = Hyprland::parseDesiredState(bytes, catalog, actions);
  if (current
      && Hyprland::serializeDesiredState(*current.value) == bytes) {
    return CompatibleDesiredState{.state = *current.value};
  }

  const auto object = Hyprland::JsonSupport::parseStrictObject(
      bytes, Hyprland::maximumDesiredStateBytes, 64
  );
  if (!object) {
    return std::nullopt;
  }

  const auto storedCatalogDigest = object.value->value(
      QStringLiteral("catalogDigest")
  ).toString();
  const auto storedActionCatalogDigest = object.value->value(
      QStringLiteral("actionCatalogDigest")
  ).toString();
  if (catalog.digest == QLatin1String(Hyprland::catalog057Digest)
      && storedCatalogDigest != catalog.digest) {
    const auto &prior = previousRelease();
    if (!prior.catalog || !prior.actions)
      return std::nullopt;
    auto parsed = parseCompatibleDesiredState(bytes, *prior.catalog.value, *prior.actions.value);
    if (!parsed || parsed->state.readOnly)
      return std::nullopt;
    parsed->previousRelease = true;
    return parsed;
  }
  const auto preDeviceQuarantineAuthority =
      acceptsBindingsQuarantineAuthority(catalog)
      && storedCatalogDigest
          == QLatin1String(preDeviceQuarantineCatalogDigest);
  const auto preBindingsQuarantineAuthority =
      acceptsBindingsQuarantineAuthority(catalog)
      && storedCatalogDigest
          == QLatin1String(deviceQuarantineCatalogDigest);
  const auto currentCatalogAuthority =
      storedCatalogDigest == Hyprland::catalogDigest(catalog);
  const auto preSharedSpacingAuthority =
      acceptsPreSharedSpacingAuthority(actions)
      && storedActionCatalogDigest
          == QLatin1String(preSharedSpacingActionCatalogDigest);
  const auto currentActionAuthority =
      storedActionCatalogDigest == Hyprland::actionCatalogDigest(actions);
  if ((!preDeviceQuarantineAuthority
       && !preBindingsQuarantineAuthority
       && !currentCatalogAuthority)
      || (!preSharedSpacingAuthority && !currentActionAuthority)
      || (!preDeviceQuarantineAuthority
          && !preBindingsQuarantineAuthority
          && !preSharedSpacingAuthority)) {
    return std::nullopt;
  }

  auto migratedObject = *object.value;
  migratedObject.insert(
      QStringLiteral("catalogDigest"), Hyprland::catalogDigest(catalog)
  );
  migratedObject.insert(
      QStringLiteral("actionCatalogDigest"),
      Hyprland::actionCatalogDigest(actions)
  );
  auto migratedBytes = Hyprland::JsonSupport::canonicalJson(migratedObject);
  migratedBytes.append('\n');
  const auto migrated = Hyprland::parseDesiredState(
      QByteArrayView(migratedBytes), catalog, actions
  );
  if (!migrated || migrated.value->readOnly) {
    return std::nullopt;
  }
  if (preSharedSpacingAuthority) {
    for (const auto &rule : migrated.value->workspaceRules) {
      if (rule.id == QLatin1String(Hyprland::sharedSpacingWorkspaceRuleId)
          || rule.selector == QLatin1String(
              Hyprland::sharedSpacingWorkspaceRuleSelector
          )) {
        return std::nullopt;
      }
    }
  }

  auto legacyState = *migrated.value;
  legacyState.catalogDigest = storedCatalogDigest;
  legacyState.actionCatalogDigest = storedActionCatalogDigest;
  if (Hyprland::serializeDesiredState(legacyState) != bytes) {
    return std::nullopt;
  }
  return CompatibleDesiredState{
      .state = std::move(legacyState),
      .preSharedSpacingAuthority = preSharedSpacingAuthority,
      .preDeviceQuarantineAuthority = preDeviceQuarantineAuthority,
      .preBindingsQuarantineAuthority = preBindingsQuarantineAuthority,
  };
}

// Older Shortcuts editors materialized the entire shipped layer on Save.
// Only the exact old record is inherited. A changed ID, enabled flag, chord,
// description or any other field still belongs to the user.
bool removeStoredCloseDefault(DesiredState &state) {
  if (state.readOnly || state.bindings.isEmpty()) return false;
  const auto *shipped = Hyprland::shippedDefaultKeybindingById(
      u"hyprshelld.default.window.close");
  if (!shipped) return false;
  auto previous = *shipped;
  previous.action = QStringLiteral("window.kill");
  return state.bindings.removeOne(previous);
}

[[nodiscard]] std::optional<DesiredState> currentAuthorityState(
    const CompatibleDesiredState &stored,
    const Hyprland::Catalog &catalog,
    const Hyprland::ActionCatalog &actions,
    const bool checkLegacyClose
) {
  auto current = stored.state;
  if (!(checkLegacyClose && removeStoredCloseDefault(current))
      && !stored.previousRelease && !stored.preSharedSpacingAuthority
      && !stored.preDeviceQuarantineAuthority
      && !stored.preBindingsQuarantineAuthority) {
    return current;
  }
  if (stored.previousRelease) {
    current.targetHyprland = Hyprland::toString(catalog.hyprland.reviewedVersion);
    current.compatibility = Hyprland::CompatibilityDecision::Exact;
    for (auto it = current.overrides.begin(); it != current.overrides.end();) {
      const auto *option = Hyprland::findOption(catalog, it.key());
      if (option && option->type == Hyprland::OptionType::Enumeration
          && it.value().isBool())
        it.value() = it.value().toBool() ? 1 : 0;
      if (!option || !option->writable
          || !Hyprland::validateOptionValue(*option, it.value()).isEmpty()) {
        current.retainedOverrides.insert(it.key(), it.value());
        it = current.overrides.erase(it);
      } else {
        ++it;
      }
    }
  }
  current.catalogDigest = Hyprland::catalogDigest(catalog);
  current.actionCatalogDigest = Hyprland::actionCatalogDigest(actions);
  const auto bytes = Hyprland::serializeDesiredState(current);
  const auto verified = Hyprland::parseDesiredState(
      QByteArrayView(bytes), catalog, actions
  );
  if (!verified || *verified.value != current) {
    return std::nullopt;
  }
  return current;
}

[[nodiscard]] std::optional<ActivationRequirement>
parseRequirement(const QString &name) {
  if (name == QStringLiteral("reload"))
    return ActivationRequirement::Reload;
  if (name == QStringLiteral("restart"))
    return ActivationRequirement::Restart;
  if (name == QStringLiteral("session"))
    return ActivationRequirement::Session;
  return std::nullopt;
}

struct AppliedRecord final {
  quint64 revision = 0;
  QString snapshotDigest;
  QString generation;
  QString nonce;
  QString entrypoint;
  ActivationRequirement requirement = ActivationRequirement::Reload;

  friend bool operator==(const AppliedRecord &,
                         const AppliedRecord &) = default;
};

[[nodiscard]] QJsonObject appliedObject(const AppliedRecord &record) {
  return {
      {QStringLiteral("formatVersion"), 1},
      {QStringLiteral("revision"), QString::number(record.revision)},
      {QStringLiteral("snapshotDigest"), record.snapshotDigest},
      {QStringLiteral("generation"), record.generation},
      {QStringLiteral("activationNonce"), record.nonce},
      {QStringLiteral("entrypoint"), record.entrypoint},
      {QStringLiteral("requiredActivation"),
       activationRequirementName(record.requirement)},
  };
}

[[nodiscard]] QByteArray appliedBytes(const AppliedRecord &record) {
  auto bytes = Hyprland::JsonSupport::canonicalJson(appliedObject(record));
  bytes.append('\n');
  return bytes;
}

[[nodiscard]] std::optional<AppliedRecord>
parseAppliedObject(const QJsonObject &object) {
  static const QSet<QString> expected{
      QStringLiteral("formatVersion"),      QStringLiteral("revision"),
      QStringLiteral("snapshotDigest"),     QStringLiteral("generation"),
      QStringLiteral("activationNonce"),    QStringLiteral("entrypoint"),
      QStringLiteral("requiredActivation"),
  };
  quint64 revision = 0;
  const auto requirement = parseRequirement(
      object.value(QStringLiteral("requiredActivation")).toString());
  const auto digest = object.value(QStringLiteral("snapshotDigest")).toString();
  const auto generation = object.value(QStringLiteral("generation")).toString();
  const auto nonce = object.value(QStringLiteral("activationNonce")).toString();
  const auto entrypoint = object.value(QStringLiteral("entrypoint")).toString();
  if (keysOf(object) != expected ||
      object.value(QStringLiteral("formatVersion")).toInt(-1) != 1 ||
      !parseRevision(object.value(QStringLiteral("revision")).toString(),
                     revision) ||
      digest.size() != 64 || generation.size() != 64 || nonce.size() < 32 ||
      nonce.size() > 128 || entrypoint.isEmpty() || !requirement)
    return std::nullopt;
  return AppliedRecord{
      .revision = revision,
      .snapshotDigest = digest,
      .generation = generation,
      .nonce = nonce,
      .entrypoint = entrypoint,
      .requirement = *requirement,
  };
}

[[nodiscard]] std::optional<AppliedRecord>
parseAppliedBytes(const QByteArrayView bytes) {
  const auto parsed =
      Hyprland::JsonSupport::parseStrictObject(bytes, 4 * 1024 * 1024, 16);
  if (!parsed)
    return std::nullopt;
  const auto record = parseAppliedObject(*parsed.value);
  if (!record || QByteArrayView(appliedBytes(*record)) != bytes) {
    return std::nullopt;
  }
  return record;
}

struct NextLoginRecord final {
  DesiredState state;
  QByteArray stateBytes;
  AppliedRecord generation;
  QString routingGeneration;
  QString currentInstanceSignature;
};

[[nodiscard]] QJsonObject snapshotObject(const QByteArrayView bytes) {
  const auto parsed = Hyprland::JsonSupport::parseStrictObject(
      bytes, Hyprland::maximumDesiredStateBytes, 64);
  return parsed ? *parsed.value : QJsonObject{};
}

[[nodiscard]] QJsonObject nextLoginObject(const NextLoginRecord &record) {
  return {
      {QStringLiteral("formatVersion"), 1},
      {QStringLiteral("snapshot"), snapshotObject(record.stateBytes)},
      {QStringLiteral("generation"), appliedObject(record.generation)},
      {QStringLiteral("routingGeneration"), record.routingGeneration},
      {QStringLiteral("currentInstanceSignature"), record.currentInstanceSignature},
  };
}

[[nodiscard]] QByteArray nextLoginBytes(const NextLoginRecord &record) {
  return Hyprland::JsonSupport::canonicalJson(nextLoginObject(record)) + '\n';
}

[[nodiscard]] std::optional<NextLoginRecord> parseNextLoginObject(
    const QJsonObject &object, const Hyprland::Catalog &catalog,
    const Hyprland::ActionCatalog &actions) {
  static const QSet<QString> expected{
      QStringLiteral("formatVersion"), QStringLiteral("snapshot"),
      QStringLiteral("generation"), QStringLiteral("routingGeneration"),
      QStringLiteral("currentInstanceSignature")};
  if (keysOf(object) != expected
      || object.value(QStringLiteral("formatVersion")).toInt(-1) != 1
      || !object.value(QStringLiteral("snapshot")).isObject()
      || !object.value(QStringLiteral("generation")).isObject()
      || object.value(QStringLiteral("currentInstanceSignature")).toString().isEmpty()
      || object.value(QStringLiteral("currentInstanceSignature")).toString().size() > 192
      || !validSha256(object.value(QStringLiteral("routingGeneration")).toString()))
    return std::nullopt;
  auto bytes = Hyprland::JsonSupport::canonicalJson(
      object.value(QStringLiteral("snapshot"))) + '\n';
  const auto state = parseCompatibleDesiredState(bytes, catalog, actions);
  const auto generation = parseAppliedObject(
      object.value(QStringLiteral("generation")).toObject());
  if (!state || state->state.readOnly || !generation
      || generation->revision != state->state.revision
      || generation->snapshotDigest != hashBytes(bytes)
      || (generation->requirement != ActivationRequirement::Restart
          && generation->requirement != ActivationRequirement::Session))
    return std::nullopt;
  return NextLoginRecord{state->state, std::move(bytes), *generation,
                        object.value(QStringLiteral("routingGeneration")).toString(),
                        object.value(QStringLiteral("currentInstanceSignature")).toString()};
}

enum class PendingKind { Apply, AvailableApply, Recovery, DisplayPreview };
enum class PendingPhase { Prepared, Committing };

struct PendingRecord final {
  PendingKind kind = PendingKind::Apply;
  PendingPhase phase = PendingPhase::Prepared;
  quint64 expectedRevision = 0;
  QString beforeDesiredDigest;
  DesiredState candidate;
  QByteArray candidateBytes;
  QString snapshotDigest;
  AppliedRecord after;
  std::optional<AppliedRecord> before;
  std::optional<NextLoginRecord> nextLogin;
};

[[nodiscard]] QByteArray pendingBytes(const PendingRecord &pending) {
  const auto kindName = pending.kind == PendingKind::Apply
      ? QStringLiteral("apply")
      : pending.kind == PendingKind::AvailableApply
          ? QStringLiteral("available-apply")
      : pending.kind == PendingKind::Recovery
          ? QStringLiteral("recovery")
          : QStringLiteral("display-preview");
  QJsonObject object{
      {QStringLiteral("formatVersion"), 1},
      {QStringLiteral("kind"), kindName},
      {QStringLiteral("phase"), pending.phase == PendingPhase::Prepared
                                    ? QStringLiteral("prepared")
                                    : QStringLiteral("committing")},
      {QStringLiteral("expectedRevision"),
       QString::number(pending.expectedRevision)},
      {QStringLiteral("beforeDesiredDigest"), pending.beforeDesiredDigest},
      {QStringLiteral("candidateSnapshot"),
       snapshotObject(pending.candidateBytes)},
      {QStringLiteral("snapshotDigest"), pending.snapshotDigest},
      {QStringLiteral("afterActivation"), appliedObject(pending.after)},
      {QStringLiteral("beforeActivation"),
       pending.before ? QJsonValue(appliedObject(*pending.before))
                      : QJsonValue::Null},
  };
  if (pending.kind == PendingKind::AvailableApply) {
    object.insert(QStringLiteral("nextLogin"), pending.nextLogin
        ? QJsonValue(nextLoginObject(*pending.nextLogin)) : QJsonValue::Null);
  }
  auto bytes = Hyprland::JsonSupport::canonicalJson(object);
  bytes.append('\n');
  return bytes;
}

[[nodiscard]] std::optional<PendingRecord>
parsePendingBytes(const QByteArrayView bytes, const Hyprland::Catalog &catalog,
                  const Hyprland::ActionCatalog &actions) {
  const auto parsed =
      Hyprland::JsonSupport::parseStrictObject(
          bytes, 2 * Hyprland::maximumDesiredStateBytes + 64 * 1024, 64);
  if (!parsed)
    return std::nullopt;
  const auto object = *parsed.value;
  QSet<QString> expected{
      QStringLiteral("formatVersion"),
      QStringLiteral("kind"),
      QStringLiteral("phase"),
      QStringLiteral("expectedRevision"),
      QStringLiteral("beforeDesiredDigest"),
      QStringLiteral("candidateSnapshot"),
      QStringLiteral("snapshotDigest"),
      QStringLiteral("afterActivation"),
      QStringLiteral("beforeActivation"),
  };
  if (object.value(QStringLiteral("kind")) == QStringLiteral("available-apply"))
    expected.insert(QStringLiteral("nextLogin"));
  quint64 expectedRevision = 0;
  const auto beforeDesiredDigest =
      object.value(QStringLiteral("beforeDesiredDigest")).toString();
  if (keysOf(object) != expected ||
      object.value(QStringLiteral("formatVersion")).toInt(-1) != 1 ||
      !parseRevision(
          object.value(QStringLiteral("expectedRevision")).toString(),
          expectedRevision) ||
      !validSha256(beforeDesiredDigest) ||
      !object.value(QStringLiteral("candidateSnapshot")).isObject() ||
      !object.value(QStringLiteral("afterActivation")).isObject()) {
    return std::nullopt;
  }
  PendingKind kind;
  const auto kindName = object.value(QStringLiteral("kind")).toString();
  if (kindName == QStringLiteral("apply"))
    kind = PendingKind::Apply;
  else if (kindName == QStringLiteral("available-apply"))
    kind = PendingKind::AvailableApply;
  else if (kindName == QStringLiteral("recovery"))
    kind = PendingKind::Recovery;
  else if (kindName == QStringLiteral("display-preview"))
    kind = PendingKind::DisplayPreview;
  else
    return std::nullopt;
  PendingPhase phase;
  const auto phaseName = object.value(QStringLiteral("phase")).toString();
  if (phaseName == QStringLiteral("prepared"))
    phase = PendingPhase::Prepared;
  else if (phaseName == QStringLiteral("committing"))
    phase = PendingPhase::Committing;
  else
    return std::nullopt;

  auto candidateBytes = Hyprland::JsonSupport::canonicalJson(
      object.value(QStringLiteral("candidateSnapshot")));
  candidateBytes.append('\n');
  const auto candidate = parseCompatibleDesiredState(
      QByteArrayView(candidateBytes), catalog, actions
  );
  const auto after = parseAppliedObject(
      object.value(QStringLiteral("afterActivation")).toObject());
  if (!candidate || !after || after->revision != candidate->state.revision ||
      after->snapshotDigest != hashBytes(candidateBytes) ||
      object.value(QStringLiteral("snapshotDigest")).toString() !=
          after->snapshotDigest)
    return std::nullopt;
  std::optional<AppliedRecord> before;
  if (!object.value(QStringLiteral("beforeActivation")).isNull()) {
    if (!object.value(QStringLiteral("beforeActivation")).isObject()) {
      return std::nullopt;
    }
    before = parseAppliedObject(
        object.value(QStringLiteral("beforeActivation")).toObject());
    if (!before)
      return std::nullopt;
  }
  if (((kind == PendingKind::Apply || kind == PendingKind::AvailableApply) &&
       candidate->state.revision != expectedRevision) ||
      ((kind == PendingKind::Recovery ||
        kind == PendingKind::DisplayPreview) &&
       (expectedRevision == std::numeric_limits<quint64>::max() ||
        candidate->state.revision != expectedRevision + 1))) {
    return std::nullopt;
  }
  if (kind == PendingKind::Apply &&
      beforeDesiredDigest != after->snapshotDigest) {
    return std::nullopt;
  }
  std::optional<NextLoginRecord> nextLogin;
  if (kind == PendingKind::AvailableApply
      && !object.value(QStringLiteral("nextLogin")).isNull()) {
    nextLogin = parseNextLoginObject(
        object.value(QStringLiteral("nextLogin")).toObject(), catalog, actions);
    if (!nextLogin || nextLogin->generation.revision != expectedRevision
        || nextLogin->generation.snapshotDigest != beforeDesiredDigest
        || nextLogin->routingGeneration != after->generation
        || beforeDesiredDigest == after->snapshotDigest)
      return std::nullopt;
  }
  if (kind == PendingKind::AvailableApply && !nextLogin
      && beforeDesiredDigest != after->snapshotDigest)
    return std::nullopt;
  PendingRecord result{
      .kind = kind,
      .phase = phase,
      .expectedRevision = expectedRevision,
      .beforeDesiredDigest = beforeDesiredDigest,
      .candidate = std::move(candidate->state),
      .candidateBytes = std::move(candidateBytes),
      .snapshotDigest = after->snapshotDigest,
      .after = *after,
      .before = before,
      .nextLogin = std::move(nextLogin),
  };
  if (QByteArrayView(pendingBytes(result)) != bytes)
    return std::nullopt;
  return result;
}

[[nodiscard]] AuthorityResult
authorityFailure(const QString &code, const QString &message,
                 const AuthoritySnapshot &snapshot) {
  return {
      .success = false,
      .errorCode = code,
      .errorMessage = message,
      .snapshot = snapshot,
  };
}

} // namespace

struct ConfigurationTransaction::Impl final {
  StorePaths paths;
  Hyprland::Catalog catalog;
  Hyprland::ActionCatalog actions;
  std::optional<ReleaseDiagnostic> diagnostic;
  PersistentStore store;
  GenerationStore generations;
  bool initialized = false;
  bool failed = false;
  enum class DisplayAbort { None, RemoveJournal, SyncRemoval };
  DisplayAbort displayAbort = DisplayAbort::None;
  QString loadState = QStringLiteral("unavailable");
  DesiredState desired;
  QByteArray desiredBytes;
  QString desiredDigest;
  std::optional<DesiredState> appliedState;
  QByteArray lastGoodBytes;
  std::optional<AppliedRecord> applied;
  std::optional<PendingRecord> pending;
  std::optional<NextLoginRecord> nextLogin;
  std::optional<DesiredState> observedState;
  QString observedInstance;
  struct MissingConfiguration {
    QByteArray desired;
    QByteArray lastGood;
    QByteArray activation;

    QByteArray decision(bool restore) const {
      return (restore ? QByteArrayLiteral("restore:") : QByteArrayLiteral("defaults:"))
          + hashBytes(desired).toLatin1() + hashBytes(lastGood).toLatin1()
          + hashBytes(activation).toLatin1();
    }
  };
  std::optional<MissingConfiguration> missing;
  bool desiredSemanticallyMatchesApplied = false;
  // Before the first check the old editor's materialized defaults and an
  // intentional Window Kill override are indistinguishable. Afterwards only
  // the original immutable generations may retain old default provenance.
  QByteArray closeProfile;
  bool appliedStoredCloseDefault = false;
  QString closeUpdateNonce;

  Impl(StorePaths storePaths, Hyprland::Catalog scalarCatalog,
       Hyprland::ActionCatalog actionCatalog)
      : paths(std::move(storePaths)), catalog(std::move(scalarCatalog)),
        actions(std::move(actionCatalog)), store(paths), generations(store) {}

  [[nodiscard]] AuthoritySnapshot snapshot() const {
    AuthoritySnapshot result;
    const bool unavailable = failed || displayAbort != DisplayAbort::None;
    if (!initialized || unavailable || desiredBytes.isEmpty()) {
      result.loadState = unavailable ? QStringLiteral("unavailable") : loadState;
      result.applyState =
          unavailable ? QStringLiteral("failed") : QStringLiteral("unavailable");
      // Losing desired-state authority does not erase the last durable
      // applied tuple. Preserve it so GenerationDigest remains empty
      // exactly when no managed generation has ever been activated.
      if (applied) {
        result.appliedRevision = applied->revision;
        result.generationDigest = applied->generation;
      }
      return result;
    }
    result.available = true;
    result.writable = !desired.readOnly && !pending && !missing;
    result.desiredState = desiredBytes;
    const auto *sessionState = observedState ? &*observedState
                                            : appliedState ? &*appliedState : nullptr;
    if (sessionState) {
      result.appliedDesiredState = Hyprland::serializeDesiredState(*sessionState);
      result.storedLegacyCloseDefault = observedState && nextLogin
          ? observedState->bindings.size() != nextLogin->state.bindings.size()
          : appliedStoredCloseDefault;
    }
    result.revision = desired.revision;
    result.catalogDigest = desired.catalogDigest;
    result.actionCatalogDigest = desired.actionCatalogDigest;
    result.loadState = loadState;
    if (applied) {
      result.appliedRevision = applied->revision;
      result.generationDigest = applied->generation;
      result.sessionConfigurationState = QStringLiteral("verified-reload");
    }
    if (nextLogin) {
      result.stagedRevision = nextLogin->generation.revision;
      result.stagedGenerationDigest = nextLogin->generation.generation;
      result.sessionConfigurationState = observedState
          ? QStringLiteral("observed-at-startup") : QStringLiteral("staged");
    }
    if (desired.readOnly) {
      result.applyState = QStringLiteral("retained");
      return result;
    }
    if (applied
        && (applied->snapshotDigest == desiredDigest
            || desiredSemanticallyMatchesApplied
            || (observedState && *observedState == desired))
        && !pending) {
      result.applyState = QStringLiteral("current");
      return result;
    }
    result.applyState =
        applied ? QStringLiteral("retained") : QStringLiteral("inactive");
    if (pending) {
      result.requiredActivation = pending->nextLogin
          ? pending->nextLogin->generation.requirement : pending->after.requirement;
    } else {
      result.requiredActivation = activationRequirementForDelta(
          sessionState, desired, catalog
      );
    }
    return result;
  }

  [[nodiscard]] AuthorityResult fail(QString code, QString message) const {
    return authorityFailure(code, message, snapshot());
  }

  [[nodiscard]] bool readCanonicalSnapshot(const StoreFile file,
                                           QByteArray &bytes,
                                           DesiredState &state,
                                           QString &error) const {
    const auto stored = store.read(file);
    if (!stored.present()) {
      error = stored.status == StoreReadStatus::Missing
                  ? QStringLiteral("A required compositor snapshot is missing")
                  : stored.errorMessage;
      return false;
    }
    const auto parsed = parseCompatibleDesiredState(
        QByteArrayView(stored.bytes), catalog, actions
    );
    if (!parsed) {
      error = QStringLiteral(
          "A persistent compositor snapshot is invalid or non-canonical");
      return false;
    }
    bytes = stored.bytes;
    state = parsed->state;
    return true;
  }

  [[nodiscard]] bool persistentStateMatchesBefore(const PendingRecord &record,
                                                  QString &error) const {
    QByteArray currentDesiredBytes;
    DesiredState currentDesired;
    if (!readCanonicalSnapshot(StoreFile::Desired, currentDesiredBytes,
                               currentDesired, error) ||
        currentDesired.revision != record.expectedRevision ||
        hashBytes(currentDesiredBytes) != record.beforeDesiredDigest) {
      if (error.isEmpty()) {
        error = QStringLiteral(
            "The desired snapshot changed after the transaction was prepared");
      }
      return false;
    }

    const auto activationRead = store.read(StoreFile::Activation);
    if (record.before) {
      if (!activationRead.present() ||
          activationRead.bytes != appliedBytes(*record.before)) {
        error = QStringLiteral(
            "The activation tuple changed after the transaction was prepared");
        return false;
      }
    } else if (activationRead.status != StoreReadStatus::Missing) {
      error = activationRead.present()
                  ? QStringLiteral("An activation tuple appeared after the "
                                   "transaction was prepared")
                  : activationRead.errorMessage;
      return false;
    }

    const auto lastGoodRead = store.read(StoreFile::LastGood);
    if (record.before) {
      if (!lastGoodRead.present()) {
        error = lastGoodRead.status == StoreReadStatus::Missing
                    ? QStringLiteral("The prior last-good snapshot disappeared")
                    : lastGoodRead.errorMessage;
        return false;
      }
      const auto parsed = parseCompatibleDesiredState(
          QByteArrayView(lastGoodRead.bytes), catalog, actions
      );
      if (!parsed || parsed->state.readOnly
          || parsed->state.revision != record.before->revision ||
          hashBytes(lastGoodRead.bytes) != record.before->snapshotDigest) {
        error = QStringLiteral(
            "The prior last-good snapshot changed after prepare");
        return false;
      }
    } else if (lastGoodRead.status != StoreReadStatus::Missing) {
      error = lastGoodRead.present()
                  ? QStringLiteral("A last-good snapshot appeared after the "
                                   "transaction was prepared")
                  : lastGoodRead.errorMessage;
      return false;
    }
    return true;
  }

  [[nodiscard]] bool crossCheckGeneration(const PendingRecord &record,
                                          QString &error) const {
    return verifyGeneration(record, catalog, actions, error);
  }

  [[nodiscard]] bool verifyGeneration(const PendingRecord &record,
                                      const Hyprland::Catalog &catalog,
                                      const Hyprland::ActionCatalog &actions,
                                      QString &error) const {
    const auto verified = generations.verify(record.after.nonce);
    if (!verified.success || !verified.generation) {
      error = verified.errorMessage;
      return false;
    }
    const auto &generation = *verified.generation;
    const auto candidateCatalogDigest = record.candidate.catalogDigest;
    if (catalog.digest == QLatin1String(Hyprland::catalog057Digest)
        && candidateCatalogDigest != catalog.digest) {
      const auto &prior = previousRelease();
      if (!prior.catalog || !prior.actions) {
        error = QStringLiteral("The previous Hyprland contract is unavailable");
        return false;
      }
      return checkManifest(record, generation, *prior.catalog.value, *prior.actions.value, error);
    }
    return checkManifest(record, generation, catalog, actions, error);
  }

  static bool checkManifest(const PendingRecord &record, const auto &generation,
                            const Hyprland::Catalog &catalog,
                            const Hyprland::ActionCatalog &actions, QString &error) {
    const auto candidateCatalogDigest = record.candidate.catalogDigest;
    const auto catalogAuthorityCompatible =
        candidateCatalogDigest == Hyprland::catalogDigest(catalog)
        || (acceptsBindingsQuarantineAuthority(catalog)
            && (candidateCatalogDigest == QLatin1String(
                    preDeviceQuarantineCatalogDigest
                )
                || candidateCatalogDigest == QLatin1String(
                    deviceQuarantineCatalogDigest
                )));
    const auto candidateActionDigest = record.candidate.actionCatalogDigest;
    const auto actionAuthorityCompatible =
        candidateActionDigest == Hyprland::actionCatalogDigest(actions)
        || (acceptsPreSharedSpacingAuthority(actions)
            && candidateActionDigest == QLatin1String(
                preSharedSpacingActionCatalogDigest
            ));
    if (generation.id != record.after.generation ||
        generation.entrypoint != record.after.entrypoint ||
        generation.snapshotDigest != record.snapshotDigest ||
        generation.revision != record.candidate.revision) {
      error = QStringLiteral(
          "The immutable generation does not match the transaction journal");
      return false;
    }
    const auto manifest = Hyprland::JsonSupport::parseStrictObject(
        QByteArrayView(generation.manifest), 4 * 1024 * 1024, 32);
    if (!manifest ||
        manifest.value->value(QStringLiteral("catalogDigest")).toString() !=
            candidateCatalogDigest ||
        manifest.value->value(QStringLiteral("actionCatalogDigest"))
                .toString() != candidateActionDigest ||
        manifest.value->value(QStringLiteral("targetHyprland")).toString() !=
            record.candidate.targetHyprland ||
        !manifest.value->value(QStringLiteral("compatibleHyprland"))
             .isObject() ||
        manifest.value->value(QStringLiteral("compatibleHyprland"))
                .toObject() != compatibleHyprlandObject(catalog) ||
        !catalogAuthorityCompatible ||
        !actionAuthorityCompatible) {
      error = QStringLiteral(
          "The generation is outside the active catalog authority");
      return false;
    }
    return true;
  }

  [[nodiscard]] bool crossCheckNextLogin(const NextLoginRecord &record,
                                        QString &error) const {
    return crossCheckGeneration(PendingRecord{
        .candidate = record.state, .candidateBytes = record.stateBytes,
        .snapshotDigest = record.generation.snapshotDigest,
        .after = record.generation}, error);
  }

  [[nodiscard]] StoreOperationResult persistNextLogin(
      const std::optional<NextLoginRecord> &record) {
    return record ? store.write(StoreFile::NextLogin, nextLoginBytes(*record))
                  : store.remove(StoreFile::NextLogin);
  }

  [[nodiscard]] bool loadNextLogin(QString &error) {
    nextLogin.reset();
    const auto stored = store.read(StoreFile::NextLogin);
    if (stored.status == StoreReadStatus::Missing) return true;
    if (!stored.present()) { error = stored.errorMessage; return false; }
    const auto object = Hyprland::JsonSupport::parseStrictObject(
        stored.bytes, Hyprland::maximumDesiredStateBytes + 64 * 1024, 64);
    const auto parsed = object
        ? parseNextLoginObject(*object.value, catalog, actions) : std::nullopt;
    if (!parsed || nextLoginBytes(*parsed) != stored.bytes || !applied
        || parsed->routingGeneration != applied->generation
        || !crossCheckNextLogin(*parsed, error)) {
      if (error.isEmpty()) error = QStringLiteral("Next-login configuration metadata is inconsistent");
      return false;
    }
    nextLogin = *parsed;
    return true;
  }

  [[nodiscard]] bool reconcilePending(QString &error) {
    const auto stored = store.read(StoreFile::Pending);
    if (stored.status == StoreReadStatus::Missing)
      return true;
    if (!stored.present()) {
      error = stored.errorMessage;
      return false;
    }
    auto parsed =
        parsePendingBytes(QByteArrayView(stored.bytes), catalog, actions);
    if (!parsed) {
      error = QStringLiteral("The pending compositor transaction is invalid");
      return false;
    }
    pending = std::move(*parsed);
    if (!crossCheckGeneration(*pending, error))
      return false;
    if (pending->nextLogin && !crossCheckNextLogin(*pending->nextLogin, error))
      return false;

    QByteArray currentDesiredBytes;
    DesiredState currentDesired;
    if (!readCanonicalSnapshot(StoreFile::Desired, currentDesiredBytes,
                               currentDesired, error)) {
      return false;
    }
    const auto currentDesiredDigest = hashBytes(currentDesiredBytes);
    const auto desiredIsBefore =
        currentDesired.revision == pending->expectedRevision &&
        currentDesiredDigest == pending->beforeDesiredDigest;
    const auto desiredIsAfter =
        currentDesired.revision == pending->candidate.revision &&
        currentDesiredDigest == pending->snapshotDigest;
    const auto availableApply = pending->kind == PendingKind::AvailableApply;
    if ((!desiredIsBefore && !desiredIsAfter) || (availableApply && !desiredIsBefore)) {
      error = QStringLiteral(
          "Pending recovery found an unrelated desired snapshot");
      return false;
    }

    const auto activationRead = store.read(StoreFile::Activation);
    std::optional<AppliedRecord> currentActivation;
    if (activationRead.present()) {
      currentActivation = parseAppliedBytes(activationRead.bytes);
      if (!currentActivation) {
        error =
            QStringLiteral("The activation record is invalid during recovery");
        return false;
      }
    } else if (activationRead.status != StoreReadStatus::Missing) {
      error = activationRead.errorMessage;
      return false;
    }
    const auto activationIsBefore = currentActivation == pending->before;
    const auto activationIsAfter =
        currentActivation && *currentActivation == pending->after;
    if (!activationIsBefore && !activationIsAfter) {
      error = QStringLiteral(
          "Pending recovery found an unrelated activation tuple");
      return false;
    }

    const auto lastGoodRead = store.read(StoreFile::LastGood);
    bool lastGoodIsBefore = false;
    bool lastGoodIsAfter = false;
    if (lastGoodRead.status == StoreReadStatus::Missing) {
      lastGoodIsBefore = !pending->before;
    } else if (!lastGoodRead.present()) {
      error = lastGoodRead.errorMessage;
      return false;
    } else {
      const auto parsedLast = parseCompatibleDesiredState(
          QByteArrayView(lastGoodRead.bytes), catalog, actions
      );
      if (!parsedLast || parsedLast->state.readOnly) {
        error = QStringLiteral(
            "Pending recovery found an invalid last-good snapshot");
        return false;
      }
      const auto lastGoodDigest = hashBytes(lastGoodRead.bytes);
      lastGoodIsAfter =
          parsedLast->state.revision == pending->candidate.revision &&
          lastGoodDigest == pending->snapshotDigest;
      lastGoodIsBefore =
          pending->before &&
          parsedLast->state.revision == pending->before->revision &&
          lastGoodDigest == pending->before->snapshotDigest;
    }
    if (!lastGoodIsBefore && !lastGoodIsAfter) {
      error = QStringLiteral(
          "Pending recovery found an unrelated last-good snapshot");
      return false;
    }

    if (pending->phase == PendingPhase::Prepared) {
      if (!desiredIsBefore || !activationIsBefore || !lastGoodIsBefore) {
        error = QStringLiteral(
            "Prepared transaction recovery found modified authority state");
        return false;
      }
      const auto removed = store.remove(StoreFile::Pending);
      if (!removed.success) {
        error = removed.errorMessage;
        return false;
      }
      pending.reset();
      loadState = QStringLiteral("recovered");
      return true;
    }

    // "committing" is the durable success decision written only after the
    // executor proved the exact nonce. Roll forward every mirror.
    if ((activationIsAfter && ((!availableApply && !desiredIsAfter) || !lastGoodIsAfter)) ||
        (lastGoodIsAfter && !availableApply && !desiredIsAfter)) {
      error = QStringLiteral(
          "Confirmed transaction mirrors violate durable write order");
      return false;
    }
    if ((!availableApply && !store.write(StoreFile::Desired, pending->candidateBytes).success) ||
        !store.write(StoreFile::LastGood, pending->candidateBytes).success ||
        !store.write(StoreFile::Activation, appliedBytes(pending->after))
             .success || !persistNextLogin(pending->nextLogin).success) {
      error = QStringLiteral(
          "Cannot roll forward a confirmed compositor transaction");
      return false;
    }
    const auto removed = store.remove(StoreFile::Pending);
    if (!removed.success) {
      error = removed.errorMessage;
      return false;
    }
    pending.reset();
    loadState = QStringLiteral("recovered");
    return true;
  }

  [[nodiscard]] DesiredState initialState() const {
    auto state = Hyprland::defaultDesiredState(catalog, actions);
    if (actions.digest == QLatin1String(Hyprland::reviewedActionCatalogDigest)
        || actions.digest == QLatin1String(Hyprland::actionCatalog057Digest))
      state.bindings = Hyprland::initialKeyBindings();
    return state;
  }

  void loadCloseProfile() {
    const auto saved = store.read(StoreFile::CloseShortcutProfile);
    if (saved.status == StoreReadStatus::Missing) return;
    // A damaged checkpoint is not proof that a saved choice is an old default.
    if (!saved.present() || !saved.bytes.startsWith("v1\n")) {
      qWarning() << "Cannot verify the close shortcut checkpoint. Keeping saved overrides.";
      closeProfile = QByteArrayLiteral("v1\n");
      return;
    }
    closeProfile = saved.bytes;
  }

  bool legacyCloseGeneration(const AppliedRecord &record) const {
    return closeProfile.isEmpty() || closeProfile.split('\n').contains(record.generation.toLatin1());
  }

  void tryCheckpointCloseProfile() {
    QString error;
    if (!checkpointCloseProfile(error))
      qWarning() << "Could not record the Super+Q migration. Will retry before saving a matching override.";
  }

  [[nodiscard]] bool checkpointCloseProfile(QString &error) {
    if (!closeProfile.isEmpty() || missing || desired.readOnly) return true;
    // A failed or interrupted refresh can leave an old applied or staged
    // snapshot in place. Pin those proofs without rewriting last-good.
    QByteArray checkpoint("v1\n");
    if (applied) checkpoint += applied->generation.toLatin1() + '\n';
    if (nextLogin) checkpoint += nextLogin->generation.generation.toLatin1() + '\n';
    const auto saved = store.write(StoreFile::CloseShortcutProfile, checkpoint);
    if (!saved.success) {
      error = saved.errorMessage;
      return false;
    }
    closeProfile = checkpoint;
    return true;
  }

  [[nodiscard]] bool canResolve(const AppliedRecord &record) const {
    return validSha256(record.generation) && validSha256(record.snapshotDigest)
        && record.entrypoint == generations.directoryForNonce(record.nonce)
                                    + QStringLiteral("/hyprland.lua")
        && generations.absentAfterReset(record.nonce)
        && store.read(StoreFile::Pending).status == StoreReadStatus::Missing
        && store.read(StoreFile::NextLogin).status == StoreReadStatus::Missing;
  }

  [[nodiscard]] std::optional<QByteArray> resolutionCandidate(
      const MissingConfiguration &saved, bool restore) const {
    const auto previous = parseCompatibleDesiredState(saved.desired, catalog, actions);
    const auto last = parseCompatibleDesiredState(saved.lastGood, catalog, actions);
    const auto record = parseAppliedBytes(saved.activation);
    if (!previous || previous->state.readOnly || !last || last->state.readOnly
        || !record || !canResolve(*record)
        || record->snapshotDigest != hashBytes(saved.lastGood)
        || record->revision != last->state.revision
        || record->revision > previous->state.revision
        || previous->state.revision == std::numeric_limits<quint64>::max())
      return std::nullopt;

    auto chosen = restore ? currentAuthorityState(*last, catalog, actions, legacyCloseGeneration(*record))
                          : std::optional<DesiredState>(initialState());
    if (!chosen) return std::nullopt;
    chosen->revision = previous->state.revision + 1;
    const auto bytes = Hyprland::serializeDesiredState(*chosen);
    const auto parsed = Hyprland::parseDesiredState(bytes, catalog, actions);
    if (!parsed || parsed.value->readOnly || *parsed.value != *chosen)
      return std::nullopt;
    return bytes;
  }

  // A durable decision binds the three archived inputs. A crash can leave
  // only a prefix of the writes below. Never overwrite unrelated new state.
  [[nodiscard]] bool finishResolution(QString &error) {
    const auto decision = store.read(StoreFile::Resolution);
    if (decision.status == StoreReadStatus::Missing) return true;
    const auto old = store.read(StoreFile::PreviousDesired);
    const auto good = store.read(StoreFile::PreviousLastGood);
    const auto active = store.read(StoreFile::PreviousActivation);
    const MissingConfiguration saved{old.bytes, good.bytes, active.bytes};
    const bool restore = decision.bytes == saved.decision(true);
    const auto candidate = resolutionCandidate(saved, restore);
    if (!decision.present() || !old.present() || !good.present() || !active.present()
        || (!restore && decision.bytes != saved.decision(false)) || !candidate) {
      error = QStringLiteral("Cannot verify the pending compositor recovery");
      return false;
    }
    const auto &bytes = *candidate;
    const auto current = store.read(StoreFile::Desired);
    const auto activation = store.read(StoreFile::Activation);
    const auto lastGood = store.read(StoreFile::LastGood);
    const bool removedActivation = activation.status == StoreReadStatus::Missing;
    const bool removedGood = lastGood.status == StoreReadStatus::Missing;
    if (!current.present() || (current.bytes != old.bytes && current.bytes != bytes)
        || (!removedActivation && (!activation.present() || activation.bytes != active.bytes))
        || (!removedGood && (!lastGood.present() || lastGood.bytes != good.bytes))
        || (removedGood && !removedActivation)
        || (removedActivation && current.bytes != bytes)) {
      error = QStringLiteral("The saved compositor settings changed during recovery");
      return false;
    }
    const auto check = [&](const StoreOperationResult &op) {
      if (!op.success) error = op.errorMessage;
      return op.success;
    };
    if ((current.bytes != bytes && !check(store.write(StoreFile::Desired, bytes)))
        || !check(store.remove(StoreFile::Activation))
        || !check(store.remove(StoreFile::LastGood))
        || !check(store.remove(StoreFile::Resolution))) return false;
    missing.reset();
    loadState = restore ? QStringLiteral("recovered") : QStringLiteral("defaulted");
    return true;
  }

  // Diagnose a release mismatch without opening a second authority or
  // migrating anything. A damaged snapshot or generation keeps its error.
  void checkSavedRelease(const StoreReadResult &wanted, const StoreReadResult &good,
                         const StoreReadResult &active, QString &error) const {
    if (!diagnostic || good.present() != active.present()) return;
    const auto &[version, other, commands] = *diagnostic;
    const auto target = parseCompatibleDesiredState(wanted.bytes, other, commands);
    if (!target || target->state.readOnly) return;
    bool matches = target->state.catalogDigest == other.digest;
    const auto staged = store.read(StoreFile::NextLogin);
    if (!good.present()) {
      if (staged.status != StoreReadStatus::Missing) return;
    } else {
      const auto last = parseCompatibleDesiredState(good.bytes, other, commands);
      const auto record = parseAppliedBytes(active.bytes);
      QString detail;
      if (!last || last->state.readOnly || !record || record->revision != last->state.revision
          || record->snapshotDigest != hashBytes(good.bytes)
          || !verifyGeneration({.candidate = last->state, .candidateBytes = good.bytes,
                                .snapshotDigest = record->snapshotDigest, .after = *record},
                               other, commands, detail)) return;
      matches |= last->state.catalogDigest == other.digest;
      if (staged.status != StoreReadStatus::Missing) {
        if (!staged.present()) return;
        const auto object = Hyprland::JsonSupport::parseStrictObject(
            staged.bytes, Hyprland::maximumDesiredStateBytes + 64 * 1024, 64);
        const auto next = object
            ? parseNextLoginObject(*object.value, other, commands) : std::nullopt;
        if (!next || nextLoginBytes(*next) != staged.bytes
            || next->routingGeneration != record->generation
            || !verifyGeneration({.candidate = next->state, .candidateBytes = next->stateBytes,
                                  .snapshotDigest = next->generation.snapshotDigest,
                                  .after = next->generation}, other, commands, detail)) return;
      }
    }
    if (!matches) return;
    if (version == QStringLiteral("0.57.2"))
      error = QStringLiteral("This Hyprland 0.57.2 build is not the reviewed release. "
                             "Saved settings are unchanged.");
    else if (version.startsWith(QStringLiteral("0.56.")))
      error = QStringLiteral("Hyprland %1 is running. Settings were saved for a newer Hyprland "
                             "(0.57.2) and are unchanged.").arg(version);
    else
      error = QStringLiteral("Hyprland %1 is running. Settings saved for Hyprland 0.57.2 "
                             "are unchanged.").arg(version);
  }

  [[nodiscard]] bool loadSnapshots(QString &error) {
    desiredSemanticallyMatchesApplied = false;
    auto desiredRead = store.read(StoreFile::Desired);
    auto lastGoodRead = store.read(StoreFile::LastGood);
    const auto activationRead = store.read(StoreFile::Activation);
    if ((desiredRead.status != StoreReadStatus::Missing &&
         !desiredRead.present()) ||
        (lastGoodRead.status != StoreReadStatus::Missing &&
         !lastGoodRead.present()) ||
        (activationRead.status != StoreReadStatus::Missing &&
         !activationRead.present())) {
      error = !desiredRead.errorMessage.isEmpty() ? desiredRead.errorMessage
              : !lastGoodRead.errorMessage.isEmpty()
                  ? lastGoodRead.errorMessage
                  : activationRead.errorMessage;
      return false;
    }

    if (desiredRead.status == StoreReadStatus::Missing &&
        lastGoodRead.status == StoreReadStatus::Missing) {
      if (activationRead.present()) {
        error = QStringLiteral(
            "Activation metadata exists without either desired snapshot");
        return false;
      }
      if (paths.previouslyPresent.contains(paths.desiredPath())) {
        error = QStringLiteral("Waiting for %1").arg(paths.desiredPath());
        return false;
      }
      desired = initialState();
      desiredBytes = Hyprland::serializeDesiredState(desired);
      const auto written = store.write(StoreFile::Desired, desiredBytes);
      if (!written.success) {
        error = written.errorMessage;
        return false;
      }
      desiredRead = {.status = StoreReadStatus::Present, .bytes = desiredBytes};
      loadState = QStringLiteral("defaulted");
    }

    if (desiredRead.status == StoreReadStatus::Missing) {
      // last-good is intentionally not a revision watermark. If a newer
      // desired snapshot was lost, deriving last-good+1 could decrement
      // or reuse an already-issued CAS token (ABA).
      error =
          QStringLiteral("The desired snapshot is missing while last-good "
                         "exists; monotonic revision recovery is unavailable");
      return false;
    }

    const auto parsedDesired = parseCompatibleDesiredState(
        QByteArrayView(desiredRead.bytes), catalog, actions
    );
    if (!parsedDesired) {
      error = QStringLiteral(
          "The desired snapshot is invalid or outside compatible authority"
      );
      checkSavedRelease(desiredRead, lastGoodRead, activationRead, error);
      return false;
    }
    const auto currentDesired = currentAuthorityState(
        *parsedDesired, catalog, actions, closeProfile.isEmpty()
    );
    if (!currentDesired) {
      error = QStringLiteral(
          "The desired snapshot cannot be migrated to current authority"
      );
      checkSavedRelease(desiredRead, lastGoodRead, activationRead, error);
      return false;
    }
    desired = *currentDesired;
    desiredBytes = Hyprland::serializeDesiredState(desired);
    const auto migrateDesiredAuthority =
        parsedDesired->previousRelease || parsedDesired->preSharedSpacingAuthority
        || parsedDesired->preDeviceQuarantineAuthority
        || parsedDesired->preBindingsQuarantineAuthority
        || desired.bindings.size() != parsedDesired->state.bindings.size();
    if (!migrateDesiredAuthority && desiredBytes != desiredRead.bytes) {
      error = QStringLiteral("The desired snapshot is not canonical");
      return false;
    }
    desiredDigest = hashBytes(desiredBytes);
    if (desired.readOnly)
      loadState = QStringLiteral("unsupported");

    if (lastGoodRead.status == StoreReadStatus::Missing) {
      if (activationRead.present()) {
        error = QStringLiteral(
            "Activation metadata exists without last-good state");
        return false;
      }
      applied.reset();
      appliedState.reset();
      lastGoodBytes.clear();
      if (migrateDesiredAuthority) {
        const auto migrated = store.write(StoreFile::Desired, desiredBytes);
        if (!migrated.success) {
          error = migrated.errorMessage;
          return false;
        }
      }
      return true;
    }
    if (!activationRead.present()) {
      error =
          QStringLiteral("Last-good state exists without activation metadata");
      return false;
    }
    const auto parsedLast = parseCompatibleDesiredState(
        QByteArrayView(lastGoodRead.bytes), catalog, actions
    );
    const auto parsedActivation = parseAppliedBytes(activationRead.bytes);
    if (!parsedLast || parsedLast->state.readOnly || !parsedActivation ||
        parsedActivation->revision != parsedLast->state.revision ||
        parsedActivation->snapshotDigest != hashBytes(lastGoodRead.bytes)) {
      error = QStringLiteral("Last-good and activation metadata disagree");
      checkSavedRelease(desiredRead, lastGoodRead, activationRead, error);
      return false;
    }
    PendingRecord proof{
        .candidate = parsedLast->state,
        .candidateBytes = lastGoodRead.bytes,
        .snapshotDigest = parsedActivation->snapshotDigest,
        .after = *parsedActivation,
    };
    if (!desired.readOnly && parsedActivation->revision <= desired.revision
        && canResolve(*parsedActivation)) {
      // Keep the original bytes untouched until the user chooses how to
      // proceed. Do not expose a verified applied revision or take control.
      missing = MissingConfiguration{
          desiredRead.bytes, lastGoodRead.bytes, activationRead.bytes};
      loadState = QStringLiteral("missing-generation");
      return true;
    }
    if (!crossCheckGeneration(proof, error))
      return false;
    const auto currentApplied = currentAuthorityState(
        *parsedLast, catalog, actions, legacyCloseGeneration(*parsedActivation)
    );
    if (!currentApplied) {
      error = QStringLiteral(
          "The last-good snapshot cannot be migrated to current authority"
      );
      return false;
    }
    applied = *parsedActivation;
    appliedState = *currentApplied;
    appliedStoredCloseDefault = appliedState->bindings.size() != parsedLast->state.bindings.size();
    lastGoodBytes = lastGoodRead.bytes;
    desiredSemanticallyMatchesApplied =
        applied->revision == desired.revision && *appliedState == desired;
    if (migrateDesiredAuthority) {
      const auto migrated = store.write(StoreFile::Desired, desiredBytes);
      if (!migrated.success) {
        error = migrated.errorMessage;
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] AuthorityResult stageCandidate(
      const quint64 expectedRevision,
      const QString &nonce,
      const QDateTime &createdAt,
      const PendingKind kind,
      DesiredState candidate,
      QByteArray candidateBytes,
      std::optional<NextLoginRecord> staged = std::nullopt,
      const SessionGenerationSelection &selection = {},
      const QString &targetInstanceSignature = {}
  ) {
    const auto safetyErrors = Hyprland::validateManagedActivationSafety(
        candidate, catalog
    );
    if (!safetyErrors.isEmpty()) {
      return fail(
          QStringLiteral("VerificationFailed"), describeErrors(safetyErrors)
      );
    }
    const auto candidateDigest = hashBytes(candidateBytes);
    auto requirement = activationRequirementForDelta(
        observedState ? &*observedState : appliedState ? &*appliedState : nullptr,
        candidate, catalog
    );
    const auto directory = generations.directoryForNonce(nonce);
    auto rendered = renderGeneration(candidate, catalog, actions, directory,
                                     paths.userCustomPath(), nonce, createdAt, selection);
    if (!rendered) {
      const auto deferred =
          std::ranges::any_of(rendered.errors, [](const auto &item) {
            return item.code == QStringLiteral("renderer.broker-unavailable") ||
                   item.code == QStringLiteral("renderer.uwsm-unavailable");
          });
      return fail(deferred ? QStringLiteral("ActivationRequired")
                           : QStringLiteral("VerificationFailed"),
                  describeErrors(rendered.errors));
    }
    // The renderer reports the strongest mode in the target in isolation.
    // A transaction has a live applied baseline, so unchanged restart or
    // session settings must not upgrade an otherwise reload-only delta.
    rendered.value->activationRequirement = requirement;
    const auto published = generations.publish(*rendered.value);
    if (!published.success || !published.generation) {
      return fail(QStringLiteral("VerificationFailed"), published.errorMessage);
    }
    // A failed one-shot update must not accumulate orphan generations.
    // Never prune anything referenced by a pending or ambiguous decision.
    auto cleanup = qScopeGuard([&] {
      if (nonce == closeUpdateNonce && !failed && !pending
          && !generations.discardAborted(nonce, published.generation->id))
        qWarning() << "Could not remove the unprepared shortcut generation";
    });
    PendingRecord transaction{
        .kind = kind,
        .phase = PendingPhase::Prepared,
        .expectedRevision = expectedRevision,
        .beforeDesiredDigest = desiredDigest,
        .candidate = std::move(candidate),
        .candidateBytes = std::move(candidateBytes),
        .snapshotDigest = candidateDigest,
        .after =
            AppliedRecord{
                .revision = published.generation->revision,
                .snapshotDigest = candidateDigest,
                .generation = published.generation->id,
                .nonce = nonce,
                .entrypoint = published.generation->entrypoint,
                .requirement = requirement,
            },
        .before = applied,
    };
    if (staged) {
      staged->routingGeneration = transaction.after.generation;
      transaction.nextLogin = std::move(staged);
    }
    QString verificationError;
    if (!crossCheckGeneration(transaction, verificationError)) {
      return fail(QStringLiteral("VerificationFailed"), verificationError);
    }
    if (transaction.nextLogin
        && !crossCheckNextLogin(*transaction.nextLogin, verificationError))
      return fail(QStringLiteral("VerificationFailed"), verificationError);
    const auto persisted =
        store.write(StoreFile::Pending, pendingBytes(transaction));
    if (!persisted.success) {
      if (persisted.committedButNotDurable)
        failed = true;
      return fail(QStringLiteral("PersistenceFailed"), persisted.errorMessage);
    }
    pending = std::move(transaction);
    return {
        .success = true,
        .snapshot = snapshot(),
        .prepared =
            ActivationGeneration{
                .id = published.generation->id,
                .nonce = nonce,
                .snapshotDigest = published.generation->snapshotDigest,
                .revision = published.generation->revision,
                .directory = published.generation->directory,
                .entrypoint = published.generation->entrypoint,
                .manifest = published.generation->manifest,
                .requirement = requirement,
                .targetInstanceSignature = targetInstanceSignature,
            },
    };
  }

  [[nodiscard]] AuthorityResult prepare(const quint64 expectedRevision,
                                        const QString &nonce,
                                        const QDateTime &createdAt,
                                        const bool recovery) {
    if (!initialized || failed)
      return fail(QStringLiteral("Unavailable"),
                  QStringLiteral("The compositor authority is unavailable"));
    if (desired.readOnly || missing)
      return fail(
          QStringLiteral("ReadOnly"),
          QStringLiteral(
              "The desired snapshot is compatibility-preserved read-only"));
    if (pending)
      return fail(
          QStringLiteral("ApplyFailed"),
          QStringLiteral("A compositor transaction is already pending"));
    if (expectedRevision != desired.revision)
      return fail(QStringLiteral("StaleRevision"),
                  QStringLiteral("The desired revision changed"));
    if (recovery && !appliedState)
      return fail(
          QStringLiteral("RecoveryUnavailable"),
          QStringLiteral("No successfully applied snapshot is available"));
    if (recovery && expectedRevision == std::numeric_limits<quint64>::max())
      return fail(QStringLiteral("RevisionExhausted"),
                  QStringLiteral("The desired revision cannot advance"));

    DesiredState candidate = recovery
        ? (observedState ? *observedState : *appliedState) : desired;
    if (recovery)
      candidate.revision = expectedRevision + 1;
    auto candidateBytes = Hyprland::serializeDesiredState(candidate);
    return stageCandidate(
        expectedRevision, nonce, createdAt,
        recovery ? PendingKind::Recovery : PendingKind::Apply,
        std::move(candidate), std::move(candidateBytes), std::nullopt, {},
        recovery ? observedInstance : QString{}
    );
  }

  [[nodiscard]] AuthorityResult prepareAvailable(
      const quint64 expectedRevision, const QString &nonce,
      const QDateTime &createdAt, const QString &instanceSignature) {
    if (!initialized || failed || !appliedState || !applied)
      return fail(QStringLiteral("Unavailable"),
                  QStringLiteral("A known managed session baseline is required"));
    if (desired.readOnly || missing)
      return fail(QStringLiteral("ReadOnly"), QStringLiteral("The desired snapshot is read-only"));
    if (pending)
      return fail(QStringLiteral("ApplyFailed"), QStringLiteral("A compositor transaction is already pending"));
    if (expectedRevision != desired.revision)
      return fail(QStringLiteral("StaleRevision"), QStringLiteral("The desired revision changed"));
    if (instanceSignature.isEmpty())
      return fail(QStringLiteral("VerificationFailed"), QStringLiteral("The current compositor instance is unavailable"));
    if (observedState && observedInstance != instanceSignature)
      return fail(QStringLiteral("VerificationFailed"), QStringLiteral(
          "The compositor session changed after its startup configuration was observed"));
    if (nextLogin && !observedState
        && instanceSignature != nextLogin->currentInstanceSignature)
      return fail(QStringLiteral("ActivationRequired"), QStringLiteral(
          "The next-sign-in configuration has not been observed in this compositor session; its reload baseline is unknown"));

    const auto &baseline = observedState ? *observedState : *appliedState;
    auto candidate = reloadableDesiredState(baseline, desired, catalog);
    auto candidateBytes = Hyprland::serializeDesiredState(candidate);
    const auto parsed = Hyprland::parseDesiredState(candidateBytes, catalog, actions);
    if (!parsed || parsed.value->readOnly
        || activationRequirementForDelta(&baseline, candidate, catalog)
            != ActivationRequirement::Reload)
      return fail(QStringLiteral("VerificationFailed"),
                  QStringLiteral("The available configuration is not a valid reload-only snapshot"));
    if (candidate == desired)
      return stageCandidate(expectedRevision, nonce, createdAt,
          PendingKind::AvailableApply, std::move(candidate), std::move(candidateBytes),
          std::nullopt, {}, instanceSignature);

    const auto safetyErrors = Hyprland::validateManagedActivationSafety(desired, catalog);
    if (!safetyErrors.isEmpty())
      return fail(QStringLiteral("VerificationFailed"), describeErrors(safetyErrors));
    const auto startupNonce = hashBytes(QByteArrayLiteral("next-login:") + nonce.toUtf8());
    const auto startupDirectory = generations.directoryForNonce(startupNonce);
    auto rendered = renderGeneration(desired, catalog, actions, startupDirectory,
        paths.userCustomPath(), startupNonce, createdAt,
        SessionGenerationSelection{.recordSessionSelection = true});
    if (!rendered)
      return fail(QStringLiteral("VerificationFailed"), describeErrors(rendered.errors));
    const auto published = generations.publish(*rendered.value);
    if (!published.success || !published.generation)
      return fail(QStringLiteral("VerificationFailed"), published.errorMessage);
    NextLoginRecord staged{
        .state = desired, .stateBytes = desiredBytes,
        .generation = AppliedRecord{
            .revision = desired.revision, .snapshotDigest = desiredDigest,
            .generation = published.generation->id, .nonce = startupNonce,
            .entrypoint = published.generation->entrypoint,
            .requirement = activationRequirementForDelta(&baseline, desired, catalog)},
        .currentInstanceSignature = instanceSignature,
    };
    return stageCandidate(expectedRevision, nonce, createdAt,
        PendingKind::AvailableApply, std::move(candidate), std::move(candidateBytes),
        std::move(staged), SessionGenerationSelection{
            .recordSessionSelection = true,
            .currentInstanceSignature = instanceSignature,
            .nextLoginNonce = startupNonce,
            .nextLoginEntrypoint = published.generation->entrypoint,
            .priorEntrypoint = applied->entrypoint}, instanceSignature);
  }

  [[nodiscard]] AuthorityResult prepareDisplay(
      const quint64 expectedRevision,
      const Hyprland::DisplayProfile &profile,
      const Hyprland::ConnectedDisplayTopology &topology,
      const QString &nonce,
      const QDateTime &createdAt
  ) {
    if (!initialized || failed)
      return fail(QStringLiteral("Unavailable"),
                  QStringLiteral("The compositor authority is unavailable"));
    if (desired.readOnly || missing)
      return fail(QStringLiteral("ReadOnly"),
                  QStringLiteral("The desired snapshot is read-only"));
    if (pending)
      return fail(QStringLiteral("ConfirmationPending"),
                  QStringLiteral("A compositor transaction is already pending"));
    if (expectedRevision != desired.revision)
      return fail(QStringLiteral("StaleRevision"),
                  QStringLiteral("The desired revision changed"));
    const auto exactAppliedBaseline = applied && appliedState
        && ((observedState && *observedState == desired)
            || (applied->revision == desired.revision
                && (applied->snapshotDigest == desiredDigest
                    || desiredSemanticallyMatchesApplied)
                && *appliedState == desired));
    if (!exactAppliedBaseline) {
      return fail(
          QStringLiteral("DisplayScopeConflict"),
          QStringLiteral(
              "A display preview requires the exact current applied baseline"
          )
      );
    }
    const auto candidate = Hyprland::buildDisplayCandidate(
        desired, profile, topology, catalog, actions
    );
    if (!candidate) {
      return fail(QStringLiteral("InvalidDisplayProfile"),
                  describeErrors(candidate.errors));
    }
    return stageCandidate(
        expectedRevision, nonce, createdAt, PendingKind::DisplayPreview,
        candidate.value->state, candidate.value->bytes,
        std::nullopt, {}, observedInstance
    );
  }
};

ConfigurationTransaction::ConfigurationTransaction(
    StorePaths paths, Hyprland::Catalog catalog,
    Hyprland::ActionCatalog actionCatalog, std::optional<ReleaseDiagnostic> diagnostic)
    : impl_(std::make_unique<Impl>(std::move(paths), std::move(catalog),
                                   std::move(actionCatalog))) {
  impl_->diagnostic = std::move(diagnostic);
}

ConfigurationTransaction::~ConfigurationTransaction() = default;

AuthorityResult ConfigurationTransaction::initialize() {
  if (impl_->initialized) {
    return impl_->fail(
        QStringLiteral("Unavailable"),
        QStringLiteral("The compositor authority was already initialized"));
  }
  const auto stored = impl_->store.initialize();
  if (!stored.success) {
    impl_->failed = true;
    impl_->loadState = QStringLiteral("unavailable");
    return impl_->fail(QStringLiteral("Unavailable"), stored.errorMessage);
  }
  const auto generated = impl_->generations.initialize();
  if (!generated.success) {
    impl_->failed = true;
    impl_->generations.shutdown();
    impl_->store.shutdown();
    return impl_->fail(QStringLiteral("Unavailable"), generated.errorMessage);
  }
  impl_->initialized = true;
  impl_->loadState = QStringLiteral("normal");
  QString error;
  impl_->loadCloseProfile();
  if (!impl_->finishResolution(error) || !impl_->reconcilePending(error)
      || !impl_->loadSnapshots(error)
      || !impl_->loadNextLogin(error)) {
    impl_->failed = true;
    impl_->loadState = QStringLiteral("unavailable");
    impl_->generations.shutdown();
    impl_->store.shutdown();
    impl_->initialized = false;
    return impl_->fail(QStringLiteral("Unavailable"), error);
  }
  impl_->tryCheckpointCloseProfile();
  return {.success = true, .snapshot = impl_->snapshot()};
}

AuthorityResult ConfigurationTransaction::resolveMissingConfiguration(
    quint64 expectedRevision, bool restoreLastGood) {
  if (!impl_->initialized || impl_->failed || !impl_->missing)
    return impl_->fail(QStringLiteral("RecoveryUnavailable"),
                       QStringLiteral("No missing configuration to recover"));
  if (expectedRevision != impl_->desired.revision)
    return impl_->fail(QStringLiteral("StaleRevision"),
                       QStringLiteral("The desired revision changed"));
  if (expectedRevision == std::numeric_limits<quint64>::max())
    return impl_->fail(QStringLiteral("RevisionExhausted"),
                       QStringLiteral("The desired revision cannot advance"));

  auto &store = impl_->store;
  const auto &saved = *impl_->missing;
  const auto record = parseAppliedBytes(saved.activation);
  const auto matches = [&](StoreFile file, const QByteArray &expected) {
    const auto current = store.read(file);
    return current.present() && current.bytes == expected;
  };
  if (!record || !impl_->canResolve(*record)
      || store.read(StoreFile::Resolution).status != StoreReadStatus::Missing
      || !matches(StoreFile::Desired, saved.desired)
      || !matches(StoreFile::LastGood, saved.lastGood)
      || !matches(StoreFile::Activation, saved.activation))
    return impl_->fail(QStringLiteral("StaleRevision"),
                       QStringLiteral("The compositor files changed during recovery"));

  // Never journal a choice that cannot be resumed. In particular, a
  // failed migration must leave Start fresh available to the user.
  if (!impl_->resolutionCandidate(saved, restoreLastGood))
    return impl_->fail(QStringLiteral("RecoveryUnavailable"),
                       QStringLiteral("Cannot prepare the selected compositor settings"));

  QString error;
  const auto save = [&](StoreFile file, const QByteArray &bytes) {
    const auto result = store.write(file, bytes);
    if (!result.success) error = result.errorMessage;
    if (result.committedButNotDurable) impl_->failed = true;
    return result.success;
  };
  if (!save(StoreFile::PreviousDesired, saved.desired)
      || !save(StoreFile::PreviousLastGood, saved.lastGood)
      || !save(StoreFile::PreviousActivation, saved.activation)
      || !save(StoreFile::Resolution, saved.decision(restoreLastGood)))
    return impl_->fail(QStringLiteral("PersistenceFailed"), error);
  if (!impl_->finishResolution(error) || !impl_->loadSnapshots(error)) {
    impl_->failed = true;
    return impl_->fail(QStringLiteral("RecoveryFailed"), error);
  }
  impl_->tryCheckpointCloseProfile();
  return {.success = true, .snapshot = impl_->snapshot()};
}

FilesystemContextResult
ConfigurationTransaction::duplicateActivationFilesystemContext() const {
  if (!impl_->initialized || impl_->failed || !impl_->store.rootsStillNamed() ||
      !impl_->generations.directoryStillNamed()) {
    return {
        .success = false,
        .errorCode = QStringLiteral("PersistenceFailed"),
        .errorMessage = QStringLiteral(
            "The compositor authority filesystem roots are unavailable"),
    };
  }

  ActivationFilesystemContext context;
  context.stateRoot = impl_->paths.stateRoot;
  context.configRoot = impl_->paths.configRoot;
  context.managedConfigRoot = impl_->paths.managedConfigRoot;
  context.stableEntrypoint = impl_->paths.stableEntrypointPath();
  context.stateDirectoryFd = duplicateDescriptor(
      impl_->store.stateDirectoryFd());
  context.configDirectoryFd = duplicateDescriptor(
      impl_->store.configDirectoryFd());
  context.managedDirectoryFd = duplicateDescriptor(
      impl_->store.managedDirectoryFd());
  context.generationsDirectoryFd = duplicateDescriptor(
      impl_->generations.directoryFd());
  if (!context.complete() || !impl_->store.rootsStillNamed() ||
      !impl_->generations.directoryStillNamed()) {
    return {
        .success = false,
        .errorCode = QStringLiteral("PersistenceFailed"),
        .errorMessage = QStringLiteral(
            "The compositor authority filesystem identity changed while "
            "being shared with the activation backend"),
    };
  }

  FilesystemContextResult result{.success = true};
  result.context.emplace(std::move(context));
  return result;
}

AuthoritySnapshot ConfigurationTransaction::snapshot() const {
  return impl_->snapshot();
}

QByteArray ConfigurationTransaction::optionCatalog() const {
  return Hyprland::canonicalCatalogJson(impl_->catalog);
}

QByteArray ConfigurationTransaction::actionCatalog() const {
  return Hyprland::canonicalActionCatalogJson(impl_->actions);
}

QByteArray ConfigurationTransaction::configSchema() const {
  return impl_->actions.configSchemaDocument;
}

Hyprland::ValidationErrors
ConfigurationTransaction::currentActivationSafetyErrors() const {
  return Hyprland::validateManagedActivationSafety(
      impl_->desired, impl_->catalog
  );
}

AuthorityResult
ConfigurationTransaction::replaceSnapshot(const quint64 expectedRevision,
                                          const QByteArray &candidateBytes) {
  if (!impl_->initialized || impl_->failed)
    return impl_->fail(
        QStringLiteral("Unavailable"),
        QStringLiteral("The compositor authority is unavailable"));
  if (impl_->desired.readOnly || impl_->missing)
    return impl_->fail(QStringLiteral("ReadOnly"),
                       QStringLiteral("The desired snapshot is read-only"));
  const auto currentToken = expectedRevision == impl_->desired.revision;
  const auto possibleRetry =
      expectedRevision != std::numeric_limits<quint64>::max() &&
      expectedRevision + 1 == impl_->desired.revision;
  if (!currentToken && !possibleRetry) {
    return impl_->fail(QStringLiteral("StaleRevision"),
                       QStringLiteral("The desired revision changed"));
  }
  const auto parsed = Hyprland::parseDesiredState(
      QByteArrayView(candidateBytes), impl_->catalog, impl_->actions);
  if (!parsed || parsed.value->readOnly ||
      parsed.value->revision != expectedRevision) {
    return impl_->fail(
        QStringLiteral("InvalidSnapshot"),
        parsed ? QStringLiteral(
                     "The candidate must embed the current expected revision")
               : describeErrors(parsed.errors));
  }
  auto canonical = Hyprland::serializeDesiredState(*parsed.value);
  if (possibleRetry) {
    auto retried = *parsed.value;
    retried.revision = impl_->desired.revision;
    if (Hyprland::serializeDesiredState(retried) == impl_->desiredBytes) {
      return {.success = true, .snapshot = impl_->snapshot()};
    }
    return impl_->fail(QStringLiteral("StaleRevision"),
                       QStringLiteral("The desired revision changed"));
  }
  if (impl_->pending)
    return impl_->fail(
        QStringLiteral("ConfirmationPending"),
        QStringLiteral("A compositor transaction is already pending")
    );
  if (canonical == impl_->desiredBytes) {
    return {.success = true, .snapshot = impl_->snapshot()};
  }
  if (expectedRevision == std::numeric_limits<quint64>::max()) {
    return impl_->fail(QStringLiteral("RevisionExhausted"),
                       QStringLiteral("The desired revision cannot advance"));
  }
  auto next = *parsed.value;
  next.revision = expectedRevision + 1;
  canonical = Hyprland::serializeDesiredState(next);
  const auto revalidated = Hyprland::parseDesiredState(
      QByteArrayView(canonical), impl_->catalog, impl_->actions);
  if (!revalidated || *revalidated.value != next) {
    return impl_->fail(
        QStringLiteral("InvalidSnapshot"),
        QStringLiteral(
            "The incremented candidate failed canonical validation"));
  }
  const auto safetyErrors = Hyprland::validateManagedActivationSafety(
      next, impl_->catalog
  );
  if (!safetyErrors.isEmpty()) {
    return impl_->fail(
        QStringLiteral("InvalidSnapshot"), describeErrors(safetyErrors)
    );
  }
  // Only an exact copy of the former default could be mistaken for an
  // unmigrated choice on restart. Other settings can still be saved.
  if (impl_->closeProfile.isEmpty()) {
    auto probe = next;
    QString error;
    if (removeStoredCloseDefault(probe) && !impl_->checkpointCloseProfile(error))
      return impl_->fail(QStringLiteral("PersistenceFailed"), error);
  }
  const auto persisted = impl_->store.write(StoreFile::Desired, canonical);
  if (!persisted.success) {
    if (persisted.committedButNotDurable)
      impl_->failed = true;
    return impl_->fail(QStringLiteral("PersistenceFailed"),
                       persisted.errorMessage);
  }
  impl_->desired = std::move(next);
  impl_->desiredBytes = std::move(canonical);
  impl_->desiredDigest = hashBytes(impl_->desiredBytes);
  impl_->desiredSemanticallyMatchesApplied = false;
  impl_->loadState = QStringLiteral("normal");
  return {.success = true, .snapshot = impl_->snapshot()};
}

AuthorityResult
ConfigurationTransaction::prepareApply(const quint64 expectedRevision,
                                       const QString &nonce,
                                       const QDateTime &createdAt) {
  return impl_->prepare(expectedRevision, nonce, createdAt, false);
}

AuthorityResult
ConfigurationTransaction::prepareAvailableApply(
    const quint64 expectedRevision, const QString &nonce,
    const QDateTime &createdAt, const QString &instanceSignature) {
  return impl_->prepareAvailable(expectedRevision, nonce, createdAt, instanceSignature);
}

bool ConfigurationTransaction::beginCloseShortcutUpdate(
    const QString &generation, const QString &nonce) {
  const auto current = impl_->snapshot();
  const auto selected = impl_->observedState ? current.stagedGenerationDigest
                                             : current.generationDigest;
  if (!current.writable || current.applyState != QStringLiteral("current")
      || generation.isEmpty() || selected != generation || nonce.isEmpty())
    return false;
  const auto previous = impl_->store.read(StoreFile::CloseShortcutAttempt);
  if (previous.status != StoreReadStatus::Missing
      && (!previous.present() || previous.bytes == generation.toLatin1()))
    return false;
  impl_->closeUpdateNonce = nonce;
  return true;
}

bool ConfigurationTransaction::recordCloseShortcutAttempt(const QString &generation) {
  if (!impl_->pending || impl_->failed || impl_->closeUpdateNonce.isEmpty()
      || impl_->pending->after.nonce != impl_->closeUpdateNonce)
    return false;
  const auto current = impl_->snapshot();
  const auto &selected = impl_->observedState ? current.stagedGenerationDigest
                                              : current.generationDigest;
  if (generation.isEmpty() || generation != selected) return false;
  const auto saved = impl_->store.write(StoreFile::CloseShortcutAttempt, generation.toLatin1());
  if (saved.committedButNotDurable && !impl_->store.remove(StoreFile::CloseShortcutAttempt).success)
    qWarning() << "Could not clear the unconfirmed shortcut update marker";
  return saved.success;
}

void ConfigurationTransaction::discardUnsentCloseShortcutAttempt() {
  if (!impl_->pending || impl_->closeUpdateNonce.isEmpty()
      || impl_->pending->after.nonce != impl_->closeUpdateNonce)
    return;
  if (!impl_->store.remove(StoreFile::CloseShortcutAttempt).success)
    qWarning() << "Could not clear the unsent shortcut update marker";
}

void ConfigurationTransaction::forgetSessionConfiguration() {
  if (!impl_->initialized || impl_->failed || impl_->pending) return;
  impl_->observedState.reset();
  impl_->observedInstance.clear();
}

void ConfigurationTransaction::observeSessionConfiguration(
    const SessionConfigurationObservation &observation) {
  if (!impl_->initialized || impl_->failed || impl_->pending
      || !observation.conclusive()) return;
  forgetSessionConfiguration();
  if (!observation.loadedAtStartup || !impl_->nextLogin
      || observation.selectedNonce != impl_->nextLogin->generation.nonce)
    return;
  QString error;
  if (!impl_->crossCheckNextLogin(*impl_->nextLogin, error)) return;
  impl_->observedState = impl_->nextLogin->state;
  if (impl_->legacyCloseGeneration(impl_->nextLogin->generation))
    removeStoredCloseDefault(*impl_->observedState);
  impl_->observedInstance = observation.instanceSignature;
}

AuthorityResult
ConfigurationTransaction::prepareRecovery(const quint64 expectedRevision,
                                          const QString &nonce,
                                          const QDateTime &createdAt) {
  return impl_->prepare(expectedRevision, nonce, createdAt, true);
}

AuthorityResult ConfigurationTransaction::prepareDisplayApply(
    const quint64 expectedRevision,
    const Hyprland::DisplayProfile &profile,
    const Hyprland::ConnectedDisplayTopology &topology,
    const QString &nonce,
    const QDateTime &createdAt
) {
  return impl_->prepareDisplay(
      expectedRevision, profile, topology, nonce, createdAt
  );
}

AuthorityResult
ConfigurationTransaction::commitApply(const QString &generation) {
  if (!impl_->initialized || impl_->failed || !impl_->pending
      || impl_->displayAbort != Impl::DisplayAbort::None)
    return impl_->fail(
        QStringLiteral("ApplyFailed"),
        QStringLiteral("No prepared compositor transaction exists"));
  if (impl_->pending->after.generation != generation)
    return impl_->fail(
        QStringLiteral("VerificationFailed"),
        QStringLiteral(
            "The generation does not match the pending transaction"));
  if (impl_->pending->phase != PendingPhase::Prepared) {
    return impl_->fail(QStringLiteral("ApplyFailed"),
                       QStringLiteral("The compositor transaction already has "
                                      "a durable commit decision"));
  }
  QString verificationError;
  if (!impl_->crossCheckGeneration(*impl_->pending, verificationError))
    return impl_->fail(QStringLiteral("VerificationFailed"), verificationError);
  if (impl_->pending->nextLogin
      && !impl_->crossCheckNextLogin(*impl_->pending->nextLogin, verificationError))
    return impl_->fail(QStringLiteral("VerificationFailed"), verificationError);
  auto committing = *impl_->pending;
  committing.phase = PendingPhase::Committing;
  auto persisted =
      impl_->store.write(StoreFile::Pending, pendingBytes(committing));
  if (!persisted.success) {
    auto result = impl_->fail(QStringLiteral("PersistenceFailed"),
                              persisted.errorMessage);
    if (persisted.committedButNotDurable) {
      impl_->failed = true;
      result = impl_->fail(QStringLiteral("PersistenceFailed"),
                           persisted.errorMessage);
      result.commitDecisionMayExist = true;
    }
    return result;
  }
  impl_->pending = std::move(committing);
  const auto durableFailure = [this](QString code, QString message) {
    auto result = impl_->fail(std::move(code), std::move(message));
    result.commitDecisionDurable = true;
    result.commitDecisionMayExist = true;
    return result;
  };
  // commitApply is invoked only after the executor positively proved this
  // generation. Persist that irreversible success decision before checking
  // or changing any mirrors; a damaged mirror must leave a one-way recovery
  // journal, never turn live activation into an abortable prepared state.
  if (!impl_->persistentStateMatchesBefore(*impl_->pending,
                                           verificationError)) {
    impl_->failed = true;
    return durableFailure(QStringLiteral("PersistenceFailed"),
                          verificationError);
  }
  if (impl_->pending->kind == PendingKind::Recovery ||
      impl_->pending->kind == PendingKind::DisplayPreview) {
    persisted =
        impl_->store.write(StoreFile::Desired, impl_->pending->candidateBytes);
    if (!persisted.success) {
      impl_->failed = true;
      return durableFailure(QStringLiteral("PersistenceFailed"),
                            persisted.errorMessage);
    }
  }
  persisted =
      impl_->store.write(StoreFile::LastGood, impl_->pending->candidateBytes);
  if (!persisted.success) {
    impl_->failed = true;
    return durableFailure(QStringLiteral("PersistenceFailed"),
                          persisted.errorMessage);
  }
  persisted = impl_->store.write(StoreFile::Activation,
                                 appliedBytes(impl_->pending->after));
  if (!persisted.success) {
    impl_->failed = true;
    return durableFailure(QStringLiteral("PersistenceFailed"),
                          persisted.errorMessage);
  }
  persisted = impl_->persistNextLogin(impl_->pending->nextLogin);
  if (!persisted.success) {
    impl_->failed = true;
    return durableFailure(QStringLiteral("PersistenceFailed"), persisted.errorMessage);
  }
  const auto publishesDesired =
      impl_->pending->kind == PendingKind::Recovery ||
      impl_->pending->kind == PendingKind::DisplayPreview;
  const auto recovery = impl_->pending->kind == PendingKind::Recovery;
  const auto committed = *impl_->pending;
  persisted = impl_->store.remove(StoreFile::Pending);
  if (!persisted.success) {
    impl_->failed = true;
    return durableFailure(QStringLiteral("PersistenceFailed"),
                          persisted.errorMessage);
  }
  impl_->pending.reset();
  if (publishesDesired) {
    impl_->desired = committed.candidate;
    impl_->desiredBytes = committed.candidateBytes;
    impl_->desiredDigest = committed.snapshotDigest;
    impl_->loadState = recovery ? QStringLiteral("recovered")
                                : QStringLiteral("normal");
  } else {
    impl_->loadState = QStringLiteral("normal");
  }
  impl_->applied = committed.after;
  impl_->appliedState = committed.candidate;
  impl_->appliedStoredCloseDefault = false;
  impl_->closeUpdateNonce.clear();
  if (!impl_->store.remove(StoreFile::CloseShortcutAttempt).success)
    qWarning() << "Could not clear the shortcut update marker";
  impl_->lastGoodBytes = committed.candidateBytes;
  impl_->nextLogin = committed.nextLogin;
  impl_->observedState.reset();
  impl_->observedInstance.clear();
  impl_->desiredSemanticallyMatchesApplied = false;
  return {
      .success = true,
      .commitDecisionDurable = true,
      .commitDecisionMayExist = true,
      .snapshot = impl_->snapshot(),
  };
}

AuthorityResult
ConfigurationTransaction::abortApply(const QString &generation) {
  if (!impl_->initialized || impl_->failed || !impl_->pending)
    return impl_->fail(
        QStringLiteral("ApplyFailed"),
        QStringLiteral("No prepared compositor transaction exists"));
  if (impl_->pending->after.generation != generation)
    return impl_->fail(
        QStringLiteral("VerificationFailed"),
        QStringLiteral(
            "The generation does not match the pending transaction"));
  if (impl_->pending->phase != PendingPhase::Prepared) {
    impl_->failed = true;
    return impl_->fail(
        QStringLiteral("ApplyFailed"),
        QStringLiteral("A confirmed commit decision cannot be aborted"));
  }
  // Once a display rollback is confirmed, only its closing step may
  // repeat. Never clear a failed or possibly committed transaction.
  const bool display = impl_->pending->kind == PendingKind::DisplayPreview;
  if (display && impl_->displayAbort == Impl::DisplayAbort::None)
    impl_->displayAbort = Impl::DisplayAbort::RemoveJournal;
  QString verificationError;
  if (!impl_->persistentStateMatchesBefore(*impl_->pending,
                                           verificationError)) {
    if (!display) impl_->failed = true;
    return impl_->fail(QStringLiteral("ApplyFailed"), verificationError);
  }
  const auto removed = display
      ? impl_->store.closeDisplayPreview(
            pendingBytes(*impl_->pending),
            impl_->displayAbort == Impl::DisplayAbort::SyncRemoval)
      : impl_->store.remove(StoreFile::Pending);
  if (!removed.success) {
    if (!display) impl_->failed = true;
    else if (removed.committedButNotDurable)
      impl_->displayAbort = Impl::DisplayAbort::SyncRemoval;
    return impl_->fail(QStringLiteral("PersistenceFailed"),
                       removed.errorMessage);
  }
  impl_->displayAbort = Impl::DisplayAbort::None;
  const auto nonce = impl_->pending->after.nonce;
  impl_->pending.reset();
  if (nonce == impl_->closeUpdateNonce) {
    impl_->closeUpdateNonce.clear();
    if (!impl_->generations.discardAborted(nonce, generation))
      qWarning() << "Could not remove the aborted shortcut generation";
  }
  return {.success = true, .snapshot = impl_->snapshot()};
}

GenerationResult
ConfigurationTransaction::verifyGeneration(const QString &nonce) const {
  return impl_->generations.verify(nonce);
}

} // namespace HyprShelld::Compositor
