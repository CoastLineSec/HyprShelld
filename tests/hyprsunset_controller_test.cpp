#include "configd/appearance_schedule.h"
#include "configd/hyprsunset_controller.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <memory>
#include <unistd.h>

namespace {

bool writeScript(const QString &path, const QByteArray &contents) {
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

QStringList readLines(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  const auto contents = QString::fromUtf8(file.readAll()).trimmed();
  return contents.isEmpty() ? QStringList()
                            : contents.split(u'\n', Qt::SkipEmptyParts);
}

} // namespace

class HyprsunsetControllerTest final : public QObject {
  Q_OBJECT

private slots:
  void init();
  void cleanup();
  void ownsAppliesAndRestoresIdentity();
  void synchronizesBrightnessAndTemperature();
  void doesNotPublishUnconfirmedDimming();
  void coalescesBrightnessWhileDisabling();
  void rejectsOutOfRangeTransforms();
  void followsCurrentScheduleAfterSleepAndTravel();
  void disablingDuringStartupStillRestoresIdentity();
  void respectsAnExternalDaemon();
  void takesOwnershipAfterExternalDaemonExits();
  void reenableDuringCancelledProbeRestartsProbe();
  void timedOutProbeStaysFailed();
  void retriesStartupOnlyToTheConfiguredBound();
  void terminalCommandFailureKeepsItsDiagnostic();
  void coalescesQueuedTemperatureRequests();
  void reportsUnavailableRuntimeTools();

private:
  [[nodiscard]] HyprShelld::HyprsunsetController::Options options() const;

