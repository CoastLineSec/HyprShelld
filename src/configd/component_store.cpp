#include "component_store.h"

#include "component/component_contract.h"
#include "component/surface_plan.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <limits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr auto workspaceSwitcherLabelModePackageDigest =
    "f4febcab5a093a803d35b93ae5300df3149f9bff5a571c759c771fe61699f0f7";
constexpr auto workspaceSwitcherIdentifierFlagsPackageDigest =
    "4887e8c9e981ce892d39382e696de83d5b2dee4236e83db6da84780064aeaf54";
constexpr auto launcherInitialPackageDigest =
    "4b1f3e577e3835271ca83c14aeb85a4a200eef3201f6b1a6a19ba7e5bce0128a";
constexpr auto systemTrayInitialPackageDigest =
    "9db4b318c70a214d9dee13c4e3a09c121c142ce8a0065a63dc8123ac4f5a5d77";
constexpr auto networkInitialPackageDigest =
    "721efd23e15d27a306d91d6ebb8f3444ae24a15ce9ed7e7c39b55d4531cc74cb";
constexpr auto networkChooserPackageDigest =
    "071c4bc6a0444aa3f205ff1cfc77551459fc3fd53e4ce3cfb0cd14487b02d067";
constexpr auto networkManagementPackageDigest =
    "d0eea73e6bb6f329a55d2724810703d1d4bdc18ee90f1dfb4f768c49ec65ab3e";
constexpr auto networkMetricsPackageDigest =
    "fca9e78a30e6e228427e454ee12c6b74edbe95950a0f80fdc80a12faaf6a09af";
constexpr auto systemMonitorInitialPackageDigest =
    "df28d39b27c3e7ec6e6d686d06b16af842d1f9206fd30f3ee667c611c424fa49";
constexpr auto systemMonitorCpuPackageDigest =
    "1472e205f6e896ca488fcc210cec034509ce02e96fb3735dbfb764cce9e0620e";
constexpr auto systemMonitorGpuPackageDigest =
    "17f5e46f42a224be19830d62bddf5fbedcd0634456645550ba16927b68938a98";
constexpr auto systemMonitorMemoryPackageDigest =
    "750c33891e7cbfc892afee92aa3f770b284726eda553e04800f6c1348ca14905";
constexpr auto systemMonitorStoragePackageDigest =
    "a6cfa2b4cc1030ebc3163c086d92e20e3f4abe43f81be0669628894d49710ebc";
constexpr auto systemMonitorHealthPackageDigest =
    "f806302f28d000dd8fb69315d804912673cc92a302b6bd215329c964ed961919";
constexpr auto systemMonitorSensorsPackageDigest =
    "80e099f7c49a2d36a55a87804d675f6ae0508fc9ba69a9b53a6830d0b8bdc7c9";
constexpr auto systemMonitorApplicationsPackageDigest =
    "cc0185b8a3fe1bd402706251d2ce125b90817e96c7ac65fa8e2d112ada66cd9f";
constexpr auto systemMonitorSectionsPackageDigest =
    "c8d3be24c1200ae1210efa9530e541a72e47e9ec5610b24790e8cd2f165145f4";
constexpr auto systemMonitorGraphsPackageDigest =
    "398a14eba8bd95431293ec970b6295e0dae4fc0675cc24c62783c30b2c35eb8e";
constexpr auto privacyScreenPackageDigest =
    "ed8e2bc7ff8e31a8052dd3f6256195162b681b5b54fd939f4d33aadac2c72194";
constexpr auto privacyDevicesPackageDigest =
    "a80efc095bd17a9db962c2e9467d953543d299c5d9bda886af21660a4187151c";
constexpr auto privacyUsbPackageDigest =
    "ea1b52d1e09a0acc9cf615fb20b12386708fb1afb2b484d8dc8c0c6bf61b2491";
constexpr auto keyboardLayoutInitialPackageDigest =
    "6be393b1f6283a8d1f2745c5254784974fb1dafa2220270bb4d2ea365cc2c6de";
constexpr auto keyboardLayoutSelectorPackageDigest =
    "818d8fd5e1810dd8ecc024289ab01f95bf7eac21f820639f86c818fd139be6a2";
constexpr auto mediaInitialPackageDigest =
    "e0bf7267dd02f2334e278615812f4be411a4472aecce949a2da9fdc5bd59dfef";
constexpr auto bluetoothInitialPackageDigest =
    "4610ccc1c91478697eac4e24199c9171620b475dce9ad4d5719fcef2422399b7";
constexpr auto bluetoothDisplayPackageDigest =
    "9b733414c0d24e913869911eb6a0a8426a3cacdece4bec218e968ce084e2b687";
constexpr auto powerInitialPackageDigest =
    "1409921ebfd26e0b0b88966cad8b4a8eb639937af49c6478cc5216971ef9cb78";
constexpr auto powerHibernatePackageDigest =
    "23098a47b47d1cede7767631b4a7a8d825365b777ea6a09dbb8f7ca7ced1331c";
constexpr auto audioInitialPackageDigest =
    "71b2f358fa2a26e0cbf95c7605236a6095204c85a6af2f32858b6f80bc16921e";
constexpr auto audioDisplayPackageDigest =
    "9125de8f5e7fb1a91fbf867699069bf856168f3f6879cca92aa1c0e8b07e8369";
constexpr auto audioAlignmentPackageDigest =
    "893f9584215144c595d8c0eec9cd34711948136447dfa1aa7c43a0a839f31249";
constexpr auto microphoneInitialPackageDigest =
    "d026d70e10d3f49e6d2b8eba9a75d04fe916b809743e4eaad67bac5dc0c98c32";
constexpr auto microphoneDisplayPackageDigest =
    "b647c3de31bd1e25593ce74a051db68a12ab6bc19e4cadfdd7c90a8e7728e17d";
constexpr auto microphoneAlignmentPackageDigest =
    "6a791bf54d6c61517ebc097e2c5dfdcde4a75220eaf11ac2689ef885f090686f";
constexpr auto sharedCalendarsPackageDigest =
    "e11b83d6c2d7c3f6f88f12325269fc871c301917ee5903044cf1c6a362fa83cf";
constexpr auto timeAlignmentPackageDigest =
    "90db21c59eb95b492b4086fd59dd7f70300acbb1e5996ccbd5ba4657e42e7863";
constexpr auto calendarAgendaPackageDigest =
    "eb9a9b5b2ebdc48af7f3d418f95624257b30f5544677db2ae18aa8b43000a839";
constexpr auto clockLayoutPackageDigest =
    "f1ebd7e9014d338b6fdb6f9727f41a5106ec152cf369c1b6165d7fde0bd7b12d";
constexpr auto calendarPopoutPackageDigest =
    "08ad7603de4cdbe47582db71c3fd7546e16c2c6366e2f8f53d8bd311c1e3df21";
constexpr auto dateTimeFacePackageDigest =
    "3e1b5796578250455d37940577fef60e7761030d6a4114fff365aa225d4beea8";
constexpr auto timeInitialPackageDigest =
    "b65ea18ba90e590f632c1592e3a6d0666c63cd5eba6d1db5c61fe102e69fb2ad";
constexpr auto timeSecondsPackageDigest =
    "2dc29c826dab275d9db8da1f21575a3d5cbef38b0f20d2ba060693f55ef3f86c";
constexpr auto calendardInitialPackageDigest =
    "37a1e016796a77731789bf3fd89f6c69a59cb614c7a6ab6d95995e4207debd1f";
constexpr auto calendardViewsPackageDigest =
    "5bb3610f39bdbbcaabf4e26998efc8f1d34ff7860f39af9b3a4a47239e14b1dc";
constexpr auto contactsdInitialPackageDigest =
    "9bc1ce10b8d60b66b971effd17b7a9e12ad6ddc3ded1472e8d5110c080c6b3fc";
constexpr auto filesInitialPackageDigest =
    "98e8acf49b721d94ef8324211834b9a43a0957ff0e0c86ceb6dd6a2c6e5dc6e8";
constexpr auto notepaddInitialPackageDigest =
    "d7dc4be5a6dc2241a3ad8895042b83f7d93f2de977b3d82a75600bf3f63d8d1c";
constexpr auto weatherdInitialPackageDigest =
    "e2c24910c5e68843e15f253f4f9766632d9b7589619fb32e2e76e4c597c5a79b";
