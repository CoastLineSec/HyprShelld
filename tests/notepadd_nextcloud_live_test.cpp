#include "accountsd/nextcloud_notes_provider.h"
#include "accountsd/nextcloud_provider.h"
#include "notepadd/editor_tabs.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <memory>
#include <unistd.h>

using namespace HyprShelld;

namespace {
QString uuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

struct Client {
    const QString &password;
    QTemporaryDir home;
    const QString account = uuid(), generation = uuid();
    std::unique_ptr<EditorTabs> tabs;
    std::unique_ptr<QSignalSpy> requests;

    explicit Client(const QString &secret) : password(secret) {}

    NoteLibrary *library() const { return tabs->library(); }
    NoteSync *sync() const { return tabs->noteSync(); }
    TextDocument *current() const { return tabs->current(); }

    bool restart()
    {
        if (!home.isValid())
            return false;
        requests.reset();
        tabs.reset();
        // Open both stores in this client's home before dispatching any requests.
        for (const auto *name : {"XDG_DATA_HOME", "XDG_STATE_HOME", "XDG_CONFIG_HOME",
                                 "XDG_CACHE_HOME", "XDG_RUNTIME_DIR", "HOME"}) {
            if (qgetenv(name) != home.path().toUtf8() && !qputenv(name, home.path().toUtf8()))
                return false;
        }
        tabs = std::make_unique<EditorTabs>();
        tabs->startRecovery();
        if (!tabs->recoveryError().isEmpty() || !library()->open())
            return false;
        requests = std::make_unique<QSignalSpy>(sync(), &NoteSync::requested);
        sync()->start();
        return true;
    }

    bool openOnlyNote()
    {
        if (!sync()->select(generation) || library()->count() != 1)
            return false;
        const auto id = library()->data(library()->index(0), library()->roleNames().key("noteId")).toString();
        return tabs->openNote(id);
    }

    bool edit(const QString &body)
    {
        current()->setText(body);
        return tabs->flushNotes() && current()->syncState() == "queued";
    }

    bool remove()
    {
        const auto row = current()->savedNote();
        return tabs->deleteNote(row.id, row.revision);
    }
};
}

class NotepaddNextcloudLiveTest final : public QObject {
    Q_OBJECT

    QString server, user, revoked;
    QString createdId;
    bool exists = false;
    int creates = 0;

    // Use the real HTTPS provider. The fixture replaces only the account grant
    // and credential handoff, so neither a desktop bus nor a keyring is needed.
    QByteArray send(const QByteArray &request, const QString &password)
    {
        QNetworkAccessManager network;
        network.setProxy(QNetworkProxy::NoProxy);
        connect(&network, &QNetworkAccessManager::finished, this, [](QNetworkReply *reply) {
            const int http = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (http != 200)
                qInfo() << "HTTP status" << http << "Qt network result" << reply->error();
        });
        Accounts::NextcloudNotesProvider provider(&network, 30000);
        QSignalSpy result(&provider, &Accounts::NextcloudNotesProvider::finished);
        provider.start(server, user, password, request);
        if (result.isEmpty() && !result.wait(32000))
            return {};
        return result.first().first().toByteArray();
    }

    enum Connection { Online, Offline, Revoked, LoseCreateReply };

