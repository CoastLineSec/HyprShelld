#include "configd/appearance_schedule.h"

#include <QDate>
#include <QDateTime>
#include <QTest>
#include <QTime>
#include <QTimeZone>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

QDateTime localDateTime(const QDate &date, const QTime &time,
                        const QTimeZone &timeZone) {
  return QDateTime(date, time, timeZone,
                   QDateTime::TransitionResolution::RelativeToBefore);
}

int minuteOfDay(const QDateTime &dateTime) {
  return dateTime.time().hour() * 60 + dateTime.time().minute();
}

} // namespace

class AppearanceScheduleTest final : public QObject {
  Q_OBJECT

private slots:
  void timeScheduleWrapsMidnight();
  void timeScheduleHonorsBothBoundaries();
  void timeScheduleRejectsInvalidInputs();
  void timeScheduleUsesCalendarDaysAcrossDst();
  void coincidentSpringBoundaries_data();
  void coincidentSpringBoundaries();
  void repeatedHourKeepsFirstTransition();
  void timeScheduleReevaluatesAfterTravelAndClockSteps();
  void solarScheduleKeepsTheSameInstantAcrossZones();
  void locationScheduleMatchesKnownSolarTimes();
  void locationScheduleFollowsSolarIntervalsAcrossMidnight_data();
  void locationScheduleFollowsSolarIntervalsAcrossMidnight();
  void locationScheduleAcceptsTheNullIslandCoordinates();
  void locationScheduleHandlesPolarDayAndNight();
  void locationScheduleRejectsInvalidCoordinates();
  void temperatureProjectionIsNeutralAndDeterministic();
};

void AppearanceScheduleTest::timeScheduleWrapsMidnight() {
  const auto zone = QTimeZone("America/New_York");
  QVERIFY(zone.isValid());

  const auto evening = HyprShelld::AppearanceSchedule::evaluateTime(
      localDateTime(QDate(2026, 8, 27), QTime(21, 0), zone), 18U * 60U,
      6U * 60U);
  QVERIFY(evening.valid);
  QVERIFY(evening.isDark);
  QCOMPARE(evening.status, HyprShelld::AppearanceSchedule::Status::Ready);
  QCOMPARE(evening.nextTransition.date(), QDate(2026, 8, 28));
  QCOMPARE(evening.nextTransition.time(), QTime(6, 0));
  QCOMPARE(evening.nextRefresh, evening.nextTransition);

  const auto afternoon = HyprShelld::AppearanceSchedule::evaluateTime(
      localDateTime(QDate(2026, 8, 27), QTime(13, 0), zone), 18U * 60U,
      6U * 60U);
  QVERIFY(afternoon.valid);
  QVERIFY(!afternoon.isDark);
  QCOMPARE(afternoon.nextTransition.date(), QDate(2026, 8, 27));
  QCOMPARE(afternoon.nextTransition.time(), QTime(18, 0));
}

void AppearanceScheduleTest::timeScheduleHonorsBothBoundaries() {
  const auto zone = QTimeZone::utc();
  const auto date = QDate(2026, 4, 12);
  const auto atDark = HyprShelld::AppearanceSchedule::evaluateTime(
      localDateTime(date, QTime(18, 0), zone), 18U * 60U, 6U * 60U);
  const auto atLight = HyprShelld::AppearanceSchedule::evaluateTime(
      localDateTime(date, QTime(6, 0), zone), 18U * 60U, 6U * 60U);
  QVERIFY(atDark.valid);
  QVERIFY(atDark.isDark);
  QVERIFY(atLight.valid);
  QVERIFY(!atLight.isDark);

  // Non-wrapping intervals are valid too: this schedule is dark from 06:00
  // until 18:00 and light for the rest of the day.
  const auto midday = HyprShelld::AppearanceSchedule::evaluateTime(
      localDateTime(date, QTime(12, 0), zone), 6U * 60U, 18U * 60U);
  QVERIFY(midday.valid);
  QVERIFY(midday.isDark);
  QCOMPARE(midday.nextTransition.time(), QTime(18, 0));
}

void AppearanceScheduleTest::timeScheduleRejectsInvalidInputs() {
  const auto now = QDateTime::currentDateTimeUtc();
  QVERIFY(!HyprShelld::AppearanceSchedule::evaluateTime(now, 60, 60).valid);
  QVERIFY(
      !HyprShelld::AppearanceSchedule::evaluateTime(now, 24U * 60U, 60).valid);
  QVERIFY(!HyprShelld::AppearanceSchedule::evaluateTime({}, 18U * 60U, 6U * 60U)
               .valid);
}