constexpr auto clockdInitialPackageDigest =
    "897099b2f0784efef7551e5a5a1a053b52fb7bdc815c67bd594f364ee4c13f43";
constexpr auto calculatordInitialPackageDigest =
    "9bfb94b6f0438034709065d27f87da559c2a9786e8e564998572741b9b7d5e9e";
constexpr auto emaildInitialPackageDigest =
    "39c35b6b5caad8944041dc4e383c967bc6f24ddda9103d82cf26c2a22ee7a92c";

enum class FileStatus {
    Missing,
    Valid,
    Damaged,
    Unsupported,
    Unreadable,
};

struct ReadResult final {
    FileStatus status = FileStatus::Missing;
    Components::ComponentConfiguration state;
    QString error;
};

class FileDescriptor final {
public:
    explicit FileDescriptor(const int value)
        : value_(value)
    {
    }

    ~FileDescriptor()
    {
        if (value_ >= 0) {
            ::close(value_);
        }
    }

    FileDescriptor(const FileDescriptor &) = delete;
    FileDescriptor &operator=(const FileDescriptor &) = delete;

    [[nodiscard]] int get() const
    {
        return value_;
    }

private:
    int value_ = -1;
};

QString openError(const QString &path, const int errorNumber)
{
    return QStringLiteral("Cannot safely read %1: %2")
        .arg(path, QString::fromLocal8Bit(std::strerror(errorNumber)));
}

QString describeErrors(const Components::ValidationErrors &errors)
{
    QStringList details;
    details.reserve(errors.size());
    for (const auto &error : errors) {
        details.append(
            QStringLiteral("%1 [%2]: %3")
                .arg(error.path, error.code, error.message)
        );
    }
    return details.join(QStringLiteral("; "));
}

bool hasUnsupportedFormat(const Components::ValidationErrors &errors)
{
    return std::ranges::any_of(errors, [](const auto &error) {
        return error.code == QStringLiteral("component-config.unsupported-format");
    });
}

bool hasExactKeys(const QJsonObject &object, QStringList keys)
{
    auto actual = object.keys();
    actual.sort();
    keys.sort();
    return actual == keys;
}

bool isExactInteger(
    const QJsonValue &value,
    const qint64 minimum,
    const qint64 maximum
)
{
    if (!value.isDouble()) {
        return false;
    }
    const auto integer = value.toInteger(minimum - 1);
    return integer >= minimum
        && integer <= maximum
        && value.toDouble() == static_cast<double>(integer);
}

std::optional<bool> previousTimeSeconds(const QJsonObject &settings)
{
    if (settings.isEmpty()) return false;
    if (!hasExactKeys(settings, {QStringLiteral("showSeconds")}) ||
        !settings.value(QStringLiteral("showSeconds")).isBool()) return std::nullopt;
    return settings.value(QStringLiteral("showSeconds")).toBool();
}

std::optional<QJsonObject> migratedTimeSettings(
    const QJsonObject &saved, const QString &digest
)
{
    if (digest == QLatin1StringView(timeSecondsPackageDigest)) {
        if (!previousTimeSeconds(saved).has_value())
            return std::nullopt;
        return Components::legacyTimeSettings();
    }
    if (digest == QLatin1StringView(timeInitialPackageDigest)) {
        if (!saved.isEmpty())
            return std::nullopt;
        return Components::legacyTimeSettings();
    }

    const bool hadSharedCalendars = digest == QLatin1StringView(sharedCalendarsPackageDigest);
    const bool hadLocalAgenda = hadSharedCalendars || digest == QLatin1StringView(calendarAgendaPackageDigest);
    const bool hadLayout = hadLocalAgenda || digest == QLatin1StringView(clockLayoutPackageDigest);
    const bool hadClickAction = hadLayout || digest == QLatin1StringView(calendarPopoutPackageDigest);
    // Date-bearing packages filled omitted instance keys from their schema.
    auto result = Components::timeDefaultSettings();
    if (!hadClickAction)
        result.insert(QStringLiteral("clickAction"), QStringLiteral("time-settings"));
    for (auto it = saved.begin(); it != saved.end(); ++it) {
        const auto key = it.key();
        if (key != QStringLiteral("displayMode") && key != QStringLiteral("dateStyle")
            && key != QStringLiteral("customDateFormat")
            && !(hadClickAction && key == QStringLiteral("clickAction"))
            && !(hadLocalAgenda && key == QStringLiteral("showLocalEvents"))
            && !(hadSharedCalendars && key == QStringLiteral("sharedCalendars"))
            && !(hadLayout && (key == QStringLiteral("layout") || key == QStringLiteral("order")
                               || key == QStringLiteral("emphasis")))) {
            return std::nullopt;
        }
        result.insert(key, it.value());
    }
    if (!Components::isValidTimeSettings(result))
        return std::nullopt;
    return result;
}

std::optional<QJsonObject> migrateWorkspaceSwitcherLabelMode(
    const QJsonObject &settings
)
{
    if (!hasExactKeys(
            settings,
            {
                QStringLiteral("labelMode"),
                QStringLiteral("showApplications"),
                QStringLiteral("maximumApplications"),
                QStringLiteral("occupiedOnly"),
                QStringLiteral("scrollMode"),
            }
        )) {
        return std::nullopt;
    }

    const auto labelMode = settings.value(QStringLiteral("labelMode"));
    const auto showApplications = settings.value(
        QStringLiteral("showApplications")
    );
    const auto maximumApplications = settings.value(
        QStringLiteral("maximumApplications")
    );
    const auto occupiedOnly = settings.value(QStringLiteral("occupiedOnly"));
    const auto scrollMode = settings.value(QStringLiteral("scrollMode"));
    if (!labelMode.isString() || !showApplications.isBool()
        || !isExactInteger(maximumApplications, 1, 5)
        || !occupiedOnly.isBool() || !scrollMode.isString()) {
        return std::nullopt;
    }

    bool showIdentifiers = false;
    bool showNames = false;
    const auto mode = labelMode.toString();
    if (mode == QStringLiteral("numbers")) {
        showIdentifiers = true;
    } else if (mode == QStringLiteral("names")) {
        showIdentifiers = true;
        showNames = true;
    } else if (mode != QStringLiteral("compact")) {
        return std::nullopt;
    }

    const auto scroll = scrollMode.toString();
    if (scroll != QStringLiteral("disabled")
        && scroll != QStringLiteral("normal")
        && scroll != QStringLiteral("reversed")) {
        return std::nullopt;
    }

    return QJsonObject{
        {QStringLiteral("showIdentifiers"), showIdentifiers},
        {QStringLiteral("showNames"), showNames},
        {QStringLiteral("showApplications"), showApplications},
        {QStringLiteral("maximumApplications"), maximumApplications},
        {QStringLiteral("occupiedOnly"), occupiedOnly},
        {QStringLiteral("scrollMode"), scrollMode},
    };
}

std::optional<Components::ComponentConfiguration>
workspaceSwitcherMigrationCandidate(
    const Components::ComponentConfiguration &current,
    const Components::ConfigurationCatalog &catalog
)
{
    const auto componentId = QString::fromLatin1(
        Components::workspaceSwitcherId
    );
    const auto desired = current.components.constFind(componentId);
    const auto live = catalog.entries.constFind(componentId);
    if (desired == current.components.cend()
        || live == catalog.entries.cend()
        || desired->packageDigest
            != QString::fromLatin1(workspaceSwitcherLabelModePackageDigest)
        || live->packageDigest
            != QString::fromLatin1(
                workspaceSwitcherIdentifierFlagsPackageDigest
            )
        || live->origin != Components::ComponentOrigin::System
        || live->type != Components::ComponentType::BarWidget
        || !desired->grantedCapabilities.isEmpty()
        || !desired->settings.isEmpty()
        || current.revision == std::numeric_limits<quint64>::max()) {
        return std::nullopt;
    }

    auto next = current;
    for (auto instance = next.instances.begin();
         instance != next.instances.end(); ++instance) {
        if (instance->componentId != componentId) {
            continue;
        }
        const auto migrated = migrateWorkspaceSwitcherLabelMode(
            instance->settings
        );
        if (!migrated) {
            return std::nullopt;
        }
        instance->settings = *migrated;
    }
    next.components[componentId].packageDigest = live->packageDigest;
    ++next.revision;

    const auto validated = Components::parseComponentConfiguration(
        QByteArrayView(Components::serializeComponentConfiguration(next)),
        catalog
    );
    if (!validated || *validated.value != next) {
        return std::nullopt;
    }
    return next;
}

