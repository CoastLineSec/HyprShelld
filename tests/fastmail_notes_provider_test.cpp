#include "accountsd/fastmail_note_mime.h"
#include "accountsd/fastmail_notes_provider.h"
#include "notepadd/editor_tabs.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cstring>

using HyprShelld::Accounts::FastmailNotesProvider;
namespace Mime = HyprShelld::Accounts::FastmailNoteMime;

namespace {
const QByteArray id = "d24af30b-d64f-47a2-9448-47fa73e085e2";
const QByteArray other = "37bdfb5c-3a93-41bd-a92d-3d3adbffc827";
const QByteArray list = R"({"op":"list"})";
const QByteArray get = R"({"op":"get","id":")" + id + R"(","etag":"79:8"})";
const QByteArray create =
    R"({"op":"create","uuid":")" + id + R"(","title":"Copy","content":"Plain\ntext"})";
const QByteArray fields =
    "HEADER.FIELDS (X-UNIFORM-TYPE-IDENTIFIER X-UNIVERSALLY-UNIQUE-IDENTIFIER)";
const QByteArray headers = "X-Uniform-Type-Identifier: com.apple.mail-note\r\n"
                           "X-Universally-Unique-Identifier: " +
                           id + "\r\n\r\n";
const QByteArray folder = "* LIST (\\HasNoChildren) \".\" \"INBOX.Notes\"\r\n";
const QByteArray validity = "* 9 EXISTS\r\n* OK [UIDVALIDITY 79] valid\r\n";
const QByteArray ok = "N3 OK [READ-ONLY] complete\r\n";

QByteArray header(int uid, const QByteArray &data) {
  return "* 1 FETCH (FLAGS (\\Seen \\Flagged) UID " + QByteArray::number(uid) + " BODY[" + fields +
         "]<0> {" + QByteArray::number(data.size()) + "}\r\n" + data + ")\r\n";
}

QByteArray body(const QByteArray &data) {
  const auto size = QByteArray::number(data.size());
  return "* 9 FETCH (RFC822.SIZE " + size + " BODY[]<0> {" + size + "}\r\n" + data +
         " FLAGS () UID 8)\r\n";
}

// A synchronous in-memory peer. Replies arrive independently of writes so tests
// can interrupt either side of the APPEND continuation.
class Peer final : public QIODevice {
public:
  Peer() { open(ReadWrite | Unbuffered); }
  bool isSequential() const override { return true; }
  qint64 bytesAvailable() const override { return incoming_.size(); }
  void reply(const QByteArray &bytes) {
    incoming_ += bytes;
    emit readyRead();
  }
  void greet() { reply("* OK [CAPABILITY IMAP4rev1] welcome\r\n"); }
  void login() {
    greet();
    reply("N1 OK login\r\n");
  }
  void examine(const QByteArray &name = folder) {
    login();
    reply(name + "N2 OK list\r\n");
    reply(validity + ok);
  }
  void beginAppend() {
    examine();
    reply("* SEARCH\r\nN4 OK checked\r\n");
  }
  QList<QByteArray> writes;

protected:
  qint64 writeData(const char *data, qint64 size) override {
    writes.append(QByteArray(data, size));
    return size;
  }
  qint64 readData(char *data, qint64 size) override {
    const auto count = qMin(size, incoming_.size());
    std::memcpy(data, incoming_.constData(), size_t(count));
    incoming_.remove(0, count);
    return count;
  }

private:
  QByteArray incoming_;
};

struct Trial {
  Peer peer;
  FastmailNotesProvider provider;
  QSignalSpy spy{&provider, &FastmailNotesProvider::finished};
  explicit Trial(const QByteArray &request, int timeout = 3000,
                 const QString &user = "test@example.invalid", const QString &secret = "a\\b\"c")
      : provider(&peer, timeout) {
    provider.start("https://unused.invalid", user, secret, request);
  }
  QJsonObject result() const {
    return spy.size() == 1 ? QJsonDocument::fromJson(spy.first().first().toByteArray()).object()
                           : QJsonObject{};
  }
  QString error() const { return result().value("error").toString(); }
};
} // namespace

