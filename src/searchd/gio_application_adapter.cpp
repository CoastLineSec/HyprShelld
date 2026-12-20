#include "gio_application_adapter.h"
#include "application_scope.h"
#include "application/first_party_application_gate.h"

#ifdef signals
#pragma push_macro("signals")
#undef signals
#define HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#endif
#include <gio/gdesktopappinfo.h>
#ifdef HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#pragma pop_macro("signals")
#undef HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#endif

#include <QByteArray>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <glib/ggettext.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <limits>
#include <mutex>
#include <optional>
#include <utility>

namespace {

struct HyprShelldLaunchContext final {
  GAppLaunchContext parentInstance;
  gchar *activationToken = nullptr;
};

struct HyprShelldLaunchContextClass final {
  GAppLaunchContextClass parentClass;
};

G_DEFINE_TYPE(HyprShelldLaunchContext, hypr_shelld_launch_context,
              G_TYPE_APP_LAUNCH_CONTEXT)

[[nodiscard]] gchar *
hypr_shelld_launch_context_startup_id(GAppLaunchContext *context, GAppInfo *,
                                      GList *) {
  const auto *launchContext =
      reinterpret_cast<const HyprShelldLaunchContext *>(context);
  return launchContext->activationToken
             ? g_strdup(launchContext->activationToken)
             : nullptr;
}

void hypr_shelld_launch_context_finalize(GObject *object) {
  auto *context = reinterpret_cast<HyprShelldLaunchContext *>(object);
  g_clear_pointer(&context->activationToken, g_free);
  G_OBJECT_CLASS(hypr_shelld_launch_context_parent_class)->finalize(object);
}

void hypr_shelld_launch_context_class_init(
    HyprShelldLaunchContextClass *contextClass) {
  auto *objectClass = G_OBJECT_CLASS(contextClass);
  objectClass->finalize = hypr_shelld_launch_context_finalize;

  auto *launchContextClass = G_APP_LAUNCH_CONTEXT_CLASS(contextClass);
  launchContextClass->get_startup_notify_id =
      hypr_shelld_launch_context_startup_id;
}

void hypr_shelld_launch_context_init(HyprShelldLaunchContext *) {}

[[nodiscard]] GAppLaunchContext *launchContext(const QString &token) {
  auto *context = reinterpret_cast<HyprShelldLaunchContext *>(
      g_object_new(hypr_shelld_launch_context_get_type(), nullptr));
  auto *appContext = G_APP_LAUNCH_CONTEXT(context);

  HyprShelld::Searchd::watchApplicationLaunches(appContext);

  // Never let a long-lived service leak an inherited token or startup ID
  // into a later launch that supplied no context.
  g_app_launch_context_unsetenv(appContext, "XDG_ACTIVATION_TOKEN");
  g_app_launch_context_unsetenv(appContext, "DESKTOP_STARTUP_ID");

  if (!token.isEmpty()) {
    const auto utf8 = token.toUtf8();
    context->activationToken = g_strdup(utf8.constData());
    g_app_launch_context_setenv(appContext, "XDG_ACTIVATION_TOKEN",
                                utf8.constData());
  }
  return appContext;
}

[[nodiscard]] QString fromUtf8(const char *value) {
  return value && g_utf8_validate(value, -1, nullptr) ? QString::fromUtf8(value)
                                                      : QString{};
}

inline constexpr qsizetype maximumDesktopDisplayNameCodeUnits = 512;
inline constexpr qsizetype maximumGenericNameCodeUnits = 512;
inline constexpr qsizetype maximumCommentCodeUnits = 2048;
inline constexpr qsizetype maximumKeywordCodeUnits = 256;
inline constexpr qsizetype maximumCategoryCodeUnits = 128;
inline constexpr qsizetype maximumActionDisplayNameCodeUnits = 512;
inline constexpr qsizetype maximumThemedIconNameCodeUnits = 512;
inline constexpr qsizetype maximumKeywords = 64;
inline constexpr qsizetype maximumCategories = 64;
inline constexpr qsizetype maximumActions = 64;
inline constexpr qsizetype maximumSourceListItems = 256;

[[nodiscard]] bool safeDisplayText(const QStringView value,
                                   const qsizetype maximumCodeUnits,
                                   const bool allowEmpty) {
  if ((!allowEmpty && value.isEmpty()) || value.size() > maximumCodeUnits) {
    return false;
  }
  for (const auto scalar : value.toString().toUcs4()) {
    const auto category = QChar::category(static_cast<char32_t>(scalar));
    if (category == QChar::Other_Control || category == QChar::Other_Format ||
        category == QChar::Separator_Line ||
        category == QChar::Separator_Paragraph) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool safeThemedIconName(const QStringView value) {
  if (!safeDisplayText(value, maximumThemedIconNameCodeUnits, false)) {
    return false;
  }

  for (const auto scalar : value.toString().toUcs4()) {
    if (scalar == U'/' || scalar == U'\\' || scalar == U':') {
      return false;
    }
  }
  return true;
}

[[nodiscard]] QString iconName(GIcon *icon) {
  if (!icon || !G_IS_THEMED_ICON(icon))
    return {};

  const auto names = g_themed_icon_get_names(G_THEMED_ICON(icon));
  if (!names)
    return {};
  for (auto index = 0; names[index]; ++index) {
    const auto candidate = fromUtf8(names[index]);
    if (safeThemedIconName(candidate))
      return candidate;
  }
  return {};
}

[[nodiscard]] bool
validAction(const HyprShelld::Searchd::ApplicationAction &action) {
  auto validation = HyprShelld::Searchd::ApplicationCatalogSnapshot::create(
      0, {HyprShelld::Searchd::ApplicationRecord(
             HyprShelld::Searchd::ApplicationRecordData{
                 .desktopId = QStringLiteral("validation.desktop"),
                 .name = QStringLiteral("Validation"),
                 .genericName = {},
                 .comment = {},
                 .keywords = {},
                 .iconName = {},
                 .freedesktopCategories = {},
                 .actions =
                     QVector<HyprShelld::Searchd::ApplicationAction>{action},
                 .terminal = false,
                 .dbusActivatable = false,
             })});
  return validation.has_value();
}

[[nodiscard]] GVariant *activationPlatformData(const QString &token) {
  GVariantBuilder platformData;
  g_variant_builder_init(&platformData, G_VARIANT_TYPE_VARDICT);
  if (!token.isEmpty()) {
    const auto utf8 = token.toUtf8();
    g_variant_builder_add(&platformData, "{sv}", "desktop-startup-id",
                          g_variant_new_string(utf8.constData()));
    g_variant_builder_add(&platformData, "{sv}", "activation-token",
                          g_variant_new_string(utf8.constData()));
  }
  return g_variant_builder_end(&platformData);
}

// Only a normal launch of the exact system desktop entry can opt into the
// managed cgroup. GIO remains responsible for user overrides, actions,
// terminals and service activation. An ambiguous reply must not launch a second
// instance.
[[nodiscard]] std::optional<bool> managedIncomingLaunch(GDesktopAppInfo *info,
                                                        const QString &token) {
  const auto id = fromUtf8(g_app_info_get_id(G_APP_INFO(info)));
  if (getuid() == 0 || id.isEmpty() || id.contains(u'/') ||
      fromUtf8(g_desktop_app_info_get_filename(info)) !=
          QStringLiteral("/usr/share/applications/") + id ||
      !QFileInfo::exists(
          QStringLiteral("/var/lib/hyprshelld-incoming-firewall/enabled-%1")
              .arg(getuid())))
    return std::nullopt;

  std::unique_ptr<GDBusConnection, decltype(&g_object_unref)> bus(
      g_bus_get_sync(G_BUS_TYPE_SYSTEM, nullptr, nullptr), &g_object_unref);
  if (!bus)
    return std::nullopt;
  GVariantBuilder env;
  g_variant_builder_init(&env, G_VARIANT_TYPE("a{ss}"));
  for (const auto field : {"WAYLAND_DISPLAY", "DISPLAY",
                           "HYPRLAND_INSTANCE_SIGNATURE", "XDG_SESSION_ID", "XAUTHORITY", "LANG", "LANGUAGE", "LC_ALL",
        "LC_MESSAGES", "LC_TIME", "LC_NUMERIC", "LC_CTYPE", "XCURSOR_THEME",
        "XCURSOR_SIZE", "QT_SCALE_FACTOR", "GDK_SCALE"}) {
    const auto value = qgetenv(field);
    if (!value.isEmpty() && value.size() <= 1024 &&
        g_utf8_validate(value.constData(), -1, nullptr))
      g_variant_builder_add(&env, "{ss}", field, value.constData());
  }
  if (!token.isEmpty())
    g_variant_builder_add(&env, "{ss}", "XDG_ACTIVATION_TOKEN",
                          token.toUtf8().constData());
  GError *error = nullptr;
  std::unique_ptr<GVariant, decltype(&g_variant_unref)> result(
      g_dbus_connection_call_sync(bus.get(), "org.hyprshelld.IncomingFirewall1",
                                  "/org/hyprshelld/IncomingFirewall1",
                                  "org.hyprshelld.IncomingFirewall1", "Launch",
                                  g_variant_new("(s@a{ss})",
                                                id.toUtf8().constData(),
                                                g_variant_builder_end(&env)),
                                  G_VARIANT_TYPE("(b)"), G_DBUS_CALL_FLAGS_NONE,
                                  12000, nullptr, &error),
      &g_variant_unref);
  if (!result) {
    const bool missing =
        g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN) ||
        g_error_matches(error, G_DBUS_ERROR,
                        G_DBUS_ERROR_SPAWN_SERVICE_NOT_FOUND);
    g_clear_error(&error);
    return missing ? std::nullopt : std::optional(false);
  }
  gboolean handled = false;
  g_variant_get(result.get(), "(b)", &handled);
  return handled ? std::optional(true) : std::nullopt;
}

[[nodiscard]] bool isMissingTerminalError(const GError *error) {
  if (!error || !g_error_matches(error, G_IO_ERROR, G_IO_ERROR_FAILED)) {
    return false;
  }

  // GDesktopAppInfo has no dedicated error code for terminal resolution.
  // Match its translated resolver diagnostic narrowly so unrelated parsing,
  // working-directory, and spawn failures remain launch rejections. If GLib
  // changes this internal diagnostic, failing closed as LaunchRejected is
  // preferable to claiming that the user's terminal is unavailable.
  constexpr auto message = "Unable to find terminal required for application";
  return g_strcmp0(error->message, g_dgettext("glib20", message)) == 0;
}

} // namespace

namespace HyprShelld::Searchd {

namespace {

constexpr std::size_t protectedApplicationCount = 4;
constexpr std::size_t protectedProjectionCount =
    std::size_t{1} << protectedApplicationCount;

[[nodiscard]] constexpr std::size_t protectedApplicationIndex(
    const FirstPartyApplication application) {
  switch (application) {
  case FirstPartyApplication::Calendard:
    return 0;
  case FirstPartyApplication::Emaild:
    return 1;
  case FirstPartyApplication::Contactsd:
    return 2;
  case FirstPartyApplication::Files:
    return 3;
  }
  Q_UNREACHABLE_RETURN(0);
}

[[nodiscard]] std::optional<FirstPartyApplication> protectedApplicationFor(
    const QStringView desktopId) {
  for (const auto application : firstPartyApplications()) {
    if (desktopId == QLatin1StringView(
                         firstPartyApplicationDescriptor(application).desktopId)) {
      return application;
    }
  }
  return std::nullopt;
}

[[nodiscard]] constexpr unsigned protectedApplicationBit(
    const FirstPartyApplication application) {
  return 1U << protectedApplicationIndex(application);
}

} // namespace

struct GioApplicationEntry::NativeHandle final {
  NativeHandle(GDesktopAppInfo *application, QByteArray dbusName,
               QByteArray dbusObjectPath)
      : application(G_DESKTOP_APP_INFO(g_object_ref(G_OBJECT(application)))),
        dbusName(std::move(dbusName)),
        dbusObjectPath(std::move(dbusObjectPath)) {}