std::optional<Components::ComponentConfiguration>
launcherDefaultMigrationCandidate(
    const Components::ComponentConfiguration &current,
    const Components::ConfigurationCatalog &catalog
)
{
    const auto workspaceComponentId = QString::fromLatin1(
        Components::workspaceSwitcherId
    );
    const auto launcherComponentId = QString::fromLatin1(
        Components::launcherComponentId
    );
    const auto workspaceInstanceId = QString::fromLatin1(
        Components::workspaceSwitcherDefaultInstanceId
    );
    const auto launcherInstanceId = QString::fromLatin1(
        Components::launcherDefaultInstanceId
    );
    const auto layoutId = QString::fromLatin1(
        Components::defaultBarLayoutId
    );
    const auto workspaceDesired = current.components.constFind(
        workspaceComponentId
    );
    const auto workspaceInstance = current.instances.constFind(
        workspaceInstanceId
    );
    const auto layout = current.bars.constFind(layoutId);
    const auto workspaceCatalog = catalog.entries.constFind(
        workspaceComponentId
    );
    const auto launcherCatalog = catalog.entries.constFind(
        launcherComponentId
    );

    // This is the exact protected default shipped immediately before Launcher.
    // Any authored revision or composition remains untouched.
    if (current.revision != 0 || current.components.size() != 1
        || workspaceDesired == current.components.cend()
        || workspaceDesired->packageDigest
            != QString::fromLatin1(
                workspaceSwitcherIdentifierFlagsPackageDigest
            )
        || !workspaceDesired->enabled
        || !workspaceDesired->grantedCapabilities.isEmpty()
        || !workspaceDesired->settings.isEmpty()
        || current.instances.size() != 1
        || workspaceInstance == current.instances.cend()
        || workspaceInstance->componentId != workspaceComponentId
        || !workspaceInstance->enabled
        || workspaceInstance->settings
            != Components::workspaceSwitcherDefaultSettings()
        || current.bars.size() != 1 || layout == current.bars.cend()
        || layout->outputs.mode != QStringLiteral("all")
        || !layout->outputs.names.isEmpty()
        || layout->start != QStringList{workspaceInstanceId}
        || !layout->center.isEmpty() || !layout->end.isEmpty()
        || workspaceCatalog == catalog.entries.cend()
        || workspaceCatalog->packageDigest
            != QString::fromLatin1(
                workspaceSwitcherIdentifierFlagsPackageDigest
            )
        || workspaceCatalog->origin != Components::ComponentOrigin::System
        || workspaceCatalog->type != Components::ComponentType::BarWidget
        || launcherCatalog == catalog.entries.cend()
        || launcherCatalog->packageDigest
            != QString::fromLatin1(launcherInitialPackageDigest)
        || launcherCatalog->origin != Components::ComponentOrigin::System
        || launcherCatalog->type != Components::ComponentType::BarWidget) {
        return std::nullopt;
    }

    auto next = current;
    next.components.insert(
        launcherComponentId,
        {
            .packageDigest = launcherCatalog->packageDigest,
            .enabled = true,
        }
    );
    next.instances.insert(
        launcherInstanceId,
        {
            .componentId = launcherComponentId,
            .enabled = true,
        }
    );
    next.bars[layoutId].start.prepend(launcherInstanceId);
    ++next.revision;

    const auto validated = Components::parseComponentConfiguration(
        QByteArrayView(Components::serializeComponentConfiguration(next)),
        catalog
    );
    if (!validated || *validated.value != next) {
        return std::nullopt;
    }
    return next;
}

