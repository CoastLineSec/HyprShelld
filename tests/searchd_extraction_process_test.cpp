#include "searchd/extraction_process.h"
#include "searchd/filesystem_name_index.h"
#include "searchd/launcher_core.h"
#include "searchd/search_service.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>

#include <fcntl.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <atomic>
#include <thread>

using namespace HyprShelld::Searchd;
using namespace std::chrono_literals;

namespace {
class TestCatalog final : public ApplicationCatalogSource {
public:
  TestCatalog() {
    ApplicationRecordData data;
    data.desktopId = QStringLiteral("org.example.Healthy.desktop");
    data.name = QStringLiteral("Healthy Application");
    auto created = ApplicationCatalogSnapshot::create(
        1, {ApplicationRecord(std::move(data))});
    snapshot_ =
        std::make_shared<ApplicationCatalogSnapshot>(std::move(*created));
  }
  std::shared_ptr<const ApplicationCatalogSnapshot> snapshot() const override {
    return snapshot_;
  }

private:
  std::shared_ptr<const ApplicationCatalogSnapshot> snapshot_;
};

class NoActivation final : public ApplicationActivationBackend {
public:
  ApplicationActivationResult
  activate(const ApplicationActivationRequest &) override {
    return ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
  }
};

QByteArray compressedPdf(int operations) {
  QByteArray content("BT /F1 12 Tf 10 10 Td\n");
  for (int i = 0; i < operations; ++i)
    content += "0 0 Td (abcdefghijklmnopqrstuvwxyz) Tj\n";
  content += "ET\n";
  const auto compressed = qCompress(content, 6).mid(4);
  const QVector<QByteArray> objects = {
      "<< /Type /Catalog /Pages 2 0 R >>",
      "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
      "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>",
      "<< /Filter /FlateDecode /Length " +
          QByteArray::number(compressed.size()) + " >>\nstream\n" + compressed +
          "\nendstream",
      "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"};
  QByteArray pdf("%PDF-1.4\n");
  QVector<qsizetype> offsets;
  for (qsizetype i = 0; i < objects.size(); ++i) {
    offsets.append(pdf.size());
    pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
  }
  const auto xref = pdf.size();
  pdf += "xref\n0 6\n0000000000 65535 f \n";
  for (const auto offset : offsets)
    pdf += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
  return pdf + "trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n" +
         QByteArray::number(xref) + "\n%%EOF\n";
}

DocumentExtractionResult
fault(char mode, std::stop_token cancellation = {},
      const ExtractionDeadline &deadline = ExtractionDeadline::unlimited()) {
  QTemporaryFile file;
  if (!file.open() || file.write(&mode, 1) != 1 || !file.flush())
    qFatal("Cannot create private extraction fixture");
  DocumentExtractionPolicy policy;
  policy.includeTextAndMarkupContents = true;
  return extractDocumentIsolated(file.handle(), u"fixture.txt", 1, policy,
                                 cancellation, deadline,
                                 QStringLiteral(HYPRSHELLD_TEST_FAULT_HELPER));
}

void verifyNoChildren() {
  int status = 0;
  QCOMPARE(::waitpid(-1, &status, WNOHANG), -1);
  QCOMPARE(errno, ECHILD);
}
} // namespace

class SearchdExtractionProcessTest final : public QObject {
  Q_OBJECT
private slots:
  void hardTimeoutAndCancellationRetireTheWorker() {
    QElapsedTimer timer;
    timer.start();
    const auto timedOut = fault('T', {}, ExtractionDeadline::after(100ms));
    QCOMPARE(timedOut.status, DocumentExtractionStatus::TimeBudgetExceeded);
    QVERIFY(timer.elapsed() < 1200);
    QVERIFY(timedOut.text.isEmpty());
    verifyNoChildren();

    std::stop_source stop;
    std::jthread cancel([&] {
      std::this_thread::sleep_for(100ms);
      stop.request_stop();
    });
    timer.restart();
    const auto cancelled = fault('T', stop.get_token());
    QCOMPARE(cancelled.status, DocumentExtractionStatus::Cancelled);
    QVERIFY(timer.elapsed() < 1200);
    verifyNoChildren();
  }