  std::unique_ptr<QTemporaryDir> directory_;
  QString probePath_;
  QString probeLogPath_;
  QString daemonPath_;
  QString hyprctlPath_;
  QString daemonLogPath_;
  QString commandLogPath_;
};

void HyprsunsetControllerTest::init() {
  directory_ = std::make_unique<QTemporaryDir>();
  QVERIFY(directory_->isValid());

  probePath_ = directory_->filePath(QStringLiteral("fake-pgrep"));
  probeLogPath_ = directory_->filePath(QStringLiteral("probes.log"));
  daemonPath_ = directory_->filePath(QStringLiteral("hyprsunset"));
  hyprctlPath_ = directory_->filePath(QStringLiteral("hyprctl"));
  daemonLogPath_ = directory_->filePath(QStringLiteral("daemon.log"));
  commandLogPath_ = directory_->filePath(QStringLiteral("commands.log"));

  QVERIFY(writeScript(probePath_, R"(#!/bin/sh
printf '%s\n' "$*" >> "$HYPRSUNSET_TEST_PROBE_LOG"
delay="${HYPRSUNSET_TEST_PROBE_DELAY:-0}"
if [ "$delay" != "0" ]; then
    sleep "$delay"
fi
exit "${HYPRSUNSET_TEST_PROBE_EXIT:-1}"
)"));
  QVERIFY(writeScript(daemonPath_, R"(#!/bin/sh
printf '%s\n' "$*" >> "$HYPRSUNSET_TEST_DAEMON_LOG"
printf '%s\n' "$XDG_CONFIG_HOME" > "$HYPRSUNSET_TEST_DAEMON_LOG.config"
config="$XDG_CONFIG_HOME/hypr/hyprsunset.conf"
if [ ! -f "$config" ] || [ -s "$config" ]; then
    exit 18
fi
if [ "${HYPRSUNSET_TEST_DAEMON_MODE:-run}" = "fail" ]; then
    exit 17
fi
trap 'exit 0' TERM INT
while :; do
    sleep 1
done
)"));
  QVERIFY(writeScript(hyprctlPath_, R"(#!/bin/sh
printf '%s\n' "$*" >> "$HYPRSUNSET_TEST_COMMAND_LOG"
delay="${HYPRSUNSET_TEST_CTL_DELAY:-0}"
if [ "$delay" != "0" ]; then
    sleep "$delay"
fi
if [ "$2" = "gamma" ]; then
    printf '%s\n' "${HYPRSUNSET_TEST_GAMMA_REPLY-ok}"
else
    printf 'ok\n'
fi
exit "${HYPRSUNSET_TEST_CTL_EXIT:-0}"
)"));

  qputenv("HYPRSUNSET_TEST_PROBE_LOG", probeLogPath_.toUtf8());
  qputenv("HYPRSUNSET_TEST_DAEMON_LOG", daemonLogPath_.toUtf8());
  qputenv("HYPRSUNSET_TEST_COMMAND_LOG", commandLogPath_.toUtf8());
  qputenv("HYPRSUNSET_TEST_PROBE_EXIT", "1");
  qputenv("HYPRSUNSET_TEST_PROBE_DELAY", "0");
  qputenv("HYPRSUNSET_TEST_DAEMON_MODE", "run");
  qputenv("HYPRSUNSET_TEST_CTL_DELAY", "0");
  qputenv("HYPRSUNSET_TEST_CTL_EXIT", "0");
  qputenv("HYPRSUNSET_TEST_GAMMA_REPLY", "ok");
}

void HyprsunsetControllerTest::cleanup() {
  for (const auto *name : {
           "HYPRSUNSET_TEST_PROBE_LOG",
           "HYPRSUNSET_TEST_DAEMON_LOG",
           "HYPRSUNSET_TEST_COMMAND_LOG",
           "HYPRSUNSET_TEST_PROBE_EXIT",
           "HYPRSUNSET_TEST_PROBE_DELAY",
           "HYPRSUNSET_TEST_DAEMON_MODE",
           "HYPRSUNSET_TEST_CTL_DELAY",
           "HYPRSUNSET_TEST_CTL_EXIT",
           "HYPRSUNSET_TEST_GAMMA_REPLY",
       }) {
    qunsetenv(name);
  }
  directory_.reset();
}

HyprShelld::HyprsunsetController::Options
HyprsunsetControllerTest::options() const {
  return {
      .hyprsunsetExecutable = daemonPath_,
      .hyprctlExecutable = hyprctlPath_,
      .processProbeExecutable = probePath_,
      .neutralTemperature = 6500,
      .maximumStartupAttempts = 3,
      .maximumCommandAttempts = 3,
      .retryBaseDelayMs = 20,
      .daemonSettleDelayMs = 20,
      .probeTimeoutMs = 500,
      .commandTimeoutMs = 1000,
      .stopTimeoutMs = 500,
      .externalProbeIntervalMs = 40,
  };
}

void HyprsunsetControllerTest::ownsAppliesAndRestoresIdentity() {
  HyprShelld::HyprsunsetController controller(options());
  QSignalSpy stateSpy(&controller,
                      &HyprShelld::HyprsunsetController::stateChanged);
  QSignalSpy temperatureSpy(
      &controller,
      &HyprShelld::HyprsunsetController::currentTemperatureChanged);

  controller.setTemperature(4321);
  controller.setEnabled(true);

  QTRY_COMPARE_WITH_TIMEOUT(
      controller.state(), HyprShelld::HyprsunsetController::State::Ready, 3000);
  QCOMPARE(controller.currentTemperature(), 4321);
  QVERIFY(controller.ownsDaemon());
  QVERIFY(controller.error().isEmpty());
  QCOMPARE(readLines(daemonLogPath_),
           QStringList{QStringLiteral("--identity --gamma 100")});
  QCOMPARE(readLines(commandLogPath_),
           QStringList{QStringLiteral("hyprsunset temperature 4321")});

  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Disabled,
                            3000);
  QCOMPARE(controller.currentTemperature(), 0);
  QVERIFY(!controller.ownsDaemon());
  const auto commands = readLines(commandLogPath_);
  QCOMPARE(commands.size(), 2);
  QCOMPARE(commands.last(), QStringLiteral("hyprsunset identity"));
  QVERIFY(stateSpy.count() > 0);
  QVERIFY(temperatureSpy.count() >= 2);
}

void HyprsunsetControllerTest::synchronizesBrightnessAndTemperature() {
  using HyprShelld::HyprsunsetController;
  using State = HyprsunsetController::State;
  HyprsunsetController controller(options());
  QSignalSpy gammaSpy(&controller, &HyprsunsetController::currentGammaChanged);
  const auto apply = [&](int temperature, int gamma) {
    controller.setTransform(temperature, gamma);
    controller.setEnabled(true);
    QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Ready, 3000);
    QCOMPARE(controller.currentTemperature(), temperature);
    QCOMPARE(controller.currentGamma(), gamma);
  };
  QCOMPARE(controller.currentGamma(), 0);
  apply(4000, 80);
  const auto config = readLines(daemonLogPath_ + QStringLiteral(".config"));
  QCOMPARE(config.size(), 1);
  QVERIFY(
      QFile::exists(config.first() + QStringLiteral("/hypr/hyprsunset.conf")));
  apply(4000, 80);
  apply(4000, 75);
  apply(6500, 75);
  apply(6500, 100);
  apply(4200, 80);
  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Disabled, 3000);
  QCOMPARE(controller.currentGamma(), 0);
  QCOMPARE(gammaSpy.count(), 5);
  QVERIFY(!QFile::exists(config.first()));
  QCOMPARE(readLines(daemonLogPath_).size(), 1);
  QCOMPARE(readLines(commandLogPath_),
           QStringList({QStringLiteral("hyprsunset temperature 4000"),
                        QStringLiteral("hyprsunset gamma 80"),
                        QStringLiteral("hyprsunset gamma 75"),
                        QStringLiteral("hyprsunset identity"),
                        QStringLiteral("hyprsunset gamma 100"),
                        QStringLiteral("hyprsunset temperature 4200"),
                        QStringLiteral("hyprsunset gamma 80"),
                        QStringLiteral("hyprsunset gamma 100"),
                        QStringLiteral("hyprsunset identity")}));
}

void HyprsunsetControllerTest::doesNotPublishUnconfirmedDimming() {
  using HyprShelld::HyprsunsetController;
  using State = HyprsunsetController::State;
  HyprsunsetController controller(options());
  qputenv("HYPRSUNSET_TEST_GAMMA_REPLY", "Invalid gamma");
  controller.setTransform(4000, 80);
  controller.setEnabled(true);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Failed, 3000);
  QVERIFY(!controller.error().isEmpty());
  QCOMPARE(controller.currentTemperature(), 0);
  QCOMPARE(controller.currentGamma(), 0);
  QCOMPARE(
      readLines(commandLogPath_).count(QStringLiteral("hyprsunset gamma 80")),
      3);
  QCOMPARE(readLines(commandLogPath_)
               .count(QStringLiteral("hyprsunset temperature 4000")),
           1);