std::optional<Components::ComponentConfiguration> migrationCandidate(
    const Components::ComponentConfiguration &current,
    const Components::ConfigurationCatalog &catalog
)
{
    auto next = current;
    if (const auto workspace = workspaceSwitcherMigrationCandidate(
            next, catalog
        )) {
        next = *workspace;
    } else if (const auto launcher = launcherDefaultMigrationCandidate(
            next, catalog
        )) {
        next = *launcher;
    }

    const auto timeId = QString::fromLatin1(Components::timeComponentId);
    const auto instanceId = QString::fromLatin1(Components::timeDefaultInstanceId);
    const auto timeCatalog = catalog.entries.constFind(timeId);
    const auto oldTime = next.components.find(timeId);
    if (oldTime != next.components.end()
        && (oldTime->packageDigest == QLatin1StringView(sharedCalendarsPackageDigest)
            || oldTime->packageDigest == QLatin1StringView(calendarAgendaPackageDigest)
            || oldTime->packageDigest == QLatin1StringView(clockLayoutPackageDigest)
            || oldTime->packageDigest == QLatin1StringView(calendarPopoutPackageDigest)
            || oldTime->packageDigest == QLatin1StringView(dateTimeFacePackageDigest)
            || oldTime->packageDigest == QLatin1StringView(timeSecondsPackageDigest)
            || oldTime->packageDigest == QLatin1StringView(timeInitialPackageDigest))
        && oldTime->settings.isEmpty() && oldTime->grantedCapabilities.isEmpty()
        && timeCatalog != catalog.entries.cend()
        && timeCatalog->packageDigest == QLatin1StringView(timeAlignmentPackageDigest)
        && timeCatalog->origin == Components::ComponentOrigin::System
        && timeCatalog->type == Components::ComponentType::BarWidget
        && current.revision < std::numeric_limits<quint64>::max()) {
        auto migrated = next.instances;
        bool recognized = true;
        for (auto &instance : migrated) {
            if (instance.componentId != timeId)
                continue;
            const auto settings = migratedTimeSettings(instance.settings, oldTime->packageDigest);
            if (!settings) {
                recognized = false;
                break;
            }
            instance.settings = *settings;
        }
        if (recognized) {
            next.instances = std::move(migrated);
            oldTime->packageDigest = timeCatalog->packageDigest;
            next.revision = current.revision + 1;
        }
    }
    // Validate every instance before upgrading the component, including disabled ones.
    const auto upgradeWidgetSettings = [&](const char *id, const char *oldDigest, const char *newDigest,
                                           const QList<const char *> &newSettings = {},
                                           QLatin1StringView emptySettingsDigest = {}) {
        auto desired = next.components.find(QString::fromLatin1(id));
        const auto entry = catalog.entries.constFind(QString::fromLatin1(id));
        if (current.revision == std::numeric_limits<quint64>::max()
            || desired == next.components.end()
            || (desired->packageDigest != QLatin1StringView(oldDigest)
                && (emptySettingsDigest.isEmpty() || desired->packageDigest != emptySettingsDigest))
            || !desired->settings.isEmpty() || !desired->grantedCapabilities.isEmpty()
            || entry == catalog.entries.cend() || entry->packageDigest != QLatin1StringView(newDigest)
            || entry->origin != Components::ComponentOrigin::System || entry->type != Components::ComponentType::BarWidget
            || entry->runtimeKind != Components::RuntimeKind::BuiltinV1 || !entry->activationSupported
            || !entry->requestedCapabilities.isEmpty())
            return;
        const bool privacy = QLatin1StringView(id) == QLatin1StringView(Components::privacyIndicatorComponentId);
        const bool expectsEmptySettings = newSettings.isEmpty() || desired->packageDigest == emptySettingsDigest;
        auto migrated = next.instances;
        for (auto &instance : migrated) {
            if (instance.componentId != QLatin1StringView(id))
                continue;
            if (expectsEmptySettings && !instance.settings.isEmpty())
                return;
            if (instance.componentId == QLatin1StringView(Components::systemMonitorComponentId)) {
                const auto display = instance.settings.value(QStringLiteral("display")).toString();
                if (display == u"graph" || display == u"graph-percent")
                    return;
                if (desired->packageDigest == QLatin1StringView(systemMonitorInitialPackageDigest)
                    || desired->packageDigest == QLatin1StringView(systemMonitorCpuPackageDigest)) {
                    const auto metrics = instance.settings.value(QStringLiteral("metrics")).toString();
                    if (metrics == u"gpu" || metrics == u"all")
                        return;
                }
            }
            for (const char *setting : newSettings) {
                if (instance.settings.contains(QLatin1StringView(setting)))
                    return;
            }
            const auto settings = Components::normalizeSettings(
                entry->settingsSchema, Components::SettingScope::Instance, instance.settings);
            if (!settings || (privacy && !Components::isValidPrivacyIndicatorWidgetSettings(*settings.value)))
                return;
            instance.settings = *settings.value;
        }
        next.instances = std::move(migrated);
        desired->packageDigest = entry->packageDigest;
        next.revision = current.revision + 1;
    };
    upgradeWidgetSettings(Components::audioComponentId, audioDisplayPackageDigest, audioAlignmentPackageDigest,
                          {"stackAlignment"}, QLatin1StringView(audioInitialPackageDigest));
    upgradeWidgetSettings(Components::microphoneComponentId, microphoneDisplayPackageDigest, microphoneAlignmentPackageDigest,
                          {"stackAlignment"}, QLatin1StringView(microphoneInitialPackageDigest));
    upgradeWidgetSettings(Components::powerComponentId, powerInitialPackageDigest, powerHibernatePackageDigest,
                          {"showHibernate"});
    for (const char *oldDigest : {privacyScreenPackageDigest, privacyDevicesPackageDigest})
        upgradeWidgetSettings(Components::privacyIndicatorComponentId, oldDigest, privacyUsbPackageDigest,
                              {"checkUsbCameras"});
    upgradeWidgetSettings(Components::keyboardLayoutComponentId, keyboardLayoutInitialPackageDigest,
                          keyboardLayoutSelectorPackageDigest, {"keyboard"});
    // Walk backwards so each older package rejects all keys introduced after it.
    QList<const char *> newMonitorSettings;
    const auto upgradeMonitor = [&](const char *oldDigest, const QList<const char *> &added) {
        newMonitorSettings.append(added);
        upgradeWidgetSettings(Components::systemMonitorComponentId, oldDigest, systemMonitorGraphsPackageDigest,
                              newMonitorSettings);
    };
    upgradeMonitor(systemMonitorSectionsPackageDigest, {"graphWidth", "graphHistory"});
    upgradeMonitor(systemMonitorApplicationsPackageDigest, {"showCpu", "showMemory", "sectionOrder", "expandedSections"});
    upgradeMonitor(systemMonitorSensorsPackageDigest, {"showApplications", "applicationSort", "applicationLimit"});
    upgradeMonitor(systemMonitorHealthPackageDigest, {"showSensors", "sensorTemperature", "sensorFanMinimum", "sensorOverrides"});
    upgradeMonitor(systemMonitorStoragePackageDigest, {"showDriveHealth", "driveWarnings", "driveTemperature"});
    upgradeMonitor(systemMonitorMemoryPackageDigest, {"showStorage", "storageDevice"});
    upgradeMonitor(systemMonitorGpuPackageDigest, {"showMemoryDetails"});
    upgradeMonitor(systemMonitorCpuPackageDigest, {"showGpu", "gpuDevice"});
    upgradeMonitor(systemMonitorInitialPackageDigest, {"showTemperature", "showFrequency", "showCores", "showVirtualMachines"});
    upgradeWidgetSettings(Components::bluetoothComponentId, bluetoothInitialPackageDigest, bluetoothDisplayPackageDigest);

    const auto networkId = QString::fromLatin1(Components::networkComponentId);
    const auto network = next.components.find(networkId);
    const auto networkCatalog = catalog.entries.constFind(networkId);
    if (network != next.components.end()
        && (network->packageDigest == QLatin1StringView(networkInitialPackageDigest)
            || network->packageDigest == QLatin1StringView(networkChooserPackageDigest)
            || network->packageDigest == QLatin1StringView(networkManagementPackageDigest))
        && network->grantedCapabilities.isEmpty() && network->settings.isEmpty()
        && networkCatalog != catalog.entries.cend() && networkCatalog->packageDigest == QLatin1StringView(networkMetricsPackageDigest)
        && networkCatalog->origin == Components::ComponentOrigin::System && networkCatalog->type == Components::ComponentType::BarWidget
        && networkCatalog->runtimeKind == Components::RuntimeKind::BuiltinV1 && networkCatalog->activationSupported
        && networkCatalog->requestedCapabilities.isEmpty()
        && current.revision < std::numeric_limits<quint64>::max()
        && std::none_of(next.instances.cbegin(), next.instances.cend(), [&](const auto &instance) {
            return instance.componentId == networkId && !instance.settings.isEmpty();
        })) {
        network->packageDigest = networkCatalog->packageDigest;
        for (auto &instance : next.instances) {
            if (instance.componentId == networkId)
                instance.settings = Components::networkWidgetDefaults();
        }
        next.revision = current.revision + 1;
    }

    const auto main = next.bars.find(QString::fromLatin1(
        Components::defaultBarLayoutId
    ));
    // A retained record, including disabled or unplaced state, marks Time as
    // already introduced. Never overwrite it during a later catalog refresh.
    // Custom configurations without the default layout remain unchanged: every
    // visual instance requires a placement, and migration must not invent a bar.
    if (main != next.bars.end()
        && !next.components.contains(timeId) && !next.instances.contains(instanceId)
        && timeCatalog != catalog.entries.cend()
        && timeCatalog->packageDigest == QLatin1StringView(timeAlignmentPackageDigest)
        && timeCatalog->origin == Components::ComponentOrigin::System
        && timeCatalog->type == Components::ComponentType::BarWidget
        && current.revision < std::numeric_limits<quint64>::max()) {
        next.components.insert(timeId, {
            .packageDigest = timeCatalog->packageDigest,
            .enabled = true,
        });
        next.instances.insert(instanceId, {
            .componentId = timeId,
            .enabled = true,
            .settings = Components::timeDefaultSettings(),
        });
        main->center.append(instanceId);
        next.revision = current.revision + 1;
    }
    // Introduce the bell once on the stock bar. A retained component record
    // also preserves the user's decision to remove or disable its instance.
    const auto notificationsId = QString::fromLatin1(Components::notificationsComponentId);
    const auto bellId = QString::fromLatin1(Components::notificationsDefaultInstanceId);
    const auto notificationsCatalog = catalog.entries.constFind(notificationsId);
    const auto launcherInstanceId = QString::fromLatin1(Components::launcherDefaultInstanceId);
    const auto workspaceInstanceId = QString::fromLatin1(Components::workspaceSwitcherDefaultInstanceId);
    const bool stockStartAndCenter = main != next.bars.end() && next.bars.size() == 1
        && main->outputs.mode == QStringLiteral("all") && main->outputs.names.isEmpty()
        && main->start == QStringList{launcherInstanceId, workspaceInstanceId}
        && main->center == QStringList{instanceId};
    if (stockStartAndCenter && main->end.isEmpty()
        && !next.components.contains(notificationsId) && !next.instances.contains(bellId)
        && notificationsCatalog != catalog.entries.cend()
        && notificationsCatalog->origin == Components::ComponentOrigin::System
        && notificationsCatalog->type == Components::ComponentType::BarWidget
        && notificationsCatalog->packageDigest == QLatin1StringView("2633df176c8f5f4dc32dde6b9d03cead9f5ddc9c81c3897b803a7557e83d3b04")
        && current.revision < std::numeric_limits<quint64>::max()) {
        next.components.insert(notificationsId, {
            .packageDigest = notificationsCatalog->packageDigest, .enabled = true,
        });
        next.instances.insert(bellId, {.componentId = notificationsId, .enabled = true});
        main->end.append(bellId);
        next.revision = current.revision + 1;
    }
    // Only extend a stock bar visibly. On a customized bar, leave the saved
    // order intact and make the new widget available to enable in Settings.
    if (main != next.bars.end() && current.revision < std::numeric_limits<quint64>::max()) {
        const auto stockWidget = [&](const QString &id, const QString &widgetId,
                                     const QJsonObject &settings) {
            const auto entry = catalog.entries.constFind(id);
            return entry != catalog.entries.cend()
                && next.components.value(id) == Components::DesiredComponent{
                    .packageDigest = entry->packageDigest, .enabled = true,
                }
                && next.instances.value(widgetId) == Components::ComponentInstance{
                    .componentId = id, .enabled = true, .settings = settings,
                };
        };
        const auto introduceWidget = [&](const QString &id, const QString &widgetId,
                                         QLatin1StringView digest, QStringList &region, const QString &before, bool stock) {
            const auto entry = catalog.entries.constFind(id);
            if (next.components.contains(id) || next.instances.contains(widgetId)
                || next.instances.size() >= Components::maximumSurfacePlanInstances
                || entry == catalog.entries.cend() || entry->packageDigest != digest
                || entry->origin != Components::ComponentOrigin::System
                || entry->type != Components::ComponentType::BarWidget
                || entry->runtimeKind != Components::RuntimeKind::BuiltinV1
                || !entry->activationSupported)
                return;
            next.components.insert(id, {.packageDigest = entry->packageDigest, .enabled = stock});
            next.instances.insert(widgetId, {.componentId = id, .enabled = true,
                .settings = Components::statusWidgetDefaults(id)});
            if (stock && !before.isEmpty())
                region.insert(region.indexOf(before), widgetId);
            else
                region.append(widgetId);
            next.revision = current.revision + 1;
        };

        const bool stock = stockStartAndCenter
            && stockWidget(QString::fromLatin1(Components::launcherComponentId), launcherInstanceId, {})
            && stockWidget(QString::fromLatin1(Components::workspaceSwitcherId), workspaceInstanceId,
                           Components::workspaceSwitcherDefaultSettings())
            && stockWidget(timeId, instanceId, Components::timeDefaultSettings())
            && stockWidget(notificationsId, bellId, {});
        const auto trayId = QString::fromLatin1(Components::systemTrayComponentId);
        const auto trayInstanceId = QString::fromLatin1(Components::systemTrayDefaultInstanceId);
        introduceWidget(trayId, trayInstanceId, QLatin1StringView(systemTrayInitialPackageDigest), main->end, bellId,
                        stock && main->end == QStringList{bellId});
        const auto audioId = QString::fromLatin1(Components::audioComponentId);
        const auto audioInstanceId = QString::fromLatin1(Components::audioDefaultInstanceId);
        const bool stockTray = stock && stockWidget(trayId, trayInstanceId, {});
        introduceWidget(audioId, audioInstanceId, QLatin1StringView(audioAlignmentPackageDigest), main->end, bellId,
                        stockTray && main->end == QStringList{trayInstanceId, bellId});
        const auto microphoneId = QString::fromLatin1(Components::microphoneComponentId);
        const auto microphoneInstanceId = QString::fromLatin1(Components::microphoneDefaultInstanceId);
        introduceWidget(microphoneId, microphoneInstanceId,
                        QLatin1StringView(microphoneAlignmentPackageDigest), main->end, bellId,
                        stockTray && stockWidget(audioId, audioInstanceId, Components::audioWidgetDefaults())
                            && main->end == QStringList{trayInstanceId, audioInstanceId, bellId});
        introduceWidget(networkId,
                        QString::fromLatin1(Components::networkDefaultInstanceId),
                        QLatin1StringView(networkMetricsPackageDigest), main->end, audioInstanceId,
                        stockTray && stockWidget(audioId, audioInstanceId, Components::audioWidgetDefaults())
                            && stockWidget(microphoneId, microphoneInstanceId, Components::audioWidgetDefaults())
                            && main->end == QStringList{trayInstanceId, audioInstanceId, microphoneInstanceId, bellId});
        const auto networkInstanceId = QString::fromLatin1(Components::networkDefaultInstanceId);
        const bool stockDevices = stockTray && stockWidget(networkId, networkInstanceId, Components::networkWidgetDefaults())
            && stockWidget(audioId, audioInstanceId, Components::audioWidgetDefaults())
            && stockWidget(microphoneId, microphoneInstanceId, Components::audioWidgetDefaults());
        const auto powerId = QString::fromLatin1(Components::powerComponentId);
        const auto powerInstanceId = QString::fromLatin1(Components::powerDefaultInstanceId);
        introduceWidget(powerId, powerInstanceId,
                        QLatin1StringView(powerHibernatePackageDigest), main->end, {},
                        stockDevices && main->end == QStringList{trayInstanceId, networkInstanceId, audioInstanceId, microphoneInstanceId, bellId});
        const bool stockPower = stockDevices && stockWidget(powerId, powerInstanceId, Components::powerWidgetDefaults());
        const auto bluetoothId = QString::fromLatin1(Components::bluetoothComponentId);
        const auto bluetoothInstanceId = QString::fromLatin1(Components::bluetoothDefaultInstanceId);
        introduceWidget(bluetoothId, bluetoothInstanceId,
                        QLatin1StringView(bluetoothDisplayPackageDigest), main->end, audioInstanceId,
                        stockPower && main->end == QStringList{trayInstanceId, networkInstanceId, audioInstanceId,
                                                               microphoneInstanceId, bellId, powerInstanceId});
        introduceWidget(QString::fromLatin1(Components::mediaComponentId),
                        QString::fromLatin1(Components::mediaDefaultInstanceId),
                        QLatin1StringView(mediaInitialPackageDigest), main->start, {},
                        stockPower && stockWidget(bluetoothId, bluetoothInstanceId, Components::bluetoothWidgetDefaults())
                            && main->end == QStringList{trayInstanceId, networkInstanceId, bluetoothInstanceId,
                                                        audioInstanceId, microphoneInstanceId, bellId, powerInstanceId});
    }
    const auto calendardId = QString::fromLatin1(Components::calendardComponentId);
    const auto calendardCatalog = catalog.entries.constFind(calendardId);
    const bool currentCalendard = calendardCatalog != catalog.entries.cend()
        && calendardCatalog->packageDigest == QLatin1StringView(calendardViewsPackageDigest)
        && calendardCatalog->origin == Components::ComponentOrigin::System
        && calendardCatalog->type == Components::ComponentType::ShellApplication
        && calendardCatalog->runtimeKind == Components::RuntimeKind::ProcessV1
        && calendardCatalog->activationSupported;
    const auto oldCalendard = next.components.find(calendardId);
    if (currentCalendard && oldCalendard != next.components.end()
        && oldCalendard->packageDigest == QLatin1StringView(calendardInitialPackageDigest)
        && current.revision < std::numeric_limits<quint64>::max()) {
        auto settings = oldCalendard->settings;
        if (!settings.contains(QStringLiteral("defaultView"))) {
            settings.insert(QStringLiteral("defaultView"), QStringLiteral("month"));
            if (Components::isValidCalendardSettings(settings)) {
                oldCalendard->settings = settings;
                oldCalendard->packageDigest = calendardCatalog->packageDigest;
                next.revision = current.revision + 1;
            }
        }
    }
    // Native applications have no visual instance or placement. Introducing
    // availability must leave custom layouts and every retained app choice alone.
    if (!next.components.contains(calendardId)
        && currentCalendard
        && current.revision < std::numeric_limits<quint64>::max()) {
        next.components.insert(calendardId, {
            .packageDigest = calendardCatalog->packageDigest,
            .enabled = true,
            .settings = Components::calendardDefaultSettings(),
        });
        next.revision = current.revision + 1;
    }
    const auto addApplication = [&](const char *id, const char *digest, const QJsonObject &settings) {
        const auto key = QString::fromLatin1(id);
        const auto entry = catalog.entries.constFind(key);
        if (next.components.contains(key) || entry == catalog.entries.cend()
            || entry->packageDigest != QLatin1StringView(digest)
            || entry->origin != Components::ComponentOrigin::System
            || entry->type != Components::ComponentType::ShellApplication
            || entry->runtimeKind != Components::RuntimeKind::ProcessV1
            || !entry->activationSupported
            || current.revision == std::numeric_limits<quint64>::max()) {
            return;
        }
        next.components.insert(key, {
            .packageDigest = entry->packageDigest,
            .enabled = true,
            .settings = settings,
        });
        next.revision = current.revision + 1;
    };
    addApplication(Components::emaildComponentId, emaildInitialPackageDigest,
                   Components::emaildDefaultSettings());
    addApplication(Components::contactsdComponentId, contactsdInitialPackageDigest, {});
    addApplication(Components::filesComponentId, filesInitialPackageDigest, {});
    addApplication(Components::notepaddComponentId, notepaddInitialPackageDigest, {});
    addApplication(Components::weatherdComponentId, weatherdInitialPackageDigest, {});
    addApplication(Components::clockdComponentId, clockdInitialPackageDigest, {});
    addApplication(Components::calculatordComponentId, calculatordInitialPackageDigest, {});
    if (next == current) {
        return std::nullopt;
    }
    const auto validated = Components::parseComponentConfiguration(
        QByteArrayView(Components::serializeComponentConfiguration(next)), catalog
    );
    return validated && *validated.value == next
        ? std::optional(next) : std::nullopt;
}

