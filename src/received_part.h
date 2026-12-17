#pragma once

#include "email_attachment.h"

#include <QDataStream>
#include <QIODevice>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <QVariantMap>

#include <optional>

namespace HyprShelld::Emaild {

struct ReceivedPart final {
  QString id;
  QString name;
  QString mimeType;
  qint64 size = 0;
  bool encodedSize = false;
  bool downloadable = true;

  friend bool operator==(const ReceivedPart &, const ReceivedPart &) = default;
};

inline bool validPartType(QStringView type) {
  static const QRegularExpression pattern(
      QStringLiteral(R"(\A[a-z0-9][a-z0-9!#$&^_.+-]*/[a-z0-9][a-z0-9!#$&^_.+-]*\z)"));
  return type.size() <= 127 && pattern.matchView(type).hasMatch();
}

inline bool validPartName(QStringView name) {
  return EmailAttachment::validName(name) && !name.trimmed().startsWith(u'.');
}

// The provider key stays with the adapter. Rebuilding the inventory before
// downloading must produce the same identifier even if the parts are reordered.
inline ReceivedPart receivedPart(QStringView key, QStringView name, QStringView mimeType,
                                 qint64 size, bool encodedSize = false, bool downloadable = true) {
  QByteArray identity;
  QDataStream stream(&identity, QIODevice::WriteOnly);
  stream.setVersion(QDataStream::Qt_6_0);
  stream << key.toString() << name.toString() << mimeType.toString() << size << encodedSize;
  const auto id = QUuid::createUuidV5(QUuid(u"cb514e4d-57f8-4600-8e3b-5cd1cf80ebbc"), identity);
  auto type = mimeType.trimmed().toString().toLower();
  return {id.toString(QUuid::WithoutBraces),
          validPartName(name) ? name.toString() : QStringLiteral("Attachment"),
          validPartType(type) ? type : QStringLiteral("application/octet-stream"),
          qMax<qint64>(size, 0), encodedSize,
          downloadable && !key.isEmpty() && size >= 0 &&
              size <= (encodedSize ? 32 * 1024 * 1024 : EmailAttachment::maxFileBytes)};
}

inline QVariantList partList(const QList<ReceivedPart> &parts) {
  QVariantList result;
  for (const auto &part : parts)
    result.append(QVariantMap{{QStringLiteral("id"), part.id}, {QStringLiteral("name"), part.name},
                              {QStringLiteral("mimeType"), part.mimeType}, {QStringLiteral("size"), part.size},
                              {QStringLiteral("encodedSize"), part.encodedSize},
                              {QStringLiteral("downloadable"), part.downloadable}});
  return result;
}

inline std::optional<QList<ReceivedPart>> parseParts(const QVariantList &list) {
  if (list.size() > EmailAttachment::maxFiles)
    return std::nullopt;
  QSet<QString> ids;
  QList<ReceivedPart> parts;
  for (const auto &value : list) {
    const auto map = value.toMap();
    const auto id = map.value(QStringLiteral("id"));
    const auto name = map.value(QStringLiteral("name"));
    const auto type = map.value(QStringLiteral("mimeType"));
    const auto size = map.value(QStringLiteral("size"));
    const auto encoded = map.value(QStringLiteral("encodedSize"));
    const auto downloadable = map.value(QStringLiteral("downloadable"));
    const auto uuid = QUuid::fromString(id.toString());
    if (map.size() != 6 || id.typeId() != QMetaType::QString || uuid.isNull() ||
        uuid.toString(QUuid::WithoutBraces) != id.toString() || ids.contains(id.toString()) ||
        name.typeId() != QMetaType::QString || !validPartName(name.toString()) ||
        type.typeId() != QMetaType::QString || !validPartType(type.toString()) ||
        size.typeId() != QMetaType::LongLong || size.toLongLong() < 0 ||
        encoded.typeId() != QMetaType::Bool || downloadable.typeId() != QMetaType::Bool ||
        (downloadable.toBool() && size.toLongLong() >
            (encoded.toBool() ? 32 * 1024 * 1024 : EmailAttachment::maxFileBytes)))
      return std::nullopt;
    ids.insert(id.toString());
    parts.append({id.toString(), name.toString(), type.toString(), size.toLongLong(),
                  encoded.toBool(), downloadable.toBool()});
  }
  return parts;
}

} // namespace HyprShelld::Emaild