  ~NativeHandle() { g_object_unref(application); }

  GDesktopAppInfo *application = nullptr;
  QByteArray dbusName;
  QByteArray dbusObjectPath;
};

GioApplicationEntry::GioApplicationEntry(
    ApplicationRecord record, const bool startupNotificationSupported)
    : record_(std::move(record)),
      startupNotificationSupported_(startupNotificationSupported) {}

GioApplicationEntry::GioApplicationEntry(
    ApplicationRecord record, const bool startupNotificationSupported,
    std::shared_ptr<NativeHandle> nativeHandle)
    : record_(std::move(record)),
      startupNotificationSupported_(startupNotificationSupported),
      nativeHandle_(std::move(nativeHandle)) {}

const ApplicationRecord &GioApplicationEntry::record() const { return record_; }

bool GioApplicationEntry::startupNotificationSupported() const {
  return startupNotificationSupported_;
}

std::expected<QVector<GioApplicationEntry>, GioApplicationCatalogLoadError>
GioDesktopApplicationLoader::load() {
  QVector<GioApplicationEntry> result;
  QSet<QString> desktopIds;
  auto *applications = g_app_info_get_all();
  for (auto *node = applications; node; node = node->next) {
    auto *appInfo = G_APP_INFO(node->data);
    if (!G_IS_DESKTOP_APP_INFO(appInfo))
      continue;

    auto *desktopInfo = G_DESKTOP_APP_INFO(appInfo);
    if (g_desktop_app_info_get_is_hidden(desktopInfo) ||
        g_desktop_app_info_get_nodisplay(desktopInfo) ||
        !g_app_info_should_show(appInfo)) {
      continue;
    }

    const auto desktopId = fromUtf8(g_app_info_get_id(appInfo));
    const auto sourceName = g_desktop_app_info_get_locale_string(
        desktopInfo, G_KEY_FILE_DESKTOP_KEY_NAME);
    const auto requiredName = fromUtf8(sourceName);
    g_free(sourceName);
    auto name = fromUtf8(g_app_info_get_display_name(appInfo));
    if (name.isEmpty())
      name = requiredName;
    if (!safeDisplayText(desktopId, maximumDesktopIdCodeUnits, false) ||
        !safeDisplayText(name, maximumDesktopDisplayNameCodeUnits, false) ||
        !safeDisplayText(requiredName, maximumDesktopDisplayNameCodeUnits,
                         false) ||
        desktopIds.contains(desktopId)) {
      continue;
    }

    const auto rawDbusActivatable = g_desktop_app_info_get_boolean(
        desktopInfo, G_KEY_FILE_DESKTOP_KEY_DBUS_ACTIVATABLE);
    const auto filename = g_desktop_app_info_get_filename(desktopInfo);
    const auto basename = filename ? g_path_get_basename(filename) : nullptr;
    auto dbusName = fromUtf8(basename);
    g_free(basename);
    if (dbusName.endsWith(QStringLiteral(".desktop"))) {
      dbusName.chop(qsizetype{8});
    } else {
      dbusName.clear();
    }
    const auto dbusNameUtf8 = dbusName.toUtf8();
    const auto dbusActivatable = rawDbusActivatable && !dbusName.isEmpty() &&
                                 dbusName.front() != u':' &&
                                 g_dbus_is_name(dbusNameUtf8.constData());
    auto dbusObjectPath = QStringLiteral("/") + dbusName;
    dbusObjectPath.replace(u'.', u'/');
    dbusObjectPath.replace(u'-', u'_');
    const auto executable = g_app_info_get_executable(appInfo);
    // DBusActivatable=true makes Exec a compatibility field, not a
    // fallback. If the file cannot identify a valid well-known service,
    // omit it rather than silently converting it into command execution.
    if ((rawDbusActivatable && !dbusActivatable) ||
        (!rawDbusActivatable && (!executable || executable[0] == '\0' ||
                                 !g_utf8_validate(executable, -1, nullptr)))) {
      continue;
    }

    QStringList keywords;
    const auto sourceKeywords = g_desktop_app_info_get_keywords(desktopInfo);
    if (sourceKeywords) {
      for (qsizetype index = 0;
           sourceKeywords[index] && index < maximumSourceListItems; ++index) {
        if (keywords.size() >= maximumKeywords)
          break;
        const auto keyword = fromUtf8(sourceKeywords[index]);
        if (safeDisplayText(keyword, maximumKeywordCodeUnits, false)) {
          keywords.append(keyword);
        }
      }
    }

    QStringList categories;
    gsize categoryCount = 0;
    const auto sourceCategories = g_desktop_app_info_get_string_list(
        desktopInfo, G_KEY_FILE_DESKTOP_KEY_CATEGORIES, &categoryCount);
    for (gsize index = 0; index < categoryCount &&
                          index < static_cast<gsize>(maximumSourceListItems);
         ++index) {
      if (categories.size() >= maximumCategories)
        break;
      const auto category = fromUtf8(sourceCategories[index]);
      if (safeDisplayText(category, maximumCategoryCodeUnits, false)) {
        categories.append(category);
      }
    }
    g_strfreev(sourceCategories);

    QVector<ApplicationAction> actions;
    QSet<QString> actionIds;
    const auto sourceActions = g_desktop_app_info_list_actions(desktopInfo);
    if (sourceActions) {
      for (qsizetype index = 0;
           sourceActions[index] && index < maximumSourceListItems; ++index) {
        if (actions.size() >= maximumActions)
          break;
        const auto actionId = fromUtf8(sourceActions[index]);
        if (actionIds.contains(actionId))
          continue;

        const auto actionNameText = g_desktop_app_info_get_action_name(
            desktopInfo, sourceActions[index]);
        const auto actionName = fromUtf8(actionNameText);
        g_free(actionNameText);
        if (!safeDisplayText(actionName, maximumActionDisplayNameCodeUnits,
                             false)) {
          continue;
        }

        ApplicationAction action(actionId, actionName);
        if (!validAction(action))
          continue;
        actionIds.insert(actionId);
        actions.append(std::move(action));
      }
    }

    auto genericName =
        fromUtf8(g_desktop_app_info_get_generic_name(desktopInfo));
    if (!safeDisplayText(genericName, maximumGenericNameCodeUnits, true)) {
      genericName.clear();
    }
    auto comment = fromUtf8(g_app_info_get_description(appInfo));
    if (!safeDisplayText(comment, maximumCommentCodeUnits, true)) {
      comment.clear();
    }

    ApplicationRecord record(ApplicationRecordData{
        .desktopId = desktopId,
        .name = name,
        .genericName = std::move(genericName),
        .comment = std::move(comment),
        .keywords = std::move(keywords),
        .iconName = iconName(g_app_info_get_icon(appInfo)),
        .freedesktopCategories = std::move(categories),
        .actions = std::move(actions),
        .terminal = static_cast<bool>(g_desktop_app_info_get_boolean(
            desktopInfo, G_KEY_FILE_DESKTOP_KEY_TERMINAL)),
        .dbusActivatable = static_cast<bool>(dbusActivatable),
    });

    auto validation = ApplicationCatalogSnapshot::create(0, {record});
    if (!validation)
      continue;

    desktopIds.insert(desktopId);
    result.append(GioApplicationEntry(
        std::move(record),
        static_cast<bool>(g_desktop_app_info_get_boolean(
            desktopInfo, G_KEY_FILE_DESKTOP_KEY_STARTUP_NOTIFY)),
        std::make_shared<GioApplicationEntry::NativeHandle>(
            desktopInfo, dbusActivatable ? dbusNameUtf8 : QByteArray{},
            dbusActivatable ? dbusObjectPath.toUtf8() : QByteArray{})));
  }
  g_list_free_full(applications, g_object_unref);

  std::sort(
      result.begin(), result.end(),
      [](const GioApplicationEntry &left, const GioApplicationEntry &right) {
        return QString::compare(left.record().desktopId(),
                                right.record().desktopId(),
                                Qt::CaseSensitive) < 0;
      });
  return result;
}

struct GioApplicationCatalog::Impl final {
  struct PublishedCatalog final {
    std::shared_ptr<const ApplicationCatalogSnapshot> snapshot;
    std::array<std::shared_ptr<const ApplicationCatalogSnapshot>,
               protectedProjectionCount>
        projections;
    QHash<QString, GioApplicationEntry> entries;
  };

