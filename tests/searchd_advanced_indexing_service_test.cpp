#include "searchd/launcher_core.h"
#include "searchd/search_service.h"
#include "searchd/search_uri_opener.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <exiv2/exiv2.hpp>

#include <sys/xattr.h>

#include <filesystem>
#include <memory>
#include <utility>

using namespace HyprShelld;
using namespace HyprShelld::Searchd;

namespace {

class EmptyCatalog final : public ApplicationCatalogSource {
public:
  EmptyCatalog() {
    auto snapshot = ApplicationCatalogSnapshot::create(1, {});
    Q_ASSERT(snapshot.has_value());
    snapshot_ = std::make_shared<ApplicationCatalogSnapshot>(
        std::move(snapshot.value()));
  }

  [[nodiscard]] std::shared_ptr<const ApplicationCatalogSnapshot>
  snapshot() const override {
    return snapshot_;
  }

private:
  std::shared_ptr<const ApplicationCatalogSnapshot> snapshot_;
};

class RejectingActivation final : public ApplicationActivationBackend {
public:
  [[nodiscard]] ApplicationActivationResult
  activate(const ApplicationActivationRequest &) override {
    return ApplicationActivationResult(
        ApplicationActivationStatus::LaunchRejected);
  }
};

class RecordingUriOpener final : public SearchUriOpener {
public:
  SearchUriOpenStatus open(const QUrl &uri) override {
    opened.append(uri);
    return SearchUriOpenStatus::Accepted;
  }

  SearchUriOpenStatus reveal(const QUrl &) override {
    return SearchUriOpenStatus::Rejected;
  }

