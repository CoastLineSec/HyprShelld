#include "searchd/media_metadata_extractor.h"
#include "searchd/extraction_process.h"
#include <QCoreApplication>

#include <QByteArray>
#include <QFile>
#include <QTemporaryDir>

#include <exiv2/exiv2.hpp>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

using namespace HyprShelld::Searchd;
using namespace Qt::StringLiterals;

namespace {

#define REQUIRE(condition)                                                     \
  do {                                                                         \
    if (!(condition))                                                          \
      throw std::runtime_error(#condition);                                    \
  } while (false)

class UniqueFd final {
public:
  explicit UniqueFd(const int descriptor = -1) : descriptor_(descriptor) {}
  ~UniqueFd() {
    if (descriptor_ >= 0)
      ::close(descriptor_);
  }
  UniqueFd(const UniqueFd &) = delete;
  UniqueFd &operator=(const UniqueFd &) = delete;
  [[nodiscard]] int get() const { return descriptor_; }

private:
  int descriptor_;
};

[[nodiscard]] UniqueFd anonymousFile(const QByteArray &bytes) {
  std::array<char, 64> path{};
  constexpr char pattern[] = "/tmp/hyprshelld-media-test-XXXXXX";
  std::copy_n(pattern, sizeof(pattern), path.begin());
  const auto descriptor = ::mkstemp(path.data());
  REQUIRE(descriptor >= 0);
  REQUIRE(::unlink(path.data()) == 0);
  REQUIRE(::write(descriptor, bytes.constData(), bytes.size()) == bytes.size());
  REQUIRE(::fsync(descriptor) == 0);
  return UniqueFd(descriptor);
}

[[nodiscard]] MediaMetadataExtractionResult
extract(const QByteArray &bytes, const QString &basename,
        const MediaMetadataExtractionPolicy &policy,
        const std::stop_token cancellation = {},
        const ExtractionDeadline &deadline = ExtractionDeadline::unlimited()) {
  const auto descriptor = anonymousFile(bytes);
  return extractMediaMetadataIsolated(
      descriptor.get(), basename, static_cast<quint64>(bytes.size()), policy,
      cancellation, deadline);
}

void appendBigEndian32(QByteArray &bytes, const quint32 value) {
  bytes.append(static_cast<char>((value >> 24) & 0xff));
  bytes.append(static_cast<char>((value >> 16) & 0xff));
  bytes.append(static_cast<char>((value >> 8) & 0xff));
  bytes.append(static_cast<char>(value & 0xff));
}

[[nodiscard]] QByteArray atom(const QByteArray &name,
                              const QByteArray &payload) {
  REQUIRE(name.size() == 4);
  QByteArray result;
  appendBigEndian32(result, static_cast<quint32>(payload.size() + 8));
  result.append(name);
  result.append(payload);
  return result;
}

[[nodiscard]] QByteArray makeTaggedMp3() {
  const QByteArray title("Music metadata needle");
  QByteArray frame("TIT2", 4);
  appendBigEndian32(frame, static_cast<quint32>(title.size() + 1));
  frame.append("\0\0", 2);
  frame.append(char{3});
  frame.append(title);
  const auto tagSize = frame.size();
  QByteArray result("ID3\x03\0\0", 6);
  result.append(static_cast<char>((tagSize >> 21) & 0x7f));
  result.append(static_cast<char>((tagSize >> 14) & 0x7f));
  result.append(static_cast<char>((tagSize >> 7) & 0x7f));
  result.append(static_cast<char>(tagSize & 0x7f));
  result.append(frame);
  QByteArray mpegFrame(417, '\0');
  mpegFrame[0] = static_cast<char>(0xff);
  mpegFrame[1] = static_cast<char>(0xfb);
  mpegFrame[2] = static_cast<char>(0x90);
  mpegFrame[3] = static_cast<char>(0x64);
  result.append(mpegFrame);
  return result;
}

[[nodiscard]] QByteArray makeTaggedMp4() {
  QByteArray ftypPayload("isom", 4);
  ftypPayload.append("\0\0\2\0", 4);
  ftypPayload.append("isommp42", 8);
  const auto ftyp = atom(QByteArrayLiteral("ftyp"), ftypPayload);

  QByteArray dataPayload("\0\0\0\1\0\0\0\0", 8);
  dataPayload.append("Video metadata needle");
  const auto data = atom(QByteArrayLiteral("data"), dataPayload);
  const auto title = atom(QByteArray("\xa9nam", 4), data);
  const auto ilst = atom(QByteArrayLiteral("ilst"), title);
  QByteArray metaPayload("\0\0\0\0", 4);
  metaPayload.append(ilst);
  const auto meta = atom(QByteArrayLiteral("meta"), metaPayload);
  const auto udta = atom(QByteArrayLiteral("udta"), meta);
  return ftyp + atom(QByteArrayLiteral("moov"), udta);
}

[[nodiscard]] QByteArray makePhoto() {
  QTemporaryDir temporary;
  REQUIRE(temporary.isValid());
  const auto path = temporary.filePath(QStringLiteral("fixture.jpg"));
  const auto encoded = QFile::encodeName(path);
  auto image =
      Exiv2::ImageFactory::create(Exiv2::ImageType::jpeg, encoded.constData());
  REQUIRE(image != nullptr);
  Exiv2::ExifData metadata;
  metadata["Exif.Image.ImageDescription"] = "Photo metadata needle";
  metadata["Exif.Image.Artist"] = "Camera Author";
  metadata["Exif.GPSInfo.GPSLatitude"] = "40/1 30/1 0/1";
  metadata["Exif.GPSInfo.GPSLatitudeRef"] = "N";
  metadata["Exif.GPSInfo.GPSLongitude"] = "74/1 15/1 0/1";
  metadata["Exif.GPSInfo.GPSLongitudeRef"] = "W";
  image->setExifData(metadata);
  image->writeMetadata();
  QFile file(path);
  REQUIRE(file.open(QIODevice::ReadOnly));
  return file.readAll();
}

void exactVersionedAllowlists() {
  REQUIRE(mediaMetadataTypeAllowlistVersion == 1);
  REQUIRE(mediaMetadataFieldAllowlistVersion == 1);
  const QVector<MediaMetadataTypeDescriptor> expectedTypes{
      {u".jpg"_s, u"image/jpeg"_s, MediaMetadataFamily::Photo},
      {u".jpeg"_s, u"image/jpeg"_s, MediaMetadataFamily::Photo},
      {u".tif"_s, u"image/tiff"_s, MediaMetadataFamily::Photo},
      {u".tiff"_s, u"image/tiff"_s, MediaMetadataFamily::Photo},
      {u".png"_s, u"image/png"_s, MediaMetadataFamily::Photo},
      {u".webp"_s, u"image/webp"_s, MediaMetadataFamily::Photo},
      {u".mp3"_s, u"audio/mpeg"_s, MediaMetadataFamily::Music},
      {u".flac"_s, u"audio/flac"_s, MediaMetadataFamily::Music},
      {u".ogg"_s, u"audio/ogg"_s, MediaMetadataFamily::Music},
      {u".oga"_s, u"audio/ogg"_s, MediaMetadataFamily::Music},
      {u".opus"_s, u"audio/opus"_s, MediaMetadataFamily::Music},
      {u".m4a"_s, u"audio/mp4"_s, MediaMetadataFamily::Music},
      {u".wav"_s, u"audio/wav"_s, MediaMetadataFamily::Music},
      {u".mp4"_s, u"video/mp4"_s, MediaMetadataFamily::Video},
      {u".m4v"_s, u"video/mp4"_s, MediaMetadataFamily::Video},
      {u".mov"_s, u"video/quicktime"_s, MediaMetadataFamily::Video},
      {u".mkv"_s, u"video/x-matroska"_s, MediaMetadataFamily::Video},
      {u".webm"_s, u"video/webm"_s, MediaMetadataFamily::Video},
  };
  REQUIRE(mediaMetadataTypesV1() == expectedTypes);
  REQUIRE(mediaMetadataFieldsV1().size() == 22);
  REQUIRE(mediaMetadataFieldsV1().first().id == u"title"_s);
  REQUIRE(mediaMetadataFieldsV1().last().id == u"gps-altitude"_s);
  REQUIRE(!mediaMetadataBackendIdentity().isEmpty());
}

void defaultsDependenciesAndBounds() {
  const auto photo = makePhoto();
  auto result = extract(photo, u"photo.jpg"_s, {});
  REQUIRE(result.status == MediaMetadataExtractionStatus::Disabled);

  MediaMetadataExtractionPolicy invalid;
  invalid.includeEmbeddedLocation = true;
  result = extract(photo, u"photo.jpg"_s, invalid);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Failed);
  REQUIRE(result.error == MediaMetadataExtractionError::InvalidPolicy);

  MediaMetadataExtractionPolicy policy;
  policy.includeDescriptiveMetadata = true;
  result = extract(QByteArrayLiteral("unknown"), u"unknown.bin"_s, policy);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Skipped);
  REQUIRE(result.skipped == MediaMetadataExtractionSkipped::UnsupportedType);

