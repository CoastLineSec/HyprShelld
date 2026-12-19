#include "contacts/contact_photo.h"

#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTest>

#include <limits>

using namespace HyprShelld::Contacts;

namespace {
QImage avatar(const QString &data) {
  const auto prefix = QStringLiteral("data:image/jpeg;base64,");
  if (!data.startsWith(prefix) || data.size() > 16 * 1024)
    return {};
  return QImage::fromData(
      QByteArray::fromBase64(data.sliced(prefix.size()).toLatin1()), "JPEG");
}
} // namespace

class ContactPhotoTest final : public QObject {
  Q_OBJECT
private slots:
  void cropAndClear() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("portrait.png");
    QImage source(400, 200, QImage::Format_ARGB32);
    source.setText("Comment", "Private metadata");
    source.fill(Qt::red);
    for (int y = 0; y < source.height(); ++y)
      for (int x = 200; x < source.width(); ++x)
        source.setPixelColor(x, y, y < 100 ? Qt::blue : Qt::transparent);
    QVERIFY(source.save(path));
    ContactsPhoto photo;
    QCOMPARE(photo.load(QUrl::fromLocalFile(path)), QString());
    const auto left = avatar(photo.crop(1, 0, 0));
    QCOMPARE(left.size(), QSize(192, 192));
    QVERIFY(left.pixelColor(96, 96).red() > 245);
    QVERIFY(left.text("Comment").isEmpty());
    QVERIFY(avatar(photo.crop(2, 1, 0)).pixelColor(96, 96).blue() > 245);
    QVERIFY(avatar(photo.crop(2, 1, 0)).pixelColor(96, 96).red() < 10);
    QVERIFY(avatar(photo.crop(2, 1, 1)).pixelColor(96, 96).red() > 245);
    QVERIFY(photo.crop(0, 0, 0).isEmpty());
    QVERIFY(photo.crop(5, 0, 0).isEmpty());
    QVERIFY(photo.crop(1, -1, 0).isEmpty());
    QVERIFY(
        photo.crop(1, 0, std::numeric_limits<double>::quiet_NaN()).isEmpty());
    photo.clear();
    QVERIFY(photo.crop(1, 0, 0).isEmpty());
  }

  void noisyJpegFits() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("noise.jpg");
    QImage source(192, 192, QImage::Format_RGB32);
    QRandomGenerator random(42);
    for (int y = 0; y < source.height(); ++y)
      for (int x = 0; x < source.width(); ++x)
        source.setPixelColor(x, y, random.bounded(2) ? Qt::black : Qt::white);
    QVERIFY(source.save(path, "JPEG", 100));
    ContactsPhoto photo;
    QCOMPARE(photo.load(QUrl::fromLocalFile(path)), QString());
    QCOMPARE(avatar(photo.crop(1, 0.5, 0.5)).size(), QSize(192, 192));
    QVERIFY(
        !photo.load(QUrl("https://example.invalid/portrait.jpg")).isEmpty());
    QVERIFY(photo.crop(1, 0, 0).isEmpty());
  }

  void rejectsUnsupportedInput() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    ContactsPhoto photo;
    const auto path = directory.filePath("photo.png");
    auto rejected = [&](const QString &file) {
      return !photo.load(QUrl::fromLocalFile(file)).isEmpty();
    };
    QVERIFY(!photo.load(QUrl("file://server/photo.png")).isEmpty());
    QVERIFY(!photo.load(QUrl("file:///tmp/test%00.jpg")).isEmpty());
    QVERIFY(rejected(directory.path()));
    QVERIFY(rejected(path));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("<svg/>") > 0);
    file.close();
    QVERIFY(rejected(path));
    QImage image(10, 10, QImage::Format_RGB32);
    image.fill(Qt::blue);
    QVERIFY(image.save(path));
    const auto link = directory.filePath("link.png");
    QVERIFY(file.link(link));
    QVERIFY(rejected(link));
    QVERIFY(file.resize(12 * 1024 * 1024 + 1));
    QVERIFY(rejected(path));
    QImage wide(8193, 1, QImage::Format_RGB32);
    wide.fill(Qt::black);
    QVERIFY(wide.save(path));
    QVERIFY(rejected(path));
  }
};

QTEST_GUILESS_MAIN(ContactPhotoTest)
#include "contact_photo_test.moc"
