#include "contact_photo.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QPainter>

#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace HyprShelld::Contacts {

QString ContactsPhoto::load(const QUrl &url) {
  clear();
  const auto path = url.toLocalFile();
  if (!url.isValid() || !url.isLocalFile() || !url.authority().isEmpty() ||
      url.hasQuery() || url.hasFragment() || !QDir::isAbsolutePath(path) ||
      path.contains(QChar::Null))
    return tr("Choose a local JPEG or PNG file.");

  const int fd =
      ::open(QFile::encodeName(path).constData(),
             O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
  if (fd < 0)
    return tr(
        "Could not open this photo. Choose a readable file instead of a link.");
  QFile file;
  if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
    ::close(fd);
    return tr("Could not open this photo.");
  }

  struct stat info{};
  if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
      info.st_size > 12 * 1024 * 1024)
    return tr("Choose a local photo up to 12 MiB.");
  QByteArray bytes = file.read(info.st_size);
  if (bytes.size() != info.st_size)
    return tr("Could not read this photo.");

  QByteArray format;
  if (bytes.startsWith("\xff\xd8\xff"))
    format = "jpeg";
  else if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
    format = "png";
  else
    return tr("Choose a JPEG or PNG photo.");

  QBuffer source(&bytes);
  source.open(QIODevice::ReadOnly);
  QImageReader reader(&source, format);
  reader.setAutoDetectImageFormat(false);
  reader.setAutoTransform(true);
  const QSize size = reader.size();
  if (size.isEmpty() || size.width() > 8192 || size.height() > 8192 ||
      qint64(size.width()) * size.height() > 16'000'000)
    return tr(
        "Choose a valid photo up to 16 megapixels and 8192 pixels per side.");
  image_ = reader.read();
  if (image_.isNull())
    return tr("Could not decode this photo.");
  if (image_.width() > 1600 || image_.height() > 1600)
    image_ = image_.scaled(1600, 1600, Qt::KeepAspectRatio,
                           Qt::SmoothTransformation);
  return {};
}

QString ContactsPhoto::crop(double zoom, double horizontal,
                            double vertical) const {
  if (image_.isNull() || !std::isfinite(zoom) || !std::isfinite(horizontal) ||
      !std::isfinite(vertical) || zoom < 1 || zoom > 4 || horizontal < 0 ||
      horizontal > 1 || vertical < 0 || vertical > 1)
    return {};

  const int side =
      qMax(1, qRound(qMin(image_.width(), image_.height()) / zoom));
  const QRect source(qRound(horizontal * (image_.width() - side)),
                     qRound(vertical * (image_.height() - side)), side, side);

  // Paint into a fresh opaque image so no original metadata or hidden
  // transparent pixels survive.
  QImage avatar(192, 192, QImage::Format_RGB32);
  avatar.fill(Qt::white);
  QPainter painter(&avatar);
  painter.setRenderHint(QPainter::SmoothPixmapTransform);
  painter.drawImage(avatar.rect(), image_, source);
  painter.end();

  for (const int quality : {90, 75, 60, 45, 30, 15, 8}) {
    QBuffer output;
    output.open(QIODevice::WriteOnly);
    if (!avatar.save(&output, "JPEG", quality))
      return {};
    const auto result =
        QByteArrayLiteral("data:image/jpeg;base64,") + output.data().toBase64();
    if (result.size() <= 16 * 1024)
      return QString::fromLatin1(result);
  }
  return {};
}

} // namespace HyprShelld::Contacts
