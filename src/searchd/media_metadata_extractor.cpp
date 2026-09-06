#include "media_metadata_extractor.h"

#include <QByteArray>
#include <QChar>
#include <QStringDecoder>

#include <exiv2/exiv2.hpp>
#include <taglib/flacfile.h>
#include <taglib/matroskafile.h>
#include <taglib/mp4file.h>
#include <taglib/mpegfile.h>
#include <taglib/opusfile.h>
#include <taglib/taglib.h>
#include <taglib/tbytevectorstream.h>
#include <taglib/tpropertymap.h>
#include <taglib/vorbisfile.h>
#include <taglib/wavfile.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Searchd {
namespace {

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
  [[nodiscard]] explicit operator bool() const { return descriptor_ >= 0; }

private:
  int descriptor_;
};

const QVector<MediaMetadataTypeDescriptor> &makeTypes() {
  static const QVector<MediaMetadataTypeDescriptor> types{
      {QStringLiteral(".jpg"), QStringLiteral("image/jpeg"),
       MediaMetadataFamily::Photo},
      {QStringLiteral(".jpeg"), QStringLiteral("image/jpeg"),
       MediaMetadataFamily::Photo},
      {QStringLiteral(".tif"), QStringLiteral("image/tiff"),
       MediaMetadataFamily::Photo},
      {QStringLiteral(".tiff"), QStringLiteral("image/tiff"),
       MediaMetadataFamily::Photo},
      {QStringLiteral(".png"), QStringLiteral("image/png"),
       MediaMetadataFamily::Photo},
      {QStringLiteral(".webp"), QStringLiteral("image/webp"),
       MediaMetadataFamily::Photo},
      {QStringLiteral(".mp3"), QStringLiteral("audio/mpeg"),
       MediaMetadataFamily::Music},
      {QStringLiteral(".flac"), QStringLiteral("audio/flac"),
       MediaMetadataFamily::Music},
      {QStringLiteral(".ogg"), QStringLiteral("audio/ogg"),
       MediaMetadataFamily::Music},
      {QStringLiteral(".oga"), QStringLiteral("audio/ogg"),
       MediaMetadataFamily::Music},
      {QStringLiteral(".opus"), QStringLiteral("audio/opus"),
       MediaMetadataFamily::Music},
      {QStringLiteral(".m4a"), QStringLiteral("audio/mp4"),
       MediaMetadataFamily::Music},
      {QStringLiteral(".wav"), QStringLiteral("audio/wav"),
       MediaMetadataFamily::Music},
      {QStringLiteral(".mp4"), QStringLiteral("video/mp4"),
       MediaMetadataFamily::Video},
      {QStringLiteral(".m4v"), QStringLiteral("video/mp4"),
       MediaMetadataFamily::Video},
      {QStringLiteral(".mov"), QStringLiteral("video/quicktime"),
       MediaMetadataFamily::Video},
      {QStringLiteral(".mkv"), QStringLiteral("video/x-matroska"),
       MediaMetadataFamily::Video},
      {QStringLiteral(".webm"), QStringLiteral("video/webm"),
       MediaMetadataFamily::Video},
  };
  return types;
}