void AppearanceScheduleTest::timeScheduleUsesCalendarDaysAcrossDst() {
  const auto zone = QTimeZone("America/New_York");
  QVERIFY(zone.isValid());
  const auto now = localDateTime(QDate(2024, 3, 9), QTime(20, 0), zone);
  const auto result = HyprShelld::AppearanceSchedule::evaluateTime(
      now, 18U * 60U, 2U * 60U + 30U);
  QVERIFY(result.valid);
  QVERIFY(result.isDark);
  QCOMPARE(result.nextTransition.date(), QDate(2024, 3, 10));
  // 02:30 is skipped when DST starts. Qt's explicit forward resolution
  // retains the intended wall-clock offset at 03:30 instead of adding 24h.
  QCOMPARE(result.nextTransition.time(), QTime(3, 30));
  QCOMPARE(now.secsTo(result.nextTransition), 6 * 60 * 60 + 30 * 60);
}

void AppearanceScheduleTest::coincidentSpringBoundaries_data() {
  QTest::addColumn<QDateTime>("collision");
  QTest::addColumn<quint32>("dark");
  QTest::addColumn<quint32>("light");
  const auto newYork = localDateTime(QDate(2026, 3, 8), QTime(3, 30),
                                     QTimeZone("America/New_York"));
  QTest::newRow("skipped-light") << newYork << 210U << 150U;
  QTest::newRow("skipped-dark") << newYork << 150U << 210U;
  QTest::newRow("half-hour-gap")
      << localDateTime(QDate(2026, 10, 4), QTime(2, 45),
                       QTimeZone("Australia/Lord_Howe"))
      << 165U << 135U;
}

void AppearanceScheduleTest::coincidentSpringBoundaries() {
  QFETCH(QDateTime, collision);
  QFETCH(quint32, dark);
  QFETCH(quint32, light);
  using HyprShelld::AppearanceSchedule;
  // The shifted start and the end of the interval are the same instant.
  // There is no visible switch until the following day's first boundary.
  const auto first = std::min(dark, light);
  const auto next = localDateTime(collision.date().addDays(1),
                                  QTime(first / 60, first % 60),
                                  collision.timeZone());
  for (const auto delta : {-1, 0, 1}) {
    const auto result = AppearanceSchedule::evaluateTime(
        collision.addMSecs(delta), dark, light);
    QVERIFY(result.valid);
    QCOMPARE(result.isDark, dark > light);
    QCOMPARE(result.nextTransition, next);
    QCOMPARE(result.nextRefresh, next);
    QCOMPARE(AppearanceSchedule::targetTemperature(result, 4000, 6500, false),
             dark > light ? 4000U : 6500U);
  }
  QCOMPARE(AppearanceSchedule::evaluateTime(next, dark, light).isDark,
           dark < light);
}

void AppearanceScheduleTest::repeatedHourKeepsFirstTransition() {
  using HyprShelld::AppearanceSchedule;
  const QTimeZone zone("America/New_York");
  const auto first = localDateTime(QDate(2026, 11, 1), QTime(1, 30), zone);
  const auto repeated = first.addSecs(3600);
  QCOMPARE(first.time(), repeated.time());
  QVERIFY(first.offsetFromUtc() != repeated.offsetFromUtc());
  const auto before = AppearanceSchedule::evaluateTime(first.addMSecs(-1), 90, 360);
  QVERIFY(!before.isDark);
  QCOMPARE(before.nextTransition, first);
  for (const auto &now : {first, repeated.addSecs(-900), repeated}) {
    const auto result = AppearanceSchedule::evaluateTime(now, 90, 360);
    QVERIFY(result.isDark);
    QCOMPARE(result.nextTransition, localDateTime(now.date(), QTime(6, 0), zone));
  }
}

void AppearanceScheduleTest::timeScheduleReevaluatesAfterTravelAndClockSteps() {
  using HyprShelld::AppearanceSchedule;
  const auto instant = localDateTime(QDate(2026, 1, 2), QTime(13, 0),
                                     QTimeZone::utc());
  const auto newYork = instant.toTimeZone(QTimeZone("America/New_York"));
  const auto kathmandu = instant.toTimeZone(QTimeZone("Asia/Kathmandu"));
  const auto evaluate = [](const QDateTime &now) {
    return AppearanceSchedule::evaluateTime(now, 18U * 60, 6U * 60);
  };
  QVERIFY(!evaluate(newYork).isDark);
  const auto evening = evaluate(kathmandu);
  QVERIFY(evening.isDark);
  QCOMPARE(evening.nextTransition,
           localDateTime(QDate(2026, 1, 3), QTime(6, 0), kathmandu.timeZone()));
  const auto resumed = evaluate(kathmandu.addSecs(36 * 3600));
  QVERIFY(!resumed.isDark);
  QCOMPARE(resumed.nextTransition.date(), QDate(2026, 1, 4));
  QCOMPARE(resumed.nextTransition.time(), QTime(18, 0));
  QCOMPARE(evaluate(kathmandu).nextTransition, evening.nextTransition);
}