class FastmailNotesProviderTest final : public QObject {
  Q_OBJECT

private slots:
  void validatesBeforeLogin() {
    for (const auto &command :
         {QByteArray(R"({"op":"delete"})"), QByteArray(R"({"op":"update"})"),
          QByteArray(R"({"op":"delete","op":"list"})"), QByteArray(get).replace("79:8", "79:8,9"),
          QByteArray(get).replace("79:8", "0:8"), QByteArray(get).replace(id, id + ":79:9"),
          QByteArray(create).replace(id, "bad"), QByteArray(create).replace("Copy", "X\\nBad")}) {
      Trial trial(command);
      QCOMPARE(trial.error(), "invalid");
      QVERIFY(trial.peer.writes.isEmpty());
    }
    Trial unsafe(list, 1000, "test@example.invalid", "unsafe\r\nLOGOUT");
    QCOMPARE(unsafe.error(), "invalid");
    Trial denied(list);
    denied.peer.greet();
    QCOMPARE(denied.peer.writes.first(), "N1 LOGIN \"test@example.invalid\" \"a\\\\b\\\"c\"\r\n");
    denied.peer.reply("N1 NO private account diagnostic\r\n");
    QCOMPARE(denied.result(), QJsonObject({{"error", "denied"}}));
  }

  void mailboxAndEpochRequired() {
    for (const auto &row : {QByteArray("* LIST () \"/\" \"MailNotes\"\r\n"),
                            QByteArray("* LIST (\\Noselect) \"/\" \"Notes\"\r\n"),
                            folder + "* LIST () \".\" \"Notes\"\r\n"}) {
      Trial trial(create);
      trial.peer.login();
      trial.peer.reply(row + "N2 OK list\r\n");
      QVERIFY(!trial.error().isEmpty());
      QCOMPARE(trial.peer.writes.size(), 2);
    }
    Trial missing(list);
    missing.peer.login();
    missing.peer.reply(folder + "N2 OK list\r\n" + ok);
    QCOMPARE(missing.error(), "invalid");
    Trial changed(QByteArray(get).replace("79:", "80:"));
    changed.peer.examine();
    QCOMPARE(changed.error(), "conflict");
    QCOMPARE(changed.peer.writes.size(), 3);
  }

  void inventorySeparatesCopiesAndSkipsMail() {
    Trial trial(list);
    auto &peer = trial.peer;
    peer.examine();
    QCOMPARE(peer.writes.at(1), "N2 LIST \"\" \"*Notes\"\r\n");
    QCOMPARE(peer.writes.at(2), "N3 EXAMINE \"INBOX.Notes\"\r\n");
    QCOMPARE(peer.writes.last(), "N4 UID SEARCH UNDELETED\r\n");
    peer.reply("* SEARCH 8 11 19\r\nN4 OK found\r\n");
    QCOMPARE(peer.writes.last(),
             "N5 UID FETCH 8,11,19 (UID FLAGS BODY.PEEK[" + fields + "]<0.16385>)\r\n");
    peer.reply(header(19, headers) + header(8, headers) + header(11, "\r\n"));
    QVERIFY(trial.spy.isEmpty());
    peer.reply("N5 OK complete\r\n");
    const auto result = trial.result().value("notes").toArray();
    QCOMPARE(result.size(), 2);
    QCOMPARE(result.first().toObject().value("id").toString(), QString::fromLatin1(id));
    QCOMPARE(result.first().toObject().value("etag").toString(), "79:8");
    QCOMPARE(result.last().toObject().value("id").toString(), QString::fromLatin1(id) + ":79:19");
    QCOMPARE(peer.writes.size(), 5);
  }