const QVector<MediaMetadataFieldDescriptor> &makeFields() {
  static const QVector<MediaMetadataFieldDescriptor> fields{
      {QStringLiteral("title"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("subtitle"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("description"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("comment"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("creator"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("album-artist"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("album"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("composer"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("genre"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("date"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("copyright"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("keywords"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("camera-make"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("camera-model"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("lens"), MediaMetadataFieldGroup::Descriptive},
      {QStringLiteral("location-name"), MediaMetadataFieldGroup::Location},
      {QStringLiteral("city"), MediaMetadataFieldGroup::Location},
      {QStringLiteral("state"), MediaMetadataFieldGroup::Location},
      {QStringLiteral("country"), MediaMetadataFieldGroup::Location},
      {QStringLiteral("gps-latitude"), MediaMetadataFieldGroup::Location},
      {QStringLiteral("gps-longitude"), MediaMetadataFieldGroup::Location},
      {QStringLiteral("gps-altitude"), MediaMetadataFieldGroup::Location},
  };
  return fields;
}

[[nodiscard]] bool validBasename(const QStringView basename) {
  if (basename.isEmpty() || basename == u"." || basename == u".." ||
      basename.contains(u'/') || basename.contains(QChar::Null) ||
      basename.toUtf8().size() > maximumDocumentBasenameUtf8Bytes) {
    return false;
  }
  for (qsizetype index = 0; index < basename.size(); ++index) {
    const auto value = basename.at(index);
    if (value.isHighSurrogate()) {
      if (++index >= basename.size() || !basename.at(index).isLowSurrogate())
        return false;
    } else if (value.isLowSurrogate()) {
      return false;
    }
  }
  return true;
}

[[nodiscard]] const MediaMetadataTypeDescriptor *
descriptorForBasename(const QStringView basename) {
  const auto &types = makeTypes();
  const auto found =
      std::find_if(types.cbegin(), types.cend(), [&](const auto &descriptor) {
        return basename.endsWith(descriptor.extension, Qt::CaseInsensitive);
      });
  return found == types.cend() ? nullptr : std::addressof(*found);
}

[[nodiscard]] bool timesEqual(const timespec &left, const timespec &right) {
  return left.tv_sec == right.tv_sec && left.tv_nsec == right.tv_nsec;
}

[[nodiscard]] bool sameFileSnapshot(const struct stat &left,
                                    const struct stat &right) {
  return left.st_dev == right.st_dev && left.st_ino == right.st_ino &&
         left.st_mode == right.st_mode && left.st_size == right.st_size &&
         timesEqual(left.st_mtim, right.st_mtim) &&
         timesEqual(left.st_ctim, right.st_ctim);
}

struct ExtractionControl final {
  std::stop_token cancellation;
  const ExtractionDeadline &deadline;

  [[nodiscard]] bool interrupted(MediaMetadataExtractionError &error) const {
    if (cancellation.stop_requested()) {
      error = MediaMetadataExtractionError::Cancelled;
      return true;
    }
    if (deadline.expired()) {
      error = MediaMetadataExtractionError::TimeBudgetExceeded;
      return true;
    }
    return false;
  }
};

[[nodiscard]] bool readDescriptorBytes(const int descriptor,
                                       const quint64 expectedSize,
                                       const ExtractionControl &control,
                                       QByteArray &bytes,
                                       MediaMetadataExtractionError &error) {
  if (expectedSize >
      static_cast<quint64>(std::numeric_limits<qsizetype>::max())) {
    error = MediaMetadataExtractionError::ResourceLimitExceeded;
    return false;
  }
  bytes.resize(static_cast<qsizetype>(expectedSize));
  quint64 offset = 0;
  while (offset < expectedSize) {
    if (control.interrupted(error))
      return false;
    const auto amount = static_cast<std::size_t>(
        std::min<quint64>(expectedSize - offset, 64ULL * 1'024ULL));
    const auto count = ::pread(descriptor, bytes.data() + offset, amount,
                               static_cast<off_t>(offset));
    if (count < 0 && errno == EINTR)
      continue;
    if (count <= 0) {
      error = MediaMetadataExtractionError::ReadFailed;
      return false;
    }
    offset += static_cast<quint64>(count);
  }
  return true;
}

[[nodiscard]] std::optional<QString> strictUtf8(const std::string &value) {
  QStringDecoder decoder(QStringDecoder::Utf8,
                         QStringConverter::Flag::Stateless);
  const QString decoded =
      decoder.decode(QByteArrayView(value.data(), value.size()));
  if (decoder.hasError() || decoded.contains(QChar::Null))
    return std::nullopt;
  return decoded;
}

[[nodiscard]] QString sanitizeValue(QString value, bool &truncated) {
  QString safe;
  safe.reserve(std::min(value.size(), maximumMediaMetadataValueCodeUnits));
  for (qsizetype index = 0; index < value.size(); ++index) {
    const auto character = value.at(index);
    if (character.isHighSurrogate()) {
      if (index + 1 >= value.size() || !value.at(index + 1).isLowSurrogate())
        continue;
      if (safe.size() + 2 > maximumMediaMetadataValueCodeUnits) {
        truncated = true;
        break;
      }
      safe.append(character);
      safe.append(value.at(++index));
      continue;
    }
    if (character.isLowSurrogate())
      continue;
    if (QChar::category(character.unicode()) == QChar::Other_Control)
      safe.append(u' ');
    else
      safe.append(character);
    if (safe.size() == maximumMediaMetadataValueCodeUnits) {
      truncated = index + 1 < value.size();
      break;
    }
  }
  return safe.simplified();
}

void appendField(QString &destination, const QStringView id, QString value,
                 bool &truncated) {
  value = sanitizeValue(std::move(value), truncated);
  if (value.isEmpty())
    return;
  const auto line = id.toString() + QStringLiteral(": ") + value + u'\n';
  const auto remaining = maximumMediaMetadataTextCodeUnits - destination.size();
  if (remaining <= 0) {
    truncated = true;
    return;
  }
  destination.append(line.left(remaining));
  if (line.size() > remaining)
    truncated = true;
}

template <typename Data, typename Key>
[[nodiscard]] std::optional<QString>
firstExivValue(const Data &data,
               const std::initializer_list<const char *> keys) {
  for (const auto *keyName : keys) {
    try {
      const auto found = data.findKey(Key(keyName));
      if (found == data.end())
        continue;
      if (const auto decoded = strictUtf8(found->toString()); decoded)
        return decoded;
    } catch (const Exiv2::Error &) {
      continue;
    }
  }
  return std::nullopt;
}

[[nodiscard]] std::optional<QString>
firstPhotoValue(const Exiv2::Image &image,
                const std::initializer_list<const char *> exifKeys,
                const std::initializer_list<const char *> iptcKeys,
                const std::initializer_list<const char *> xmpKeys) {
  if (const auto value = firstExivValue<Exiv2::ExifData, Exiv2::ExifKey>(
          image.exifData(), exifKeys))
    return value;
  if (const auto value = firstExivValue<Exiv2::IptcData, Exiv2::IptcKey>(
          image.iptcData(), iptcKeys))
    return value;
  return firstExivValue<Exiv2::XmpData, Exiv2::XmpKey>(image.xmpData(),
                                                       xmpKeys);
}

[[nodiscard]] bool expectedPhotoType(const QStringView extension,
                                     const Exiv2::ImageType type) {
  if (extension == u".jpg" || extension == u".jpeg")
    return type == Exiv2::ImageType::jpeg;
  if (extension == u".tif" || extension == u".tiff")
    return type == Exiv2::ImageType::tiff || type == Exiv2::ImageType::bigtiff;
  if (extension == u".png")
    return type == Exiv2::ImageType::png;
  if (extension == u".webp")
    return type == Exiv2::ImageType::webp;
  return false;
}

[[nodiscard]] std::optional<double> gpsCoordinate(const Exiv2::ExifData &data,
                                                  const char *coordinateKey,
                                                  const char *referenceKey) {
  try {
    const auto coordinate = data.findKey(Exiv2::ExifKey(coordinateKey));
    const auto reference = data.findKey(Exiv2::ExifKey(referenceKey));
    if (coordinate == data.end() || reference == data.end() ||
        coordinate->count() < 3)
      return std::nullopt;
    const auto degrees = coordinate->toFloat(0);
    const auto minutes = coordinate->toFloat(1);
    const auto seconds = coordinate->toFloat(2);
    double value = degrees + minutes / 60.0 + seconds / 3600.0;
    const auto ref = reference->toString();
    if (ref == "S" || ref == "W")
      value = -value;
    if (!std::isfinite(value))
      return std::nullopt;
    return value;
  } catch (const Exiv2::Error &) {
    return std::nullopt;
  }
}

[[nodiscard]] bool extractPhoto(const QByteArray &bytes,
                                const MediaMetadataTypeDescriptor &type,
                                const MediaMetadataExtractionPolicy &policy,
                                const ExtractionControl &control,
                                MediaMetadataExtractionResult &result) {
  try {
    auto image = Exiv2::ImageFactory::open(
        reinterpret_cast<const Exiv2::byte *>(bytes.constData()),
        static_cast<std::size_t>(bytes.size()));
    if (!image || !expectedPhotoType(type.extension, image->imageType())) {
      result.error = MediaMetadataExtractionError::InvalidMediaType;
      return false;
    }
    if (control.interrupted(result.error))
      return false;
    image->readMetadata();
    if (control.interrupted(result.error))
      return false;

    const auto add = [&](const QStringView id,
                         const std::initializer_list<const char *> exif,
                         const std::initializer_list<const char *> iptc,
                         const std::initializer_list<const char *> xmp) {
      if (const auto value = firstPhotoValue(*image, exif, iptc, xmp))
        appendField(result.descriptiveText, id, *value,
                    result.descriptiveTruncated);
    };
    if (policy.includeDescriptiveMetadata) {
      add(u"title", {}, {"Iptc.Application2.Headline"}, {"Xmp.dc.title"});
      add(u"subtitle", {}, {}, {"Xmp.photoshop.Headline"});
      add(u"description", {"Exif.Image.ImageDescription"},
          {"Iptc.Application2.Caption"}, {"Xmp.dc.description"});
      add(u"comment", {"Exif.Photo.UserComment"}, {}, {"Xmp.exif.UserComment"});
      add(u"creator", {"Exif.Image.Artist"}, {"Iptc.Application2.Byline"},
          {"Xmp.dc.creator"});
      add(u"date", {"Exif.Photo.DateTimeOriginal", "Exif.Image.DateTime"},
          {"Iptc.Application2.DateCreated"}, {"Xmp.photoshop.DateCreated"});
      add(u"copyright", {"Exif.Image.Copyright"},
          {"Iptc.Application2.Copyright"}, {"Xmp.dc.rights"});
      add(u"keywords", {}, {"Iptc.Application2.Keywords"}, {"Xmp.dc.subject"});
      add(u"camera-make", {"Exif.Image.Make"}, {}, {});
      add(u"camera-model", {"Exif.Image.Model"}, {}, {});
      add(u"lens", {"Exif.Photo.LensModel"}, {}, {"Xmp.aux.Lens"});
    }
    if (policy.includeEmbeddedLocation) {
      const auto addLocation =
          [&](const QStringView id,
              const std::initializer_list<const char *> exif,
              const std::initializer_list<const char *> iptc,
              const std::initializer_list<const char *> xmp) {
            if (const auto value = firstPhotoValue(*image, exif, iptc, xmp))
              appendField(result.locationText, id, *value,
                          result.locationTruncated);
          };
      addLocation(u"location-name", {}, {"Iptc.Application2.SubLocation"},
                  {"Xmp.iptc.Location"});
      addLocation(u"city", {}, {"Iptc.Application2.City"},
                  {"Xmp.photoshop.City"});
      addLocation(u"state", {}, {"Iptc.Application2.ProvinceState"},
                  {"Xmp.photoshop.State"});
      addLocation(u"country", {}, {"Iptc.Application2.CountryName"},
                  {"Xmp.photoshop.Country"});
      if (const auto latitude =
              gpsCoordinate(image->exifData(), "Exif.GPSInfo.GPSLatitude",
                            "Exif.GPSInfo.GPSLatitudeRef");
          latitude && std::abs(*latitude) <= 90.0) {
        appendField(result.locationText, u"gps-latitude",
                    QString::number(*latitude, 'f', 6),
                    result.locationTruncated);
      }
      if (const auto longitude =
              gpsCoordinate(image->exifData(), "Exif.GPSInfo.GPSLongitude",
                            "Exif.GPSInfo.GPSLongitudeRef");
          longitude && std::abs(*longitude) <= 180.0) {
        appendField(result.locationText, u"gps-longitude",
                    QString::number(*longitude, 'f', 6),
                    result.locationTruncated);
      }
      try {
        const auto altitude = image->exifData().findKey(
            Exiv2::ExifKey("Exif.GPSInfo.GPSAltitude"));
        if (altitude != image->exifData().end() && altitude->count() > 0) {
          auto value = static_cast<double>(altitude->toFloat());
          const auto reference = image->exifData().findKey(
              Exiv2::ExifKey("Exif.GPSInfo.GPSAltitudeRef"));
          if (reference != image->exifData().end() &&
              reference->toString() == "1")
            value = -value;
          if (std::isfinite(value))
            appendField(result.locationText, u"gps-altitude",
                        QString::number(value, 'f', 2),
                        result.locationTruncated);
        }
      } catch (const Exiv2::Error &) {
      }
    }
    return true;
  } catch (const Exiv2::Error &) {
    result.error = MediaMetadataExtractionError::MalformedMetadata;
    return false;
  } catch (const std::exception &) {
    result.error = MediaMetadataExtractionError::MalformedMetadata;
    return false;
  }
}

[[nodiscard]] QString tagString(const TagLib::String &value) {
  const auto encoded = value.to8Bit(true);
  return QString::fromUtf8(encoded.data(),
                           static_cast<qsizetype>(encoded.size()));
}

void appendTagField(const TagLib::PropertyMap &properties, const char *key,
                    const QStringView id, QString &destination,
                    bool &truncated) {
  const auto values = properties[TagLib::String(key, TagLib::String::Latin1)];
  for (const auto &value : values) {
    appendField(destination, id, tagString(value), truncated);
    if (destination.size() == maximumMediaMetadataTextCodeUnits)
      return;
  }
}

[[nodiscard]] std::unique_ptr<TagLib::File>
openTagFile(const QStringView extension, TagLib::IOStream *stream) {
  if (extension == u".mp3")
    return std::make_unique<TagLib::MPEG::File>(stream, false);
  if (extension == u".flac")
    return std::make_unique<TagLib::FLAC::File>(stream, false);
  if (extension == u".ogg" || extension == u".oga")
    return std::make_unique<TagLib::Ogg::Vorbis::File>(stream, false);
  if (extension == u".opus")
    return std::make_unique<TagLib::Ogg::Opus::File>(stream, false);
  if (extension == u".wav")
    return std::make_unique<TagLib::RIFF::WAV::File>(stream, false);
  if (extension == u".m4a" || extension == u".mp4" || extension == u".m4v" ||
      extension == u".mov")
    return std::make_unique<TagLib::MP4::File>(stream, false);
  if (extension == u".mkv" || extension == u".webm")
    return std::make_unique<TagLib::Matroska::File>(stream, false);
  return {};
}

[[nodiscard]] bool expectedTaggedMediaSignature(const QByteArrayView bytes,
                                                const QStringView extension) {
  const auto begins = [&](const QByteArrayView prefix) {
    return bytes.size() >= prefix.size() &&
           bytes.first(prefix.size()) == prefix;
  };
  if (extension == u".mp3") {
    return begins(QByteArrayView("ID3", 3)) ||
           (bytes.size() >= 2 &&
            static_cast<unsigned char>(bytes.at(0)) == 0xffU &&
            (static_cast<unsigned char>(bytes.at(1)) & 0xe0U) == 0xe0U);
  }
  if (extension == u".flac")
    return begins(QByteArrayView("fLaC", 4));
  if (extension == u".ogg" || extension == u".oga") {
    return begins(QByteArrayView("OggS", 4)) &&
           bytes.first(std::min<qsizetype>(bytes.size(), 256))
                   .indexOf(QByteArrayView("vorbis", 6)) >= 0;
  }
  if (extension == u".opus") {
    return begins(QByteArrayView("OggS", 4)) &&
           bytes.first(std::min<qsizetype>(bytes.size(), 256))
                   .indexOf(QByteArrayView("OpusHead", 8)) >= 0;
  }
  if (extension == u".wav") {
    return bytes.size() >= 12 && begins(QByteArrayView("RIFF", 4)) &&
           bytes.sliced(8, 4) == QByteArrayView("WAVE", 4);
  }
  if (extension == u".m4a" || extension == u".mp4" || extension == u".m4v" ||
      extension == u".mov") {
    return bytes.size() >= 12 &&
           bytes.sliced(4, 4) == QByteArrayView("ftyp", 4);
  }
  if (extension == u".mkv" || extension == u".webm") {
    return bytes.size() >= 4 &&
           static_cast<unsigned char>(bytes.at(0)) == 0x1aU &&
           static_cast<unsigned char>(bytes.at(1)) == 0x45U &&
           static_cast<unsigned char>(bytes.at(2)) == 0xdfU &&
           static_cast<unsigned char>(bytes.at(3)) == 0xa3U;
  }
  return false;
}

[[nodiscard]] bool extractTaggedMedia(
    const QByteArray &bytes, const MediaMetadataTypeDescriptor &type,
    const MediaMetadataExtractionPolicy &policy,
    const ExtractionControl &control, MediaMetadataExtractionResult &result) {
  if (!expectedTaggedMediaSignature(bytes, type.extension)) {
    result.error = MediaMetadataExtractionError::InvalidMediaType;
    return false;
  }
  TagLib::ByteVector data(bytes.constData(),
                          static_cast<unsigned int>(bytes.size()));
  TagLib::ByteVectorStream stream(data);
  auto file = openTagFile(type.extension, &stream);
  if (control.interrupted(result.error))
    return false;
  if (!file || !file->isValid()) {
    result.error = MediaMetadataExtractionError::InvalidMediaType;
    return false;
  }
  const auto properties = file->properties();
  if (control.interrupted(result.error))
    return false;
  if (policy.includeDescriptiveMetadata) {
    const std::array fields{
        std::pair{"TITLE", u"title"},
        std::pair{"SUBTITLE", u"subtitle"},
        std::pair{"DESCRIPTION", u"description"},
        std::pair{"COMMENT", u"comment"},
        std::pair{"ARTIST", u"creator"},
        std::pair{"ALBUMARTIST", u"album-artist"},
        std::pair{"ALBUM", u"album"},
        std::pair{"COMPOSER", u"composer"},
        std::pair{"GENRE", u"genre"},
        std::pair{"DATE", u"date"},
        std::pair{"COPYRIGHT", u"copyright"},
        std::pair{"KEYWORDS", u"keywords"},
    };
    for (const auto &[key, id] : fields) {
      if (control.interrupted(result.error))
        return false;
      appendTagField(properties, key, QStringView(id), result.descriptiveText,
                     result.descriptiveTruncated);
    }
  }
  return true;
}

void clearSensitiveResult(MediaMetadataExtractionResult &result) {
  result.descriptiveText.clear();
  result.locationText.clear();
  result.descriptiveTruncated = false;
  result.locationTruncated = false;
}

} // namespace

const QVector<MediaMetadataTypeDescriptor> &mediaMetadataTypesV1() {
  return makeTypes();
}

const QVector<MediaMetadataFieldDescriptor> &mediaMetadataFieldsV1() {
  return makeFields();
}

QString mediaMetadataBackendIdentity() {
  return QStringLiteral("exiv2-") +
         QString::fromStdString(Exiv2::versionString()) +
         QStringLiteral(";taglib-%1.%2.%3")
             .arg(TAGLIB_MAJOR_VERSION)
             .arg(TAGLIB_MINOR_VERSION)
             .arg(TAGLIB_PATCH_VERSION);
}

MediaMetadataExtractionResult extractMediaMetadataFromFileDescriptor(
    const int fileDescriptor, const QStringView safeBasename,
    const quint64 declaredSizeBytes,
    const MediaMetadataExtractionPolicy &policy,
    const std::stop_token cancellation, const ExtractionDeadline &deadline) {
  MediaMetadataExtractionResult result;
  const ExtractionControl control{cancellation, deadline};
  if (policy.includeEmbeddedLocation && !policy.includeDescriptiveMetadata) {
    result.error = MediaMetadataExtractionError::InvalidPolicy;
    return result;
  }
  if (!policy.includeDescriptiveMetadata) {
    result.status = MediaMetadataExtractionStatus::Disabled;
    result.skipped = MediaMetadataExtractionSkipped::NoEnabledSources;
    return result;
  }
  if (!validBasename(safeBasename)) {
    result.error = MediaMetadataExtractionError::InvalidBasename;
    return result;
  }
  const auto *type = descriptorForBasename(safeBasename);
  if (!type) {
    result.status = MediaMetadataExtractionStatus::Skipped;
    result.skipped = MediaMetadataExtractionSkipped::UnsupportedType;
    return result;
  }
  result.family = type->family;
  result.mediaType = type->mediaType;
  if (control.interrupted(result.error)) {
    result.status = result.error == MediaMetadataExtractionError::Cancelled
                        ? MediaMetadataExtractionStatus::Cancelled
                        : MediaMetadataExtractionStatus::TimeBudgetExceeded;
    return result;
  }
  const UniqueFd descriptor(::fcntl(fileDescriptor, F_DUPFD_CLOEXEC, 3));
  if (!descriptor) {
    result.error = MediaMetadataExtractionError::DescriptorDuplicationFailed;
    return result;
  }
  struct stat before{};
  if (::fstat(descriptor.get(), &before) != 0) {
    result.error = MediaMetadataExtractionError::DescriptorInspectionFailed;
    return result;
  }
  if (!S_ISREG(before.st_mode) || before.st_size < 0) {
    result.error = MediaMetadataExtractionError::NotRegularFile;
    return result;
  }
  if (static_cast<quint64>(before.st_size) != declaredSizeBytes) {
    result.error = MediaMetadataExtractionError::SizeMismatch;
    return result;
  }
  if (declaredSizeBytes >
      documentInputSizeLimitBytes(policy.maximumInputSize)) {
    result.status = MediaMetadataExtractionStatus::Skipped;
    result.skipped = MediaMetadataExtractionSkipped::SizeLimitExceeded;
    result.error = MediaMetadataExtractionError::None;
    return result;
  }
  QByteArray bytes;
  if (!readDescriptorBytes(descriptor.get(), declaredSizeBytes, control, bytes,
                           result.error)) {
    result.status =
        result.error == MediaMetadataExtractionError::Cancelled
            ? MediaMetadataExtractionStatus::Cancelled
        : result.error == MediaMetadataExtractionError::TimeBudgetExceeded
            ? MediaMetadataExtractionStatus::TimeBudgetExceeded
            : MediaMetadataExtractionStatus::Failed;
    clearSensitiveResult(result);
    return result;
  }
  result.bytesRead = declaredSizeBytes;
  struct stat afterRead{};
  if (::fstat(descriptor.get(), &afterRead) != 0) {
    result.error = MediaMetadataExtractionError::DescriptorInspectionFailed;
    clearSensitiveResult(result);
    return result;
  }
  if (!sameFileSnapshot(before, afterRead)) {
    result.error = MediaMetadataExtractionError::FileChanged;
    clearSensitiveResult(result);
    return result;
  }

  const auto extracted =
      type->family == MediaMetadataFamily::Photo
          ? extractPhoto(bytes, *type, policy, control, result)
          : extractTaggedMedia(bytes, *type, policy, control, result);
  struct stat afterParse{};
  if (::fstat(descriptor.get(), &afterParse) != 0) {
    result.error = MediaMetadataExtractionError::DescriptorInspectionFailed;
    clearSensitiveResult(result);
    return result;
  }
  if (!sameFileSnapshot(before, afterParse)) {
    result.error = MediaMetadataExtractionError::FileChanged;
    clearSensitiveResult(result);
    return result;
  }
  if (!extracted) {
    clearSensitiveResult(result);
    result.status =
        result.error == MediaMetadataExtractionError::Cancelled
            ? MediaMetadataExtractionStatus::Cancelled
        : result.error == MediaMetadataExtractionError::TimeBudgetExceeded
            ? MediaMetadataExtractionStatus::TimeBudgetExceeded
            : MediaMetadataExtractionStatus::Failed;
    return result;
  }
  if (control.interrupted(result.error)) {
    clearSensitiveResult(result);
    result.status = result.error == MediaMetadataExtractionError::Cancelled
                        ? MediaMetadataExtractionStatus::Cancelled
                        : MediaMetadataExtractionStatus::TimeBudgetExceeded;
    return result;
  }
  result.status = result.descriptiveTruncated || result.locationTruncated
                      ? MediaMetadataExtractionStatus::CompleteWithTruncation
                      : MediaMetadataExtractionStatus::Complete;
  result.error = MediaMetadataExtractionError::None;
  result.skipped = MediaMetadataExtractionSkipped::None;
  return result;
}

} // namespace HyprShelld::Searchd