    bool exchange(Client &client, Connection link = Online)
    {
        auto *sync = client.sync();
        if (!sync->busy())
            sync->sync();
        bool listed = false;
        while (sync->busy()) {
            if (client.requests->size() != 1)
                return false;
            const auto call = client.requests->takeFirst();
            const auto token = call.at(0).toULongLong();
            const auto request = call.at(3).toByteArray();
            if (request.isEmpty()) {
                if (link == Offline) {
                    sync->complete(token, {});
                    return !sync->busy();
                }
                const QJsonObject grant{{"id", client.account}, {"generation", client.generation},
                                        {"label", "Test account"}};
                sync->complete(token, QJsonDocument(QJsonArray{grant}).toJson());
                continue;
            }

            if (call.at(1).toString() != client.account || call.at(2).toString() != client.generation)
                return false;
            const auto command = QJsonDocument::fromJson(request).object();
            const auto op = command["op"].toString();
            // Never fetch or mutate a note that did not originate in this run.
            if (op != "list" && (!listed || (op == "create" ? exists
                : createdId.isEmpty() || command["id"] != createdId)))
                return false;

            const auto reply = send(request, link == Revoked ? revoked : client.password);
            const auto data = QJsonDocument::fromJson(reply).object();
            const auto error = data.value("error").toString();
            if (link == Revoked) {
                if (op != "list" || error != "denied")
                    return false;
                sync->complete(token, reply);
                return !sync->busy() && client.requests->isEmpty();
            }
            if (data.isEmpty() || (!error.isEmpty() && !(op == "get" && !exists && error == "missing"))) {
                qWarning() << "Nextcloud operation failed" << op << error;
                return false;
            }
            if (op == "list") {
                const auto rows = data.value("notes").toArray();
                if (!data.value("notes").isArray() || rows.size() != (exists ? 1 : 0)
                    || (exists && rows.first().toObject()["id"] != createdId)) {
                    qWarning() << "Expected an empty disposable library or only this test's note.";
                    return false;
                }
                listed = true;
            } else if (op == "create") {
                ++creates;
                createdId = data.value("note").toObject()["id"].toString();
                if (createdId.isEmpty())
                    return false;
                exists = true;
                if (link == LoseCreateReply) {
                    sync->invalidate();
                    return true;
                }
            } else if (op == "delete") {
                if (!data.value("deleted").toBool())
                    return false;
                exists = false;
            }
            sync->complete(token, reply);
        }
        return listed && link == Online && sync->select(client.generation);
    }

private slots:
    void twoClients()
    {
        // Only accept an explicit loopback endpoint and a pipe or file containing
        // a single JSON object with the disposable user's credentials.
        server = NextcloudProvider::canonicalServer(qEnvironmentVariable("HYPRSHELLD_NOTES_TEST_URL"));
        QVERIFY(QUrl(server).host() == "127.0.0.1");
        QFile ca(qEnvironmentVariable("HYPRSHELLD_NOTES_TEST_CA"));
        QVERIFY(ca.open(QIODevice::ReadOnly));
        const auto certs = QSslCertificate::fromDevice(&ca);
        QVERIFY(!certs.isEmpty());
        const auto defaults = QSslConfiguration::defaultConfiguration();
        const auto reset = qScopeGuard([&] { QSslConfiguration::setDefaultConfiguration(defaults); });
        auto tls = defaults;
        tls.setCaCertificates(certs);
        QSslConfiguration::setDefaultConfiguration(tls);

        QFile input;
        QVERIFY(!isatty(STDIN_FILENO) && input.open(stdin, QIODevice::ReadOnly));
        QString firstPassword, secondPassword;
        const auto clear = qScopeGuard([&] {
            firstPassword.fill(QChar{});
            secondPassword.fill(QChar{});
            revoked.fill(QChar{});
        });
        {
            auto line = input.readLine(16384);
            const auto credentials = QJsonDocument::fromJson(line).object();
            line.fill('\0');
            user = credentials.value("user").toString();
            firstPassword = credentials.value("password").toString();
            secondPassword = credentials.value("secondPassword").toString();
            revoked = credentials.value("revokedPassword").toString();
            QVERIFY(!user.isEmpty() && !firstPassword.isEmpty() && !secondPassword.isEmpty());
            QVERIFY(firstPassword != secondPassword);
        }

        Client a(firstPassword), b(secondPassword);
        QVERIFY(a.restart());
        QVERIFY(b.restart());
        QVERIFY(exchange(a));
        QVERIFY(exchange(b));
        QCOMPARE(a.library()->count(), 0);
        QCOMPARE(b.library()->count(), 0);
        qInfo("Both clients connected to an empty Notes library");

        const QString title = "Notepadd " + uuid().left(8);
        const QString text = QStringLiteral("# Day trip\nCafé, 雪 and 🌱\n");
        QVERIFY(a.tabs->createNote(title, a.generation));
        QVERIFY(a.edit(text));
        QVERIFY(exchange(a));
        QCOMPARE(a.current()->syncState(), QString{});
        QVERIFY(exchange(b));
        QVERIFY(b.openOnlyNote());
        QCOMPARE(b.current()->text(), text);
        QCOMPARE(b.current()->title(), title);
        QVERIFY(a.current()->noteId() != b.current()->noteId());
        QCOMPARE(a.current()->savedNote().remote, b.current()->savedNote().remote);
        qInfo("Client A created a UTF-8 note and B opened it");

        const auto first = b.current()->savedNote();
        QVERIFY(b.tabs->pinNote(first.id, first.revision, true));
        QVERIFY(exchange(b));
        QVERIFY(exchange(a));
        QVERIFY(a.current()->savedNote().pinned);
        const auto pinned = b.current()->savedNote();
        QVERIFY(b.tabs->renameNote(pinned.id, pinned.revision, title + " revised"));
        QVERIFY(exchange(b));
        QVERIFY(exchange(a));
        QCOMPARE(a.current()->title(), title + " revised");
        qInfo("A received B's favorite and rename changes");

        const QString offline = text + "Saved offline\n";
        QVERIFY(b.edit(offline));
        QVERIFY(exchange(b, Offline));
        QVERIFY(b.restart());
        QVERIFY(exchange(b, Offline));
        QVERIFY(b.openOnlyNote());
        QCOMPARE(b.current()->text(), offline);
        QCOMPARE(b.current()->syncState(), "queued");
        if (!revoked.isEmpty()) {
            QVERIFY(exchange(b, Revoked));
            QCOMPARE(b.current()->text(), offline);
            QCOMPARE(b.current()->syncState(), "queued");
            qInfo("The server rejected a revoked credential and B retained its queued text");
        }
        QVERIFY(exchange(b));
        QCOMPARE(b.current()->syncState(), QString{});
        QVERIFY(exchange(a));
        QCOMPARE(a.current()->text(), offline);
        qInfo("B restarted without Online Accounts and synchronized its queued edit on reconnect");

        QVERIFY(a.edit("Server version"));
        QVERIFY(b.edit("Offline conflict"));
        QVERIFY(exchange(a));
        QVERIFY(exchange(b));
        QCOMPARE(b.current()->text(), "Offline conflict");
        QVERIFY(b.current()->collection().isEmpty());
        QVERIFY(b.current()->title().contains("(conflict)"));
        QVERIFY(b.openOnlyNote());
        QCOMPARE(b.current()->text(), "Server version");
        QCOMPARE(creates, 1);
        qInfo("A and B changed the same note, both versions survived");

        // Deleting an out-of-date cached copy must not discard a newer edit.
        QVERIFY(b.remove());
        QVERIFY(exchange(b, Offline));
        QVERIFY(a.edit("Changed before deletion"));
        QVERIFY(exchange(a));
        QVERIFY(b.restart());
        QVERIFY(exchange(b));
        QVERIFY(b.openOnlyNote());
        QCOMPARE(b.current()->text(), "Changed before deletion");
        QCOMPARE(b.current()->syncState(), QString{});
        qInfo("A newer server edit cancelled B's queued deletion after a restart");

        QVERIFY(b.remove());
        QVERIFY(exchange(b));
        QVERIFY(exchange(a));
        QCOMPARE(a.library()->count(), 0);
        QCOMPARE(b.library()->count(), 0);
        QVERIFY(b.sync()->select({}));
        QCOMPARE(b.library()->count(), 1);
        qInfo("Deletion propagated to A and B kept its local conflict copy");

        QVERIFY(b.tabs->createNote(title, b.generation));
        QVERIFY(b.edit("Pending acknowledgement"));
        const auto localId = b.current()->noteId();
        QVERIFY(exchange(b, LoseCreateReply));
        QVERIFY(b.restart());
        QVERIFY(exchange(b));
        const auto pending = b.library()->read(localId);
        QVERIFY(pending && pending->state == "uncertain");
        QVERIFY(b.sync()->keepUncertain(localId, pending->revision));
        QVERIFY(exchange(b));
        QVERIFY(exchange(a));
        QVERIFY(a.openOnlyNote());
        QCOMPARE(a.current()->text(), "Pending acknowledgement");
        QCOMPARE(creates, 2);
        QVERIFY(a.remove());
        QVERIFY(exchange(a));
        QVERIFY(exchange(b));
        QCOMPARE(b.library()->count(), 0);
        QVERIFY(!exists);
        qInfo("Lost delivery acknowledgement did not duplicate the note, final inventory is empty");
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsEmpty("HYPRSHELLD_NOTES_TEST_URL"))
        return 77;
    NotepaddNextcloudLiveTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "notepadd_nextcloud_live_test.moc"
