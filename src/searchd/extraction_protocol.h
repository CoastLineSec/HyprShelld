#pragma once

#include "extraction_process.h"

#include <QDataStream>
#include <QIODevice>
#include <QStringDecoder>

namespace HyprShelld::Searchd::ExtractionProtocol {

inline constexpr quint32 version = 1;
inline constexpr qsizetype maximumRequestBytes = 16 * 1024;
inline constexpr int inputDescriptor = 3;
enum class Kind : quint8 { Document, Media, ExtendedAttributes };

inline void writeText(QDataStream &stream, const QString &text) {
  const auto bytes = text.toUtf8();
  stream << quint32(bytes.size());
  stream.writeRawData(bytes.constData(), bytes.size());
}

// Check the length before allocating: a corrupt worker cannot turn a short
// response into an attacker-selected allocation in Searchd.
inline QString readText(QDataStream &stream, qsizetype maximumUnits) {
  quint32 size = 0;
  stream >> size;
  if (size > quint64(maximumUnits) * 4 ||
      size > quint64(stream.device()->bytesAvailable())) {
    stream.setStatus(QDataStream::ReadCorruptData);
    return {};
  }
  QByteArray bytes(size, Qt::Uninitialized);
  if (stream.readRawData(bytes.data(), size) != size) {
    stream.setStatus(QDataStream::ReadCorruptData);
    return {};
  }
  QStringDecoder decoder(QStringDecoder::Utf8);
  const QString text = decoder(bytes);
  if (decoder.hasError() || text.size() > maximumUnits) {
    stream.setStatus(QDataStream::ReadCorruptData);
    return {};
  }
  return text;
}

template <typename Enum> inline Enum readEnum(QDataStream &stream, Enum last) {
  quint8 value = 0;
  stream >> value;
  if (value > static_cast<quint8>(last))
    stream.setStatus(QDataStream::ReadCorruptData);
  return static_cast<Enum>(value);
}

inline void writeResult(QDataStream &s, const DocumentExtractionResult &r) {
  s << quint8(r.status) << quint8(r.skipped) << quint8(r.error)
    << quint8(r.family);
  for (const auto &text :
       {r.mediaType, r.text, r.metadata.title, r.metadata.author,
        r.metadata.subject, r.metadata.keywords})
    writeText(s, text);
  s << r.bytesRead << r.textTruncated << r.metadataTruncated;
}
inline void readResult(QDataStream &s, DocumentExtractionResult &r) {
  r.status = readEnum(s, DocumentExtractionStatus::Failed);
  r.skipped = readEnum(s, DocumentExtractionSkipped::EncryptedDocument);
  r.error = readEnum(s, DocumentExtractionError::HelperFailed);
  r.family = readEnum(s, DocumentSourceFamily::OpenXml);
  r.mediaType = readText(s, 256);
  r.text = readText(s, maximumExtractedTextCodeUnits);
  r.metadata.title = readText(s, maximumDocumentMetadataFieldCodeUnits);
  r.metadata.author = readText(s, maximumDocumentMetadataFieldCodeUnits);
  r.metadata.subject = readText(s, maximumDocumentMetadataFieldCodeUnits);
  r.metadata.keywords = readText(s, maximumDocumentMetadataFieldCodeUnits);
  s >> r.bytesRead >> r.textTruncated >> r.metadataTruncated;
}
inline void writeResult(QDataStream &s,
                        const MediaMetadataExtractionResult &r) {
  s << quint8(r.status) << quint8(r.skipped) << quint8(r.error)
    << quint8(r.family);
  writeText(s, r.mediaType);
  writeText(s, r.descriptiveText);
  writeText(s, r.locationText);
  s << r.bytesRead << r.descriptiveTruncated << r.locationTruncated;
}
inline void readResult(QDataStream &s, MediaMetadataExtractionResult &r) {
  r.status = readEnum(s, MediaMetadataExtractionStatus::Failed);
  r.skipped = readEnum(s, MediaMetadataExtractionSkipped::SizeLimitExceeded);
  r.error = readEnum(s, MediaMetadataExtractionError::HelperFailed);
  r.family = readEnum(s, MediaMetadataFamily::Video);
  r.mediaType = readText(s, 256);
  r.descriptiveText = readText(s, maximumMediaMetadataTextCodeUnits);
  r.locationText = readText(s, maximumMediaMetadataTextCodeUnits);
  s >> r.bytesRead >> r.descriptiveTruncated >> r.locationTruncated;
}
inline void writeResult(QDataStream &s,
                        const UserExtendedAttributeExtractionResult &r) {
  s << quint8(r.status) << quint8(r.error);
  writeText(s, r.text);
  s << r.bytesRead << r.invalidTextValues << r.resourceLimitedValues
    << r.truncated;
}
inline void readResult(QDataStream &s,
                       UserExtendedAttributeExtractionResult &r) {
  r.status = readEnum(s, UserExtendedAttributeExtractionStatus::Failed);
  r.error = readEnum(s, UserExtendedAttributeExtractionError::HelperFailed);
  r.text = readText(s, maximumUserExtendedAttributeTextCodeUnits);
  s >> r.bytesRead >> r.invalidTextValues >> r.resourceLimitedValues >>
      r.truncated;
}

} // namespace HyprShelld::Searchd::ExtractionProtocol