void AppearanceScheduleTest::solarScheduleKeepsTheSameInstantAcrossZones() {
  using HyprShelld::AppearanceSchedule;
  const auto now = localDateTime(QDate(2026, 3, 8), QTime(7, 0),
                                 QTimeZone("America/New_York"));
  const auto other = now.toTimeZone(QTimeZone("Pacific/Kiritimati"));
  QVERIFY(now.date() != other.date());
  const auto home = AppearanceSchedule::evaluateLocation(now, 40.7128, -74.0060);
  const auto away = AppearanceSchedule::evaluateLocation(other, 40.7128, -74.0060);
  QVERIFY(home.valid && away.valid);
  QCOMPARE(away.isDark, home.isDark);
  QCOMPARE(away.nextTransition.toUTC(), home.nextTransition.toUTC());
  QCOMPARE(away.nextTransition.timeZone(), other.timeZone());
  QCOMPARE(AppearanceSchedule::targetTemperature(home, 4000, 6500, true),
           AppearanceSchedule::targetTemperature(away, 4000, 6500, true));
}

void AppearanceScheduleTest::locationScheduleMatchesKnownSolarTimes() {
  const auto zone = QTimeZone("America/New_York");
  QVERIFY(zone.isValid());
  const auto noon = localDateTime(QDate(2024, 6, 21), QTime(12, 0), zone);
  const auto result =
      HyprShelld::AppearanceSchedule::evaluateLocation(noon, 40.7128, -74.0060);
  QVERIFY(result.valid);
  QVERIFY(!result.isDark);
  QCOMPARE(result.solarCondition,
           HyprShelld::AppearanceSchedule::SolarCondition::Normal);
  QCOMPARE(result.status, HyprShelld::AppearanceSchedule::Status::Ready);
  QVERIFY(result.sunrise.isValid());
  QVERIFY(result.sunset.isValid());
  QCOMPARE(result.sunrise.date(), QDate(2024, 6, 21));
  QCOMPARE(result.sunset.date(), QDate(2024, 6, 21));
  QVERIFY(std::abs(minuteOfDay(result.sunrise) - (5 * 60 + 25)) <= 15);
  QVERIFY(std::abs(minuteOfDay(result.sunset) - (20 * 60 + 30)) <= 15);
  QCOMPARE(result.nextTransition, result.sunset);
  QVERIFY(result.daylightBlend > 0.95);

  const auto atSunrise = HyprShelld::AppearanceSchedule::evaluateLocation(
      result.sunrise, 40.7128, -74.0060);
  const auto atSunset = HyprShelld::AppearanceSchedule::evaluateLocation(
      result.sunset, 40.7128, -74.0060);
  QVERIFY(atSunrise.valid);
  QVERIFY(!atSunrise.isDark);
  QVERIFY(atSunset.valid);
  QVERIFY(atSunset.isDark);
}

void AppearanceScheduleTest::locationScheduleAcceptsTheNullIslandCoordinates() {
  const auto result = HyprShelld::AppearanceSchedule::evaluateLocation(
      localDateTime(QDate(2026, 3, 20), QTime(12, 0), QTimeZone::utc()), 0.0,
      0.0);
  QVERIFY(result.valid);
  QCOMPARE(result.solarCondition,
           HyprShelld::AppearanceSchedule::SolarCondition::Normal);
  QVERIFY(result.sunrise.isValid());
  QVERIFY(result.sunset.isValid());
}

void AppearanceScheduleTest::
    locationScheduleFollowsSolarIntervalsAcrossMidnight_data() {
  QTest::addColumn<QDateTime>("now");
  QTest::addColumn<double>("longitude");
  QTest::addColumn<int>("solarDateOffset");
  QTest::newRow("previous-day-sunset-after-midnight")
      << localDateTime(QDate(2026, 6, 15), QTime(0, 15),
                       QTimeZone("Atlantic/Reykjavik"))
      << -24.5 << -1;
  QTest::newRow("next-day-sunrise-before-midnight")
      << localDateTime(QDate(2026, 6, 14), QTime(23, 45), QTimeZone::utc())
      << 24.5 << 1;
}

