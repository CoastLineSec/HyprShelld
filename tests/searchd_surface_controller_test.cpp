#include "searchd_surface_controller.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

namespace {

[[nodiscard]] bool writeExecutable(const QString &path,
                                   const QByteArray &contents) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
      file.write(contents) != contents.size()) {
    return false;
  }
  file.close();
  return QFile::setPermissions(path, QFileDevice::ReadOwner |
                                         QFileDevice::WriteOwner |
                                         QFileDevice::ExeOwner);
}

[[nodiscard]] QStringList readLines(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
    return {};
  const auto text = QString::fromUtf8(file.readAll()).trimmed();
  return text.isEmpty() ? QStringList{} : text.split(u'\n', Qt::SkipEmptyParts);
}

} // namespace

class SearchdSurfaceControllerTest final : public QObject {
  Q_OBJECT

private slots:
  void init();
  void cleanup();
  void dispatchesOnlyTheTwoClosedSurfaceActions_data();
  void dispatchesOnlyTheTwoClosedSurfaceActions();
  void rejectsAnOverlappingRequest();
  void reportsARejectedDispatchAndRecovers_data();
  void reportsARejectedDispatchAndRecovers();
  void rejectsUnknownConfigurationProviders_data();
  void rejectsUnknownConfigurationProviders();
  void reportsAMissingShortcutWithoutDispatching();
  void rejectsMalformedShortcutData_data();
  void rejectsMalformedShortcutData();
  void rejectsOversizedShortcutData();
  void rejectsTooManyShortcutRegistrations();
  void terminatesATimedOutPreflight();
  void terminatesATimedOutDispatch();
  void rejectsAnUnavailableControlTool();

private:
  [[nodiscard]] HyprShelld::SearchdSurfaceController::Options
  options(int timeoutMilliseconds = 1000) const;

  std::unique_ptr<QTemporaryDir> directory_;
  QString executablePath_;
  QString logPath_;
};

void SearchdSurfaceControllerTest::init() {
  directory_ = std::make_unique<QTemporaryDir>();
  QVERIFY(directory_->isValid());
  executablePath_ = directory_->filePath(QStringLiteral("hyprctl"));
  logPath_ = directory_->filePath(QStringLiteral("requests.log"));

  QVERIFY(writeExecutable(executablePath_, R"(#!/bin/sh
printf '%s\n' "$*" >> "$SEARCHD_SURFACE_TEST_LOG"
if [ "$1" = "-j" ] && [ "$2" = "globalshortcuts" ] && [ "$#" -eq 2 ]; then
    delay="${SEARCHD_SURFACE_TEST_PREFLIGHT_DELAY:-0}"
    if [ "$delay" = "forever" ]; then
        while :; do :; done
    elif [ "$delay" != "0" ]; then
        sleep "$delay"
    fi
    if [ "${SEARCHD_SURFACE_TEST_PREFLIGHT_OUTPUT_MODE:-json}" = "oversized" ]; then
        index=0
        while [ "$index" -lt 270 ]; do
            printf '%1024s' x
            index=$((index + 1))
        done
        exit 0
    fi
    printf '%s\n' "$SEARCHD_SURFACE_TEST_SHORTCUTS_JSON"
    exit "${SEARCHD_SURFACE_TEST_PREFLIGHT_EXIT:-0}"
fi

provider="${SEARCHD_SURFACE_TEST_PROVIDER:-lua}"
if [ "$1" = "-j" ] && [ "$2" = "status" ] && [ "$#" -eq 2 ]; then
    if [ "${SEARCHD_SURFACE_TEST_STATUS_JSON+x}" ]; then
        printf '%s\n' "$SEARCHD_SURFACE_TEST_STATUS_JSON"
    else
        printf '{"configProvider":"%s","backend":"drm"}\n' "$provider"
    fi
    exit 0
fi

if [ "$1" != "dispatch" ] || [ "$#" -ne 2 ]; then
    exit 7
fi
case "$provider|$2" in
    'lua|hl.dsp.global("hyprshelld:full-launcher")'|'lua|hl.dsp.global("hyprshelld:search-bar")') ;;
    'hyprlang|global hyprshelld:full-launcher'|'hyprlang|global hyprshelld:search-bar') ;;
    *) printf '%s\n' 'Invalid dispatcher'; exit 0 ;;