  explicit Impl(std::unique_ptr<GioApplicationCatalogLoader> loader)
      : ownedLoader(std::move(loader)), loader(ownedLoader.get()) {}

  explicit Impl(GioApplicationCatalogLoader &loader) : loader(&loader) {}

  std::unique_ptr<GioApplicationCatalogLoader> ownedLoader;
  GioApplicationCatalogLoader *loader = nullptr;
  std::atomic<std::shared_ptr<const PublishedCatalog>> published;
  std::atomic<unsigned> enabledApplications{0};
  std::mutex refreshMutex;
};

GioApplicationCatalog::GioApplicationCatalog()
    : impl_(std::make_unique<Impl>(
          std::make_unique<GioDesktopApplicationLoader>())) {}

GioApplicationCatalog::GioApplicationCatalog(
    GioApplicationCatalogLoader &loader)
    : impl_(std::make_unique<Impl>(loader)) {}

GioApplicationCatalog::~GioApplicationCatalog() = default;

std::shared_ptr<const ApplicationCatalogSnapshot>
GioApplicationCatalog::snapshot() const {
  const auto catalog = impl_->published.load(std::memory_order_acquire);
  if (!catalog)
    return nullptr;
  const auto enabled = impl_->enabledApplications.load(std::memory_order_acquire)
                       & (protectedProjectionCount - 1U);
  return catalog->projections[enabled];
}

void GioApplicationCatalog::setProtectedApplicationEnabled(
    const FirstPartyApplication application, const bool enabled) {
  const auto bit = protectedApplicationBit(application);
  auto current = impl_->enabledApplications.load(std::memory_order_acquire);
  while (true) {
    const auto next = enabled ? current | bit : current & ~bit;
    if (impl_->enabledApplications.compare_exchange_weak(
            current, next, std::memory_order_release,
            std::memory_order_acquire)) {
      return;
    }
  }
}

void GioApplicationCatalog::setCalendardEnabled(const bool enabled) {
  setProtectedApplicationEnabled(FirstPartyApplication::Calendard, enabled);
}

GioApplicationCatalogRefreshStatus GioApplicationCatalog::refresh() {
  const std::lock_guard lock(impl_->refreshMutex);
  const auto loaded = impl_->loader->load();
  if (!loaded) {
    return GioApplicationCatalogRefreshStatus::SourceUnavailable;
  }

  const auto current = impl_->published.load(std::memory_order_acquire);
  if (current &&
      current->snapshot->generation() == std::numeric_limits<quint64>::max()) {
    return GioApplicationCatalogRefreshStatus::GenerationExhausted;
  }
  const auto generation =
      current ? current->snapshot->generation() + 1 : quint64{1};

  QVector<ApplicationRecord> records;
  records.reserve(loaded->size());
  for (const auto &entry : *loaded)
    records.append(entry.record());

  auto snapshot =
      ApplicationCatalogSnapshot::create(generation, std::move(records));
  if (!snapshot) {
    return GioApplicationCatalogRefreshStatus::InvalidCatalog;
  }

  auto published = std::make_shared<Impl::PublishedCatalog>();
  published->snapshot =
      std::make_shared<ApplicationCatalogSnapshot>(std::move(*snapshot));
  for (std::size_t mask = 0; mask < protectedProjectionCount; ++mask) {
    QVector<ApplicationRecord> filtered;
    filtered.reserve(published->snapshot->applications().size());
    for (const auto &record : published->snapshot->applications()) {
      const auto application = protectedApplicationFor(record.desktopId());
      if (!application
          || (mask & protectedApplicationBit(*application)) != 0) {
        filtered.append(record);
      }
    }
    auto projection = ApplicationCatalogSnapshot::create(
        generation, std::move(filtered));
    if (!projection) {
      return GioApplicationCatalogRefreshStatus::InvalidCatalog;
    }
    published->projections[mask] =
        std::make_shared<ApplicationCatalogSnapshot>(std::move(*projection));
  }
  published->entries.reserve(loaded->size());
  for (const auto &entry : *loaded) {
    published->entries.insert(entry.record().desktopId(), entry);
  }

  impl_->published.store(std::move(published), std::memory_order_release);
  return GioApplicationCatalogRefreshStatus::Published;
}

std::expected<GioApplicationEntry, ApplicationActivationStatus>
GioApplicationCatalog::activationEntry(const quint64 catalogGeneration,
                                       const QStringView desktopId) const {
  if (const auto application = protectedApplicationFor(desktopId)) {
    const auto enabled =
        impl_->enabledApplications.load(std::memory_order_acquire);
    if ((enabled & protectedApplicationBit(*application)) == 0) {
      return std::unexpected(ApplicationActivationStatus::EntryUnavailable);
    }
  }
  const auto catalog = impl_->published.load(std::memory_order_acquire);
  if (!catalog) {
    return std::unexpected(ApplicationActivationStatus::CatalogUnavailable);
  }
  if (catalog->snapshot->generation() != catalogGeneration) {
    return std::unexpected(ApplicationActivationStatus::StaleCatalog);
  }
  const auto entry = catalog->entries.constFind(desktopId.toString());
  if (entry == catalog->entries.cend()) {
    return std::unexpected(ApplicationActivationStatus::EntryUnavailable);
  }
  return *entry;
}

ApplicationActivationResult GioSystemApplicationLaunchExecutor::launch(
    const GioApplicationEntry &entry,
    const ApplicationActivationRequest &request) {
  if (!entry.nativeHandle_ || !entry.nativeHandle_->application) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::EntryUnavailable);
  }