void AppearanceScheduleTest::
    locationScheduleFollowsSolarIntervalsAcrossMidnight() {
  QFETCH(QDateTime, now);
  QFETCH(double, longitude);
  QFETCH(int, solarDateOffset);
  const auto interval = HyprShelld::AppearanceSchedule::evaluateLocation(
      localDateTime(now.date().addDays(solarDateOffset), QTime(12, 0),
                    now.timeZone()),
      65.5, longitude);
  QVERIFY(interval.sunrise <= now);
  QVERIFY(now < interval.sunset);

  const auto result =
      HyprShelld::AppearanceSchedule::evaluateLocation(now, 65.5, longitude);
  QVERIFY(result.valid);
  QVERIFY(!result.isDark);
  QCOMPARE(result.nextTransition, interval.sunset);
  const auto atSunrise = HyprShelld::AppearanceSchedule::evaluateLocation(
      interval.sunrise, 65.5, longitude);
  const auto atSunset = HyprShelld::AppearanceSchedule::evaluateLocation(
      interval.sunset, 65.5, longitude);
  QVERIFY(!atSunrise.isDark);
  QVERIFY(atSunset.isDark);
}

void AppearanceScheduleTest::locationScheduleHandlesPolarDayAndNight() {
  const auto zone = QTimeZone("Europe/Oslo");
  QVERIFY(zone.isValid());
  const auto summer = HyprShelld::AppearanceSchedule::evaluateLocation(
      localDateTime(QDate(2024, 6, 21), QTime(12, 0), zone), 69.6492, 18.9553);
  QVERIFY(summer.valid);
  QVERIFY(!summer.isDark);
  QCOMPARE(summer.solarCondition,
           HyprShelld::AppearanceSchedule::SolarCondition::PolarDay);
  QCOMPARE(summer.status, HyprShelld::AppearanceSchedule::Status::NoTransition);
  QVERIFY(!summer.sunrise.isValid());
  QVERIFY(!summer.sunset.isValid());
  QCOMPARE(summer.nextRefresh.date(), QDate(2024, 6, 22));
  QVERIFY(summer.nextTransition.isValid());
  QVERIFY(summer.nextTransition > summer.nextRefresh);

  const auto winter = HyprShelld::AppearanceSchedule::evaluateLocation(
      localDateTime(QDate(2024, 12, 21), QTime(12, 0), zone), 69.6492, 18.9553);
  QVERIFY(winter.valid);
  QVERIFY(winter.isDark);
  QCOMPARE(winter.solarCondition,
           HyprShelld::AppearanceSchedule::SolarCondition::PolarNight);
  QCOMPARE(winter.status, HyprShelld::AppearanceSchedule::Status::NoTransition);
  QVERIFY(winter.nextTransition.isValid());
}

void AppearanceScheduleTest::locationScheduleRejectsInvalidCoordinates() {
  const auto now = QDateTime::currentDateTimeUtc();
  QVERIFY(
      !HyprShelld::AppearanceSchedule::evaluateLocation(now, 90.1, 0.0).valid);
  QVERIFY(!HyprShelld::AppearanceSchedule::evaluateLocation(now, 0.0, -180.1)
               .valid);
  QVERIFY(!HyprShelld::AppearanceSchedule::evaluateLocation(
               now, std::numeric_limits<double>::quiet_NaN(), 0.0)
               .valid);
}

void AppearanceScheduleTest::temperatureProjectionIsNeutralAndDeterministic() {
  HyprShelld::AppearanceSchedule::Evaluation evaluation;
  QCOMPARE(HyprShelld::AppearanceSchedule::targetTemperature(evaluation, 4000,
                                                             6500, true),
           6500U);

  evaluation.valid = true;
  evaluation.isDark = true;
  evaluation.daylightBlend = 0.5;
  QCOMPARE(HyprShelld::AppearanceSchedule::targetTemperature(evaluation, 4000,
                                                             6500, false),
           4000U);
  QCOMPARE(HyprShelld::AppearanceSchedule::targetTemperature(evaluation, 4000,
                                                             6500, true),
           5250U);
  QCOMPARE(HyprShelld::AppearanceSchedule::statusName(
               HyprShelld::AppearanceSchedule::Status::NoTransition),
           QStringLiteral("no-transition"));
}

QTEST_GUILESS_MAIN(AppearanceScheduleTest)

#include "appearance_schedule_test.moc"