esac

delay="${SEARCHD_SURFACE_TEST_DISPATCH_DELAY:-0}"
if [ "$delay" = "forever" ]; then
    while :; do :; done
elif [ "$delay" != "0" ]; then
    sleep "$delay"
fi
printf '%s\n' "${SEARCHD_SURFACE_TEST_DISPATCH_OUTPUT-ok}"
exit "${SEARCHD_SURFACE_TEST_DISPATCH_EXIT:-0}"
)"));
  qputenv("SEARCHD_SURFACE_TEST_LOG", logPath_.toUtf8());
  qputenv(
      "SEARCHD_SURFACE_TEST_SHORTCUTS_JSON",
      R"([{"name":"hyprshelld:full-launcher","description":"Open the Searchd Full launcher"},{"name":"hyprshelld:search-bar","description":"Open the Searchd Search bar"}])");
  qputenv("SEARCHD_SURFACE_TEST_PREFLIGHT_DELAY", "0");
  qputenv("SEARCHD_SURFACE_TEST_PREFLIGHT_EXIT", "0");
  qputenv("SEARCHD_SURFACE_TEST_PREFLIGHT_OUTPUT_MODE", "json");
  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_DELAY", "0");
  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_EXIT", "0");
}

void SearchdSurfaceControllerTest::cleanup() {
  qunsetenv("SEARCHD_SURFACE_TEST_LOG");
  qunsetenv("SEARCHD_SURFACE_TEST_SHORTCUTS_JSON");
  qunsetenv("SEARCHD_SURFACE_TEST_PREFLIGHT_DELAY");
  qunsetenv("SEARCHD_SURFACE_TEST_PREFLIGHT_EXIT");
  qunsetenv("SEARCHD_SURFACE_TEST_PREFLIGHT_OUTPUT_MODE");
  qunsetenv("SEARCHD_SURFACE_TEST_PROVIDER");
  qunsetenv("SEARCHD_SURFACE_TEST_STATUS_JSON");
  qunsetenv("SEARCHD_SURFACE_TEST_DISPATCH_DELAY");
  qunsetenv("SEARCHD_SURFACE_TEST_DISPATCH_EXIT");
  qunsetenv("SEARCHD_SURFACE_TEST_DISPATCH_OUTPUT");
  directory_.reset();
}

HyprShelld::SearchdSurfaceController::Options
SearchdSurfaceControllerTest::options(const int timeoutMilliseconds) const {
  return {.hyprctlExecutable = executablePath_,
          .timeoutMilliseconds = timeoutMilliseconds};
}

void SearchdSurfaceControllerTest::dispatchesOnlyTheTwoClosedSurfaceActions_data() {
  QTest::addColumn<QByteArray>("provider");
  QTest::addColumn<bool>("includePortalHotkey");
  QTest::addColumn<QString>("fullLauncherDispatch");
  QTest::addColumn<QString>("searchBarDispatch");

  const auto luaFull = QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:full-launcher\")");
  const auto luaSearch = QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:search-bar\")");
  QTest::newRow("0.56-lua") << QByteArray("lua") << false << luaFull << luaSearch;
  QTest::newRow("0.56-hyprlang")
      << QByteArray("hyprlang") << false
      << QStringLiteral("dispatch global hyprshelld:full-launcher")
      << QStringLiteral("dispatch global hyprshelld:search-bar");
  QTest::newRow("0.57-mixed-shortcut-protocols")
      << QByteArray("lua") << true << luaFull << luaSearch;
}