  qputenv("HYPRSUNSET_TEST_GAMMA_REPLY", "ok");
  controller.retry();
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Ready, 3000);
  QCOMPARE(controller.currentTemperature(), 4000);
  QCOMPARE(controller.currentGamma(), 80);

  // A successful temperature change followed by a rejected gamma command
  // must not leave the old confirmed pair visible.
  qputenv("HYPRSUNSET_TEST_GAMMA_REPLY", "Invalid gamma");
  controller.setTransform(4200, 70);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Failed, 3000);
  QCOMPARE(controller.currentTemperature(), 0);
  QCOMPARE(controller.currentGamma(), 0);
  qputenv("HYPRSUNSET_TEST_GAMMA_REPLY", "ok");
  controller.retry();
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Ready, 3000);
  QCOMPARE(controller.currentTemperature(), 4200);
  QCOMPARE(controller.currentGamma(), 70);
  QCOMPARE(readLines(commandLogPath_)
               .count(QStringLiteral("hyprsunset temperature 4200")),
           1);
  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Disabled, 3000);
}

void HyprsunsetControllerTest::coalescesBrightnessWhileDisabling() {
  using HyprShelld::HyprsunsetController;
  using State = HyprsunsetController::State;
  HyprsunsetController controller(options());
  controller.setTransform(4000, 85);
  controller.setEnabled(true);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Ready, 3000);
  qputenv("HYPRSUNSET_TEST_CTL_DELAY", "0.15");
  controller.setTransform(4000, 80);
  QTRY_COMPARE_WITH_TIMEOUT(readLines(commandLogPath_).size(), 3, 2000);
  controller.setTransform(4000, 75);
  controller.setTransform(4000, 85);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Ready, 3000);
  QCOMPARE(controller.currentGamma(), 85);
  QCOMPARE(readLines(commandLogPath_).last(),
           QStringLiteral("hyprsunset gamma 85"));

  controller.setTransform(4100, 65);
  QTRY_COMPARE_WITH_TIMEOUT(readLines(commandLogPath_).size(), 5, 2000);
  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Disabled, 3000);
  QCOMPARE(readLines(commandLogPath_).mid(4),
           QStringList({QStringLiteral("hyprsunset temperature 4100"),
                        QStringLiteral("hyprsunset gamma 100"),
                        QStringLiteral("hyprsunset identity")}));
  QCOMPARE(controller.currentGamma(), 0);
}