ReadResult readSnapshot(
    const QString &path,
    const Components::ConfigurationCatalog &catalog
)
{
    const auto encodedPath = QFile::encodeName(path);
    const auto rawDescriptor = ::open(
        encodedPath.constData(),
        O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW
    );
    if (rawDescriptor < 0) {
        const auto errorNumber = errno;
        if (errorNumber == ENOENT || errorNumber == ENOTDIR) {
            return {};
        }
        return {
            .status = FileStatus::Unreadable,
            .error = openError(path, errorNumber),
        };
    }
    const FileDescriptor descriptor(rawDescriptor);

    struct stat metadata {};
    if (::fstat(descriptor.get(), &metadata) != 0) {
        return {
            .status = FileStatus::Unreadable,
            .error = openError(path, errno),
        };
    }
    if (!S_ISREG(metadata.st_mode)) {
        return {
            .status = FileStatus::Unreadable,
            .error = QStringLiteral(
                "Component configuration is not a regular file: %1"
            ).arg(path),
        };
    }

    const auto size = metadata.st_size;
    if (size < 0
        || size > Components::maximumComponentConfigurationBytes) {
        return {
            .status = FileStatus::Damaged,
            .error = QStringLiteral("Component configuration exceeds the size limit: %1")
                         .arg(path),
        };
    }

    QFile file;
    if (!file.open(
            descriptor.get(),
            QIODevice::ReadOnly,
            QFileDevice::DontCloseHandle
        )) {
        return {
            .status = FileStatus::Unreadable,
            .error = QStringLiteral("Cannot read %1: %2")
                         .arg(path, file.errorString()),
        };
    }
    const auto bytes = file.read(
        Components::maximumComponentConfigurationBytes + 1
    );
    if (bytes.size() > Components::maximumComponentConfigurationBytes) {
        return {
            .status = FileStatus::Damaged,
            .error = QStringLiteral("Component configuration exceeds the size limit: %1")
                         .arg(path),
        };
    }
    if (file.error() != QFileDevice::NoError) {
        return {
            .status = FileStatus::Unreadable,
            .error = QStringLiteral("Cannot read %1: %2")
                         .arg(path, file.errorString()),
        };
    }

    auto parsed = Components::parseComponentConfiguration(
        QByteArrayView(bytes),
        catalog
    );
    if (!parsed) {
        return {
            .status = hasUnsupportedFormat(parsed.errors)
                ? FileStatus::Unsupported
                : FileStatus::Damaged,
            .error = QStringLiteral("Invalid component configuration in %1: %2")
                         .arg(path, describeErrors(parsed.errors)),
        };
    }
    return {
        .status = FileStatus::Valid,
        .state = std::move(*parsed.value),
    };
}

