#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>

#include <optional>

namespace HyprShelld::Accounts::FastmailNoteMime {

[[nodiscard]] QString identity(const QByteArray &headers);

// The display fields are a projection. Keep the original message separately.
[[nodiscard]] QJsonObject decode(const QByteArray &raw);

struct PreviewImage {
  QString cid;
  QByteArray mimeType, bytes;
};

struct PreviewSource {
  QString title;
  QString body;
  bool html = false;
  int imageParts = 0;
  QList<PreviewImage> images;
};

// Local, untrusted source only. Sanitize markup and validate image data before display.
[[nodiscard]] std::optional<PreviewSource> preview(const QByteArray &raw);

// For new notes only. Reconstructing an existing note loses rich content.
[[nodiscard]] QByteArray encode(const QString &uuid, const QString &title, const QString &content);

} // namespace HyprShelld::Accounts::FastmailNoteMime