  QVector<QUrl> opened;
};

[[nodiscard]] std::filesystem::path nativePath(const QString &path) {
  const auto encoded = QFile::encodeName(path);
  return std::filesystem::path(encoded.constData());
}

void createPhoto(const QString &path) {
  QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
  const auto encoded = QFile::encodeName(path);
  auto image =
      Exiv2::ImageFactory::create(Exiv2::ImageType::jpeg, encoded.constData());
  QVERIFY(image != nullptr);
  Exiv2::ExifData metadata;
  metadata["Exif.Image.ImageDescription"] = "servicecuratedmediamarker";
  metadata["Exif.GPSInfo.GPSLatitude"] = "40/1 30/1 0/1";
  metadata["Exif.GPSInfo.GPSLatitudeRef"] = "N";
  metadata["Exif.GPSInfo.GPSLongitude"] = "74/1 15/1 0/1";
  metadata["Exif.GPSInfo.GPSLongitudeRef"] = "W";
  image->setExifData(metadata);
  image->writeMetadata();
}

void createXattrFile(const QString &path) {
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(file.write(QByteArrayLiteral("ordinary body")), qint64{13});
  file.close();
  const auto encoded = QFile::encodeName(path);
  constexpr char value[] = "servicexattrmarker";
  QCOMPARE(::setxattr(encoded.constData(), "user.search.tags", value,
                      sizeof(value) - 1, 0),
           0);
}

struct FilesystemState final {
  QString status;
  qulonglong revision = 0;
  qulonglong generation = 0;
  qulonglong files = 0;
  qulonglong folders = 0;
  qulonglong contentFiles = 0;
  qulonglong metadataFiles = 0;
  qulonglong bytes = 0;
  qlonglong lastSuccess = -1;
  HyprShelld::Search1::FilesystemSkippedCounts skipped;
  HyprShelld::Search1::FilesystemRootHealthRows rootHealth;
  QString error;
};

[[nodiscard]] FilesystemState filesystemState(SearchService &service) {
  FilesystemState result;
  result.status = service.GetFilesystemIndexState(
      result.revision, result.generation, result.files, result.folders,
      result.contentFiles, result.metadataFiles, result.bytes,
      result.lastSuccess, result.skipped, result.rootHealth, result.error);
  return result;
}

[[nodiscard]] bool usable(const FilesystemState &state) {
  return (state.status == QStringLiteral("ready") ||
          state.status == QStringLiteral("changes-delayed") ||
          state.status == QStringLiteral("partial")) &&
         state.generation != 0;
}

void queryOne(SearchService &service, const QString &requestId,
              const qulonglong generation, const QString &query,
              const QString &matchField, const bool expectExcerpt,
              HyprShelld::Search1::FilesystemResultRow &result) {
  qulonglong returnedGeneration = 0;
  QString status;
  const auto rows =
      service.QueryFilesystem(requestId, generation, QStringLiteral("file"),
                              query, 8, returnedGeneration, status);
  QCOMPARE(returnedGeneration, generation);
  QVERIFY(status == QStringLiteral("complete") ||
          status == QStringLiteral("partial"));
  QCOMPARE(rows.size(), 1);
  QCOMPARE(rows.first().matchField, matchField);
  QCOMPARE(!rows.first().excerpt.isEmpty(), expectExcerpt);
  if (expectExcerpt)
    QVERIFY(rows.first().excerpt.contains(query, Qt::CaseInsensitive));
  QVERIFY(!rows.first().resultId.contains(rows.first().name));
  QVERIFY(!rows.first().resultId.contains(rows.first().displayLocation));
  result = rows.first();
}

[[nodiscard]] QStringList expectedSkippedCodes() {
  return {
      QStringLiteral("invalid-roots"),
      QStringLiteral("duplicate-roots"),
      QStringLiteral("unsupported-filesystem-roots"),
      QStringLiteral("hidden-entries"),
      QStringLiteral("symbolic-links"),
      QStringLiteral("rejected-symlink-targets"),
      QStringLiteral("mount-boundaries"),
      QStringLiteral("unsupported-filesystem-entries"),
      QStringLiteral("special-entries"),
      QStringLiteral("invalid-names"),
      QStringLiteral("invalid-attributes"),
      QStringLiteral("excluded-entries"),
      QStringLiteral("over-depth-limit"),
      QStringLiteral("over-path-limit"),
      QStringLiteral("access-failures"),
      QStringLiteral("loops"),
      QStringLiteral("duplicate-directory-targets"),
      QStringLiteral("entry-limit"),
      QStringLiteral("extraction-unsupported-types"),
      QStringLiteral("extraction-source-disabled"),
      QStringLiteral("extraction-size-limit-exceeded"),
      QStringLiteral("extraction-encrypted-documents"),
      QStringLiteral("extraction-changed-files"),
      QStringLiteral("extraction-resource-limits"),
      QStringLiteral("extraction-failures"),
      QStringLiteral("extraction-time-budget-exceeded"),
      QStringLiteral("media-unsupported-types"),
      QStringLiteral("media-size-limit-exceeded"),
      QStringLiteral("media-time-budget-exceeded"),
      QStringLiteral("media-resource-limits"),
      QStringLiteral("media-failures"),
      QStringLiteral("xattr-unsupported-filesystems"),
      QStringLiteral("xattr-access-failures"),
      QStringLiteral("xattr-invalid-text-values"),
      QStringLiteral("xattr-resource-limits"),
      QStringLiteral("xattr-time-budget-exceeded"),
      QStringLiteral("xattr-failures"),
  };
}

} // namespace

class SearchdAdvancedIndexingServiceTest final : public QObject {
  Q_OBJECT

private slots:
  void advancedPolicyQueriesAndActivatesOnlyOpaqueRows() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto root = temporary.filePath(QStringLiteral("root"));
    const auto photo = root + QStringLiteral("/photo.jpg");
    const auto tagged = root + QStringLiteral("/tagged.txt");
    createPhoto(photo);
    createXattrFile(tagged);