bool writeSnapshot(
    const QString &path,
    const Components::ComponentConfiguration &state,
    QString &error
)
{
    const auto parent = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(parent)) {
        error = QStringLiteral("Cannot create component configuration directory %1")
                    .arg(parent);
        return false;
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        error = QStringLiteral("Cannot write %1: %2")
                    .arg(path, file.errorString());
        return false;
    }
    if (!file.setPermissions(
            QFileDevice::ReadOwner | QFileDevice::WriteOwner
        )) {
        error = QStringLiteral("Cannot protect %1: %2")
                    .arg(path, file.errorString());
        file.cancelWriting();
        return false;
    }
    const auto bytes = Components::serializeComponentConfiguration(state);
    if (file.write(bytes) != bytes.size()) {
        error = QStringLiteral("Cannot write %1: %2")
                    .arg(path, file.errorString());
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        error = QStringLiteral("Cannot commit %1: %2")
                    .arg(path, file.errorString());
        return false;
    }
    return true;
}

bool protectedDefaultMatchesCatalog(
    const Components::ComponentConfiguration &state,
    const Components::ConfigurationCatalog &catalog,
    QString &error
)
{
    const auto calendardId = QString::fromLatin1(Components::calendardComponentId);
    const auto calendardDesired = state.components.constFind(calendardId);
    const auto calendardCatalog = catalog.entries.constFind(calendardId);
    const auto emaildId = QString::fromLatin1(Components::emaildComponentId);
    const auto contactsdId = QString::fromLatin1(Components::contactsdComponentId);
    const auto filesId = QString::fromLatin1(Components::filesComponentId);
    const auto notepaddId = QString::fromLatin1(Components::notepaddComponentId);
    const auto weatherdId = QString::fromLatin1(Components::weatherdComponentId);
    const auto clockdId = QString::fromLatin1(Components::clockdComponentId);
    const auto calculatordId = QString::fromLatin1(Components::calculatordComponentId);
    const auto emaildDesired = state.components.constFind(emaildId);
    const auto contactsdDesired = state.components.constFind(contactsdId);
    const auto filesDesired = state.components.constFind(filesId);
    const auto notepaddDesired = state.components.constFind(notepaddId);
    const auto weatherdDesired = state.components.constFind(weatherdId);
    const auto clockdDesired = state.components.constFind(clockdId);
    const auto calculatordDesired = state.components.constFind(calculatordId);
    const auto emaildCatalog = catalog.entries.constFind(emaildId);
    const auto contactsdCatalog = catalog.entries.constFind(contactsdId);
    const auto filesCatalog = catalog.entries.constFind(filesId);
    const auto notepaddCatalog = catalog.entries.constFind(notepaddId);
    const auto weatherdCatalog = catalog.entries.constFind(weatherdId);
    const auto clockdCatalog = catalog.entries.constFind(clockdId);
    const auto calculatordCatalog = catalog.entries.constFind(calculatordId);
    const auto timeId = QString::fromLatin1(Components::timeComponentId);
    const auto timeInstanceId = QString::fromLatin1(Components::timeDefaultInstanceId);
    const auto timeDesired = state.components.constFind(timeId);
    const auto timeCatalog = catalog.entries.constFind(timeId);
    const auto timeInstance = state.instances.constFind(timeInstanceId);
    const auto workspaceComponentId = QString::fromLatin1(
        Components::workspaceSwitcherId
    );
    const auto launcherComponentId = QString::fromLatin1(
        Components::launcherComponentId
    );
    const auto workspaceDesired = state.components.constFind(
        workspaceComponentId
    );
    const auto launcherDesired = state.components.constFind(
        launcherComponentId
    );
    const auto workspaceCatalog = catalog.entries.constFind(
        workspaceComponentId
    );
    const auto launcherCatalog = catalog.entries.constFind(
        launcherComponentId
    );
    const auto validStatusWidget = [&](const char *componentId, const char *instanceId) {
        const auto id = QString::fromLatin1(componentId);
        const auto entry = catalog.entries.constFind(id);
        return entry != catalog.entries.cend()
            && state.components.value(id) == Components::DesiredComponent{
                .packageDigest = entry->packageDigest, .enabled = true,
            }
            && state.instances.value(QString::fromLatin1(instanceId)) == Components::ComponentInstance{
                .componentId = id, .enabled = true,
                .settings = Components::statusWidgetDefaults(id),
            };
    };
    if (!validStatusWidget(Components::notificationsComponentId, Components::notificationsDefaultInstanceId)
        || !validStatusWidget(Components::systemTrayComponentId, Components::systemTrayDefaultInstanceId)
        || !validStatusWidget(Components::mediaComponentId, Components::mediaDefaultInstanceId)
        || !validStatusWidget(Components::bluetoothComponentId, Components::bluetoothDefaultInstanceId)
        || !validStatusWidget(Components::powerComponentId, Components::powerDefaultInstanceId)
        || !validStatusWidget(Components::networkComponentId, Components::networkDefaultInstanceId)
        || !validStatusWidget(Components::audioComponentId, Components::audioDefaultInstanceId)
        || !validStatusWidget(Components::microphoneComponentId, Components::microphoneDefaultInstanceId)
        || calendardDesired == state.components.cend()
        || calendardCatalog == catalog.entries.cend()
        || calendardDesired->packageDigest != calendardCatalog->packageDigest
        || emaildDesired == state.components.cend()
        || contactsdDesired == state.components.cend()
        || filesDesired == state.components.cend()
        || notepaddDesired == state.components.cend()
        || weatherdDesired == state.components.cend()
        || clockdDesired == state.components.cend()
        || calculatordDesired == state.components.cend()
        || emaildCatalog == catalog.entries.cend()
        || contactsdCatalog == catalog.entries.cend()
        || filesCatalog == catalog.entries.cend()
        || notepaddCatalog == catalog.entries.cend()
        || weatherdCatalog == catalog.entries.cend()
        || clockdCatalog == catalog.entries.cend()
        || calculatordCatalog == catalog.entries.cend()
        || emaildDesired->packageDigest != emaildCatalog->packageDigest
        || contactsdDesired->packageDigest != contactsdCatalog->packageDigest
        || filesDesired->packageDigest != filesCatalog->packageDigest
        || notepaddDesired->packageDigest != notepaddCatalog->packageDigest
        || weatherdDesired->packageDigest != weatherdCatalog->packageDigest
        || clockdDesired->packageDigest != clockdCatalog->packageDigest
        || calculatordDesired->packageDigest != calculatordCatalog->packageDigest
        || timeDesired == state.components.cend()
        || timeCatalog == catalog.entries.cend()
        || timeDesired->packageDigest != timeCatalog->packageDigest
        || workspaceDesired == state.components.cend()
        || launcherDesired == state.components.cend()
        || workspaceCatalog == catalog.entries.cend()
        || launcherCatalog == catalog.entries.cend()
        || workspaceDesired->packageDigest != workspaceCatalog->packageDigest
        || launcherDesired->packageDigest != launcherCatalog->packageDigest) {
        error = QStringLiteral(
            "Protected component defaults do not match the built-in catalog digests"
        );
        return false;
    }
    const auto workspaceInstanceId = QString::fromLatin1(
        Components::workspaceSwitcherDefaultInstanceId
    );
    const auto launcherInstanceId = QString::fromLatin1(
        Components::launcherDefaultInstanceId
    );
    const auto workspaceInstance = state.instances.constFind(
        workspaceInstanceId
    );
    const auto launcherInstance = state.instances.constFind(
        launcherInstanceId
    );
    const auto layout = state.bars.constFind(QString::fromLatin1(
        Components::defaultBarLayoutId
    ));
    if (state.revision != 0 || state.components.size() != 19
        || !calendardDesired->enabled
        || !calendardDesired->grantedCapabilities.isEmpty()
        || calendardDesired->settings != Components::calendardDefaultSettings()
        || !emaildDesired->enabled
        || !contactsdDesired->enabled
        || !filesDesired->enabled
        || !notepaddDesired->enabled
        || !weatherdDesired->enabled
        || !clockdDesired->enabled
        || !calculatordDesired->enabled
        || !emaildDesired->grantedCapabilities.isEmpty()
        || !contactsdDesired->grantedCapabilities.isEmpty()
        || !filesDesired->grantedCapabilities.isEmpty()
        || !notepaddDesired->grantedCapabilities.isEmpty()
        || !weatherdDesired->grantedCapabilities.isEmpty()
        || !clockdDesired->grantedCapabilities.isEmpty()
        || !calculatordDesired->grantedCapabilities.isEmpty()
        || emaildDesired->settings != Components::emaildDefaultSettings()
        || !contactsdDesired->settings.isEmpty()
        || !filesDesired->settings.isEmpty()
        || !notepaddDesired->settings.isEmpty()
        || !weatherdDesired->settings.isEmpty()
        || !clockdDesired->settings.isEmpty()
        || !calculatordDesired->settings.isEmpty()
        || !timeDesired->enabled
        || !timeDesired->grantedCapabilities.isEmpty()
        || !timeDesired->settings.isEmpty()
        || timeInstance == state.instances.cend()
        || timeInstance->componentId != timeId
        || !timeInstance->enabled
        || timeInstance->settings != Components::timeDefaultSettings()
        || !workspaceDesired->enabled
        || !workspaceDesired->grantedCapabilities.isEmpty()
        || !workspaceDesired->settings.isEmpty()
        || !launcherDesired->enabled
        || !launcherDesired->grantedCapabilities.isEmpty()
        || !launcherDesired->settings.isEmpty()
        || state.instances.size() != 11
        || workspaceInstance == state.instances.cend()
        || workspaceInstance->componentId != workspaceComponentId
        || !workspaceInstance->enabled
        || workspaceInstance->settings
            != Components::workspaceSwitcherDefaultSettings()
        || launcherInstance == state.instances.cend()
        || launcherInstance->componentId != launcherComponentId
        || !launcherInstance->enabled || !launcherInstance->settings.isEmpty()
        || state.bars.size() != 1 || layout == state.bars.cend()
        || layout->outputs.mode != QStringLiteral("all")
        || !layout->outputs.names.isEmpty()
        || layout->start
            != QStringList{launcherInstanceId, workspaceInstanceId, QString::fromLatin1(Components::mediaDefaultInstanceId)}
        || layout->center != QStringList{timeInstanceId}
        || layout->end != QStringList{
            QString::fromLatin1(Components::systemTrayDefaultInstanceId),
            QString::fromLatin1(Components::networkDefaultInstanceId),
            QString::fromLatin1(Components::bluetoothDefaultInstanceId),
            QString::fromLatin1(Components::audioDefaultInstanceId),
            QString::fromLatin1(Components::microphoneDefaultInstanceId),
            QString::fromLatin1(Components::notificationsDefaultInstanceId),
            QString::fromLatin1(Components::powerDefaultInstanceId)}) {
        error = QStringLiteral(
            "Protected component defaults do not match the compiled first-run composition"
        );
        return false;
    }
    return true;
}