  void noPartialInventory() {
    for (const auto &reply :
         {QByteArray("N4 OK missing search\r\n"), QByteArray("* SEARCH 8 8\r\nN4 OK response\r\n"),
          QByteArray("* SEARCH 8 9\r\nN4 OK found\r\n") + header(8, headers) +
              "N5 OK missing uid\r\n",
          QByteArray("* SEARCH 8\r\nN4 OK found\r\n") + header(9, headers),
          QByteArray("* SEARCH 8\r\nN4 OK found\r\n") + header(8, QByteArray(16385, 'x'))}) {
      Trial trial(list);
      trial.peer.examine();
      trial.peer.reply(reply);
      QCOMPARE(trial.error(), "invalid");
      QVERIFY(!trial.result().contains("notes"));
    }
    Trial empty(list);
    empty.peer.examine("* LIST () \"/\" Notes\r\n");
    empty.peer.reply("* SEARCH\r\nN4 OK done\r\n");
    QCOMPARE(empty.result().value("notes"), QJsonValue(QJsonArray{}));
  }

  void batchesAreBoundedAndComplete() {
    Trial trial(list);
    auto &peer = trial.peer;
    peer.examine();
    QByteArray search = "* SEARCH";
    QByteArray batch;
    for (int i = 1; i <= 129; ++i) {
      search += ' ' + QByteArray::number(i);
      if (i <= 128)
        batch += header(i, headers);
    }
    peer.reply(search + "\r\nN4 OK found\r\n");
    QVERIFY(peer.writes.last().contains(",128 (UID FLAGS"));
    peer.reply(batch + "N5 OK first\r\n");
    QVERIFY(trial.spy.isEmpty());
    QVERIFY(peer.writes.last().startsWith("N6 UID FETCH 129 (UID FLAGS"));
    peer.reply(
        header(129, headers).replace("X-UNIFORM-TYPE-IDENTIFIER", "\"X-UNIFORM-TYPE-IDENTIFIER\"") +
        "N6 OK done\r\n");
    QCOMPARE(trial.result().value("notes").toArray().size(), 129);

    Trial oversized(list);
    oversized.peer.examine();
    oversized.peer.reply("* SEARCH" + QByteArray(" 1").repeated(10001) + "\r\n");
    QCOMPARE(oversized.error(), "invalid");
    QCOMPARE(oversized.peer.writes.size(), 4);
  }

  void fragmentedGetPreservesOriginal() {
    Trial trial(QByteArray(get).replace(id, id + ":79:8"));
    auto &peer = trial.peer;
    peer.examine("* LIST () \"/\" INBOX/Notes\r\n");
    QCOMPARE(peer.writes[2], "N3 EXAMINE \"INBOX/Notes\"\r\n");
    QCOMPARE(peer.writes.last(),
             "N4 UID FETCH 8 (UID FLAGS RFC822.SIZE BODY.PEEK[]<0.8388608>)\r\n");
    const auto raw = "Subject: Original\r\nContent-Type: text/plain\r\n" + headers +
                     "N4 OK fake reply\r\n* BYE\r\nhello\r\n";
    for (char c : body(raw))
      peer.reply(QByteArray(1, c));
    QVERIFY(trial.spy.isEmpty());
    peer.reply("N4 OK done\r\n");
    const auto note = trial.result().value("note").toObject();
    QCOMPARE(note.value("id").toString(), QString::fromLatin1(id) + ":79:8");
    QCOMPARE(note.value("etag").toString(), "79:8");
    QCOMPARE(note.value("title").toString(), "Original");
    QCOMPARE(note.value("favorite"), QJsonValue(false));
    QCOMPARE(note.value("readonly"), QJsonValue(false));
    QCOMPARE(QByteArray::fromBase64(note.value("original").toString().toLatin1()), raw);
  }

  void rejectsUnverifiedGet() {
    const auto raw = Mime::encode(QString::fromLatin1(id), "Test", "Hello");
    QVERIFY(!raw.isEmpty());
    for (const auto &reply : {body(raw).replace("UID 8", "UID 9"), body(raw).replace(id, other),
                              body(raw).replace("FLAGS ()", "FLAGS (\\Deleted)"),
                              body(raw).replace("RFC822.SIZE ", "RFC822.SIZE 2"),
                              QByteArray("* 1 FETCH (UID 8 BODY[]<0> {8388609}\r\n"),
                              QByteArray("N4 OK missing\r\n")}) {
      Trial trial(get);
      trial.peer.examine();
      trial.peer.reply(reply + "N4 OK fetched\r\n");
      QVERIFY(!trial.error().isEmpty());
      QVERIFY(!trial.result().contains("note"));
    }
  }

