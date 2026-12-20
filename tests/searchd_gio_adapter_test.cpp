#include "searchd/gio_application_adapter.h"
#include "searchd/qprocess_search_settings_opener.h"

#include <QtTest>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QTemporaryDir>

#ifdef signals
#pragma push_macro("signals")
#undef signals
#define HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#endif
#include <gio/gio.h>
#ifdef HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#pragma pop_macro("signals")
#undef HYPRSHELLD_RESTORE_QT_SIGNALS_MACRO
#endif

#include <atomic>
#include <chrono>
#include <clocale>
#include <condition_variable>
#include <cstdio>
#include <expected>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include <unistd.h>

using namespace HyprShelld::Searchd;

namespace {

template <typename T>
concept ExposesExec = requires(const T &value) { value.exec(); };

template <typename T>
concept ExposesDesktopFile = requires(const T &value) { value.desktopFile(); };

static_assert(!ExposesExec<GioApplicationEntry>);
static_assert(!ExposesDesktopFile<GioApplicationEntry>);

[[nodiscard]] QJsonArray stringArray(const QStringList &values) {
  QJsonArray result;
  for (const auto &value : values)
    result.append(value);
  return result;
}

[[nodiscard]] bool writeJsonFile(const QString &path,
                                 const QJsonObject &value) {
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    return false;
  QSaveFile file(path);
  file.setDirectWriteFallback(false);
  if (!file.open(QIODevice::WriteOnly))
    return false;
  const auto contents = QJsonDocument(value).toJson(QJsonDocument::Compact);
  return file.write(contents) == contents.size() && file.commit();
}

[[nodiscard]] int writeJsonToStandardOutput(const QJsonObject &value) {
  const auto contents = QJsonDocument(value).toJson(QJsonDocument::Compact);
  return std::fwrite(contents.constData(), 1,
                     static_cast<std::size_t>(contents.size()),
                     stdout) == static_cast<std::size_t>(contents.size())
             ? 0
             : 1;
}

[[nodiscard]] QString
activationStatusName(const ApplicationActivationStatus status) {
  switch (status) {
  case ApplicationActivationStatus::Accepted:
    return QStringLiteral("accepted");
  case ApplicationActivationStatus::CatalogUnavailable:
    return QStringLiteral("catalog-unavailable");
  case ApplicationActivationStatus::StaleCatalog:
    return QStringLiteral("stale-catalog");
  case ApplicationActivationStatus::EntryUnavailable:
    return QStringLiteral("entry-unavailable");
  case ApplicationActivationStatus::ActionUnavailable:
    return QStringLiteral("action-unavailable");
  case ApplicationActivationStatus::TerminalUnavailable:
    return QStringLiteral("terminal-unavailable");
  case ApplicationActivationStatus::ActivationContextUnavailable:
    return QStringLiteral("activation-context-unavailable");
  case ApplicationActivationStatus::LaunchRejected:
    return QStringLiteral("launch-rejected");
  }
  return QStringLiteral("launch-rejected");
}

[[nodiscard]] int runExecRecorder(int argc, char **argv) {
  if (argc < 3)
    return 2;

  QJsonArray arguments;
  for (auto index = 3; index < argc; ++index) {
    arguments.append(QString::fromUtf8(argv[index]));
  }
  const auto record = QJsonObject{
      {QStringLiteral("arguments"), arguments},
      {QStringLiteral("workingDirectory"), QDir::currentPath()},
      {QStringLiteral("activationToken"),
       QString::fromUtf8(qgetenv("XDG_ACTIVATION_TOKEN"))},
      {QStringLiteral("startupId"),
       QString::fromUtf8(qgetenv("DESKTOP_STARTUP_ID"))},
      {QStringLiteral("desktopFile"),
       QString::fromUtf8(qgetenv("GIO_LAUNCHED_DESKTOP_FILE"))},
  };
  return writeJsonFile(QString::fromUtf8(argv[2]), record) ? 0 : 3;
}

[[nodiscard]] int runActivationProbe(int argc, char **argv) {
  if (argc != 5)
    return 2;

  GioApplicationCatalog catalog;
  if (catalog.refresh() != GioApplicationCatalogRefreshStatus::Published) {
    return 3;
  }
  const auto snapshot = catalog.snapshot();
  if (!snapshot)
    return 4;

  const auto desktopId = QString::fromUtf8(argv[2]);
  const auto actionArgument = QString::fromUtf8(argv[3]);
  const auto actionId = actionArgument == QStringLiteral("-")
                            ? std::optional<QString>{}
                            : std::optional<QString>{actionArgument};
  GioSystemApplicationLaunchExecutor executor;
  GioApplicationActivationBackend backend(catalog, executor);
  LauncherCore launcher(catalog, backend);
  const auto result = launcher.activate(ApplicationActivationRequest(
      snapshot->generation(), desktopId, actionId, QString::fromUtf8(argv[4])));
  return writeJsonToStandardOutput(QJsonObject{
      {QStringLiteral("status"), activationStatusName(result.status())},
      {QStringLiteral("diagnostic"), result.diagnostic()},
  });
}

struct DbusServiceState final {
  QString recordPath;
  GMainLoop *loop = nullptr;
  bool reject = false;
  bool handled = false;
  bool timedOut = false;
};

void handleApplicationMethod(GDBusConnection *, const gchar *,
                             const gchar *objectPath,
                             const gchar *interfaceName,
                             const gchar *methodName, GVariant *parameters,
                             GDBusMethodInvocation *invocation,
                             gpointer userData) {
  auto *state = static_cast<DbusServiceState *>(userData);
  GVariant *platformData = nullptr;
  GVariant *actionParameters = nullptr;
  const gchar *actionId = nullptr;
  if (g_strcmp0(methodName, "Activate") == 0) {
    g_variant_get(parameters, "(@a{sv})", &platformData);
  } else if (g_strcmp0(methodName, "ActivateAction") == 0) {
    g_variant_get(parameters, "(&s@av@a{sv})", &actionId, &actionParameters,
                  &platformData);
  }

  QJsonArray platformKeys;
  QString desktopStartupId;
  QString activationToken;
  if (platformData) {
    GVariantIter iter;
    gchar *key = nullptr;
    GVariant *value = nullptr;
    g_variant_iter_init(&iter, platformData);
    while (g_variant_iter_next(&iter, "{sv}", &key, &value)) {
      platformKeys.append(QString::fromUtf8(key));
      if (g_strcmp0(key, "desktop-startup-id") == 0 &&
          g_variant_is_of_type(value, G_VARIANT_TYPE_STRING)) {
        desktopStartupId =
            QString::fromUtf8(g_variant_get_string(value, nullptr));
      } else if (g_strcmp0(key, "activation-token") == 0 &&
                 g_variant_is_of_type(value, G_VARIANT_TYPE_STRING)) {
        activationToken =
            QString::fromUtf8(g_variant_get_string(value, nullptr));
      }
      g_free(key);
      g_variant_unref(value);
    }
  }

  const auto recorded = writeJsonFile(
      state->recordPath,
      QJsonObject{
          {QStringLiteral("objectPath"), QString::fromUtf8(objectPath)},
          {QStringLiteral("interface"), QString::fromUtf8(interfaceName)},
          {QStringLiteral("method"), QString::fromUtf8(methodName)},
          {QStringLiteral("signature"),
           QString::fromUtf8(g_variant_get_type_string(parameters))},
          {QStringLiteral("actionId"),
           actionId ? QString::fromUtf8(actionId) : QString{}},
          {QStringLiteral("actionParameterCount"),
           actionParameters
               ? static_cast<int>(g_variant_n_children(actionParameters))
               : 0},
          {QStringLiteral("platformKeys"), platformKeys},
          {QStringLiteral("desktopStartupId"), desktopStartupId},
          {QStringLiteral("activationToken"), activationToken},
      });

  if (!recorded) {
    g_dbus_method_invocation_return_dbus_error(
        invocation, "org.hyprshelld.Test.RecordFailed",
        "Could not record the activation request");
  } else if (state->reject) {
    g_dbus_method_invocation_return_dbus_error(
        invocation, "org.hyprshelld.Test.Rejected",
        "Synthetic activation rejection");
  } else {
    g_dbus_method_invocation_return_value(invocation, g_variant_new("()"));
  }

  if (actionParameters)
    g_variant_unref(actionParameters);
  if (platformData)
    g_variant_unref(platformData);
  state->handled = true;
  g_main_loop_quit(state->loop);
}

gboolean timeOutDbusService(gpointer userData) {
  auto *state = static_cast<DbusServiceState *>(userData);
  state->timedOut = true;
  g_main_loop_quit(state->loop);
  return G_SOURCE_REMOVE;
}

[[nodiscard]] int runDbusService(int argc, char **argv) {
  if (argc != 4)
    return 2;

  constexpr auto introspectionXml = R"XML(
<node>
  <interface name="org.freedesktop.Application">
    <method name="Activate">
      <arg type="a{sv}" direction="in"/>
    </method>
    <method name="ActivateAction">
      <arg type="s" direction="in"/>
      <arg type="av" direction="in"/>
      <arg type="a{sv}" direction="in"/>
    </method>
  </interface>
</node>
)XML";

