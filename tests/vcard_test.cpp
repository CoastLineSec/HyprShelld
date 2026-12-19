#include "contacts/vcard.h"
#include <QBuffer>
#include <QImage>
#include <QTest>

using namespace HyprShelld::Contacts;

namespace {
QVariantMap first(const QVariantMap &result) {
  return result.value("cards").toList().value(0).toMap();
}
QVariantMap row(const QString &value, const QString &label,
                const QString &type = {}) {
  QVariantMap result{{"value", value}, {"label", label}};
  if (!type.isEmpty())
    result["type"] = type;
  return result;
}
const QByteArray card =
    "BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Jane Doe\r\nEND:VCARD\r\n";
} // namespace

class VCardTest final : public QObject {
  Q_OBJECT
private slots:
  void roundTrip() {
    const auto notes =
        QString("私の連絡先 👩🏽‍💻\n").repeated(20) +
        ";,\\\nEND:VCARD";
    QVariantMap input{
        {"firstName", "高橋, ;\\"},
        {"lastName", "Doe"},
        {"jobTitle", "Doctor"},
        {"organization", "Research; Inc."},
        {"privateNote", "secret"},
        {"id", "secret"},
        {"notes", notes},
        {"displayName", "secret"},
        {"lists", QVariantList{"secret"}},
        {"favorite", true},
        {"linkedIds", QVariantList{"secret"}},
        {"emails", QVariantList{row("jane@example.com", "Work"),
                                row("doe@example.com", "After hours;")}},
        {"phones", QVariantList{row("+1 202-555-0191", "Mobile")}},
        {"addresses",
         QVariantList{row("10 Main St; Unit 2\nTown, Region", "Home")}},
        {"details",
         QVariantList{row("Lee", "", "middleName"),
                      row("Sales", "", "department"),
                      row("--02-29", "Born", "birthday"),
                      row("2004-02-29", "", "anniversary"),
                      row("https://example.com/?a=1,b=2", "", "website"),
                      row("friend", "A, B", "relationship"),
                      row("she/her", "", "pronouns"),
                      row("hello", "Example", "custom")}}};
    for (int version : {3, 4}) {
      const auto data = VCard::write(input, version);
      QVERIFY(!data.isEmpty());
      QVERIFY(!data.contains("secret"));
      for (const auto &line : data.split('\n')) {
        QVERIFY(line.size() <= 76);
        QVERIFY(line.isValidUtf8());
      }
      const auto result = VCard::parse(data);
      QVERIFY2(result["ok"].toBool(), qPrintable(result["error"].toString()));
      QVERIFY(result["warning"].toString().isEmpty());
      const auto output = first(result);
      for (const auto *key :
           {"firstName", "lastName", "notes", "jobTitle", "organization",
            "emails", "phones", "addresses", "details"})
        QCOMPARE(output.value(key), input.value(key));
    }
    QVERIFY(VCard::write(input, 2).isEmpty());
    QVERIFY(
        VCard::write({{"displayName", "secret"}, {"privateNote", "secret"}}, 4)
            .isEmpty());
  }

  void interoperable() {
    auto result = VCard::parse(
        "BEGIN:VCARD\nVERSION:3.0\nFN;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:"
        "Fran=C3=\n=A7ois\n"
        "EMAIL;TYPE=HOME:home@example.com\nitem1.EMAIL;TYPE=INTERNET,PREF:"
        "preferred@example.com\nitem1.X-ABLabel:_$!<Work>!$_\n"
        "TEL;VALUE=uri:tel:+1234\nADR;TYPE=HOME:;;Main\\; "
        "St;Boston;MA;12345;US\n"
        "NOTE:An unfolded\n  "
        "note\nX-UNKNOWN:test\nPHOTO:https://example.invalid/"
        "photo\nEND:VCARD\n" +
        card);
    QVERIFY(result["ok"].toBool());
    QCOMPARE(result["cards"].toList().size(), 2);
    QVERIFY(!result["warning"].toString().isEmpty());
    const auto item = first(result);
    QCOMPARE(item.value("firstName").toString(), "François");
    QCOMPARE(item.value("notes").toString(), "An unfolded note");
    QCOMPARE(item.value("emails").toList().first().toMap(),
             row("preferred@example.com", "Work"));
    QCOMPARE(item.value("phones").toList().first().toMap(), row("+1234", ""));
    QCOMPARE(item.value("addresses").toList().first().toMap(),
             row("Main; St\nBoston\nMA\n12345\nUS", "Home"));
    QVERIFY(!item.contains("photo"));
  }

  void malformedEncodings() {
    for (const auto &field : QList<QByteArray>{
             "NOTE;ENCODING=QUOTED-PRINTABLE:bad=ZZ", "NOTE;ENCODING=B:??",
             "NOTE;ENCODING=B;ENCODING=B:YWJj"}) {
      const auto result = VCard::parse("BEGIN:VCARD\nVERSION:3.0\nFN:Jane\n" +
                                       field + "\nEND:VCARD");
      QVERIFY(!result.value("ok").toBool());
    }
  }

  void rejectPartialAndOversized() {
    QVERIFY(VCard::parse(card.repeated(500))["ok"].toBool());
    for (const auto &bad : QList<QByteArray>{
             "", "BEGIN:VCARD\nEND:VCARD", card + "BEGIN:VCARD",
             card + "garbage", card.repeated(501),
             QByteArray(8 * 1024 * 1024 + 1, ' '),
             "BEGIN:VCARD\nVERSION:4.0\nNOTE:" + QByteArray(65536, 'a') +
                 "\nFN:Name\nEND:VCARD",
             "BEGIN:VCARD\nVERSION:4.0\nFN:\xff\nEND:VCARD",
             "BEGIN:VCARD\nFN:No version\nEND:VCARD",
             "BEGIN:VCARD\nVERSION:4.0\nNOTE:No name\nEND:VCARD"}) {
      const auto result = VCard::parse(bad);
      QVERIFY(!result.value("ok").toBool());
      QVERIFY(result.value("cards").toList().isEmpty());
    }
  }
  void photos() {
    for (int width : {100, 2049}) {
      QImage image(width, 80, QImage::Format_RGB32);
      image.fill(Qt::blue);
      image.setText("metadata", "secret");
      QBuffer buffer;
      buffer.open(QIODevice::WriteOnly);
      QVERIFY(image.save(&buffer, "PNG"));
      const auto result = VCard::parse(
          "BEGIN:VCARD\nVERSION:4.0\nFN:Photo\nPHOTO:data:image/png;base64," +
          buffer.data().toBase64() + "\nEND:VCARD");
      QVERIFY(result.value("ok").toBool());
      const auto input = first(result);
      if (width > 2048) {
        QVERIFY(!input.contains("photo"));
        QVERIFY(!result["warning"].toString().isEmpty());
        continue;
      }
      for (int version : {3, 4}) {
        const auto data = VCard::write(input, version);
        const auto photo = first(VCard::parse(data)).value("photo").toString();
        QVERIFY(photo.startsWith("data:image/jpeg;base64,"));
        QVERIFY(photo.size() <= 16384);
        const auto image = QImage::fromData(
            QByteArray::fromBase64(photo.section(',', 1).toLatin1()), "JPEG");
        QCOMPARE(image.size(), QSize(192, 192));
        QVERIFY(image.text("metadata").isEmpty());
      }
    }
  }
};

QTEST_GUILESS_MAIN(VCardTest)
#include "vcard_test.moc"