void HyprsunsetControllerTest::rejectsOutOfRangeTransforms() {
  using HyprShelld::HyprsunsetController;
  using State = HyprsunsetController::State;
  HyprsunsetController controller(options());
  controller.setTransform(4000, 80);
  controller.setEnabled(true);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Ready, 3000);
  controller.setTransform(999, 80);
  controller.setTransform(20001, 80);
  controller.setTransform(4000, 49);
  controller.setTransform(4000, 101);
  QVERIFY(!controller.error().isEmpty());
  QCOMPARE(controller.desiredTemperature(), 4000);
  QCOMPARE(controller.currentGamma(), 80);
  QCOMPARE(readLines(commandLogPath_).size(), 2);
  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(), State::Disabled, 3000);
}

void HyprsunsetControllerTest::followsCurrentScheduleAfterSleepAndTravel() {
  using HyprShelld::AppearanceSchedule;
  using HyprShelld::HyprsunsetController;
  HyprsunsetController controller(options());
  const auto apply = [&controller](const QDateTime &now) {
    const auto schedule = AppearanceSchedule::evaluateTime(now, 18 * 60, 6 * 60);
    QVERIFY(schedule.valid);
    controller.setTemperature(static_cast<int>(
        AppearanceSchedule::targetTemperature(schedule, 4000, 6500, false)));
    controller.setEnabled(true);
    QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                              HyprsunsetController::State::Ready, 3000);
  };
  const QDateTime evening(QDate(2026, 3, 7), QTime(19, 0),
                          QTimeZone("America/New_York"));
  apply(evening);
  QCOMPARE(controller.currentTemperature(), 4000);

  // Cross three schedule boundaries and the spring clock change in one step.
  const auto morning = evening.addSecs(36 * 3600);
  apply(morning);
  QCOMPARE(controller.currentTemperature(), 6500);
  apply(morning.toTimeZone(QTimeZone("Pacific/Honolulu")));
  QCOMPARE(controller.currentTemperature(), 4000);
  QCOMPARE(readLines(daemonLogPath_).size(), 1);
  QCOMPARE(readLines(commandLogPath_),
           QStringList({QStringLiteral("hyprsunset temperature 4000"),
                        QStringLiteral("hyprsunset identity"),
                        QStringLiteral("hyprsunset temperature 4000")}));
  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprsunsetController::State::Disabled, 3000);
}