  std::unique_ptr<GDBusConnection, decltype(&g_object_unref)> sessionBus(
      nullptr, &g_object_unref);
  if (entry.record().dbusActivatable()) {
    GError *busError = nullptr;
    sessionBus.reset(g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &busError));
    if (!sessionBus) {
      g_clear_error(&busError);
      return ApplicationActivationResult(
          ApplicationActivationStatus::LaunchRejected);
    }
    g_clear_error(&busError);

    GVariant *parameters = nullptr;
    if (request.actionId()) {
      GVariantBuilder actionParameters;
      g_variant_builder_init(&actionParameters, G_VARIANT_TYPE("av"));
      const auto actionId = request.actionId()->toUtf8();
      parameters =
          g_variant_new("(s@av@a{sv})", actionId.constData(),
                        g_variant_builder_end(&actionParameters),
                        activationPlatformData(request.activationToken()));
    } else {
      parameters = g_variant_new(
          "(@a{sv})", activationPlatformData(request.activationToken()));
    }

    constexpr gint dbusActivationTimeoutMilliseconds = 5000;
    GError *activationError = nullptr;
    std::unique_ptr<GVariant, decltype(&g_variant_unref)> reply(
        g_dbus_connection_call_sync(
            sessionBus.get(), entry.nativeHandle_->dbusName.constData(),
            entry.nativeHandle_->dbusObjectPath.constData(),
            "org.freedesktop.Application",
            request.actionId() ? "ActivateAction" : "Activate", parameters,
            G_VARIANT_TYPE_UNIT, G_DBUS_CALL_FLAGS_NONE,
            dbusActivationTimeoutMilliseconds, nullptr, &activationError),
        &g_variant_unref);
    g_clear_error(&activationError);
    return ApplicationActivationResult(
        reply ? ApplicationActivationStatus::Accepted
              : ApplicationActivationStatus::LaunchRejected);
  }

  std::unique_ptr<GAppLaunchContext, decltype(&g_object_unref)> context(
      launchContext(request.activationToken()), &g_object_unref);
  if (request.actionId()) {
    const auto actionId = request.actionId()->toUtf8();
    g_desktop_app_info_launch_action(entry.nativeHandle_->application,
                                     actionId.constData(), context.get());
    // GIO's action API has no synchronous failure result. Accepted means
    // dispatch was attempted, not that the application remained alive.
    return ApplicationActivationResult(ApplicationActivationStatus::Accepted);
  }

  if (!entry.record().terminal()) {
    const auto handled = managedIncomingLaunch(entry.nativeHandle_->application,
                                               request.activationToken());
    if (handled.has_value())
      return ApplicationActivationResult(
          *handled ? ApplicationActivationStatus::Accepted
                   : ApplicationActivationStatus::LaunchRejected);
  }

  GError *launchError = nullptr;
  const auto accepted =
      g_app_info_launch(G_APP_INFO(entry.nativeHandle_->application), nullptr,
                        context.get(), &launchError);
  const auto status =
      accepted ? ApplicationActivationStatus::Accepted
      : entry.record().terminal() && isMissingTerminalError(launchError)
          ? ApplicationActivationStatus::TerminalUnavailable
          : ApplicationActivationStatus::LaunchRejected;
  g_clear_error(&launchError);
  return ApplicationActivationResult(status);
}