  void appendOnlyAfterCheckAndContinuation() {
    Trial trial(create);
    auto &peer = trial.peer;
    peer.beginAppend();
    QCOMPARE(peer.writes[3], "N4 UID SEARCH HEADER X-Universally-Unique-Identifier " + id + "\r\n");
    QCOMPARE(peer.writes.size(), 5);
    QVERIFY(!trial.provider.mutationSubmitted());
    peer.reply("+ Ready\r\n");
    QCOMPARE(peer.writes.size(), 6);
    QVERIFY(trial.provider.mutationSubmitted());
    const auto literal = peer.writes.last().chopped(2);
    QCOMPARE(peer.writes[4],
             "N5 APPEND \"INBOX.Notes\" (\\Seen) {" + QByteArray::number(literal.size()) + "}\r\n");
    QCOMPARE(Mime::identity(literal), QString::fromLatin1(id));
    QCOMPARE(Mime::decode(literal).value("content").toString(), "Plain\ntext");
    QVERIFY(trial.spy.isEmpty());
    peer.reply("N5 OK [APPENDUID 79 25] complete\r\n");
    QCOMPARE(trial.result(), QJsonObject({{"created", true}}));
    QCOMPARE(peer.writes.size(), 6);
  }

  void notepaddRoundTripAfterLostAcknowledgment() {
    QTemporaryDir home;
    QVERIFY(home.isValid());
    for (const auto *name : {"XDG_DATA_HOME", "XDG_STATE_HOME", "HOME", "XDG_RUNTIME_DIR"})
      QVERIFY(qputenv(name, home.path().toUtf8()));
    HyprShelld::EditorTabs tabs;
    auto *sync = tabs.noteSync();
    auto *library = tabs.library();
    QSignalSpy calls(sync, &HyprShelld::NoteSync::requested);
    auto reply = [&](const QByteArray &json) {
      QCOMPARE(calls.size(), 1);
      sync->complete(calls.takeFirst().at(0).toULongLong(), json);
    };
    auto request = [&]() {
      return calls.isEmpty() ? QByteArray{} : calls.first().at(3).toByteArray();
    };
    const auto accounts = R"([{"id":"d5c00d45-c181-40e0-aa6f-4bb06cf4a885","generation":"29252794-245c-402f-ae43-c1fb5308ec5a","label":"Example","provider":"fastmail"}])";
    auto inventory = [&]() {
      reply(accounts);
      Trial listing(request());
      listing.peer.examine();
      listing.peer.reply("* SEARCH 8\r\nN4 OK found\r\n" + header(8, headers) + "N5 OK complete\r\n");
      reply(QJsonDocument(listing.result()).toJson());
    };

    sync->start();
    inventory();
    const auto original = "Subject: Orchard\r\nContent-Type: multipart/related; boundary=m\r\n" +
                          headers + "--m\r\nContent-Type: text/html\r\n\r\n<b>Fruit</b>"
                          "<img src=\"cid:picture\">\r\n--m\r\nContent-Type: image/png\r\n"
                          "Content-ID: <picture>\r\nContent-Transfer-Encoding: base64\r\n\r\n"
                          "iVBORw0KGgo=\r\n--m--\r\n";
    Trial download(request());
    download.peer.examine();
    download.peer.reply(body(original) + "N4 OK fetched\r\n");
    reply(QJsonDocument(download.result()).toJson());
    QVERIFY(sync->select("29252794-245c-402f-ae43-c1fb5308ec5a"));
    QCOMPARE(library->count(), 1);
    auto first = [&]() {
      return library->data(library->index(0), library->roleNames().key("noteId")).toString();
    };
    QVERIFY(tabs.openNote(first()));
    auto *doc = tabs.current();
    QCOMPARE(doc->text(), "Fruit");
    QCOMPARE(doc->originalImages(), 1);
    doc->setText("Fresh <fruit>\nCafé");
    QVERIFY(sync->publish(doc->noteId(), doc->noteRevision()));
    inventory();
    Trial upload(request());
    upload.peer.beginAppend();
    upload.peer.reply("+ ready\r\n");
    QVERIFY(upload.provider.mutationSubmitted());
    const auto appended = upload.peer.writes.last().chopped(2);
    const auto newId = Mime::identity(appended).toLatin1();
    QVERIFY(!newId.isEmpty() && newId != id);
    upload.provider.cancel();
    reply(QJsonDocument(upload.result()).toJson());
    QCOMPARE(doc->syncState(), "uncertain");
    QCOMPARE(library->count(), 2);
    auto restored = library->read(first());
    QVERIFY(restored);
    const auto path = home.filePath("original.eml");
    QVERIFY(library->exportOriginal(restored->id, restored->revision, QUrl::fromLocalFile(path)));
    QFile exported(path);
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QCOMPARE(exported.readAll(), original);

    sync->sync();
    reply(accounts);
    Trial refreshed(request());
    refreshed.peer.examine();
    refreshed.peer.reply("* SEARCH 8 9\r\nN4 OK found\r\n" + header(8, headers) +
                         header(9, QByteArray(headers).replace(id, newId)) + "N5 OK done\r\n");
    reply(QJsonDocument(refreshed.result()).toJson());
    Trial confirm(request());
    confirm.peer.examine();
    QVERIFY(confirm.peer.writes.last().startsWith("N4 UID FETCH 9 "));
    confirm.peer.reply(body(appended).replace("UID 8)", "UID 9)") + "N4 OK fetched\r\n");
    reply(QJsonDocument(confirm.result()).toJson());
    QVERIFY(calls.isEmpty());
    QVERIFY(doc->syncState().isEmpty());
    QCOMPARE(doc->text(), "Fresh <fruit>\nCafé");
    QCOMPARE(doc->originalImages(), 0);
    QCOMPARE(library->count(), 2);
  }