  GError *error = nullptr;
  std::unique_ptr<GDBusNodeInfo, decltype(&g_dbus_node_info_unref)> nodeInfo(
      g_dbus_node_info_new_for_xml(introspectionXml, &error),
      &g_dbus_node_info_unref);
  if (!nodeInfo) {
    g_clear_error(&error);
    return 3;
  }
  std::unique_ptr<GDBusConnection, decltype(&g_object_unref)> connection(
      g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error), &g_object_unref);
  if (!connection) {
    g_clear_error(&error);
    return 4;
  }

  DbusServiceState state{
      .recordPath = QString::fromUtf8(argv[2]),
      .loop = g_main_loop_new(nullptr, false),
      .reject = QByteArrayView(argv[3]) == QByteArrayView("reject"),
  };
  const GDBusInterfaceVTable vtable{
      .method_call = handleApplicationMethod,
      .get_property = nullptr,
      .set_property = nullptr,
      .padding = {},
  };
  const auto registrationId = g_dbus_connection_register_object(
      connection.get(), "/org/hyprshelld/SearchdAdapterProbe",
      nodeInfo->interfaces[0], &vtable, &state, nullptr, &error);
  if (registrationId == 0) {
    g_clear_error(&error);
    g_main_loop_unref(state.loop);
    return 5;
  }

  std::unique_ptr<GVariant, decltype(&g_variant_unref)> requestNameReply(
      g_dbus_connection_call_sync(
          connection.get(), "org.freedesktop.DBus", "/org/freedesktop/DBus",
          "org.freedesktop.DBus", "RequestName",
          g_variant_new("(su)", "org.hyprshelld.SearchdAdapterProbe",
                        guint32{4}),
          G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 5000, nullptr, &error),
      &g_variant_unref);
  guint32 requestNameResult = 0;
  if (requestNameReply) {
    g_variant_get(requestNameReply.get(), "(u)", &requestNameResult);
  }
  if (!requestNameReply || requestNameResult != 1) {
    g_clear_error(&error);
    g_dbus_connection_unregister_object(connection.get(), registrationId);
    g_main_loop_unref(state.loop);
    return 6;
  }
  g_clear_error(&error);

  std::fputs("READY\n", stdout);
  std::fflush(stdout);
  const auto timeoutSource =
      g_timeout_add_seconds(10, timeOutDbusService, &state);
  g_main_loop_run(state.loop);
  if (!state.timedOut)
    g_source_remove(timeoutSource);
  g_dbus_connection_flush_sync(connection.get(), nullptr, nullptr);
  g_dbus_connection_unregister_object(connection.get(), registrationId);
  g_main_loop_unref(state.loop);
  return state.handled && !state.timedOut ? 0 : 7;
}

[[nodiscard]] int runCatalogProbe() {
  GioApplicationCatalog catalog;
  if (catalog.refresh() != GioApplicationCatalogRefreshStatus::Published) {
    return 2;
  }
  const auto snapshot = catalog.snapshot();
  if (!snapshot)
    return 3;

  QJsonObject applications;
  for (const auto &record : snapshot->applications()) {
    QJsonArray actions;
    for (const auto &action : record.actions()) {
      actions.append(QJsonObject{
          {QStringLiteral("id"), action.id()},
          {QStringLiteral("name"), action.name()},
          {QStringLiteral("icon"), action.iconName()},
      });
    }
    applications.insert(
        record.desktopId(),
        QJsonObject{
            {QStringLiteral("name"), record.name()},
            {QStringLiteral("genericName"), record.genericName()},
            {QStringLiteral("comment"), record.comment()},
            {QStringLiteral("keywords"), stringArray(record.keywords())},
            {QStringLiteral("categories"),
             stringArray(record.freedesktopCategories())},
            {QStringLiteral("icon"), record.iconName()},
            {QStringLiteral("terminal"), record.terminal()},
            {QStringLiteral("dbusActivatable"), record.dbusActivatable()},
            {QStringLiteral("actions"), actions},
        });
  }

  const auto output =
      QJsonDocument(QJsonObject{
                        {QStringLiteral("generation"),
                         QString::number(snapshot->generation())},
                        {QStringLiteral("applications"), applications},
                    })
          .toJson(QJsonDocument::Compact);
  const auto outputSize = static_cast<std::size_t>(output.size());
  if (std::fwrite(output.constData(), 1, outputSize, stdout) != outputSize) {
    return 4;
  }
  return 0;
}

[[nodiscard]] ApplicationRecord
application(QString id, QString name, QVector<ApplicationAction> actions = {},
            const bool dbusActivatable = false) {
  return ApplicationRecord(ApplicationRecordData{
      .desktopId = std::move(id),
      .name = std::move(name),
      .genericName = {},
      .comment = {},
      .keywords = {},
      .iconName = {},
      .freedesktopCategories = {},
      .actions = std::move(actions),
      .terminal = false,
      .dbusActivatable = dbusActivatable,
  });
}

[[nodiscard]] bool writeFile(const QString &root, const QString &relativePath,
                             const QByteArray &contents) {
  const auto path = QDir(root).filePath(relativePath);
  if (!QDir().mkpath(QFileInfo(path).absolutePath()))
    return false;
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return false;
  return file.write(contents) == contents.size() && file.flush();
}

class FakeLoader final : public GioApplicationCatalogLoader {
public:
  QVector<GioApplicationEntry> entries;
  bool unavailable = false;

  [[nodiscard]] std::expected<QVector<GioApplicationEntry>,
                              GioApplicationCatalogLoadError>
  load() override {
    if (unavailable) {
      return std::unexpected(GioApplicationCatalogLoadError::SourceUnavailable);
    }
    return entries;
  }
};

class FakeLaunchExecutor final : public GioApplicationLaunchExecutor {
public:
  struct Call final {
    ApplicationActivationRequest request;
    QString applicationName;
    bool startupNotificationSupported = false;
  };

  QVector<Call> calls;
  std::function<void()> beforeReturn;
  ApplicationActivationResult result{ApplicationActivationStatus::Accepted};

  [[nodiscard]] ApplicationActivationResult
  launch(const GioApplicationEntry &entry,
         const ApplicationActivationRequest &request) override {
    calls.append(Call{
        .request = request,
        .applicationName = entry.record().name(),
        .startupNotificationSupported = entry.startupNotificationSupported(),
    });
    if (beforeReturn)
      beforeReturn();
    return result;
  }
};

} // namespace

class SearchdGioAdapterTest final : public QObject {
  Q_OBJECT

public:
  explicit SearchdGioAdapterTest(QString xdgRoot)
      : xdgRoot_(std::move(xdgRoot)) {}

private slots:
  void initTestCase() {
    QVERIFY(!xdgRoot_.isEmpty());
    userData_ = QDir(xdgRoot_).filePath(QStringLiteral("user"));
    systemHigh_ = QDir(xdgRoot_).filePath(QStringLiteral("system-high"));
    systemLow_ = QDir(xdgRoot_).filePath(QStringLiteral("system-low"));
    bin_ = QDir(xdgRoot_).filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(bin_));

    QVERIFY(writeFile(bin_, QStringLiteral("present-tool"),
                      QByteArrayLiteral("#!/bin/sh\nexit 0\n")));
    const auto tool = QDir(bin_).filePath(QStringLiteral("present-tool"));
    QVERIFY(QFile::setPermissions(tool, QFileDevice::ReadOwner |
                                            QFileDevice::WriteOwner |
                                            QFileDevice::ExeOwner));
    QVERIFY(writeFile(bin_, QStringLiteral("nonexec-tool"),
                      QByteArrayLiteral("not executable\n")));

    QVERIFY(writeDesktopEntries());

    activationWorkingDirectory_ =
        QDir(xdgRoot_).filePath(QStringLiteral("activation-working-directory"));
    terminalBin_ = QDir(xdgRoot_).filePath(QStringLiteral("terminal-bin"));
    ghosttyBin_ = QDir(xdgRoot_).filePath(QStringLiteral("ghostty-bin"));
    kittyBin_ = QDir(xdgRoot_).filePath(QStringLiteral("kitty-bin"));
    QVERIFY(QDir().mkpath(activationWorkingDirectory_));
    QVERIFY(QDir().mkpath(terminalBin_));
    QVERIFY(QDir().mkpath(ghosttyBin_));
    QVERIFY(QDir().mkpath(kittyBin_));
    const auto terminalHelper =
        QDir(terminalBin_).filePath(QStringLiteral("xdg-terminal-exec"));
    QVERIFY(
        QFile::link(QCoreApplication::applicationFilePath(), terminalHelper));
    QVERIFY(QFile::link(QCoreApplication::applicationFilePath(),
                        QDir(ghosttyBin_).filePath(QStringLiteral("ghostty"))));
    QVERIFY(QFile::link(QCoreApplication::applicationFilePath(),
                        QDir(kittyBin_).filePath(QStringLiteral("kitty"))));