void HyprsunsetControllerTest::respectsAnExternalDaemon() {
  qputenv("HYPRSUNSET_TEST_PROBE_EXIT", "0");
  HyprShelld::HyprsunsetController controller(options());
  controller.setTransform(3901, 80);
  controller.setEnabled(true);

  QTRY_COMPARE_WITH_TIMEOUT(
      controller.state(),
      HyprShelld::HyprsunsetController::State::ExternalDaemon, 2000);
  QVERIFY(!controller.ownsDaemon());
  QCOMPARE(controller.currentTemperature(), 0);
  QVERIFY(readLines(daemonLogPath_).isEmpty());
  QVERIFY(readLines(commandLogPath_).isEmpty());

  controller.setEnabled(false);
  QCOMPARE(controller.state(),
           HyprShelld::HyprsunsetController::State::Disabled);
  QVERIFY(readLines(commandLogPath_).isEmpty());
}

void HyprsunsetControllerTest::takesOwnershipAfterExternalDaemonExits() {
  qputenv("HYPRSUNSET_TEST_PROBE_EXIT", "0");
  HyprShelld::HyprsunsetController controller(options());
  controller.setTransform(3901, 80);
  controller.setEnabled(true);

  QTRY_COMPARE_WITH_TIMEOUT(
      controller.state(),
      HyprShelld::HyprsunsetController::State::ExternalDaemon, 2000);
  qputenv("HYPRSUNSET_TEST_PROBE_EXIT", "1");

  QTRY_COMPARE_WITH_TIMEOUT(
      controller.state(), HyprShelld::HyprsunsetController::State::Ready, 3000);
  QVERIFY(controller.ownsDaemon());
  QCOMPARE(controller.currentTemperature(), 3901);
  QCOMPARE(controller.currentGamma(), 80);

  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Disabled,
                            3000);
}

void HyprsunsetControllerTest::reenableDuringCancelledProbeRestartsProbe() {
  qputenv("HYPRSUNSET_TEST_PROBE_DELAY", "0.25");
  HyprShelld::HyprsunsetController controller(options());
  controller.setTemperature(4200);
  controller.setEnabled(true);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Probing,
                            1000);

  controller.setEnabled(false);
  controller.setEnabled(true);

  QTRY_COMPARE_WITH_TIMEOUT(
      controller.state(), HyprShelld::HyprsunsetController::State::Ready, 3000);
  QCOMPARE(controller.currentTemperature(), 4200);
  QVERIFY(controller.ownsDaemon());

  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Disabled,
                            3000);
}

void HyprsunsetControllerTest::timedOutProbeStaysFailed() {
  qputenv("HYPRSUNSET_TEST_PROBE_DELAY", "0.25");
  auto controllerOptions = options();
  controllerOptions.probeTimeoutMs = 30;
  HyprShelld::HyprsunsetController controller(controllerOptions);

  controller.setEnabled(true);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Failed,
                            1000);
  QCOMPARE(controller.error(),
           QStringLiteral("The hyprsunset process probe timed out"));
  const auto expectedProbe = QStringLiteral("-u %1 -x hyprsunset")
                                 .arg(static_cast<qulonglong>(::geteuid()));
  QCOMPARE(readLines(probeLogPath_), QStringList{expectedProbe});

  QTest::qWait(350);
  QCOMPARE(controller.state(), HyprShelld::HyprsunsetController::State::Failed);
  QCOMPARE(controller.error(),
           QStringLiteral("The hyprsunset process probe timed out"));
  QCOMPARE(readLines(probeLogPath_), QStringList{expectedProbe});
}

void HyprsunsetControllerTest::disablingDuringStartupStillRestoresIdentity() {
  auto controllerOptions = options();
  controllerOptions.daemonSettleDelayMs = 500;
  HyprShelld::HyprsunsetController controller(controllerOptions);
  controller.setEnabled(true);
  QTRY_COMPARE_WITH_TIMEOUT(readLines(daemonLogPath_).size(), 1, 2000);
  controller.setEnabled(false);

  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Disabled,
                            3000);
  QVERIFY(!controller.ownsDaemon());
  const auto commands = readLines(commandLogPath_);
  QCOMPARE(commands, QStringList{QStringLiteral("hyprsunset identity")});
}

