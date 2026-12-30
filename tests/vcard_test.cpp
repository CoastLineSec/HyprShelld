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
  void providerLabels() {
    const auto read = [](const QByteArray &fields) {
      return VCard::readProvider("BEGIN:VCARD\r\nVERSION:4.0\r\nUID:one\r\n" +
                                 fields + "\r\nEND:VCARD\r\n");
    };
    for (const auto *line : {"FN:local@example.test\r\nN:;;;;\r\nEMAIL:local@example.test",
                             "FN:123\r\nTEL:123", "NICKNAME:Only", "N:;;Only;;",
                             "N:;;;Only;", "N:;;;;Only", "FN:Only", "ORG:Only"}) {
      const auto record = read(line);
      QVERIFY(!record.value("skipped").toBool());
      QVERIFY(!record.value("incomplete").toBool());
      QVERIFY(!record.value("card").toMap().isEmpty());
    }
    for (const auto *line : {"NOTE:Only", "ADR:;;Only;;;;", "BDAY:20010101",
                             "URL:https://example.test"})
      QVERIFY(read(line).value("skipped").toBool());
  }

  void providerExtensions() {
    QImage image(40, 36, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    QBuffer buffer;
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "PNG"));
    const QByteArray extensions =
        "item9.EMAIL;TYPE=INTERNET;X-PRIVATE=1:test@example.test\r\n"
        "item9.X-ABLabel:_$!<Studio>!$_\r\n"
        "X-APPLE-EXTRA;INDEX=1:opaque\\,value\r\n"
        "PHOTO;ENCODING=b;TYPE=PNG:" +
        buffer.data().toBase64();
    const auto raw = "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:person\r\nFN:Alex\r\n" +
                     extensions + "\r\nEND:VCARD\r\n";
    auto contact = first(VCard::parse(raw));
    QVERIFY(contact.contains("photo"));
    QCOMPARE(contact.value("emails").toList().value(0).toMap(),
             row("test@example.test", "Studio"));
    contact["notes"] = "Edited";
    contact["privateNote"] = "private";
    auto updated = VCard::writeProvider(contact, 4, raw, {});
    QVERIFY(updated.replace("\r\n ", "").contains(extensions));
    QVERIFY(updated.contains("NOTE:Edited"));
    QVERIFY(!updated.contains("private"));
    for (const QByteArray kind :
         {"KIND:Group ", "X-ADDRESSBOOKSERVER-KIND:group",
          "MEMBER:urn:uuid:test", "X-ADDRESSBOOKSERVER-MEMBER:person"}) {
      auto group = raw;
      group.replace("END:VCARD", kind + "\r\nEND:VCARD");
      QVERIFY(VCard::providerIdentity(group).value("group").toBool());
      QVERIFY(VCard::writeProvider(contact, 3, group, {}).isEmpty());
    }
  }

  void repeatedProviderFields_data() {
    QTest::addColumn<QString>("edit");
    for (const auto *field : {"notes", "jobTitle", "organization", "rename",
                              "remove", "clear", "unrelated"})
      QTest::newRow(field) << QString::fromLatin1(field);
  }

  void repeatedProviderFields() {
    QFETCH(QString, edit);
    const QByteArray notes = "a.NOTE:Previous\\, note\r\na.X-ABLabel:Home\r\n";
    const QByteArray title = "b.TITLE:Previous title\r\nb.X-ABLabel:Other\r\n";
    const QByteArray group = "c.ORG:Old\\; name;One;Two\r\nc.X-ABLabel:Earlier\r\n";
    const QByteArray extra = "X-DEPARTMENT:Three\r\n";
    for (bool firstExtra : {false, true}) {
      const auto departments = (firstExtra ? extra + group : group + extra) +
                               "ORG:Current;Four;Five\r\n";
      const auto raw = "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:test\r\nFN:Label\r\n" +
                       notes + title + departments +
                       "NOTE:Current note\r\nTITLE:Current title\r\nEND:VCARD\r\n";
      auto input = first(VCard::parse(raw));
      auto fields = input.value("details").toList();
      QCOMPARE(fields.size(), 5);
      if (edit == "rename") {
        auto last = fields.last().toMap();
        last["value"] = "Six";
        fields.last() = last;
      } else if (edit == "remove") {
        fields.removeAt(1);
        fields.removeLast();
      } else if (edit == "clear") {
        input["notes"] = input["jobTitle"] = input["organization"] = "";
        fields.clear();
      } else if (edit == "unrelated") {
        input["firstName"] = "Edited";
      } else {
        input[edit] = "Edited";
      }
      input["details"] = fields;
      auto result = VCard::writeProvider(input, 3, raw, {});
      const auto output = first(VCard::parse(result));
      result.replace("\r\n ", "");
      QVERIFY(result.contains(notes) && result.contains(title));
      QVERIFY(result.contains("c.X-ABLabel:Earlier"));
      QVERIFY(result.contains("c.ORG:Old\\; name"));
      if (edit == "notes" || edit == "jobTitle" || edit == "unrelated")
        QVERIFY(result.contains(departments));
      if (edit == "clear") {
        QVERIFY(output.value("notes") == "Previous, note");
        QVERIFY(output.value("jobTitle") == "Previous title");
        QVERIFY(output.value("organization") == "Old; name");
      } else {
        for (const auto *key : {"jobTitle", "notes", "organization"})
          QVERIFY(output.value(key) == input.value(key));
      }
      QVERIFY(output.value("details").toList() == fields);
    }
  }

  void unshownPhotosStayOnTheServer() {
    const auto photo = [](int width, Qt::GlobalColor color) {
      QImage image(width, 16, QImage::Format_RGB32);
      image.fill(color);
      QBuffer buffer;
      buffer.open(QIODevice::WriteOnly);
      if (!image.save(&buffer, "PNG"))
        return QByteArray{};
      return "PHOTO;ENCODING=b;TYPE=PNG:" + buffer.data().toBase64() + "\r\n";
    };
    const auto original = photo(16, Qt::blue);
    const auto second = photo(16, Qt::red);
    const QByteArray prefix = "BEGIN:VCARD\r\nVERSION:3.0\r\nUID:one\r\nFN:Label\r\n";
    const QByteArray end = "END:VCARD\r\n";
    const auto chosen = first(VCard::parse(prefix + photo(16, Qt::green) + end)).value("photo");
    QVERIFY(!chosen.toString().isEmpty());
    const QByteArray hidden = "item7.PHOTO;VALUE=URI:https://example.test/icon\r\n"
                              "item7.X-ABLabel:Other\r\nPHOTO:\r\n"
                              "PHOTO:data:image/webp;base64,UklGRg==\r\n" +
                              photo(3000, Qt::yellow);
    for (const bool shown : {false, true}) {
      const auto raw = prefix + hidden + (shown ? original + second : QByteArray{}) + end;
      const auto record = VCard::readProvider(raw);
      QVERIFY(!record.value("incomplete").toBool());
      auto card = record.value("card").toMap();
      QCOMPARE(card.contains("photo"), shown);
      card["notes"] = "Edit";
      auto kept = VCard::writeProvider(card, 3, raw, {});
      QVERIFY(kept.replace("\r\n ", "").contains(hidden));
      if (shown)
        QVERIFY(kept.contains(original + second));
      card["photo"] = chosen;
      auto replaced = VCard::writeProvider(card, 3, raw, {});
      QVERIFY(first(VCard::parse(replaced)).value("photo") == chosen);
      replaced.replace("\r\n ", "");
      QVERIFY(replaced.contains(hidden));
      QVERIFY(replaced.indexOf("PHOTO;ENCODING=b;TYPE=JPEG:") < replaced.indexOf(hidden));
      QVERIFY(!replaced.contains(original));
      QCOMPARE(replaced.contains(second), shown);
      card["photo"] = "";
      auto cleared = VCard::writeProvider(card, 3, raw, {});
      cleared.replace("\r\n ", "");
      QVERIFY(cleared.contains(hidden));
      QVERIFY(!cleared.contains(original));
      QCOMPARE(cleared.contains(second), shown);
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