    ordinaryRecord_ = recordPath(QStringLiteral("ordinary.json"));
    actionRecord_ = recordPath(QStringLiteral("action.json"));
    actionFallbackRecord_ = recordPath(QStringLiteral("action-fallback.json"));
    dbusFallbackRecord_ = recordPath(QStringLiteral("dbus-fallback.json"));
    dbusActionFallbackRecord_ =
        recordPath(QStringLiteral("dbus-action-fallback.json"));
    terminalRecord_ = recordPath(QStringLiteral("terminal.json"));
    QVERIFY(writeActivationDesktopEntries());
  }

  void loadsXdgPrecedenceVisibilityLocalizationAndActions() {
    const auto probe =
        catalogProbe(QStringLiteral("Hyprland"), QStringLiteral("en_US:en"),
                     QStringLiteral("en_US.UTF-8"));
    QVERIFY2(probe.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(probe->value(QStringLiteral("generation")).toString(), "1");
    const auto applications =
        probe->value(QStringLiteral("applications")).toObject();

    QCOMPARE(applications.value(QStringLiteral("precedence.desktop"))
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("User precedence"));
    QCOMPARE(applications.value(QStringLiteral("directory-precedence.desktop"))
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("Higher system directory"));

    const QStringList omitted{
        QStringLiteral("hidden.desktop"),
        QStringLiteral("no-display.desktop"),
        QStringLiteral("not-hyprland.desktop"),
        QStringLiteral("missing-tryexec.desktop"),
        QStringLiteral("missing-exec.desktop"),
        QStringLiteral("invalid-dbus.desktop"),
        QStringLiteral("invalid-dbus-with-exec.desktop"),
        QStringLiteral("malformed-masks-lower.desktop"),
        QStringLiteral("hidden-masks-lower.desktop"),
        QStringLiteral("hidden-high-masks-lower.desktop"),
        QStringLiteral("desktop-excluded-masks-lower.desktop"),
        QStringLiteral("nonexec-tryexec.desktop"),
        QStringLiteral("absolute-nonexec-tryexec.desktop"),
        QStringLiteral("absolute-missing-tryexec.desktop"),
        QStringLiteral("invalid-utf8.desktop"),
        QStringLiteral("oversized-name.desktop"),
        QStringLiteral(":1.42.desktop"),
    };
    for (const auto &desktopId : omitted) {
      QVERIFY2(!applications.contains(desktopId), qPrintable(desktopId));
    }

    const QStringList present{
        QStringLiteral("only-hyprland.desktop"),
        QStringLiteral("present-tryexec.desktop"),
        QStringLiteral("absolute-tryexec.desktop"),
        QStringLiteral("vendor-tool.desktop"),
        QStringLiteral("nested-org.example.Nested.desktop"),
    };
    for (const auto &desktopId : present) {
      QVERIFY2(applications.contains(desktopId), qPrintable(desktopId));
    }

    QCOMPARE(applications.value(QStringLiteral("localized.desktop"))
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("Exact English US"));

    const auto ordinary =
        applications.value(QStringLiteral("org.example.Ordinary.desktop"))
            .toObject();
    QCOMPARE(ordinary.value(QStringLiteral("name")).toString(),
             QStringLiteral("Ordinary Application"));
    QCOMPARE(ordinary.value(QStringLiteral("genericName")).toString(),
             QStringLiteral("Localized Utility Console"));
    QCOMPARE(ordinary.value(QStringLiteral("comment")).toString(),
             QStringLiteral("Localized synthetic catalog row"));
    QCOMPARE(ordinary.value(QStringLiteral("keywords")).toArray(),
             QJsonArray({QStringLiteral("alpha"), QStringLiteral("beta")}));
    QCOMPARE(ordinary.value(QStringLiteral("categories")).toArray(),
             QJsonArray({QStringLiteral("Utility"), QStringLiteral("System")}));
    QCOMPARE(ordinary.value(QStringLiteral("icon")).toString(),
             QStringLiteral("utilities-terminal"));
    for (const auto &desktopId : {
             QStringLiteral("absolute-icon.desktop"),
             QStringLiteral("file-uri-icon.desktop"),
             QStringLiteral("oversized-themed-icon.desktop"),
         }) {
      QVERIFY2(applications.contains(desktopId), qPrintable(desktopId));
      const auto icon = applications.value(desktopId)
                            .toObject()
                            .value(QStringLiteral("icon"))
                            .toString();
      QVERIFY2(icon.isEmpty(), qPrintable(desktopId + u": " + icon));
    }
    const auto oversizedOptional =
        applications.value(QStringLiteral("oversized-optional.desktop"))
            .toObject();
    QVERIFY(!oversizedOptional.isEmpty());
    QVERIFY(oversizedOptional.value(QStringLiteral("genericName"))
                .toString()
                .isEmpty());
    QVERIFY(oversizedOptional.value(QStringLiteral("comment"))
                .toString()
                .isEmpty());
    QVERIFY(ordinary.value(QStringLiteral("dbusActivatable")).toBool());
    const auto actions = ordinary.value(QStringLiteral("actions")).toArray();
    QCOMPARE(actions.size(), 2);
    QCOMPARE(actions.at(0).toObject().value(QStringLiteral("id")).toString(),
             QStringLiteral("New"));
    QCOMPARE(actions.at(0).toObject().value(QStringLiteral("name")).toString(),
             QStringLiteral("New Window"));
    QCOMPARE(actions.at(1).toObject().value(QStringLiteral("id")).toString(),
             QStringLiteral("Second"));
    QVERIFY(actions.at(0)
                .toObject()
                .value(QStringLiteral("icon"))
                .toString()
                .isEmpty());

    QVERIFY(applications.value(QStringLiteral("org.example.DBusOnly.desktop"))
                .toObject()
                .value(QStringLiteral("dbusActivatable"))
                .toBool());
    QVERIFY(
        applications.value(QStringLiteral("nested-org.example.Nested.desktop"))
            .toObject()
            .value(QStringLiteral("dbusActivatable"))
            .toBool());
    QVERIFY(applications.value(QStringLiteral("terminal.desktop"))
                .toObject()
                .value(QStringLiteral("terminal"))
                .toBool());

    const auto invalidOptional =
        applications
            .value(QStringLiteral("org.example.InvalidOptional.desktop"))
            .toObject();
    QVERIFY(!invalidOptional.isEmpty());
    const auto hasReplacementCharacter = [](const QJsonArray &values) {
      for (const auto &value : values) {
        if (value.toString().contains(QChar::ReplacementCharacter)) {
          return true;
        }
      }
      return false;
    };
    QVERIFY(!hasReplacementCharacter(
        invalidOptional.value(QStringLiteral("keywords")).toArray()));
    QVERIFY(!hasReplacementCharacter(
        invalidOptional.value(QStringLiteral("categories")).toArray()));
    QVERIFY(!invalidOptional.value(QStringLiteral("icon"))
                 .toString()
                 .contains(QChar::ReplacementCharacter));
    const auto optionalActions =
        invalidOptional.value(QStringLiteral("actions")).toArray();
    QCOMPARE(optionalActions.size(), 1);
    QCOMPARE(optionalActions.first()
                 .toObject()
                 .value(QStringLiteral("id"))
                 .toString(),
             QStringLiteral("Good"));
  }

  void qualifiesDesktopVisibilityInAFreshProcess() {
    const auto probe =
        catalogProbe(QStringLiteral("GNOME"), QStringLiteral("en_US:en"),
                     QStringLiteral("en_US.UTF-8"));
    QVERIFY2(probe.has_value(), qPrintable(lastProbeError_));
    const auto applications =
        probe->value(QStringLiteral("applications")).toObject();
    QVERIFY(!applications.contains(QStringLiteral("only-hyprland.desktop")));
    QVERIFY(applications.contains(QStringLiteral("not-hyprland.desktop")));
    QCOMPARE(applications
                 .value(QStringLiteral("desktop-excluded-masks-lower.desktop"))
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("GNOME-only higher entry"));
  }

  void qualifiesLocaleFallbackInFreshProcesses() {
    const auto languageProbe =
        catalogProbe(QStringLiteral("Hyprland"), QStringLiteral("en"),
                     QStringLiteral("en_US.UTF-8"));
    QVERIFY2(languageProbe.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(languageProbe->value(QStringLiteral("applications"))
                 .toObject()
                 .value(QStringLiteral("localized.desktop"))
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("Language English"));

    const auto defaultProbe = catalogProbe(
        QStringLiteral("Hyprland"), QStringLiteral("C"), QStringLiteral("C"));
    QVERIFY2(defaultProbe.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(defaultProbe->value(QStringLiteral("applications"))
                 .toObject()
                 .value(QStringLiteral("localized.desktop"))
                 .toObject()
                 .value(QStringLiteral("name"))
                 .toString(),
             QStringLiteral("Default name"));
  }

  void usesOnlyTypedFakeActivationAndFailsClosedOnContextLoss() {
    FakeLoader loader;
    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.Ordinary.desktop"),
                        QStringLiteral("Ordinary Application"),
                        {ApplicationAction(QStringLiteral("New"),
                                           QStringLiteral("New Window"))},
                        true),
            true),
        GioApplicationEntry(
            application(QStringLiteral("org.example.NoStartup.desktop"),
                        QStringLiteral("No startup notification"), {}, true),
            false),
        GioApplicationEntry(
            application(QStringLiteral("terminal.desktop"),
                        QStringLiteral("Terminal Application"))),
    };
    GioApplicationCatalog catalog(loader);
    QCOMPARE(catalog.refresh(), GioApplicationCatalogRefreshStatus::Published);
    const auto snapshot = catalog.snapshot();
    QVERIFY(snapshot);

    FakeLaunchExecutor executor;
    GioApplicationActivationBackend backend(catalog, executor);
    LauncherCore launcher(catalog, backend);

    const ApplicationActivationRequest actionRequest(
        snapshot->generation(), QStringLiteral("org.example.Ordinary.desktop"),
        QStringLiteral("New"), QStringLiteral("wayland-token"));
    QCOMPARE(launcher.activate(actionRequest).status(),
             ApplicationActivationStatus::Accepted);
    QCOMPARE(executor.calls.size(), 1);
    QCOMPARE(executor.calls.first().request, actionRequest);
    QCOMPARE(executor.calls.first().applicationName,
             QStringLiteral("Ordinary Application"));
    QVERIFY(executor.calls.first().startupNotificationSupported);

    QCOMPARE(launcher
                 .activate(ApplicationActivationRequest(
                     snapshot->generation(),
                     QStringLiteral("org.example.Ordinary.desktop"),
                     QStringLiteral("Unknown")))
                 .status(),
             ApplicationActivationStatus::ActionUnavailable);
    QCOMPARE(executor.calls.size(), 1);

    QCOMPARE(launcher
                 .activate(ApplicationActivationRequest(
                     snapshot->generation(),
                     QStringLiteral("org.example.NoStartup.desktop"),
                     std::nullopt, QStringLiteral("must-not-be-dropped")))
                 .status(),
             ApplicationActivationStatus::ActivationContextUnavailable);
    QCOMPARE(executor.calls.size(), 1);

    QCOMPARE(launcher
                 .activate(ApplicationActivationRequest(
                     snapshot->generation(),
                     QStringLiteral("org.example.NoStartup.desktop")))
                 .status(),
             ApplicationActivationStatus::Accepted);
    QCOMPARE(executor.calls.size(), 2);

    executor.result = ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
    QCOMPARE(
        launcher
            .activate(ApplicationActivationRequest(
                snapshot->generation(), QStringLiteral("terminal.desktop")))
            .status(),
        ApplicationActivationStatus::LaunchRejected);
    QCOMPARE(executor.calls.size(), 3);
  }

  void bindsActivationToTheExactPublishedGeneration() {
    FakeLoader loader;
    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.App.desktop"),
                        QStringLiteral("Version one"))),
    };
    GioApplicationCatalog catalog(loader);
    QCOMPARE(catalog.refresh(), GioApplicationCatalogRefreshStatus::Published);
    const auto generationOne = catalog.snapshot()->generation();

    FakeLaunchExecutor executor;
    GioApplicationActivationBackend backend(catalog, executor);
    LauncherCore launcher(catalog, backend);

    QCOMPARE(launcher
                 .activate(ApplicationActivationRequest(
                     generationOne, QStringLiteral("org.example.App.desktop")))
                 .status(),
             ApplicationActivationStatus::Accepted);
    QCOMPARE(executor.calls.size(), 1);
    QCOMPARE(executor.calls.first().applicationName,
             QStringLiteral("Version one"));

    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.App.desktop"),
                        QStringLiteral("Version two"))),
    };
    QCOMPARE(catalog.refresh(), GioApplicationCatalogRefreshStatus::Published);

    const auto generationTwo = catalog.snapshot()->generation();
    QCOMPARE(generationTwo, generationOne + 1);
    QCOMPARE(launcher
                 .activate(ApplicationActivationRequest(
                     generationOne, QStringLiteral("org.example.App.desktop")))
                 .status(),
             ApplicationActivationStatus::StaleCatalog);
    QCOMPARE(executor.calls.size(), 1);

    QCOMPARE(launcher
                 .activate(ApplicationActivationRequest(
                     generationTwo, QStringLiteral("org.example.App.desktop")))
                 .status(),
             ApplicationActivationStatus::Accepted);
    QCOMPARE(executor.calls.size(), 2);
    QCOMPARE(executor.calls.last().applicationName,
             QStringLiteral("Version two"));
  }

  void serializesRefreshAcrossFinalActivationDispatch() {
    using namespace std::chrono_literals;

    FakeLoader loader;
    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.App.desktop"),
                        QStringLiteral("Version one"))),
    };
    GioApplicationCatalog catalog(loader);
    QCOMPARE(catalog.refresh(), GioApplicationCatalogRefreshStatus::Published);
    const auto generationOne = catalog.snapshot()->generation();

    FakeLaunchExecutor executor;
    GioApplicationActivationBackend backend(catalog, executor);

    std::mutex gateMutex;
    std::condition_variable gateChanged;
    bool executorEntered = false;
    bool releaseExecutor = false;
    executor.beforeReturn = [&] {
      std::unique_lock gateLock(gateMutex);
      executorEntered = true;
      gateChanged.notify_all();
      gateChanged.wait(gateLock, [&] { return releaseExecutor; });
    };

    ApplicationActivationResult activationResult(
        ApplicationActivationStatus::LaunchRejected);
    std::thread activationThread([&] {
      activationResult = backend.activate(ApplicationActivationRequest(
          generationOne, QStringLiteral("org.example.App.desktop")));
    });

    bool enteredInTime = false;
    {
      std::unique_lock gateLock(gateMutex);
      enteredInTime =
          gateChanged.wait_for(gateLock, 2s, [&] { return executorEntered; });
    }

    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.App.desktop"),
                        QStringLiteral("Version two"))),
    };
    std::atomic_bool refreshFinished{false};
    auto refreshStatus = GioApplicationCatalogRefreshStatus::SourceUnavailable;
    std::thread refreshThread([&] {
      refreshStatus = catalog.refresh();
      refreshFinished.store(true, std::memory_order_release);
    });

    std::this_thread::sleep_for(30ms);
    const auto refreshWaited = !refreshFinished.load(std::memory_order_acquire);
    {
      const std::lock_guard gateLock(gateMutex);
      releaseExecutor = true;
    }
    gateChanged.notify_all();
    activationThread.join();
    refreshThread.join();

    QVERIFY(enteredInTime);
    QVERIFY(refreshWaited);
    QCOMPARE(activationResult.status(), ApplicationActivationStatus::Accepted);
    QCOMPARE(refreshStatus, GioApplicationCatalogRefreshStatus::Published);
    QCOMPARE(executor.calls.size(), 1);
    QCOMPARE(executor.calls.first().applicationName,
             QStringLiteral("Version one"));
    QCOMPARE(catalog.snapshot()->generation(), generationOne + 1);
    QCOMPARE(catalog.snapshot()
                 ->application(QStringLiteral("org.example.App.desktop"))
                 ->name(),
             QStringLiteral("Version two"));
  }

  void rejectsARefreshBetweenCoreValidationAndBackendDispatch() {
    class RefreshThenDelegate final : public ApplicationActivationBackend {
    public:
      RefreshThenDelegate(GioApplicationCatalog &catalog,
                          GioApplicationActivationBackend &delegate)
          : catalog(catalog), delegate(delegate) {}

      [[nodiscard]] ApplicationActivationResult
      activate(const ApplicationActivationRequest &request) override {
        refreshStatus = catalog.refresh();
        return delegate.activate(request);
      }

      GioApplicationCatalog &catalog;
      GioApplicationActivationBackend &delegate;
      GioApplicationCatalogRefreshStatus refreshStatus =
          GioApplicationCatalogRefreshStatus::SourceUnavailable;
    };

    FakeLoader loader;
    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.App.desktop"),
                        QStringLiteral("Version one"))),
    };
    GioApplicationCatalog catalog(loader);
    QCOMPARE(catalog.refresh(), GioApplicationCatalogRefreshStatus::Published);
    const auto generationOne = catalog.snapshot()->generation();

    FakeLaunchExecutor executor;
    GioApplicationActivationBackend backend(catalog, executor);
    RefreshThenDelegate racingBackend(catalog, backend);
    LauncherCore launcher(catalog, racingBackend);

    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.App.desktop"),
                        QStringLiteral("Version two"))),
    };
    QCOMPARE(launcher
                 .activate(ApplicationActivationRequest(
                     generationOne, QStringLiteral("org.example.App.desktop")))
                 .status(),
             ApplicationActivationStatus::StaleCatalog);
    QCOMPARE(racingBackend.refreshStatus,
             GioApplicationCatalogRefreshStatus::Published);
    QVERIFY(executor.calls.isEmpty());
    QCOMPARE(catalog.snapshot()->generation(), generationOne + 1);
  }

  void preservesThePriorSnapshotWhenRefreshFails() {
    FakeLoader loader;
    loader.entries = {
        GioApplicationEntry(
            application(QStringLiteral("org.example.Good.desktop"),
                        QStringLiteral("Good"))),
    };
    GioApplicationCatalog catalog(loader);
    QCOMPARE(catalog.refresh(), GioApplicationCatalogRefreshStatus::Published);
    const auto prior = catalog.snapshot();
    QVERIFY(prior);

    loader.unavailable = true;
    QCOMPARE(catalog.refresh(),
             GioApplicationCatalogRefreshStatus::SourceUnavailable);
    QCOMPARE(catalog.snapshot(), prior);

    loader.unavailable = false;
    loader.entries = {
        GioApplicationEntry(application(QStringLiteral("duplicate.desktop"),
                                        QStringLiteral("First"))),
        GioApplicationEntry(application(QStringLiteral("duplicate.desktop"),
                                        QStringLiteral("Second"))),
    };
    QCOMPARE(catalog.refresh(),
             GioApplicationCatalogRefreshStatus::InvalidCatalog);
    QCOMPARE(catalog.snapshot(), prior);
    QCOMPARE(prior->generation(), quint64{1});
    QVERIFY(prior->application(QStringLiteral("org.example.Good.desktop")));
  }

  void preservesSettingsArgumentsWhenNoUserManagerIsAvailable() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings"));
    const auto record = directory.filePath(QStringLiteral("args"));
    QProcessSearchSettingsOpener opener(path);
    QCOMPARE(opener.open("settings.network.firewall", "firewall"),
             SearchSettingsOpenStatus::HandlerUnavailable);

    QVERIFY(writeFile(directory.path(), "settings",
                      "#!/bin/sh\n"
                      "printf '%s\\n' \"$@\" > \"$0.tmp\"\n"
                      "/usr/bin/mv \"$0.tmp\" \"${0%/*}/args\"\n"));
    QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner |
                                           QFileDevice::ExeOwner));
    QCOMPARE(opener.open("settings.network.firewall", "firewall"),
             SearchSettingsOpenStatus::Accepted);
    QTRY_VERIFY(QFile::exists(record));
    QFile result(record);
    QVERIFY(result.open(QIODevice::ReadOnly));
    QCOMPARE(result.readAll(),
             QByteArray("--route\nsettings.network.firewall\n--anchor\nfirewall\n"));
  }

  void launchesOrdinaryEntriesThroughGioWithFieldCodesAndPath() {
    QVERIFY(QFile::remove(ordinaryRecord_) || !QFile::exists(ordinaryRecord_));
    const auto activation =
        activationProbe(QStringLiteral("ordinary-activation.desktop"),
                        std::nullopt, QStringLiteral("ordinary-token"), bin_);
    QVERIFY2(activation.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(activation->value(QStringLiteral("status")).toString(),
             QStringLiteral("accepted"));

    const auto record = waitForJsonRecord(ordinaryRecord_);
    QVERIFY2(record.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(record->value(QStringLiteral("arguments")).toArray(),
             QJsonArray({
                 QStringLiteral("literal"),
                 QStringLiteral("Ordinary Activation Probe"),
                 QDir(userData_).filePath(QStringLiteral(
                     "applications/ordinary-activation.desktop")),
                 QStringLiteral("--icon"),
                 QStringLiteral("hyprshelld-launcher-test"),
                 QStringLiteral("%"),
             }));
    QCOMPARE(record->value(QStringLiteral("workingDirectory")).toString(),
             activationWorkingDirectory_);
    QCOMPARE(record->value(QStringLiteral("activationToken")).toString(),
             QStringLiteral("ordinary-token"));
    QCOMPARE(record->value(QStringLiteral("startupId")).toString(),
             QStringLiteral("ordinary-token"));
    QCOMPARE(record->value(QStringLiteral("desktopFile")).toString(),
             QDir(userData_).filePath(
                 QStringLiteral("applications/ordinary-activation.desktop")));
  }

  void dispatchesDeclaredExecActionsThroughGio() {
    QVERIFY(QFile::remove(actionRecord_) || !QFile::exists(actionRecord_));
    QVERIFY(QFile::remove(actionFallbackRecord_) ||
            !QFile::exists(actionFallbackRecord_));
    const auto activation = activationProbe(
        QStringLiteral("declared-action-activation.desktop"),
        QStringLiteral("New"), QStringLiteral("action-token"), bin_);
    QVERIFY2(activation.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(activation->value(QStringLiteral("status")).toString(),
             QStringLiteral("accepted"));

    const auto record = waitForJsonRecord(actionRecord_);
    QVERIFY2(record.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(record->value(QStringLiteral("arguments")).toArray(),
             QJsonArray({
                 QStringLiteral("declared-action"),
                 QStringLiteral("Declared Action Probe"),
                 QDir(userData_).filePath(QStringLiteral(
                     "applications/declared-action-activation.desktop")),
                 QStringLiteral("--icon"),
                 QStringLiteral("hyprshelld-action-test"),
                 QStringLiteral("%"),
             }));
    QCOMPARE(record->value(QStringLiteral("workingDirectory")).toString(),
             activationWorkingDirectory_);
    QCOMPARE(record->value(QStringLiteral("activationToken")).toString(),
             QStringLiteral("action-token"));
    QVERIFY(!QFile::exists(actionFallbackRecord_));
  }

  void sendsExactDbusActivateAndActivateActionRequests() {
    const auto verifyCommonRequest = [](const QJsonObject &record,
                                        const QString &method,
                                        const QString &signature,
                                        const QString &token) {
      QCOMPARE(record.value(QStringLiteral("objectPath")).toString(),
               QStringLiteral("/org/hyprshelld/SearchdAdapterProbe"));
      QCOMPARE(record.value(QStringLiteral("interface")).toString(),
               QStringLiteral("org.freedesktop.Application"));
      QCOMPARE(record.value(QStringLiteral("method")).toString(), method);
      QCOMPARE(record.value(QStringLiteral("signature")).toString(), signature);
      QCOMPARE(record.value(QStringLiteral("platformKeys")).toArray(),
               QJsonArray({
                   QStringLiteral("desktop-startup-id"),
                   QStringLiteral("activation-token"),
               }));
      QCOMPARE(record.value(QStringLiteral("desktopStartupId")).toString(),
               token);
      QCOMPARE(record.value(QStringLiteral("activationToken")).toString(),
               token);
    };

    const auto activateRecordPath =
        recordPath(QStringLiteral("dbus-activate.json"));
    QProcess activateService;
    QVERIFY2(startDbusService(activateService, activateRecordPath, false),
             qPrintable(lastProbeError_));
    const auto activate = activationProbe(
        QStringLiteral("org.hyprshelld.SearchdAdapterProbe.desktop"),
        std::nullopt, QStringLiteral("dbus-activate-token"), bin_);
    QVERIFY2(activate.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(activate->value(QStringLiteral("status")).toString(),
             QStringLiteral("accepted"));
    QVERIFY2(activateService.waitForFinished(5000),
             qPrintable(activateService.errorString()));
    QCOMPARE(activateService.exitStatus(), QProcess::NormalExit);
    QCOMPARE(activateService.exitCode(), 0);
    const auto activateRecord = waitForJsonRecord(activateRecordPath);
    QVERIFY2(activateRecord.has_value(), qPrintable(lastProbeError_));
    verifyCommonRequest(*activateRecord, QStringLiteral("Activate"),
                        QStringLiteral("(a{sv})"),
                        QStringLiteral("dbus-activate-token"));
    QCOMPARE(activateRecord->value(QStringLiteral("actionId")).toString(),
             QString{});
    QCOMPARE(
        activateRecord->value(QStringLiteral("actionParameterCount")).toInt(),
        0);

    const auto actionRecordPath =
        recordPath(QStringLiteral("dbus-action.json"));
    QProcess actionService;
    QVERIFY2(startDbusService(actionService, actionRecordPath, false),
             qPrintable(lastProbeError_));
    const auto action = activationProbe(
        QStringLiteral("org.hyprshelld.SearchdAdapterProbe.desktop"),
        QStringLiteral("New"), QStringLiteral("dbus-action-token"), bin_);
    QVERIFY2(action.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(action->value(QStringLiteral("status")).toString(),
             QStringLiteral("accepted"));
    QVERIFY2(actionService.waitForFinished(5000),
             qPrintable(actionService.errorString()));
    QCOMPARE(actionService.exitStatus(), QProcess::NormalExit);
    QCOMPARE(actionService.exitCode(), 0);
    const auto actionRecord = waitForJsonRecord(actionRecordPath);
    QVERIFY2(actionRecord.has_value(), qPrintable(lastProbeError_));
    verifyCommonRequest(*actionRecord, QStringLiteral("ActivateAction"),
                        QStringLiteral("(sava{sv})"),
                        QStringLiteral("dbus-action-token"));
    QCOMPARE(actionRecord->value(QStringLiteral("actionId")).toString(),
             QStringLiteral("New"));
    QCOMPARE(
        actionRecord->value(QStringLiteral("actionParameterCount")).toInt(), 0);
    QVERIFY(!QFile::exists(dbusFallbackRecord_));
    QVERIFY(!QFile::exists(dbusActionFallbackRecord_));
  }

  void neverFallsBackToExecAfterDbusRejection() {
    QVERIFY(QFile::remove(dbusFallbackRecord_) ||
            !QFile::exists(dbusFallbackRecord_));
    const auto rejectionRecordPath =
        recordPath(QStringLiteral("dbus-rejection.json"));
    QProcess service;
    QVERIFY2(startDbusService(service, rejectionRecordPath, true),
             qPrintable(lastProbeError_));
    const auto activation = activationProbe(
        QStringLiteral("org.hyprshelld.SearchdAdapterProbe.desktop"),
        std::nullopt, QStringLiteral("dbus-rejection-token"), bin_);
    QVERIFY2(activation.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(activation->value(QStringLiteral("status")).toString(),
             QStringLiteral("launch-rejected"));
    QVERIFY2(service.waitForFinished(5000), qPrintable(service.errorString()));
    QCOMPARE(service.exitStatus(), QProcess::NormalExit);
    QCOMPARE(service.exitCode(), 0);
    QVERIFY(waitForJsonRecord(rejectionRecordPath).has_value());
    QTest::qWait(100);
    QVERIFY(!QFile::exists(dbusFallbackRecord_));

    auto unavailableBus = QProcessEnvironment::systemEnvironment();
    unavailableBus.insert(
        QStringLiteral("DBUS_SESSION_BUS_ADDRESS"),
        QStringLiteral("unix:path=/nonexistent/hyprshelld-searchd-adapter"));
    const auto noBusActivation = activationProbe(
        QStringLiteral("org.hyprshelld.SearchdAdapterProbe.desktop"),
        std::nullopt, QString{}, bin_, unavailableBus);
    QVERIFY2(noBusActivation.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(noBusActivation->value(QStringLiteral("status")).toString(),
             QStringLiteral("launch-rejected"));
    QTest::qWait(100);
    QVERIFY(!QFile::exists(dbusFallbackRecord_));
  }

  void distinguishesTerminalResolutionFromOtherLaunchFailures() {
    QVERIFY(QFile::remove(terminalRecord_) || !QFile::exists(terminalRecord_));
    const auto unavailableTerminal =
        activationProbe(QStringLiteral("terminal-activation-probe.desktop"),
                        std::nullopt, QString{}, bin_);
    QVERIFY2(unavailableTerminal.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(unavailableTerminal->value(QStringLiteral("status")).toString(),
             QStringLiteral("terminal-unavailable"));
    QVERIFY(!QFile::exists(terminalRecord_));

    const auto ordinaryBadWorkingDirectory =
        activationProbe(QStringLiteral("ordinary-invalid-path.desktop"),
                        std::nullopt, QString{}, bin_);
    QVERIFY2(ordinaryBadWorkingDirectory.has_value(),
             qPrintable(lastProbeError_));
    QCOMPARE(
        ordinaryBadWorkingDirectory->value(QStringLiteral("status")).toString(),
        QStringLiteral("launch-rejected"));

    const auto terminalPath = terminalBin_ + u':' + bin_;
    const auto availableTerminal = activationProbe(
        QStringLiteral("terminal-activation-probe.desktop"), std::nullopt,
        QStringLiteral("terminal-token"), terminalPath);
    QVERIFY2(availableTerminal.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(availableTerminal->value(QStringLiteral("status")).toString(),
             QStringLiteral("accepted"));
    const auto terminalRecord = waitForJsonRecord(terminalRecord_);
    QVERIFY2(terminalRecord.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(terminalRecord->value(QStringLiteral("arguments")).toArray(),
             QJsonArray({QStringLiteral("terminal")}));
    QCOMPARE(
        terminalRecord->value(QStringLiteral("activationToken")).toString(),
        QStringLiteral("terminal-token"));

    const auto badWorkingDirectory =
        activationProbe(QStringLiteral("terminal-invalid-path.desktop"),
                        std::nullopt, QString{}, terminalPath);
    QVERIFY2(badWorkingDirectory.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(badWorkingDirectory->value(QStringLiteral("status")).toString(),
             QStringLiteral("launch-rejected"));
  }

  void qualifiesCurrentArchGhosttyAndKittyTerminalResolution() {
    if (glib_major_version != 2 || glib_minor_version < 88) {
      QSKIP("The recorded Arch terminal-resolver qualification targets GLib "
            "2.88 or newer.");
    }

    QVERIFY(QFile::remove(terminalRecord_) || !QFile::exists(terminalRecord_));
    const auto ghosttyPath = ghosttyBin_ + u':' + bin_;
    const auto ghostty = activationProbe(
        QStringLiteral("terminal-activation-probe.desktop"), std::nullopt,
        QStringLiteral("ghostty-token"), ghosttyPath);
    QVERIFY2(ghostty.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(ghostty->value(QStringLiteral("status")).toString(),
             QStringLiteral("accepted"));
    const auto ghosttyRecord = waitForJsonRecord(terminalRecord_);
    QVERIFY2(ghosttyRecord.has_value(), qPrintable(lastProbeError_));
    QCOMPARE(ghosttyRecord->value(QStringLiteral("arguments")).toArray(),
             QJsonArray({QStringLiteral("terminal")}));
    QCOMPARE(ghosttyRecord->value(QStringLiteral("activationToken")).toString(),
             QStringLiteral("ghostty-token"));

    // GLib 2.88's closed fallback list does not include Kitty. This is a
    // deliberate fail-closed qualification, not a guessed Kitty invocation.
    if (glib_minor_version == 88) {
      QVERIFY(QFile::remove(terminalRecord_) ||
              !QFile::exists(terminalRecord_));
      const auto kittyPath = kittyBin_ + u':' + bin_;
      const auto kitty = activationProbe(
          QStringLiteral("terminal-activation-probe.desktop"), std::nullopt,
          QStringLiteral("kitty-token"), kittyPath);
      QVERIFY2(kitty.has_value(), qPrintable(lastProbeError_));
      QCOMPARE(kitty->value(QStringLiteral("status")).toString(),
               QStringLiteral("terminal-unavailable"));
      QVERIFY(!QFile::exists(terminalRecord_));
    }
  }

private:
  [[nodiscard]] QString recordPath(const QString &fileName) const {
    return QDir(xdgRoot_).filePath(QStringLiteral("activation-records/") +
                                   fileName);
  }

  [[nodiscard]] std::optional<QJsonObject>
  waitForJsonRecord(const QString &path) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
      QFile file(path);
      if (file.open(QIODevice::ReadOnly)) {
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error == QJsonParseError::NoError && document.isObject()) {
          lastProbeError_.clear();
          return document.object();
        }
      }
      QTest::qWait(10);
    }
    lastProbeError_ =
        QStringLiteral("activation record was not written: %1").arg(path);
    return std::nullopt;
  }

  [[nodiscard]] std::optional<QJsonObject>
  activationProbe(const QString &desktopId,
                  const std::optional<QString> &actionId,
                  const QString &activationToken, const QString &path,
                  QProcessEnvironment environment = {}) {
    if (environment.isEmpty()) {
      environment = QProcessEnvironment::systemEnvironment();
    }
    environment.insert(QStringLiteral("PATH"), path);
    environment.insert(QStringLiteral("GIO_USE_VFS"), QStringLiteral("local"));
    environment.insert(QStringLiteral("GSETTINGS_BACKEND"),
                       QStringLiteral("memory"));

    QProcess process;
    process.setProcessEnvironment(environment);
    process.start(QCoreApplication::applicationFilePath(),
                  {
                      QStringLiteral("--activation-probe"),
                      desktopId,
                      actionId.value_or(QStringLiteral("-")),
                      activationToken,
                  },
                  QIODevice::ReadOnly);
    if (!process.waitForStarted(5000) || !process.waitForFinished(8000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
      lastProbeError_ =
          QStringLiteral("activation probe failed: %1 %2")
              .arg(QString::fromUtf8(process.readAllStandardError()),
                   process.errorString());
      return std::nullopt;
    }

    QJsonParseError error;
    const auto document =
        QJsonDocument::fromJson(process.readAllStandardOutput(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
      lastProbeError_ = QStringLiteral("invalid activation probe JSON: %1")
                            .arg(error.errorString());
      return std::nullopt;
    }
    lastProbeError_.clear();
    return document.object();
  }

  [[nodiscard]] bool startDbusService(QProcess &process, const QString &record,
                                      const bool reject) {
    if (!QFile::remove(record) && QFile::exists(record)) {
      lastProbeError_ =
          QStringLiteral("could not remove stale D-Bus record: %1").arg(record);
      return false;
    }

    process.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
    process.start(
        QCoreApplication::applicationFilePath(),
        {
            QStringLiteral("--dbus-application-service"),
            record,
            reject ? QStringLiteral("reject") : QStringLiteral("accept"),
        },
        QIODevice::ReadOnly);
    if (!process.waitForStarted(5000)) {
      lastProbeError_ = QStringLiteral("D-Bus helper did not start: %1")
                            .arg(process.errorString());
      return false;
    }

    QElapsedTimer timer;
    timer.start();
    while (!process.canReadLine() && timer.elapsed() < 5000) {
      process.waitForReadyRead(100);
      if (process.state() == QProcess::NotRunning)
        break;
    }
    const auto ready =
        process.canReadLine() ? process.readLine() : QByteArray{};
    if (ready != QByteArrayLiteral("READY\n")) {
      lastProbeError_ =
          QStringLiteral("D-Bus helper was not ready: %1 %2")
              .arg(QString::fromUtf8(process.readAllStandardError()),
                   process.errorString());
      return false;
    }
    lastProbeError_.clear();
    return true;
  }

  [[nodiscard]] static QByteArray desktopExecToken(const QString &value) {
    const auto utf8 = value.toUtf8();
    std::unique_ptr<gchar, decltype(&g_free)> quoted(
        g_shell_quote(utf8.constData()), &g_free);
    return QByteArray(quoted.get());
  }

  [[nodiscard]] bool writeActivationDesktopEntries() {
    const auto desktop = [](const QByteArray &body) {
      return QByteArrayLiteral("[Desktop Entry]\nType=Application\n") + body;
    };
    const auto executable =
        desktopExecToken(QCoreApplication::applicationFilePath());
    const auto recorder = [&](const QString &record) {
      return executable + QByteArrayLiteral(" --exec-recorder ") +
             desktopExecToken(record);
    };

    return writeFile(userData_,
                     QStringLiteral("applications/ordinary-activation.desktop"),
                     desktop(QByteArrayLiteral(
                                 "Name=Ordinary Activation Probe\n"
                                 "Icon=hyprshelld-launcher-test\nExec=") +
                             recorder(ordinaryRecord_) +
                             QByteArrayLiteral(
                                 " literal %c %k %i %% %f %F %u %U\nPath=") +
                             activationWorkingDirectory_.toUtf8() +
                             QByteArrayLiteral("\nStartupNotify=true\n"))) &&
           writeFile(
               userData_,
               QStringLiteral(
                   "applications/declared-action-activation.desktop"),
               desktop(QByteArrayLiteral("Name=Declared Action Probe\n"
                                         "Icon=hyprshelld-action-test\nExec=") +
                       recorder(actionFallbackRecord_) +
                       QByteArrayLiteral(" main-fallback\nPath=") +
                       activationWorkingDirectory_.toUtf8() +
                       QByteArrayLiteral("\nStartupNotify=true\nActions=New;\n"
                                         "\n[Desktop Action New]\n"
                                         "Name=New Window\nExec=") +
                       recorder(actionRecord_) +
                       QByteArrayLiteral(" declared-action %c %k %i %%\n"))) &&
           writeFile(
               userData_,
               QStringLiteral("applications/"
                              "org.hyprshelld.SearchdAdapterProbe.desktop"),
               desktop(QByteArrayLiteral(
                           "Name=D-Bus Activation Probe\n"
                           "DBusActivatable=true\nStartupNotify=true\nExec=") +
                       recorder(dbusFallbackRecord_) +
                       QByteArrayLiteral(" dbus-fallback\nActions=New;\n"
                                         "\n[Desktop Action New]\n"
                                         "Name=New Window\nExec=") +
                       recorder(dbusActionFallbackRecord_) +
                       QByteArrayLiteral(" dbus-action-fallback\n"))) &&
           writeFile(
               userData_,
               QStringLiteral("applications/terminal-activation-probe.desktop"),
               desktop(
                   QByteArrayLiteral("Name=Terminal Activation Probe\nExec=") +
                   recorder(terminalRecord_) +
                   QByteArrayLiteral(
                       " terminal\nTerminal=true\nStartupNotify=true\n"))) &&
           writeFile(
               userData_,
               QStringLiteral("applications/ordinary-invalid-path.desktop"),
               desktop(QByteArrayLiteral(
                           "Name=Ordinary Invalid Path Probe\nExec=") +
                       recorder(recordPath(
                           QStringLiteral("ordinary-invalid-path.json"))) +
                       QByteArrayLiteral(" invalid-path\nPath=") +
                       QDir(xdgRoot_)
                           .filePath(QStringLiteral("does-not-exist"))
                           .toUtf8() +
                       QByteArrayLiteral("\n"))) &&
           writeFile(
               userData_,
               QStringLiteral("applications/terminal-invalid-path.desktop"),
               desktop(
                   QByteArrayLiteral(
                       "Name=Terminal Invalid Path Probe\nExec=") +
                   recorder(recordPath(
                       QStringLiteral("terminal-invalid-path.json"))) +
                   QByteArrayLiteral(" invalid-path\nTerminal=true\nPath=") +
                   QDir(xdgRoot_)
                       .filePath(QStringLiteral("does-not-exist"))
                       .toUtf8() +
                   QByteArrayLiteral("\n")));
  }

  [[nodiscard]] std::optional<QJsonObject>
  catalogProbe(const QString &currentDesktop, const QString &language,
               const QString &locale) {
    QProcess process;
    QProcessEnvironment environment;
    const QDir root(xdgRoot_);
    environment.insert(QStringLiteral("HOME"),
                       root.filePath(QStringLiteral("home")));
    environment.insert(QStringLiteral("XDG_DATA_HOME"), userData_);
    environment.insert(QStringLiteral("XDG_DATA_DIRS"),
                       systemHigh_ + u':' + systemLow_);
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"),
                       root.filePath(QStringLiteral("config")));
    environment.insert(QStringLiteral("XDG_CACHE_HOME"),
                       root.filePath(QStringLiteral("cache")));
    environment.insert(QStringLiteral("XDG_STATE_HOME"),
                       root.filePath(QStringLiteral("state")));
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"),
                       root.filePath(QStringLiteral("runtime")));
    environment.insert(QStringLiteral("XDG_CURRENT_DESKTOP"), currentDesktop);
    environment.insert(QStringLiteral("LANGUAGE"), language);
    environment.insert(QStringLiteral("LANG"), locale);
    environment.insert(QStringLiteral("LC_ALL"), locale);
    environment.insert(QStringLiteral("PATH"), bin_);
    environment.insert(QStringLiteral("GIO_USE_VFS"), QStringLiteral("local"));
    environment.insert(QStringLiteral("GSETTINGS_BACKEND"),
                       QStringLiteral("memory"));
    environment.insert(
        QStringLiteral("DBUS_SESSION_BUS_ADDRESS"),
        QStringLiteral("unix:path=/nonexistent/hyprshelld-searchd-test"));
    for (const auto &variable : {
             QByteArrayLiteral("ASAN_OPTIONS"),
             QByteArrayLiteral("LSAN_OPTIONS"),
             QByteArrayLiteral("UBSAN_OPTIONS"),
         }) {
      if (qEnvironmentVariableIsSet(variable.constData())) {
        environment.insert(QString::fromLatin1(variable),
                           qEnvironmentVariable(variable.constData()));
      }
    }
    process.setProcessEnvironment(environment);
    process.start(QCoreApplication::applicationFilePath(),
                  {QStringLiteral("--catalog-probe")}, QIODevice::ReadOnly);
    if (!process.waitForStarted(5000) || !process.waitForFinished(5000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
      lastProbeError_ =
          QStringLiteral("catalog probe failed: %1 %2")
              .arg(QString::fromUtf8(process.readAllStandardError()),
                   process.errorString());
      return std::nullopt;
    }

    QJsonParseError error;
    const auto document =
        QJsonDocument::fromJson(process.readAllStandardOutput(), &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
      lastProbeError_ = QStringLiteral("invalid catalog probe JSON: %1")
                            .arg(error.errorString());
      return std::nullopt;
    }
    lastProbeError_.clear();
    return document.object();
  }

  [[nodiscard]] bool writeDesktopEntries() {
    const auto desktop = [](const QByteArray &body) {
      return QByteArrayLiteral("[Desktop Entry]\nType=Application\n") + body;
    };

    return writeFile(systemHigh_,
                     QStringLiteral("applications/precedence.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=System precedence\nExec=/usr/bin/true\n"))) &&
           writeFile(userData_,
                     QStringLiteral("applications/precedence.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=User precedence\nExec=/usr/bin/true\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/directory-precedence.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Higher system directory\nExec=/usr/bin/true\n"))) &&
           writeFile(
               systemLow_,
               QStringLiteral("applications/directory-precedence.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Lower system directory\nExec=/usr/bin/true\n"))) &&
           writeFile(systemHigh_, QStringLiteral("applications/hidden.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=System hidden target\nExec=/usr/bin/true\n"))) &&
           writeFile(userData_, QStringLiteral("applications/hidden.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=User tombstone\nHidden=true\n"))) &&
           writeFile(
               systemHigh_, QStringLiteral("applications/no-display.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=No display\nExec=/usr/bin/true\nNoDisplay=true\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/only-hyprland.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Only Hyprland\nExec=/usr/bin/true\n"
                         "OnlyShowIn=Hyprland;\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/not-hyprland.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Not Hyprland\nExec=/usr/bin/true\n"
                         "NotShowIn=Hyprland;\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/present-tryexec.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Present TryExec\nExec=/usr/bin/true\n"
                         "TryExec=present-tool\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/missing-tryexec.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Missing TryExec\nExec=/usr/bin/true\n"
                   "TryExec=definitely-not-installed-hyprshelld-test\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/nonexec-tryexec.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Non-executable TryExec\nExec=/usr/bin/true\n"
                         "TryExec=nonexec-tool\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/absolute-nonexec-tryexec.desktop"),
               desktop(
                   QByteArrayLiteral("Name=Absolute non-executable TryExec\n"
                                     "Exec=/usr/bin/true\nTryExec=") +
                   QDir(bin_)
                       .filePath(QStringLiteral("nonexec-tool"))
                       .toUtf8() +
                   '\n')) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/absolute-missing-tryexec.desktop"),
               desktop(
                   QByteArrayLiteral("Name=Absolute missing TryExec\n"
                                     "Exec=/usr/bin/true\nTryExec=") +
                   QDir(bin_).filePath(QStringLiteral("not-present")).toUtf8() +
                   '\n')) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/absolute-tryexec.desktop"),
               desktop(
                   QByteArrayLiteral(
                       "Name=Absolute TryExec\nExec=/usr/bin/true\nTryExec=") +
                   QDir(bin_)
                       .filePath(QStringLiteral("present-tool"))
                       .toUtf8() +
                   '\n')) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/missing-exec.desktop"),
                     desktop(QByteArrayLiteral("Name=Missing Exec\n"))) &&
           writeFile(
               systemHigh_, QStringLiteral("applications/invalid-dbus.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Invalid D-Bus identity\nDBusActivatable=true\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/invalid-dbus-with-exec.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Invalid D-Bus identity with fallback\n"
                   "DBusActivatable=true\nExec=/usr/bin/true\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/malformed-masks-lower.desktop"),
               desktop(QByteArrayLiteral("Name=Malformed higher entry\n"))) &&
           writeFile(
               systemLow_,
               QStringLiteral("applications/malformed-masks-lower.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Valid lower entry\nExec=/usr/bin/true\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/hidden-masks-lower.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Hidden higher entry\nNoDisplay=true\n"
                         "Exec=/usr/bin/true\n"))) &&
           writeFile(systemLow_,
                     QStringLiteral("applications/hidden-masks-lower.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Visible lower entry\nExec=/usr/bin/true\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/hidden-high-masks-lower.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Hidden higher entry\nHidden=true\n"))) &&
           writeFile(
               systemLow_,
               QStringLiteral("applications/hidden-high-masks-lower.desktop"),
               desktop(QByteArrayLiteral("Name=Visible lower hidden "
                                         "target\nExec=/usr/bin/true\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral(
                         "applications/desktop-excluded-masks-lower.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=GNOME-only higher entry\n"
                         "Exec=/usr/bin/true\nOnlyShowIn=GNOME;\n"))) &&
           writeFile(
               systemLow_,
               QStringLiteral(
                   "applications/desktop-excluded-masks-lower.desktop"),
               desktop(QByteArrayLiteral("Name=Visible lower desktop target\n"
                                         "Exec=/usr/bin/true\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/vendor/tool.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Nested Tool\nExec=/usr/bin/true\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/localized.desktop"),
                     desktop(QByteArrayLiteral("Name=Default name\n"
                                               "Name[en]=Language English\n"
                                               "Name[en_US]=Exact English US\n"
                                               "Exec=/usr/bin/true\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/absolute-icon.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Absolute icon path\n"
                         "Icon=/tmp/hyprshelld-private-icon.png\n"
                         "Exec=/usr/bin/true\n"))) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/file-uri-icon.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=File URI icon\n"
                         "Icon=file:///tmp/hyprshelld-private-icon.png\n"
                         "Exec=/usr/bin/true\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral("applications/oversized-themed-icon.desktop"),
               desktop(QByteArrayLiteral("Name=Oversized themed icon\nIcon=")) +
                   QByteArray(513, 'i') +
                   QByteArrayLiteral("\nExec=/usr/bin/true\n")) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/oversized-name.desktop"),
                     desktop(QByteArrayLiteral("Name=")) +
                         QByteArray(513, 'n') +
                         QByteArrayLiteral("\nExec=/usr/bin/true\n")) &&
           writeFile(systemHigh_,
                     QStringLiteral("applications/oversized-optional.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Bounded optional fields\nGenericName=")) +
                         QByteArray(513, 'g') +
                         QByteArrayLiteral("\nComment=") +
                         QByteArray(2049, 'c') +
                         QByteArrayLiteral("\nExec=/usr/bin/true\n")) &&
           writeFile(
               userData_,
               QStringLiteral("applications/org.example.Ordinary.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=Ordinary Application\n"
                   "GenericName=Utility Console\n"
                   "GenericName[en_US]=Localized Utility Console\n"
                   "Comment=Synthetic catalog row\n"
                   "Comment[en_US]=Localized synthetic catalog row\n"
                   "Keywords=alpha;beta;\n"
                   "Categories=Utility;System;\n"
                   "Icon=utilities-terminal\n"
                   "Exec=/usr/bin/true\n"
                   "DBusActivatable=true\n"
                   "StartupNotify=true\n"
                   "Actions=New;New;Second;Oversized;New;\n"
                   "\n[Desktop Action New]\n"
                   "Name=Base action\n"
                   "Name[en_US]=New Window\n"
                   "Icon=window-new\n"
                   "Exec=/usr/bin/true --new\n"
                   "\n[Desktop Action Second]\n"
                   "Name=Second Action\n"
                   "Exec=/usr/bin/true --second\n"
                   "\n[Desktop Action Oversized]\n"
                   "Name=")) +
                   QByteArray(513, 'a') +
                   QByteArrayLiteral("\nExec=/usr/bin/true --oversized\n")) &&
           writeFile(
               systemHigh_, QStringLiteral("applications/invalid-utf8.desktop"),
               desktop(QByteArrayLiteral("Name=") + QByteArray(1, '\xff') +
                       QByteArrayLiteral("\nExec=/usr/bin/true\n"))) &&
           writeFile(
               systemHigh_,
               QStringLiteral(
                   "applications/org.example.InvalidOptional.desktop"),
               desktop(QByteArrayLiteral("Name=Invalid optional fields\n"
                                         "Exec=/usr/bin/true\nKeywords=good;") +
                       QByteArray(1, '\xff') +
                       QByteArrayLiteral(";last;\nCategories=Utility;") +
                       QByteArray(1, '\xff') +
                       QByteArrayLiteral(
                           ";\nIcon=\xff\nActions=Good;Bad\\nId;Good;\n"
                           "\n[Desktop Action Good]\n"
                           "Name=Good Action\nExec=/usr/bin/true --good\n"))) &&
           writeFile(
               userData_,
               QStringLiteral("applications/org.example.DBusOnly.desktop"),
               desktop(QByteArrayLiteral(
                   "Name=D-Bus only\nDBusActivatable=true\n"))) &&
           writeFile(
               userData_,
               QStringLiteral("applications/nested/org.example.Nested.desktop"),
               desktop(QByteArrayLiteral("Name=Nested D-Bus application\n"
                                         "DBusActivatable=true\n"))) &&
           writeFile(userData_, QStringLiteral("applications/:1.42.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Unique-name-like invalid application\n"
                         "DBusActivatable=true\n"))) &&
           writeFile(
               userData_,
               QStringLiteral("applications/org.example.NoStartup.desktop"),
               desktop(QByteArrayLiteral("Name=No startup notification\n"
                                         "Exec=/usr/bin/true\n"
                                         "DBusActivatable=true\n"
                                         "StartupNotify=false\n"))) &&
           writeFile(userData_, QStringLiteral("applications/terminal.desktop"),
                     desktop(QByteArrayLiteral(
                         "Name=Terminal Application\n"
                         "Exec=/usr/bin/true\nTerminal=true\n")));
  }

  QString xdgRoot_;
  QString userData_;
  QString systemHigh_;
  QString systemLow_;
  QString bin_;
  QString activationWorkingDirectory_;
  QString terminalBin_;
  QString ghosttyBin_;
  QString kittyBin_;
  QString ordinaryRecord_;
  QString actionRecord_;
  QString actionFallbackRecord_;
  QString dbusFallbackRecord_;
  QString dbusActionFallbackRecord_;
  QString terminalRecord_;
  QString lastProbeError_;
};

