#include "searchd_surface_controller.h"

#include <QFile>
#include <QProcess>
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
  void dispatchesOnlyTheTwoClosedSurfaceActions();
  void fakeRejectsLegacyDispatchSyntax();
  void rejectsAnOverlappingRequest();
  void reportsARejectedDispatchAndRecovers();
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

if [ "$1" != "dispatch" ] || [ "$#" -ne 2 ]; then
    exit 7
fi
case "$2" in
    'hl.dsp.global("hyprshelld:full-launcher")'|'hl.dsp.global("hyprshelld:search-bar")') ;;
    *) exit 7 ;;
esac

delay="${SEARCHD_SURFACE_TEST_DISPATCH_DELAY:-0}"
if [ "$delay" = "forever" ]; then
    while :; do :; done
elif [ "$delay" != "0" ]; then
    sleep "$delay"
fi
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
  qunsetenv("SEARCHD_SURFACE_TEST_DISPATCH_DELAY");
  qunsetenv("SEARCHD_SURFACE_TEST_DISPATCH_EXIT");
  directory_.reset();
}

HyprShelld::SearchdSurfaceController::Options
SearchdSurfaceControllerTest::options(const int timeoutMilliseconds) const {
  return {.hyprctlExecutable = executablePath_,
          .timeoutMilliseconds = timeoutMilliseconds};
}

void SearchdSurfaceControllerTest::dispatchesOnlyTheTwoClosedSurfaceActions() {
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
               QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:full-launcher\")"),
           }));

  QVERIFY(controller.openSearchBar());
  QCOMPARE(controller.pendingSurfaceMode(), QStringLiteral("search-bar"));
  QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 2, 2000);
  QCOMPARE(accepted.at(1).at(0).toString(), QStringLiteral("search-bar"));
  QCOMPARE(readLines(logPath_),
           QStringList({
               QStringLiteral("-j globalshortcuts"),
               QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:full-launcher\")"),
               QStringLiteral("-j globalshortcuts"),
               QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:search-bar\")"),
           }));
  QCOMPARE(failed.count(), 0);
}

void SearchdSurfaceControllerTest::fakeRejectsLegacyDispatchSyntax() {
  for (const auto &shortcut : {QStringLiteral("hyprshelld:full-launcher"),
                               QStringLiteral("hyprshelld:search-bar")}) {
    QProcess process;
    process.start(executablePath_,
                  {QStringLiteral("dispatch"), QStringLiteral("global"),
                   shortcut});
    QVERIFY(process.waitForFinished(1000));
    QCOMPARE(process.exitStatus(), QProcess::NormalExit);
    QCOMPARE(process.exitCode(), 7);
  }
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
               QStringLiteral("dispatch hl.dsp.global(\"hyprshelld:full-launcher\")"),
           }));
}

void SearchdSurfaceControllerTest::reportsARejectedDispatchAndRecovers() {
  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_EXIT", "17");
  HyprShelld::SearchdSurfaceController controller(options());
  QSignalSpy accepted(&controller,
                      &HyprShelld::SearchdSurfaceController::openAccepted);
  QSignalSpy failed(&controller,
                    &HyprShelld::SearchdSurfaceController::openFailed);

  QVERIFY(controller.openFullLauncher());
  QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 2000);
  QCOMPARE(failed.at(0).at(0).toString(), QStringLiteral("full-launcher"));
  QCOMPARE(controller.errorText(),
           QStringLiteral("Hyprland rejected the request."));

  qputenv("SEARCHD_SURFACE_TEST_DISPATCH_EXIT", "0");
  QVERIFY(controller.openSearchBar());
  QVERIFY(controller.errorText().isEmpty());
  QTRY_COMPARE_WITH_TIMEOUT(accepted.count(), 1, 2000);
  QVERIFY(controller.errorText().isEmpty());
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