void SearchdSurfaceControllerTest::dispatchesOnlyTheTwoClosedSurfaceActions() {
  QFETCH(QByteArray, provider);
  QFETCH(bool, includePortalHotkey);
  QFETCH(QString, fullLauncherDispatch);
  QFETCH(QString, searchBarDispatch);
  qputenv("SEARCHD_SURFACE_TEST_PROVIDER", provider);
  if (includePortalHotkey) {
    auto shortcuts = qgetenv("SEARCHD_SURFACE_TEST_SHORTCUTS_JSON");
    shortcuts.chop(1);
    shortcuts.append(R"(,{"name":"org.example.Recorder:ALT+R","description":"Record","app_id":"org.example.Recorder","trigger":"ALT+R"})");
    shortcuts.append(R"(,{"name":":ALT+F12","description":"Anonymous","app_id":"","trigger":"ALT+F12"})");
    shortcuts.append(R"(,{"name":"org.example.Recorder:","description":"Unlabelled","app_id":"org.example.Recorder","trigger":""}])");
    qputenv("SEARCHD_SURFACE_TEST_SHORTCUTS_JSON", shortcuts);
  }

  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.available());
  QVERIFY(controller.openFullLauncher());
  QVERIFY(controller.busy());
  QCOMPARE(controller.pendingSurfaceMode(), QStringLiteral("full-launcher"));
  QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 2000);
  QVERIFY(!controller.busy());
  QVERIFY(controller.pendingSurfaceMode().isEmpty());
  QVERIFY(controller.errorText().isEmpty());
  QCOMPARE(accepted.at(0).at(0).toString(), QStringLiteral("full-launcher"));
  QCOMPARE(readLines(logPath_),
           QStringList({
               QStringLiteral("-j globalshortcuts"),
               QStringLiteral("-j status"),
               fullLauncherDispatch,
           }));

  QVERIFY(controller.openSearchBar());
  QCOMPARE(controller.pendingSurfaceMode(), QStringLiteral("search-bar"));
  QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 2, 2000);
  QCOMPARE(accepted.at(1).at(0).toString(), QStringLiteral("search-bar"));
  QCOMPARE(readLines(logPath_),
           QStringList({
               QStringLiteral("-j globalshortcuts"),
               QStringLiteral("-j status"),
               fullLauncherDispatch,
               QStringLiteral("-j globalshortcuts"),
               QStringLiteral("-j status"),
               searchBarDispatch,
           }));
  QCOMPARE(failed.count(), 0);
}

void SearchdSurfaceControllerTest::rejectsAnOverlappingRequest() {
  qputenv("SEARCHD_SURFACE_TEST_PREFLIGHT_DELAY", "0.25");
  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);

  QVERIFY(controller.openFullLauncher());
  QVERIFY(!controller.openSearchBar());
  QCOMPARE(controller.pendingSurfaceMode(), QStringLiteral("full-launcher"));
  QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 2000);
  QCOMPARE(readLines(logPath_),
           QStringList({
               QStringLiteral("-j globalshortcuts"),
               QStringLiteral("-j status"),
               QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:full-launcher\")"),
           }));
}

void SearchdSurfaceControllerTest::reportsARejectedDispatchAndRecovers_data() {
  QTest::addColumn<QByteArray>("exitCode");
  QTest::addColumn<QByteArray>("reply");
  QTest::newRow("failure-exit") << QByteArray("17") << QByteArray("error: syntax");
  QTest::newRow("zero-exit-rejection") << QByteArray("0") << QByteArray("Invalid dispatcher");
  QTest::newRow("zero-exit-no-reply") << QByteArray("0") << QByteArray("");
}

void SearchdSurfaceControllerTest::reportsARejectedDispatchAndRecovers() {
  QFETCH(QByteArray, exitCode);
  QFETCH(QByteArray, reply);
  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_EXIT", exitCode);
  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_OUTPUT", reply);
  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openFullLauncher());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QCOMPARE(accepted.count(), 0);
  QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("full-launcher"));
  QCOMPARE(controller.errorText(),
           QStringLiteral("Hyprland rejected the request."));

  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_EXIT", "0");
  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_OUTPUT", "ok");
  QVERIFY(controller.openSearchBar());
  QVERIFY(controller.errorText().isEmpty());
  QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 2000);
  QVERIFY(controller.errorText().isEmpty());
}