  policy.maximumInputSize = DocumentInputSizeLimit::MiB1;
  result = extract(QByteArray(1'024 * 1'024 + 1, 'x'), u"large.jpg"_s, policy);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Skipped);
  REQUIRE(result.skipped == MediaMetadataExtractionSkipped::SizeLimitExceeded);

  const auto expired = ExtractionDeadline(ExtractionDeadline::Clock::now());
  result = extract(photo, u"photo.jpg"_s, policy, {}, expired);
  REQUIRE(result.status == MediaMetadataExtractionStatus::TimeBudgetExceeded);
  REQUIRE(result.descriptiveText.isEmpty());

  std::stop_source stop;
  stop.request_stop();
  result = extract(photo, u"photo.jpg"_s, policy, stop.get_token());
  REQUIRE(result.status == MediaMetadataExtractionStatus::Cancelled);
}

void extractsPhotoMusicAndVideoMetadata() {
  MediaMetadataExtractionPolicy policy;
  policy.includeDescriptiveMetadata = true;
  policy.includeEmbeddedLocation = true;
  auto result = extract(makePhoto(), u"renamed.JPG"_s, policy);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Complete);
  REQUIRE(result.family == MediaMetadataFamily::Photo);
  REQUIRE(result.descriptiveText.contains(u"Photo metadata needle"_s));
  REQUIRE(result.descriptiveText.contains(u"Camera Author"_s));
  REQUIRE(result.locationText.contains(u"40.500000"_s));
  REQUIRE(result.locationText.contains(u"-74.250000"_s));

  result = extract(makeTaggedMp3(), u"audio.mp3"_s, policy);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Complete);
  REQUIRE(result.family == MediaMetadataFamily::Music);
  REQUIRE(result.descriptiveText.contains(u"Music metadata needle"_s));

  result = extract(makeTaggedMp4(), u"movie.mp4"_s, policy);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Complete);
  REQUIRE(result.family == MediaMetadataFamily::Video);
  REQUIRE(result.descriptiveText.contains(u"Video metadata needle"_s));
}