int main(int argc, char **argv) {
  const auto invokedName =
      QFileInfo(QString::fromLocal8Bit(argv[0])).fileName();
  if (invokedName == QStringLiteral("xdg-terminal-exec")) {
    if (argc < 2)
      return 125;
    execvp(argv[1], argv + 1);
    return 126;
  }
  if (invokedName == QStringLiteral("ghostty")) {
    if (argc < 3 || QByteArrayView(argv[1]) != QByteArrayView("-e"))
      return 125;
    execvp(argv[2], argv + 2);
    return 126;
  }
  if (invokedName == QStringLiteral("kitty")) {
    if (argc < 2)
      return 125;
    execvp(argv[1], argv + 1);
    return 126;
  }

  if (argc >= 2 && QByteArrayView(argv[1]).startsWith("--")) {
    if (!std::setlocale(LC_ALL, ""))
      return 1;
    QCoreApplication application(argc, argv);
    const auto mode = QByteArrayView(argv[1]);
    if (mode == QByteArrayView("--catalog-probe") && argc == 2) {
      return runCatalogProbe();
    }
    if (mode == QByteArrayView("--exec-recorder")) {
      return runExecRecorder(argc, argv);
    }
    if (mode == QByteArrayView("--activation-probe")) {
      return runActivationProbe(argc, argv);
    }
    if (mode == QByteArrayView("--dbus-application-service")) {
      return runDbusService(argc, argv);
    }
    return 2;
  }

  QTemporaryDir xdgRoot;
  if (!xdgRoot.isValid())
    return 1;

  const QDir root(xdgRoot.path());
  const auto userData = root.filePath(QStringLiteral("user"));
  const auto systemHigh = root.filePath(QStringLiteral("system-high"));
  const auto systemLow = root.filePath(QStringLiteral("system-low"));
  const auto bin = root.filePath(QStringLiteral("bin"));
  const auto home = root.filePath(QStringLiteral("home"));
  const auto config = root.filePath(QStringLiteral("config"));
  const auto cache = root.filePath(QStringLiteral("cache"));
  const auto state = root.filePath(QStringLiteral("state"));
  const auto runtime = root.filePath(QStringLiteral("runtime"));
  if (!QDir().mkpath(bin) || !QDir().mkpath(home) || !QDir().mkpath(config) ||
      !QDir().mkpath(cache) || !QDir().mkpath(state) ||
      !QDir().mkpath(runtime)) {
    return 1;
  }
  if (!QFile::setPermissions(runtime, QFileDevice::ReadOwner |
                                          QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner)) {
    return 1;
  }

  qputenv("HOME", home.toUtf8());
  qputenv("XDG_DATA_HOME", userData.toUtf8());
  qputenv("XDG_DATA_DIRS", systemHigh.toUtf8() + ':' + systemLow.toUtf8());
  qputenv("XDG_CONFIG_HOME", config.toUtf8());
  qputenv("XDG_CACHE_HOME", cache.toUtf8());
  qputenv("XDG_STATE_HOME", state.toUtf8());
  qputenv("XDG_RUNTIME_DIR", runtime.toUtf8());
  qputenv("XDG_CURRENT_DESKTOP", "Hyprland");
  qputenv("LANGUAGE", "en_US:en");
  qputenv("LANG", "en_US.UTF-8");
  qputenv("LC_ALL", "en_US.UTF-8");
  qputenv("PATH", bin.toUtf8());
  if (!std::setlocale(LC_ALL, ""))
    return 1;

  QCoreApplication application(argc, argv);
  SearchdGioAdapterTest test(xdgRoot.path());
  return QTest::qExec(&test, argc, argv);
}

#include "searchd_gio_adapter_test.moc"