  void collisionAndRevocationPreventUpload() {
    Trial collision(create);
    collision.peer.examine();
    collision.peer.reply("* SEARCH 7\r\nN4 OK found\r\n");
    QCOMPARE(collision.error(), "conflict");
    QCOMPARE(collision.peer.writes.size(), 4);
    Trial revoked(create);
    revoked.peer.beginAppend();
    revoked.provider.setAuthorized([] { return false; });
    revoked.peer.reply("+ ready\r\n");
    QCOMPARE(revoked.error(), "denied");
    QCOMPARE(revoked.peer.writes.size(), 5);
    QVERIFY(!revoked.provider.mutationSubmitted());
    Trial denied(create);
    denied.peer.beginAppend();
    denied.peer.reply("N5 NO [NOPERM] private error\r\n");
    QCOMPARE(denied.error(), "readonly");
    QVERIFY(!denied.provider.mutationSubmitted());
  }

  void noRetryAfterLostAcknowledgment() {
    Trial trial(create);
    trial.peer.beginAppend();
    trial.peer.reply("+ ready\r\n");
    trial.provider.cancel();
    trial.provider.cancel();
    trial.peer.reply("N5 OK too late\r\n");
    QCOMPARE(trial.error(), "uncertain");
    QCOMPARE(trial.peer.writes.size(), 6);
    QVERIFY(trial.provider.mutationSubmitted());

    Trial stalled(create, 60);
    stalled.peer.beginAppend();
    stalled.peer.reply("+ ready\r\n");
    QVERIFY(stalled.spy.wait(1500));
    QCOMPARE(stalled.error(), "uncertain");
    QCOMPARE(stalled.peer.writes.size(), 6);
  }
};

QTEST_GUILESS_MAIN(FastmailNotesProviderTest)
#include "fastmail_notes_provider_test.moc"