std::optional<QJsonObject> componentSettingsFromLegacy(
    const LegacyWorkspaceSettings &legacy
)
{
    const auto migrated = migrateWorkspaceSwitcherLabelMode({
        {QStringLiteral("labelMode"), legacy.labelMode},
        {QStringLiteral("showApplications"), legacy.showApplications},
        {
            QStringLiteral("maximumApplications"),
            static_cast<qint64>(legacy.maximumApplications),
        },
        {QStringLiteral("occupiedOnly"), legacy.occupiedOnly},
        {QStringLiteral("scrollMode"), legacy.scrollMode},
    });
    if (!migrated
        || !Components::isValidWorkspaceSwitcherSettings(*migrated)) {
        return std::nullopt;
    }
    return migrated;
}

} // namespace

QString componentLoadStateName(const ComponentLoadState state)
{
    switch (state) {
    case ComponentLoadState::Normal: return QStringLiteral("normal");
    case ComponentLoadState::Recovered: return QStringLiteral("recovered");
    case ComponentLoadState::Defaulted: return QStringLiteral("defaulted");
    case ComponentLoadState::Unsupported: return QStringLiteral("unsupported");
    case ComponentLoadState::Unavailable: return QStringLiteral("unavailable");
    }
    return QStringLiteral("unavailable");
}

ComponentPaths ComponentPaths::standard(const QString &defaultsFile)
{
    const auto configRoot = QStandardPaths::writableLocation(
        QStandardPaths::GenericConfigLocation
    );
    const auto stateRoot = QStandardPaths::writableLocation(
        QStandardPaths::GenericStateLocation
    );
    return {
        .activeFile = QDir(configRoot).filePath(
            QStringLiteral("hyprshelld/components.json")
        ),
        .recoveryFile = QDir(stateRoot).filePath(
            QStringLiteral("hyprshelld/components.last-good.json")
        ),
        .defaultsFile = defaultsFile,
    };
}

ComponentStore::ComponentStore(
    ComponentPaths paths,
    SnapshotWriter writer
)
    : paths_(std::move(paths))
    , writer_(std::move(writer))
{
}

