#include "searchd/application_ranker.h"
#include "searchd/application_record.h"

#include <QElapsedTimer>
#include <QTextStream>
#include <QtGlobal>

#include <algorithm>

using namespace HyprShelld::Searchd;

namespace {

constexpr int applicationCount = 10'000;
constexpr int warmupCount = 18;
constexpr int sampleCount = 120;
constexpr qint64 acceptedP95Microseconds = 15'000;

[[nodiscard]] QVector<ApplicationRecord> syntheticCatalog() {
  QVector<ApplicationRecord> applications;
  applications.reserve(applicationCount);
  for (int index = 0; index < applicationCount; ++index) {
    applications.emplaceBack(ApplicationRecordData{
        .desktopId =
            QStringLiteral("org.example.application-%1.desktop").arg(index),
        .name = QStringLiteral("Application Utility %1").arg(index),
        .genericName =
            QStringLiteral("Desktop Productivity Tool %1").arg(index),
        .comment = {},
        .keywords =
            {
                QStringLiteral("editor"),
                QStringLiteral("utility"),
                QStringLiteral("workflow"),
            },
        .iconName = {},
        .freedesktopCategories = {QStringLiteral("Utility")},
        .actions = {},
        .terminal = false,
        .dbusActivatable = false,
    });
  }
  return applications;
}

[[nodiscard]] qsizetype percentileIndex(const qsizetype size,
                                        const int numerator) {
  return std::max<qsizetype>(0, (size * numerator + 99) / 100 - 1);
}

} // namespace

int main() {
  const auto applications = syntheticCatalog();
  const QStringList queries{
      QStringLiteral("application"),  QStringLiteral("utility 99"),
      QStringLiteral("productivity"), QStringLiteral("workflow"),
      QStringLiteral("aput9999"),     QStringLiteral("absent-value"),
  };

  for (int index = 0; index < warmupCount; ++index) {
    static_cast<void>(ApplicationRanker::rank(
        applications, queries.at(index % queries.size()), {}, 64));
  }

  QVector<qint64> microseconds;
  microseconds.reserve(sampleCount);
  for (int index = 0; index < sampleCount; ++index) {
    QElapsedTimer timer;
    timer.start();
    static_cast<void>(ApplicationRanker::rank(
        applications, queries.at(index % queries.size()), {}, 64));
    microseconds.append(timer.nsecsElapsed() / 1'000);
  }
  std::sort(microseconds.begin(), microseconds.end());

  const auto median = microseconds.at(percentileIndex(microseconds.size(), 50));
  const auto p95 = microseconds.at(percentileIndex(microseconds.size(), 95));
  const auto p99 = microseconds.at(percentileIndex(microseconds.size(), 99));

  QTextStream output(stdout);
  output << "catalog_size=" << applications.size() << '\n';
  output << "warmups=" << warmupCount << '\n';
  output << "samples=" << microseconds.size() << '\n';
  output << "limit=64\n";
  output << "qt_version=" << QT_VERSION_STR << '\n';
  output << "build_mode=";
#ifdef NDEBUG
  output << "release\n";
#else
  output << "debug\n";
#endif
  output << "samples_us=";
  for (qsizetype index = 0; index < microseconds.size(); ++index) {
    if (index > 0)
      output << ',';
    output << microseconds.at(index);
  }
  output << '\n';
  output << "min_us=" << microseconds.first() << '\n';
  output << "median_us=" << median << '\n';
  output << "p95_us=" << p95 << '\n';
  output << "p99_us=" << p99 << '\n';
  output << "max_us=" << microseconds.last() << '\n';
  output << "accepted_p95_us=" << acceptedP95Microseconds << '\n';
  output << "result=" << (p95 <= acceptedP95Microseconds ? "PASS" : "FAIL")
         << '\n';
  output.flush();

  return p95 <= acceptedP95Microseconds ? 0 : 1;
}