    EmptyCatalog catalog;
    RejectingActivation activation;
    LauncherCore core(catalog, activation);
    SearchService service(core, QDBusConnection::sessionBus());
    RecordingUriOpener opener;
    service.setUriOpener(&opener);
    QVERIFY(service.setFilesystemDatabasePath(nativePath(
        temporary.filePath(QStringLiteral("private/filesystem.sqlite3")))));

    SearchFilesystemConfig config{
        .enabled = true,
        .roots = {{.path = root, .excludedRelativePathPrefixes = {}}},
        .searchMediaMetadata = true,
        .searchEmbeddedGpsLocation = true,
        .searchUserExtendedAttributes = true,
        .showMatchedExcerpts = true,
    };
    QVERIFY(
        service.applySearchConfiguration(SearchExperienceConfig{}, config, 41));
    QTRY_VERIFY_WITH_TIMEOUT(usable(filesystemState(service)), 10000);
    const auto ready = filesystemState(service);
    QCOMPARE(ready.revision, 41ULL);
    QCOMPARE(ready.files, 2ULL);
    QCOMPARE(ready.contentFiles, 0ULL);
    QCOMPARE(ready.metadataFiles, 2ULL);
    QCOMPARE(ready.skipped.size(), 37);
    QStringList actualCodes;
    for (const auto &row : ready.skipped)
      actualCodes.append(row.code);
    QCOMPARE(actualCodes, expectedSkippedCodes());

    HyprShelld::Search1::FilesystemResultRow media;
    queryOne(service, QStringLiteral("advanced-media"), ready.generation,
             QStringLiteral("servicecuratedmediamarker"),
             QStringLiteral("media-metadata"), true, media);
    HyprShelld::Search1::FilesystemResultRow location;
    queryOne(service, QStringLiteral("advanced-location"), ready.generation,
             QStringLiteral("40.500000"), QStringLiteral("embedded-location"),
             true, location);
    HyprShelld::Search1::FilesystemResultRow xattr;
    queryOne(service, QStringLiteral("advanced-xattr"), ready.generation,
             QStringLiteral("servicexattrmarker"),
             QStringLiteral("user-extended-attribute"), true, xattr);

    const auto activate =
        [&](const QString &requestId,
            const HyprShelld::Search1::FilesystemResultRow &row) {
          QCOMPARE(service.ActivateFilesystemResult(requestId, row.resultId,
                                                    ready.generation,
                                                    QStringLiteral("open")),
                   QStringLiteral("accepted"));
        };
    activate(QStringLiteral("advanced-media"), media);
    activate(QStringLiteral("advanced-location"), location);
    activate(QStringLiteral("advanced-xattr"), xattr);
    QCOMPARE(opener.opened.size(), 3);
    QCOMPARE(opener.opened.at(0).toLocalFile(), photo);
    QCOMPARE(opener.opened.at(1).toLocalFile(), photo);
    QCOMPARE(opener.opened.at(2).toLocalFile(), tagged);

    config.showMatchedExcerpts = false;
    QVERIFY(
        service.applySearchConfiguration(SearchExperienceConfig{}, config, 42));
    QTRY_VERIFY_WITH_TIMEOUT(usable(filesystemState(service)), 10000);
    const auto withoutExcerpts = filesystemState(service);
    QCOMPARE(withoutExcerpts.revision, 42ULL);
    HyprShelld::Search1::FilesystemResultRow privateRow;
    queryOne(service, QStringLiteral("advanced-private"),
             withoutExcerpts.generation, QStringLiteral("servicexattrmarker"),
             QStringLiteral("user-extended-attribute"), false, privateRow);
    QVERIFY(!privateRow.name.contains(QStringLiteral("servicexattrmarker")));
    QVERIFY(!privateRow.displayLocation.contains(
        QStringLiteral("servicexattrmarker")));
    QVERIFY(!privateRow.relativeParent.contains(
        QStringLiteral("servicexattrmarker")));
  }
};

QTEST_GUILESS_MAIN(SearchdAdvancedIndexingServiceTest)

#include "searchd_advanced_indexing_service_test.moc"