  void crashMemoryAndOutputFailuresStayTyped() {
    QCOMPARE(fault('C').error, DocumentExtractionError::HelperFailed);
    QCOMPARE(fault('M').error, DocumentExtractionError::ResourceLimitExceeded);
    QCOMPARE(fault('O').error, DocumentExtractionError::ResourceLimitExceeded);
    const auto constrained = fault('P');
    QCOMPARE(constrained.status, DocumentExtractionStatus::Complete);
    QCOMPARE(constrained.text, QStringLiteral("limits-enforced"));
    verifyNoChildren();
  }

  void applicationQueriesRemainUsableDuringAndAfterNativeFailures() {
    TestCatalog catalog;
    NoActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core,
                          QDBusConnection(QStringLiteral("extractor-no-bus")));
    QVERIFY(service.applyCatalogState(QStringLiteral("ready"), 1,
                                      QStringLiteral("none")));
    qulonglong generation = 0;
    QString error;
    QCOMPARE(service.GetApplicationCatalogState(generation, error),
             QStringLiteral("ready"));
    const auto query = [&] {
      qulonglong actual = 0;
      QElapsedTimer latency;
      latency.start();
      const auto rows = service.QueryApplications(
          QStringLiteral("healthy-query"), generation,
          QStringLiteral("Healthy"), QStringLiteral("all"), 10, actual);
      QCOMPARE(rows.size(), 1);
      QCOMPARE(actual, generation);
      QVERIFY(latency.elapsed() < 500);
    };
    std::atomic_bool started = false;
    DocumentExtractionResult blocked;
    QElapsedTimer elapsed;
    elapsed.start();
    std::jthread worker([&] {
      started = true;
      blocked = fault('T');
    });
    QTRY_VERIFY(started.load());
    QTest::qWait(100);
    query();
    worker.join();
    QCOMPARE(blocked.status, DocumentExtractionStatus::TimeBudgetExceeded);
    QVERIFY(elapsed.elapsed() >= 1900);
    QVERIFY(elapsed.elapsed() < 3500);
    query();
    QCOMPARE(fault('C').error, DocumentExtractionError::HelperFailed);
    query();
    QCOMPARE(fault('M').error, DocumentExtractionError::ResourceLimitExceeded);
    query();
    verifyNoChildren();
  }

  void rawWorkerDiagnosticsNeverEscape() {
    QTemporaryFile captured;
    QVERIFY(captured.open());
    const auto saved = ::dup(STDERR_FILENO);
    QVERIFY(saved >= 0);
    QVERIFY(::dup2(captured.handle(), STDERR_FILENO) >= 0);
    const auto malformed = fault('X');
    const auto restored = ::dup2(saved, STDERR_FILENO);
    ::close(saved);
    QVERIFY(restored >= 0);
    QCOMPARE(malformed.error, DocumentExtractionError::HelperFailed);
    QVERIFY(malformed.text.isEmpty());
    QVERIFY(captured.seek(0));
    QVERIFY(captured.readAll().isEmpty());
  }

  void authorizedDescriptorSurvivesUnlinkAndSharesDeadline() {
    QTemporaryFile file;
    QVERIFY(file.open());
    const QByteArray bytes("healthy-after-failure");
    QCOMPARE(file.write(bytes), bytes.size());
    QVERIFY(file.flush());
    QCOMPARE(::unlink(QFile::encodeName(file.fileName()).constData()), 0);
    DocumentExtractionPolicy policy;
    policy.includeTextAndMarkupContents = true;
    const auto result = extractDocumentIsolated(file.handle(), u"allowed.txt",
                                                bytes.size(), policy);
    QCOMPARE(result.status, DocumentExtractionStatus::Complete);
    QCOMPARE(result.text, QString::fromUtf8(bytes));
    auto deadline = ExtractionDeadline::after(30ms);
    QCOMPARE(fault('T', {}, deadline).status,
             DocumentExtractionStatus::TimeBudgetExceeded);
    QElapsedTimer timer;
    timer.start();
    MediaMetadataExtractionPolicy media;
    media.includeDescriptiveMetadata = true;
    QCOMPARE(extractMediaMetadataIsolated(file.handle(), u"a.jpg", bytes.size(),
                                          media, {}, deadline)
                 .status,
             MediaMetadataExtractionStatus::TimeBudgetExceeded);
    QCOMPARE(
        extractUserExtendedAttributesIsolated(file.handle(), true, {}, deadline)
            .status,
        UserExtendedAttributeExtractionStatus::TimeBudgetExceeded);
    QVERIFY(timer.elapsed() < 100);
    verifyNoChildren();
  }

  void compressedPdfCannotKillIndexingOrLaterQueries() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QVERIFY(QDir(temporary.path()).mkdir(QStringLiteral("root")));
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto bomb = compressedPdf(400000);
    QVERIFY(bomb.size() < 100000);
    QFile bad(root + QStringLiteral("/a.pdf"));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    QCOMPARE(bad.write(bomb), bomb.size());
    bad.close();
    QFile good(root + QStringLiteral("/b.txt"));
    QVERIFY(good.open(QIODevice::WriteOnly));
    QCOMPARE(good.write("healthyuniquetext"), 17);
    good.close();
    FilesystemIndexPolicy policy;
    policy.enabled = true;
    policy.roots.push_back({.path = QFile::encodeName(root).toStdString()});
    policy.extraction.includeDocumentContents = true;
    policy.extraction.includeTextAndMarkupContents = true;
    const auto database =
        QFile::encodeName(temporary.filePath(QStringLiteral("index.sqlite3")))
            .toStdString();
    QElapsedTimer timer;
    timer.start();
    const auto built = FilesystemNameIndex::rebuild(database, policy);
    QVERIFY(timer.elapsed() < 4500);
    QCOMPARE(built.status, FilesystemIndexBuildStatus::CompleteWithSkips);
    QVERIFY(built.promoted);
    QVERIFY(built.skipped.extractionTimeBudgetExceeded +
                built.skipped.extractionResourceLimits +
                built.skipped.extractionFailures >
            0);
    const auto found =
        FilesystemNameIndex::query(database, policy, FilesystemEntryKind::File,
                                   QStringLiteral("healthyuniquetext"), 10);
    QCOMPARE(found.entries.size(), 1);
    verifyNoChildren();
  }

  void unsupportedMediaNeverStartsAHelper() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QVERIFY(QDir(temporary.path()).mkdir(QStringLiteral("root")));
    const auto root = temporary.filePath(QStringLiteral("root"));
    QFile ordinary(root + QStringLiteral("/ordinary.txt"));
    QVERIFY(ordinary.open(QIODevice::WriteOnly));
    QCOMPARE(ordinary.write("ordinary"), 8);
    ordinary.close();
    FilesystemIndexPolicy policy;
    policy.enabled = true;
    policy.roots.push_back({.path = QFile::encodeName(root).toStdString()});
    policy.mediaMetadata.includeDescriptiveMetadata = true;
    const auto database =
        QFile::encodeName(temporary.filePath(QStringLiteral("index.sqlite3")))
            .toStdString();
    setExtractionHelperExecutable(
        temporary.filePath(QStringLiteral("missing-helper")));
    const auto unsupported = FilesystemNameIndex::rebuild(database, policy);
    setExtractionHelperExecutable(
        QStringLiteral(HYPRSHELLD_TEST_EXTRACT_EXECUTABLE));
    QCOMPARE(unsupported.status, FilesystemIndexBuildStatus::Complete);
    QCOMPARE(unsupported.skipped.mediaUnsupportedTypes, 1ULL);
    QCOMPARE(unsupported.skipped.mediaFailures, 0ULL);
    QCOMPARE(unsupported.indexedFiles, 1ULL);
    QFile supported(root + QStringLiteral("/supported.JPG"));
    QVERIFY(supported.open(QIODevice::WriteOnly));
    QCOMPARE(supported.write("ordinary"), 8);
    supported.close();
    setExtractionHelperExecutable(
        temporary.filePath(QStringLiteral("missing-helper")));
    const auto eligible = FilesystemNameIndex::rebuild(database, policy);
    setExtractionHelperExecutable(
        QStringLiteral(HYPRSHELLD_TEST_EXTRACT_EXECUTABLE));
    QCOMPARE(eligible.status, FilesystemIndexBuildStatus::CompleteWithSkips);
    QCOMPARE(eligible.skipped.mediaUnsupportedTypes, 1ULL);
    QCOMPARE(eligible.skipped.mediaFailures, 1ULL);
    verifyNoChildren();
  }
};

QTEST_GUILESS_MAIN(SearchdExtractionProcessTest)
#include "searchd_extraction_process_test.moc"