void SearchdSurfaceControllerTest::rejectsUnknownConfigurationProviders_data() {
  QTest::addColumn<QByteArray>("status");
  QTest::newRow("unknown-request") << QByteArray("unknown request");
  QTest::newRow("wrong-type") << QByteArray(R"({"configProvider": 2})");
  QTest::newRow("unknown-provider") << QByteArray(R"({"configProvider": "other"})");
}

void SearchdSurfaceControllerTest::rejectsUnknownConfigurationProviders() {
  QFETCH(QByteArray, status);
  qputenv("SEARCHD_SURFACE_TEST_STATUS_JSON", status);
  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openFullLauncher());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QCOMPARE(accepted.count(), 0);
  QCOMPARE(controller.errorText(),
           QStringLiteral("Hyprland returned invalid configuration provider information."));
  QCOMPARE(readLines(logPath_),
           (QStringList{QStringLiteral("-j globalshortcuts"), QStringLiteral("-j status")}));
}

void SearchdSurfaceControllerTest::reportsAMissingShortcutWithoutDispatching() {
  qputenv(
      "SEARCHD_SURFACE_TEST_SHORTCUTS_JSON",
      R"([{"name":"hyprshelld:full-launcher","description":"Open the Searchd Full launcher"},{"name":"another-shell:search-bar","description":"Not Searchd"}])");
  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openSearchBar());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QCOMPARE(accepted.count(), 0);
  QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("search-bar"));
  QCOMPARE(
      controller.errorText(),
      QStringLiteral("HyprShelld shell surfaces are not available right now."));
  QCOMPARE(readLines(logPath_),
           QStringList{QStringLiteral("-j globalshortcuts")});
}

void SearchdSurfaceControllerTest::rejectsMalformedShortcutData_data() {
  QTest::addColumn<QByteArray>("output");
  QTest::addColumn<QString>("expectedError");

  const auto invalidInformation =
      QStringLiteral("Hyprland returned invalid global-shortcut information.");
  QTest::newRow("invalid-json") << QByteArray("{") << invalidInformation;
  QTest::newRow("object-root") << QByteArray("{}") << invalidInformation;
  QTest::newRow("non-object-entry") << QByteArray("[17]") << invalidInformation;
  QTest::newRow("missing-description")
      << QByteArray(R"([{"name":"hyprshelld:full-launcher"}])")
      << invalidInformation;
  QTest::newRow("unexpected-field")
      << QByteArray(
             R"([{"name":"hyprshelld:full-launcher","description":"Open","extra":true}])")
      << invalidInformation;
  QTest::newRow("wrong-field-type")
      << QByteArray(R"([{"name":42,"description":"Open"}])")
      << invalidInformation;
  QTest::newRow("control-character")
      << QByteArray(
             R"([{"name":"hyprshelld:full-launcher","description":"Open\nnow"}])")
      << invalidInformation;
  QTest::newRow("duplicate-target")
      << QByteArray(
             R"([{"name":"hyprshelld:full-launcher","description":"One"},{"name":"hyprshelld:full-launcher","description":"Two"}])")
      << QStringLiteral("Hyprland returned a duplicate Searchd shortcut.");
  QTest::newRow("bad-portal-hotkey")
      << QByteArray(R"([{"name":"recorder:record","description":"Record","app_id":"recorder","trigger":true}])")
      << invalidInformation;
  QTest::newRow("bad-portal-app-id")
      << QByteArray(R"([{"name":":ALT+F12","description":"Record","app_id":null,"trigger":"ALT+F12"}])")
      << invalidInformation;
  QTest::newRow("portal-cannot-register-product-shortcut")
      << QByteArray(R"([{"name":"hyprshelld:full-launcher","description":"Open","app_id":"hyprshelld","trigger":"full-launcher"}])")
      << QStringLiteral("Hyprland returned an ambiguous Searchd shortcut.");
  QTest::newRow("portal-collides-with-product-shortcut")
      << QByteArray(R"([{"name":"hyprshelld:full-launcher","description":"Open"},{"name":"hyprshelld:full-launcher","description":"Open","app_id":"hyprshelld","trigger":"full-launcher"}])")
      << QStringLiteral("Hyprland returned an ambiguous Searchd shortcut.");
}