void rejectsMismatchedOrMalformedTypes() {
  MediaMetadataExtractionPolicy policy;
  policy.includeDescriptiveMetadata = true;
  auto result = extract(makeTaggedMp3(), u"audio.jpg"_s, policy);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Failed);
  REQUIRE(result.descriptiveText.isEmpty());
  result = extract(QByteArrayLiteral("not metadata"), u"audio.mp3"_s, policy);
  REQUIRE(result.status == MediaMetadataExtractionStatus::Failed);
  REQUIRE(result.descriptiveText.isEmpty());
}

} // namespace

int main(int argc, char **argv) {
  QCoreApplication application(argc, argv);
  const std::vector<std::pair<const char *, std::function<void()>>> tests{
      {"exact-versioned-allowlists", exactVersionedAllowlists},
      {"defaults-dependencies-and-bounds", defaultsDependenciesAndBounds},
      {"extracts-photo-music-video-metadata",
       extractsPhotoMusicAndVideoMetadata},
      {"rejects-mismatched-malformed-types", rejectsMismatchedOrMalformedTypes},
  };
  for (const auto &[name, test] : tests) {
    try {
      test();
      std::cout << "PASS " << name << '\n';
    } catch (const std::exception &error) {
      std::cerr << "FAIL " << name << ": " << error.what() << '\n';
      return 1;
    }
  }
  return 0;
}
