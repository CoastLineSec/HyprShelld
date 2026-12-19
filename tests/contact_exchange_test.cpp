#include "contacts/contact_exchange_client.h"
#include "contactsd/contact_store.h"
#include "contacts/mail_handoff.h"
#include "contactsd/protocol.h"
#include <QUuid>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <sys/stat.h>

using namespace HyprShelld::Contacts;

class ExchangeTest : public QObject {
    Q_OBJECT
private slots:
    void mailValidation()
    {
        QVariantMap base{{"profile", QString(64, 'a')}, {"token", QUuid::createUuid().toString()},
                         {"label", "Personal"}, {"action", "add"}, {"mailbox", "Avery <avery@example.test>"}};
        QCOMPARE(emailReview(encode(base)).value("address").toString(), "avery@example.test");
        for (const auto &address : {"a@b.test, c@d.test", "Avery", "a@b.test\nBcc:x@y.test"}) {
            base["mailbox"] = address;
            QVERIFY(emailReview(encode(base)).isEmpty());
        }
        base["action"] = "import";
        base["vcard"] = "!!";
        QVERIFY(emailReview(encode(base)).isEmpty());
        base["vcard"] = QString::fromLatin1(QByteArray("card").toBase64());
        QCOMPARE(emailReview(encode(base)).value("vcard").toByteArray(), "card");
        base["action"] = "access";
        QVERIFY(!emailReview(encode(base)).contains("mailbox"));
        base["profile"] = "";
        QVERIFY(emailReview(encode(base)).isEmpty());
    }

    void reviewAndRecovery()
    {
        QTemporaryDir dir;
        ContactStore store(dir.filePath("local"));
        ContactExchangeClient client([&](const QVariantMap &op) { return store.request(op); });
        QSignalSpy replies(&client, &ContactExchangeClient::finished);
        auto result = [&replies] {
            if (replies.isEmpty() && !replies.wait(5000))
                return QVariantMap{};
            return replies.takeFirst().last().toMap();
        };
        auto okay = [&] { return result().value("ok").toBool(); };
        auto path = [&](const QString &name) { return QUrl::fromLocalFile(dir.filePath(name)); };
        const auto vcf = path("one.vcf"), json = path("book.json");
        const QVariantMap one{{"firstName", "First"}, {"privateNote", "secret"}};
        const QVariantMap other{{"firstName", "Second"}};
        QVERIFY(client.saveCard(vcf, one, 4, false).value("ok").toBool());
        QFile file(vcf.toLocalFile());
        QVERIFY(file.open(QFile::ReadOnly));
        QVERIFY(!file.readAll().contains("secret"));
        QVERIFY(!(file.permissions() & (QFile::ReadGroup | QFile::ReadOther)));
        file.close();
        QVERIFY(client.saveCard(vcf, other, 3, false).value("exists").toBool());
        QVERIFY(file.open(QFile::Append));
        QCOMPARE(file.write("\n"), 1);
        file.close();
        QVERIFY(client.saveCard(vcf, other, 3, true).value("exists").toBool());
        QVERIFY(client.saveCard(vcf, one, 3, true).value("ok").toBool());
        client.previewMail("BEGIN:VCARD\r\nVERSION:3.0\r\nFN:Mail\r\nEND:VCARD\r\n");
        QVERIFY(okay());
        client.cancel();
        client.previewImport(vcf);
        auto preview = result();
        QVERIFY2(preview.value("ok").toBool(), qPrintable(preview.value("error").toString()));
        QVERIFY(!preview.contains("token"));
        client.cancel();
        client.applyImport(true);
        QVERIFY(!okay());
        client.previewImport(vcf);
        QVERIFY(okay());
        QVERIFY(file.remove());
        QVERIFY(client.saveCard(vcf, other, 4, false).value("ok").toBool());
        client.applyImport(true);
        QCOMPARE(result().value("imported").toInt(), 1);
        client.applyImport(false);
        QVERIFY(!okay());
        client.backup(json, false);
        QVERIFY(okay());
        QFile saved(json.toLocalFile());
        QVERIFY(saved.open(QFile::ReadOnly));
        const auto bytes = saved.readAll();
        QVERIFY(bytes.contains("First"));
        QVERIFY(!bytes.contains("Second"));
        saved.close();
        client.previewRestore(json);
        auto review = result();
        QCOMPARE(review.value("total").toInt(), 1);
        QVERIFY(!review.contains("backup"));
        client.applyRestore();
        QVERIFY(okay());
        QVERIFY(saved.open(QFile::WriteOnly));
        saved.write("{\"cards\":[],\"cards\":[]}");
        saved.close();
        client.previewRestore(json);
        QVERIFY(!okay());
        client.applyRestore();
        QVERIFY(!okay());
        QVERIFY(file.link(dir.filePath("link.vcf")));
        QVERIFY(!client.saveCard(path("link.vcf"), other, 4, true).value("ok").toBool());
        QCOMPARE(mkfifo(QFile::encodeName(dir.filePath("pipe.vcf")).constData(), 0600), 0);
        for (const auto &url : {path("pipe.vcf"), path("link.vcf"), QUrl("https://example.invalid/file.vcf")}) {
            client.previewImport(url);
            QVERIFY(!okay());
        }
    }
};

QTEST_GUILESS_MAIN(ExchangeTest)
#include "contact_exchange_test.moc"