std::optional<bool> ComponentStore::legacyTimeShowSeconds(QString &error) const
{
    error.clear();
    const auto active = readSnapshot(paths_.activeFile, {});
    const auto recovery = readSnapshot(paths_.recoveryFile, {});
    for (const auto *snapshot : {&active, &recovery}) {
        if (snapshot->status == FileStatus::Unreadable || snapshot->status == FileStatus::Unsupported) {
            error = snapshot->error;
            return std::nullopt;
        }
    }
    const auto *selected = active.status == FileStatus::Valid ? &active
        : recovery.status == FileStatus::Valid ? &recovery : nullptr;
    if (!selected) {
        if (active.status == FileStatus::Damaged || recovery.status == FileStatus::Damaged)
            error = QStringLiteral("Repair component settings before upgrading the shared time display");
        return std::nullopt;
    }
    const auto timeId = QString::fromLatin1(Components::timeComponentId);
    const auto desired = selected->state.components.constFind(timeId);
    if (desired == selected->state.components.cend() ||
        desired->packageDigest != QLatin1StringView(timeSecondsPackageDigest)) return std::nullopt;
    const auto defaultInstance = selected->state.instances.constFind(
        QString::fromLatin1(Components::timeDefaultInstanceId));
    if (defaultInstance != selected->state.instances.cend() && defaultInstance->componentId == timeId) {
        const auto value = previousTimeSeconds(defaultInstance->settings);
        if (!value) error = QStringLiteral("Repair the Time display settings before upgrading");
        return value;
    }
    std::optional<bool> seconds;
    for (const auto &instance : selected->state.instances) {
        if (instance.componentId != timeId) continue;
        const auto value = previousTimeSeconds(instance.settings);
        if (!value || (seconds && *seconds != *value)) {
            error = QStringLiteral("Time instances disagree on seconds; choose one display format before upgrading");
            return std::nullopt;
        }
        seconds = value;
    }
    return seconds;
}

bool ComponentStore::write(
    const QString &path,
    const Components::ComponentConfiguration &state,
    QString &error
) const
{
    return writer_ ? writer_(path, state, error)
                   : writeSnapshot(path, state, error);
}

ComponentLoadResult ComponentStore::load(
    const Components::ConfigurationCatalog &catalog,
    const std::optional<LegacyWorkspaceSettings> &legacyWorkspaceSettings
) const
{
    const auto active = readSnapshot(paths_.activeFile, catalog);
    const auto recovery = readSnapshot(paths_.recoveryFile, catalog);
    const auto firstRun = active.status == FileStatus::Missing
        && recovery.status == FileStatus::Missing;

    if (active.status == FileStatus::Valid) {
        if (recovery.status == FileStatus::Unsupported) {
            return {
                .available = true,
                .writable = false,
                .state = active.state,
                .loadState = ComponentLoadState::Unsupported,
                .error = recovery.error,
            };
        }
        if (recovery.status == FileStatus::Unreadable) {
            return {
                .available = true,
                .writable = false,
                .state = active.state,
                .loadState = ComponentLoadState::Unavailable,
                .error = recovery.error,
            };
        }
        const auto migrated = migrate(active.state, catalog);
        if (migrated.changed || !migrated.writable) {
            return {
                .available = true,
                .writable = migrated.writable,
                .state = migrated.state,
                .loadState = migrated.writable
                    ? ComponentLoadState::Normal
                    : ComponentLoadState::Unavailable,
                .error = migrated.error,
            };
        }
        if (recovery.status != FileStatus::Valid
            || recovery.state != active.state) {
            QString error;
            if (!write(paths_.recoveryFile, active.state, error)) {
                return {
                    .available = true,
                    .writable = false,
                    .state = active.state,
                    .loadState = ComponentLoadState::Unavailable,
                    .error = error,
                };
            }
        }
        return {
            .available = true,
            .writable = true,
            .state = active.state,
            .loadState = ComponentLoadState::Normal,
        };
    }

    if (active.status == FileStatus::Unsupported) {
        return {
            .loadState = ComponentLoadState::Unsupported,
            .error = active.error,
        };
    }
    if (active.status == FileStatus::Unreadable) {
        return {
            .loadState = ComponentLoadState::Unavailable,
            .error = active.error,
        };
    }

    if (recovery.status == FileStatus::Unsupported) {
        return {
            .loadState = ComponentLoadState::Unsupported,
            .error = recovery.error,
        };
    }
    if (recovery.status == FileStatus::Unreadable) {
        return {
            .loadState = ComponentLoadState::Unavailable,
            .error = recovery.error,
        };
    }

    if (recovery.status == FileStatus::Valid) {
        const auto migrated = migrate(recovery.state, catalog);
        if (migrated.changed || !migrated.writable) {
            return {
                .available = true,
                .writable = migrated.writable,
                .state = migrated.state,
                .loadState = migrated.writable
                    ? ComponentLoadState::Recovered
                    : ComponentLoadState::Unavailable,
                .error = migrated.error,
            };
        }
        QString error;
        if (!write(paths_.activeFile, recovery.state, error)) {
            return {
                .available = true,
                .writable = false,
                .state = recovery.state,
                .loadState = ComponentLoadState::Unavailable,
                .error = error,
            };
        }
        return {
            .available = true,
            .writable = true,
            .state = recovery.state,
            .loadState = ComponentLoadState::Recovered,
        };
    }

    const auto defaults = readSnapshot(paths_.defaultsFile, catalog);
    if (defaults.status != FileStatus::Valid) {
        return {
            .loadState = defaults.status == FileStatus::Unsupported
                ? ComponentLoadState::Unsupported
                : ComponentLoadState::Unavailable,
            .error = defaults.error.isEmpty()
                ? QStringLiteral("Protected component defaults are unavailable")
                : defaults.error,
        };
    }
    QString error;
    if (!protectedDefaultMatchesCatalog(defaults.state, catalog, error)) {
        return {
            .loadState = ComponentLoadState::Unavailable,
            .error = error,
        };
    }

    auto initial = defaults.state;
    if (firstRun && legacyWorkspaceSettings) {
        const auto migrated = componentSettingsFromLegacy(
            *legacyWorkspaceSettings
        );
        if (migrated) {
            const auto instanceId = QString::fromLatin1(
                Components::workspaceSwitcherDefaultInstanceId
            );
            initial.instances[instanceId].settings = *migrated;
        }
    }

    if (!write(paths_.recoveryFile, initial, error)
        || !write(paths_.activeFile, initial, error)) {
        return {
            .loadState = ComponentLoadState::Unavailable,
            .error = error,
        };
    }
    return {
        .available = true,
        .writable = true,
        .state = initial,
        .loadState = firstRun
            ? ComponentLoadState::Normal
            : ComponentLoadState::Defaulted,
    };
}

ComponentMigrationResult ComponentStore::migrate(
    const Components::ComponentConfiguration &current,
    const Components::ConfigurationCatalog &catalog
) const
{
    ComponentMigrationResult result{.state = current};
    const auto next = migrationCandidate(current, catalog);
    if (!next) {
        return result;
    }

    if (!write(paths_.recoveryFile, *next, result.error)) {
        result.writable = false;
        return result;
    }

    result.changed = true;
    result.state = *next;
    if (!write(paths_.activeFile, *next, result.error)) {
        result.writable = false;
    }
    return result;
}

bool ComponentStore::recognizesMigration(
    const Components::ComponentConfiguration &current,
    const Components::ComponentConfiguration &candidate,
    const Components::ConfigurationCatalog &catalog
) const
{
    const auto expected = migrationCandidate(current, catalog);
    return expected && *expected == candidate;
}

bool ComponentStore::persistRevocation(
    const Components::ComponentConfiguration &state, QString &error
) const
{
    // Recovery must never restore authority that removal has acknowledged.
    return write(paths_.recoveryFile, state, error)
        && write(paths_.activeFile, state, error);
}

bool ComponentStore::persist(
    const Components::ComponentConfiguration &current,
    const Components::ComponentConfiguration &next,
    QString &error
) const
{
    if (!write(paths_.recoveryFile, current, error)
        || !write(paths_.activeFile, next, error)) {
        return false;
    }

    QString recoveryError;
    if (!write(paths_.recoveryFile, next, recoveryError)) {
        qWarning().noquote()
            << QStringLiteral("Failed to refresh component recovery state: %1")
                   .arg(recoveryError);
    }
    return true;
}

} // namespace HyprShelld