void SearchdSurfaceControllerTest::rejectsMalformedShortcutData() {
  QFETCH(QByteArray, output);
  QFETCH(QString, expectedError);
  qputenv("SEARCHD_SURFACE_TEST_SHORTCUTS_JSON", output);
  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openFullLauncher());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QCOMPARE(accepted.count(), 0);
  QCOMPARE(controller.errorText(), expectedError);
  QCOMPARE(readLines(logPath_),
           QStringList{QStringLiteral("-j globalshortcuts")});
}

void SearchdSurfaceControllerTest::rejectsOversizedShortcutData() {
  qputenv("SEARCHD_SURFACE_TEST_PREFLIGHT_OUTPUT_MODE", "oversized");
  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openSearchBar());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QCOMPARE(accepted.count(), 0);
  QCOMPARE(controller.errorText(),
           QStringLiteral("Hyprland returned too much shortcut information."));
  QCOMPARE(readLines(logPath_),
           QStringList{QStringLiteral("-j globalshortcuts")});
}

void SearchdSurfaceControllerTest::rejectsTooManyShortcutRegistrations() {
  QByteArray registrations("[");
  for (int index = 0; index < 4097; ++index) {
    if (index != 0)
      registrations.append(',');
    registrations.append(R"({"name":"x","description":""})");
  }
  registrations.append(']');
  QVERIFY(registrations.size() < 256 * 1024);
  QVERIFY(qputenv("SEARCHD_SURFACE_TEST_SHORTCUTS_JSON", registrations));

  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openFullLauncher());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QCOMPARE(accepted.count(), 0);
  QCOMPARE(controller.errorText(),
           QStringLiteral("Hyprland returned too many global shortcuts."));
  QCOMPARE(readLines(logPath_),
           QStringList{QStringLiteral("-j globalshortcuts")});
}

void SearchdSurfaceControllerTest::terminatesATimedOutPreflight() {
  qputenv("SEARCHD_SURFACE_TEST_PREFLIGHT_DELAY", "forever");
  HyprShelld::SearchdSurfaceController controller(options(30));
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openFullLauncher());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QVERIFY(!controller.busy());
  QCOMPARE(controller.errorText(),
           QStringLiteral("The Searchd surface availability check timed out."));
  QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("full-launcher"));
  QCOMPARE(readLines(logPath_),
           QStringList{QStringLiteral("-j globalshortcuts")});
}

void SearchdSurfaceControllerTest::terminatesATimedOutDispatch() {
  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_DELAY", "forever");
  HyprShelld::SearchdSurfaceController controller(options(250));
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openSearchBar());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QVERIFY(!controller.busy());
  QCOMPARE(controller.errorText(),
           QStringLiteral(
               "Hyprland did not answer before the open request timed out."));
  QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("search-bar"));
  QCOMPARE(readLines(logPath_),
           QStringList({
               QStringLiteral("-j globalshortcuts"),
               QStringLiteral("-j status"),
               QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:search-bar\")"),
           }));
}

void SearchdSurfaceControllerTest::rejectsAnUnavailableControlTool() {
  auto controllerOptions = options();
  controllerOptions.hyprctlExecutable =
      directory_->filePath(QStringLiteral("missing-hyprctl"));
  HyprShelld::SearchdSurfaceController controller(controllerOptions);
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(!controller.available());
  QVERIFY(!controller.openFullLauncher());
  QVERIFY(!controller.openSearchBar());
  QVERIFY(!controller.busy());
  QCOMPARE(accepted.count(), 0);
  QCOMPARE(failed.count(), 0);
  QVERIFY(readLines(logPath_).isEmpty());
}

QTEST_GUILESS_MAIN(SearchdSurfaceControllerTest)

#include "searchd_surface_controller_test.moc"
