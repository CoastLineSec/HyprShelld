#include "searchd/filesystem_name_index.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>
#include <QtGlobal>

#include <algorithm>
#include <filesystem>

using namespace HyprShelld::Searchd;

namespace {

constexpr int fileCount = 25'000;
constexpr int warmupCount = 18;
constexpr int sampleCount = 120;
constexpr qint64 acceptedP95Microseconds = 50'000;

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto bytes = QFile::encodeName(path);
  return std::filesystem::path(bytes.constData());
}

[[nodiscard]] qsizetype percentileIndex(const qsizetype size,
                                        const int numerator) {
  return std::max<qsizetype>(0, (size * numerator + 99) / 100 - 1);
}

[[nodiscard]] bool createCorpus(const QDir &root) {
  for (int index = 0; index < fileCount; ++index) {
    QFile file(root.filePath(
        QStringLiteral("project-report-%1.txt").arg(index, 5, 10, QChar('0'))));
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
      return false;
  }
  return root.mkpath(QStringLiteral("archive/annual-reports")) &&
         root.mkpath(QStringLiteral("projects/source-trees"));
}

} // namespace

int main() {
  QTextStream output(stdout);
  QTemporaryDir temporary;
  if (!temporary.isValid()) {
    output << "setup=temporary-directory-failed\nresult=FAIL\n";
    return 1;
  }
  QDir outer(temporary.path());
  if (!outer.mkdir(QStringLiteral("corpus"))) {
    output << "setup=corpus-directory-failed\nresult=FAIL\n";
    return 1;
  }
  const QDir root(outer.filePath(QStringLiteral("corpus")));
  if (!createCorpus(root)) {
    output << "setup=corpus-failed\nresult=FAIL\n";
    return 1;
  }

  const FilesystemIndexPolicy policy{
      .enabled = true,
      .roots = {{.path = nativePath(root.path())}},
  };
  const auto database = nativePath(outer.filePath(QStringLiteral("index.db")));
  const auto build = FilesystemNameIndex::rebuild(database, policy);
  if (build.status != FilesystemIndexBuildStatus::Complete ||
      build.generation == 0 || build.indexedFiles != fileCount) {
    output << "setup=index-build-failed\n"
           << "build_status=" << static_cast<int>(build.status) << '\n'
           << "indexed_files=" << build.indexedFiles << '\n'
           << "result=FAIL\n";
    return 1;
  }

  const QStringList queries{
      QStringLiteral("project-report-24999"), QStringLiteral("report 03125"),
      QStringLiteral("prjrpt11742"),          QStringLiteral("annual reports"),
      QStringLiteral("absent-value"),         QString{},
  };
  const auto runQuery = [&](const int index) {
    const auto queryIndex = index % queries.size();
    const auto kind = queryIndex == 3 ? FilesystemEntryKind::Folder
                                      : FilesystemEntryKind::File;
    return FilesystemNameIndex::query(database, policy, kind,
                                      queries.at(queryIndex), 64);
  };

  for (int index = 0; index < warmupCount; ++index) {
    const auto report = runQuery(index);
    if (report.status != FilesystemIndexQueryStatus::Ready) {
      output << "warmup_status=" << static_cast<int>(report.status)
             << "\nresult=FAIL\n";
      return 1;
    }
  }

  QVector<qint64> microseconds;
  microseconds.reserve(sampleCount);
  for (int index = 0; index < sampleCount; ++index) {
    QElapsedTimer timer;
    timer.start();
    const auto report = runQuery(index);
    const auto elapsed = timer.nsecsElapsed() / 1'000;
    if (report.status != FilesystemIndexQueryStatus::Ready) {
      output << "sample_status=" << static_cast<int>(report.status)
             << "\nresult=FAIL\n";
      return 1;
    }
    microseconds.append(elapsed);
  }
  std::sort(microseconds.begin(), microseconds.end());

  const auto median = microseconds.at(percentileIndex(microseconds.size(), 50));
  const auto p95 = microseconds.at(percentileIndex(microseconds.size(), 95));
  const auto p99 = microseconds.at(percentileIndex(microseconds.size(), 99));
  output << "indexed_files=" << build.indexedFiles << '\n';
  output << "indexed_folders=" << build.indexedFolders << '\n';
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