GioApplicationActivationBackend::GioApplicationActivationBackend(
    GioApplicationCatalog &catalog, GioApplicationLaunchExecutor &executor,
    std::function<bool(FirstPartyApplication)> authorizeApplication)
    : catalog_(catalog), executor_(executor),
      authorizeApplication_(std::move(authorizeApplication)) {}

GioApplicationActivationBackend::GioApplicationActivationBackend(
    GioApplicationCatalog &catalog, GioApplicationLaunchExecutor &executor,
    std::function<bool()> authorizeCalendard)
    : GioApplicationActivationBackend(
          catalog, executor,
          [authorizeCalendard = std::move(authorizeCalendard)](
              const FirstPartyApplication application) {
            return application == FirstPartyApplication::Calendard
                   && authorizeCalendard && authorizeCalendard();
          }) {}

ApplicationActivationResult GioApplicationActivationBackend::activate(
    const ApplicationActivationRequest &request) {
  // Keep the published epoch stable from the final generation check through
  // dispatch. A refresh that started first wins and makes this request stale;
  // a later refresh waits until the exact published handle has been used.
  const std::lock_guard lock(catalog_.impl_->refreshMutex);
  const auto entry = catalog_.activationEntry(request.catalogGeneration(),
                                              request.desktopId());
  if (!entry)
    return ApplicationActivationResult(entry.error());

  if (request.actionId() && !entry->record().action(*request.actionId())) {
    return ApplicationActivationResult(
        ApplicationActivationStatus::ActionUnavailable);
  }
  if (entry->record().dbusActivatable() &&
      !request.activationToken().isEmpty() &&
      !entry->startupNotificationSupported()) {
    // GIO only places a launch-context token into D-Bus platform data for
    // entries that opt into StartupNotify. Dropping the supplied Wayland
    // token would make activation provenance ambiguous, so fail closed.
    return ApplicationActivationResult(
        ApplicationActivationStatus::ActivationContextUnavailable);
  }
  if (const auto application = protectedApplicationFor(request.desktopId())) {
    if (!authorizeApplication_ || !authorizeApplication_(*application)) {
      return ApplicationActivationResult(
          ApplicationActivationStatus::EntryUnavailable);
    }
  }
  return executor_.launch(*entry, request);
}

} // namespace HyprShelld::Searchd