void HyprsunsetControllerTest::retriesStartupOnlyToTheConfiguredBound() {
  qputenv("HYPRSUNSET_TEST_DAEMON_MODE", "fail");
  auto controllerOptions = options();
  controllerOptions.maximumStartupAttempts = 3;
  controllerOptions.retryBaseDelayMs = 10;
  controllerOptions.daemonSettleDelayMs = 5;
  HyprShelld::HyprsunsetController controller(controllerOptions);

  controller.setEnabled(true);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Failed,
                            3000);
  QCOMPARE(readLines(daemonLogPath_).size(), 3);
  QVERIFY(!controller.ownsDaemon());
  QCOMPARE(controller.currentTemperature(), 0);
  QVERIFY(!controller.error().isEmpty());

  QTest::qWait(100);
  QCOMPARE(readLines(daemonLogPath_).size(), 3);
  controller.setEnabled(false);
  QCOMPARE(controller.state(),
           HyprShelld::HyprsunsetController::State::Disabled);
}

void HyprsunsetControllerTest::terminalCommandFailureKeepsItsDiagnostic() {
  qputenv("HYPRSUNSET_TEST_CTL_EXIT", "17");
  auto controllerOptions = options();
  controllerOptions.maximumCommandAttempts = 2;
  HyprShelld::HyprsunsetController controller(controllerOptions);
  controller.setTemperature(4000);
  controller.setEnabled(true);

  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Failed,
                            3000);
  const auto error = controller.error();
  QVERIFY(!error.isEmpty());
  QCOMPARE(readLines(commandLogPath_).size(), 2);

  controller.setTemperature(4000);
  QCOMPARE(controller.error(), error);
  QTest::qWait(100);
  QCOMPARE(readLines(commandLogPath_).size(), 2);

  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Disabled,
                            3000);
}

void HyprsunsetControllerTest::coalescesQueuedTemperatureRequests() {
  qputenv("HYPRSUNSET_TEST_CTL_DELAY", "0.25");
  HyprShelld::HyprsunsetController controller(options());
  controller.setTemperature(4000);
  controller.setEnabled(true);

  QTRY_COMPARE_WITH_TIMEOUT(readLines(commandLogPath_).size(), 1, 2000);
  controller.setTemperature(4100);
  controller.setTemperature(4200);
  controller.setTemperature(4300);

  QTRY_COMPARE_WITH_TIMEOUT(
      controller.state(), HyprShelld::HyprsunsetController::State::Ready, 3000);
  QCOMPARE(controller.currentTemperature(), 4300);
  const auto commands = readLines(commandLogPath_);
  QCOMPARE(commands.size(), 2);
  QCOMPARE(commands.at(0), QStringLiteral("hyprsunset temperature 4000"));
  QCOMPARE(commands.at(1), QStringLiteral("hyprsunset temperature 4300"));

  controller.setEnabled(false);
  QTRY_COMPARE_WITH_TIMEOUT(controller.state(),
                            HyprShelld::HyprsunsetController::State::Disabled,
                            3000);
}

void HyprsunsetControllerTest::reportsUnavailableRuntimeTools() {
  auto controllerOptions = options();
  controllerOptions.hyprsunsetExecutable =
      directory_->filePath(QStringLiteral("missing-hyprsunset"));
  HyprShelld::HyprsunsetController controller(controllerOptions);

  QVERIFY(!controller.available());
  QCOMPARE(controller.state(), HyprShelld::HyprsunsetController::State::Failed);
  QVERIFY(!controller.error().isEmpty());
}

QTEST_GUILESS_MAIN(HyprsunsetControllerTest)

#include "hyprsunset_controller_test.moc"
