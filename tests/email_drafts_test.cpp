#include "email/email_client.h"
#include "email/email_format_editor.h"
#include <QTextCursor>
#include <QTextDocument>
#include "email/draft_message.h"
#include "email/mailto_link.h"
#include "emaild/email_engine_service.h"

#include <QClipboard>
#include <QDateTime>
#include <QTimeZone>
#include <QDBusConnection>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <memory>

using namespace HyprShelld;
using namespace HyprShelld::Emaild;
using namespace Qt::StringLiterals;

namespace {

QString id()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

// ListView delegates live in the visual tree below its content item.
QQuickItem *visualChild(QQuickItem *root, QStringView name)
{
    if (root->objectName() == name)
        return root;
    for (auto *item : root->childItems()) {
        if (auto *found = visualChild(item, name))
            return found;
    }
    return nullptr;
}

} // namespace

class RevealProbe final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")
public:
    QStringList uris;
    QUrl folder;
    int requests = 0;
    Q_INVOKABLE void openFolder(const QUrl &url) { folder = url; }

public slots:
    void ShowItems(const QStringList &items, const QString &)
    {
        uris = items;
        ++requests;
    }
};

class ContactReviewProbe final : public QObject {
    Q_OBJECT
public:
    QByteArray received;
    Q_INVOKABLE bool importCard(const QByteArray &data) { received = data; return true; }
};

class EmailDraftsTest final : public QObject {
    Q_OBJECT

private slots:
    void contactAttachments()
    {
        const auto card = QByteArray("BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Sample\r\nEND:VCARD\r\n");
        EmailAttachments files;
        ContactReviewProbe receiver;
        const auto scope = u"profile"_s;
        const auto draft = QUuid::createUuid().toString(QUuid::WithoutBraces);
        files.begin(scope, draft);
        QVERIFY(!files.attachContact(u"other"_s, draft, card));
        QVERIFY(!files.attachContact(scope, u"other"_s, card));
        QVERIFY(!files.attachContact(scope, draft, "other"));
        QVERIFY(!files.attachContact(scope, draft, "BEGIN:VCARD\n" + QByteArray(65536,'x') + "\nEND:VCARD"));
        QVERIFY(files.attachContact(scope, draft, card));
        QVERIFY(!files.attachContact(scope, draft, card));
        const auto copies = files.forSave(scope, draft);
        QVERIFY(copies && copies->size() == 1);
        QCOMPARE(copies->first().toMap()["data"].toByteArray(), card);
        QCOMPARE(files.items().first().toMap()["name"].toString(), u"contact.vcf"_s);
        const auto id = files.items().first().toMap()["id"].toString();
        QVERIFY(!files.reviewContact(id, &receiver));
        QSignalSpy previews(&files, &EmailAttachments::previewReady);
        files.preview(id);
        QTRY_COMPARE(previews.size(), 1);
        QCOMPARE(previews.first()[1].toMap()["kind"].toString(), u"vcard"_s);
        QVERIFY(!files.reviewContact(u"other"_s, &receiver));
        QVERIFY(receiver.received.isEmpty());
        QVERIFY(files.reviewContact(id, &receiver));
        QCOMPARE(receiver.received, card);
        QVERIFY(!files.reviewContact(id, &receiver));
        files.preview(id);
        QTRY_COMPARE(previews.size(), 2);
        files.clear();
        QVERIFY(!files.reviewContact(id, &receiver));
    }

    void formatSelection();
    void formatterDestroyedFirst_data();
    void formatterDestroyedFirst();
    void documentDestroyedFirst();
    void previewIntake();
    void attachmentIntake();
    void attachmentSaving();
    void showSavedAttachments();
    void replyThroughReader_data();
    void replyThroughReader();
    void mailtoThroughWindow_data()
    {
        QTest::addColumn<bool>("contact");
        QTest::newRow("link") << false;
        QTest::newRow("contact") << true;
    }
    void mailtoThroughWindow();
    void templatesThroughWindow();
    void scheduledThroughWindow_data()
    {
        QTest::addColumn<QString>("disconnect");
        QTest::newRow("schedule") << QString{};
        QTest::newRow("engine-lost") << u"engine"_s;
        QTest::newRow("access-lost") << u"access"_s;
    }
    void scheduledThroughWindow();
    void outboxAcrossWindows();
    void recoverAcrossWindows();
};

void EmailDraftsTest::formatSelection()
{
    QTextDocument document;
    document.setPlainText(u"Test 🌿 ok"_s);
    document.documentLayout();
    EmailFormatEditor format(&document, {}, this);
    QVERIFY(!format.toggle(-1, 2, 1));
    QVERIFY(!format.toggle(0, 6, 1)); // Surrogate pair.
    QVERIFY(format.toggle(0, 4, 1));
    QVERIFY(format.toggle(2, 7, 2));
    QCOMPARE(format.formatting(), u"[[0,2,1],[2,2,3],[4,3,2]]"_s);
    QCOMPARE(format.styles(0, 4), 1);
    QCOMPARE(format.styles(2, 3), 3);
    QVERIFY(format.toggle(2, 7, 2));
    QCOMPARE(format.formatting(), u"[[0,4,1]]"_s);
    QTextCursor cursor(&document);
    cursor.insertText(u"Hi "_s);
    QCOMPARE(format.formatting(), u"[[3,4,1]]"_s);
    cursor.setPosition(4);
    cursor.insertText(u"XX"_s);
    QCOMPARE(format.formatting(), u"[[3,6,1]]"_s);
    document.undo();
    QCOMPARE(format.formatting(), u"[[3,4,1]]"_s);
    cursor.setPosition(3);
    cursor.setPosition(7, QTextCursor::KeepAnchor);
    cursor.insertText(u"Check"_s);
    QCOMPARE(format.formatting(), u"[[3,5,1]]"_s);
    cursor.setPosition(3);
    cursor.setPosition(8, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    QVERIFY(format.formatting().isEmpty());
    document.undo();
    QCOMPARE(format.formatting(), u"[[3,5,1]]"_s);
    document.redo();
    QVERIFY(format.formatting().isEmpty());
    document.undo();
    document.undo();
    QCOMPARE(format.formatting(), u"[[3,4,1]]"_s);
    QVERIFY(format.toggle(4, 5, 0));
    QCOMPARE(format.formatting(), u"[[3,1,1],[5,2,1]]"_s);
    format.clear();
    QVERIFY(format.formatting().isEmpty());
    QCOMPARE(document.toPlainText(), u"Hi Test 🌿 ok"_s);
}

void EmailDraftsTest::formatterDestroyedFirst_data()
{
    QTest::addColumn<bool>("apply");
    QTest::addColumn<bool>("clear");
    QTest::newRow("formatted") << true << false;
    QTest::newRow("cleared") << true << true;
    QTest::newRow("plain") << false << false;
}

void EmailDraftsTest::formatterDestroyedFirst()
{
    QFETCH(bool, apply);
    QFETCH(bool, clear);
    QTextDocument document;
    document.setPlainText(u"Before"_s);
    document.documentLayout();
    auto editor = std::make_unique<EmailFormatEditor>(&document, QString{}, nullptr);
    QTextCursor cursor(&document);
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(u" after"_s);
    if (apply)
        QVERIFY(editor->toggle(0, 6, 1));
    if (clear)
        editor->clear();
    QSignalSpy changes(editor.get(), &EmailFormatEditor::changed);
    const int steps = document.availableUndoSteps();
    editor.reset();
    QCOMPARE(changes.size(), 0);
    QCOMPARE(document.toPlainText(), u"Before after"_s);
    QCOMPARE(document.availableUndoSteps(), steps);
    document.undo();
    QCOMPARE(document.toPlainText(), u"Before"_s);
    document.redo();
    QCOMPARE(document.toPlainText(), u"Before after"_s);
}

void EmailDraftsTest::documentDestroyedFirst()
{
    auto document = std::make_unique<QTextDocument>();
    document->setPlainText(u"Text"_s);
    document->documentLayout();
    EmailFormatEditor editor(document.get(), u"[[0,4,2]]"_s, this);
    QSignalSpy changes(&editor, &EmailFormatEditor::changed);
    document.reset();
    QVERIFY(!editor.document());
    QCOMPARE(changes.size(), 0);
}

void EmailDraftsTest::previewIntake()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QFile message(folder.filePath(u"notes.EML"_s));
    QVERIFY(message.open(QIODevice::WriteOnly));
    const auto text = QString(16383, u'x') + u"🫖 More text"_s;
    const auto body = "From: Avery <avery@example.test>\nBcc: private@example.test\n"
                      "Subject: <b>Notes</b>\nContent-Type: text/plain; charset=utf-8\n\n"_ba + text.toUtf8();
    QCOMPARE(message.write(body), body.size());
    message.close();
    const auto url = QUrl::fromLocalFile(message.fileName());
    const auto link = folder.filePath(u"link.eml"_s);
    QVERIFY(QFile::link(message.fileName(), link));
    QFile large(folder.filePath(u"large.eml"_s));
    QVERIFY(large.open(QFile::WriteOnly));
    QVERIFY(large.resize(DraftMessage::maxBytes + 1));
    large.close();

    EmailMessagePreview preview;
    for (const auto &bad : {QUrl(u"https://example.test/mail.eml"_s), QUrl(u"file://host/file.eml"_s),
                            QUrl::fromLocalFile(link), QUrl::fromLocalFile(large.fileName()),
                            QUrl::fromLocalFile(folder.path()), QUrl::fromLocalFile(folder.filePath(u"missing.eml"_s)),
                            QUrl(url.toString() + u"?other=mail.eml"_s)}) {
        preview.openMessage(bad);
        QTRY_VERIFY(!preview.loading());
        QVERIFY(!preview.error().isEmpty());
        QVERIFY(preview.fields().isEmpty());
        QVERIFY(!preview.draft());
    }
    preview.openMessage(url);
    preview.clear();
    QVERIFY(!preview.loading());
    QVERIFY(!preview.draft());
    preview.openMessage(url);
    QVERIFY(!preview.draft());
    QTRY_VERIFY(!preview.loading());
    QVERIFY2(preview.error().isEmpty(), qPrintable(preview.error()));
    QCOMPARE(preview.fields().value("subject").toString(), u"<b>Notes</b>"_s);
    QVERIFY(preview.fields().value("truncated").toBool());
    QCOMPARE(preview.fields().value("plainBody").toString(), text.left(16383));
    QVERIFY(!preview.fields().contains("bcc"));
    QVERIFY(preview.fields().contains("from"));
    QVERIFY(message.remove());
    const auto draft = preview.draft();
    QVERIFY(draft);
    QCOMPARE(draft->value("plainBody").toString(), text);
    QVERIFY(draft->value("bcc").toString().isEmpty());
    QVERIFY(!draft->contains("from"));

    QFile html(folder.filePath(u"receipt.eml"_s));
    QVERIFY(html.open(QIODevice::WriteOnly));
    const auto source = "Content-Type: text/html; charset=UTF-8\nBcc: private@example.test\n\n"
                        "<h2>Receipt</h2><p>Paid</p><img src='https://example.test/track'>"_ba;
    QCOMPARE(html.write(source), source.size());
    html.close();
    preview.openMessage(QUrl::fromLocalFile(html.fileName()));
    QTRY_VERIFY(!preview.loading());
    QVERIFY(preview.error().isEmpty());
    QVERIFY(preview.fields().value("htmlText").toString().contains("<h2>Receipt</h2>"));
    QVERIFY(!preview.fields().value("htmlText").toString().contains("track"));
    const auto imported = preview.draft();
    QVERIFY(imported);
    QVERIFY(!imported->contains("htmlText"));
    QVERIFY(imported->value("bcc").toString().isEmpty());
    QCOMPARE(imported->value("plainBody").toString(), u"Receipt\nPaid"_s);
    preview.clear();
    QVERIFY(!preview.draft());
}

void EmailDraftsTest::attachmentIntake()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    auto makeFile = [&](const QString &name, const QByteArray &data) {
        QFile file(temporary.filePath(name));
        if (!file.open(QFile::WriteOnly) || file.write(data) != data.size())
            return QUrl{};
        return QUrl::fromLocalFile(file.fileName());
    };
    EmailAttachments files;
    files.begin(id(), id());
    QSignalSpy changes(&files, &EmailAttachments::edited);
    QSignalSpy previews(&files, &EmailAttachments::previewReady);
    const auto notes = makeFile(u"notes ☕.txt"_s, "<b>plain</b>\n");
    const auto binary = makeFile(u"sample.bin"_s, QByteArray("x\0y", 3));
    const auto link = temporary.filePath(u"link"_s);
    QVERIFY(QFile::link(notes.toLocalFile(), link));
    QFile large(temporary.filePath(u"large"_s));
    QVERIFY(large.open(QFile::WriteOnly));
    QVERIFY(large.resize(files.byteLimit() + 1));
    large.close();
    for (const auto &bad : {QUrl(u"https://example.test/notes"_s),
                            QUrl::fromLocalFile(link), QUrl::fromLocalFile(large.fileName()),
                            QUrl::fromLocalFile(temporary.path()), QUrl::fromLocalFile(temporary.filePath(u"missing"_s))}) {
        files.addFiles({notes, bad});
        QTRY_VERIFY(!files.importing());
        QVERIFY(!files.error().isEmpty());
        QCOMPARE(changes.count(), 0);
        QVERIFY(files.items().isEmpty());
    }
    files.addFiles(QList<QUrl>(files.fileLimit() + 1, notes));
    QVERIFY(!files.error().isEmpty());
    QVERIFY(!files.importing());
    files.addFiles({notes});
    files.cancelImport();
    const QByteArray prefix(16 * 1024 - 1, 'a');
    const auto longText = makeFile(u"long.txt"_s, prefix + u"☕ more"_s.toUtf8());
    files.addFiles({notes, binary, makeFile(u"empty.txt"_s, {}), longText,
                    makeFile(u"document.pdf"_s, "%PDF-1.7\n")});
    QTRY_COMPARE(changes.size(), 1);
    const auto items = files.items();
    QCOMPARE(items.size(), 5);
    QCOMPARE(items.first().toMap().value(u"name"_s).toString(), u"notes ☕.txt"_s);
    QVERIFY(!items.first().toMap().contains(u"data"_s));
    QVERIFY(QFile::remove(notes.toLocalFile()));
    for (int i = 0; i < items.size(); ++i) {
        files.preview(items[i].toMap().value(u"id"_s).toString());
        QTRY_COMPARE(previews.size(), 1);
        const auto preview = previews.takeFirst()[1].toMap();
        if (i == 0)
            QCOMPARE(preview.value(u"text"_s).toString(), u"<b>plain</b>\n"_s);
        else if (i == 3) {
            QVERIFY(preview.value(u"truncated"_s).toBool());
            QCOMPARE(preview.value(u"text"_s).toString(), QString::fromUtf8(prefix));
        } else if (i == 4)
            QVERIFY(!preview.value(u"error"_s).toString().isEmpty());
        else
            QVERIFY(preview.isEmpty());
    }
    files.clear();
    QVERIFY(files.items().isEmpty());
}

void EmailDraftsTest::showSavedAttachments()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto service = u"org.freedesktop.FileManager1"_s;
    const auto path = u"/org/freedesktop/FileManager1"_s;
    auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"attachments-probe"_s);
    RevealProbe probe;
    QVERIFY(bus.registerObject(path, &probe, QDBusConnection::ExportAllSlots));
    QDesktopServices::setUrlHandler("file", &probe, "openFolder");
    const auto cleanup = qScopeGuard([&] {
        QDesktopServices::unsetUrlHandler("file");
        bus.unregisterService(service);
        bus.unregisterObject(path);
    });
    QVERIFY(bus.registerService(service));

    const auto name = u"100% ☕.txt"_s;
    const auto duplicate = u"100% ☕ (2).txt"_s;
    const auto destination = QUrl::fromLocalFile(folder.path());
    const auto first = id();
    const QVariantList copies{
        QVariantMap{{u"id"_s, first}, {u"name"_s, name}, {u"data"_s, QByteArray("first")}},
        QVariantMap{{u"id"_s, id()}, {u"name"_s, name}, {u"data"_s, QByteArray("second")}}};
    EmailAttachments files;
    QVERIFY(files.restore(id(), id(), copies));
    QVERIFY(!files.canShowInFolder());
    files.saveAll(destination);
    QTRY_VERIFY(files.canShowInFolder());
    QCOMPARE(probe.requests, 0);
    files.showInFolder();
    files.showInFolder();
    QTRY_COMPARE(probe.requests, 1);
    QTRY_VERIFY(files.canShowInFolder());
    const auto uri = [&](const QString &file) {
        return QString::fromLatin1(QUrl::fromLocalFile(folder.filePath(file)).toEncoded());
    };
    QCOMPARE(probe.uris, (QStringList{uri(name), uri(duplicate)}));
    QVERIFY(probe.folder.isEmpty());

    // Replacing one saved name invalidates the entire selection.
    QVERIFY(QFile::remove(folder.filePath(duplicate)));
    QVERIFY(QFile::link(folder.filePath(name), folder.filePath(duplicate)));
    files.showInFolder();
    QTRY_VERIFY(files.exportFailed());
    QVERIFY(!files.canShowInFolder());
    QCOMPARE(probe.requests, 1);
    QVERIFY(probe.folder.isEmpty());

    QVERIFY(bus.unregisterService(service));
    files.saveFile(first, QUrl::fromLocalFile(folder.filePath(u"another.txt"_s)));
    QTRY_VERIFY(files.canShowInFolder());
    files.showInFolder();
    QTRY_COMPARE(probe.folder, destination);
    QTRY_VERIFY(files.canShowInFolder());
    probe.folder.clear();
    files.showInFolder();
    files.clear();
    QVERIFY(!files.canShowInFolder());
    QCoreApplication::processEvents();
    QVERIFY(probe.folder.isEmpty());
}

void EmailDraftsTest::attachmentSaving()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto url = QUrl::fromLocalFile(folder.path());
    const auto name = u"notes ☕.txt"_s;
    const auto destination = QUrl::fromLocalFile(folder.filePath(name));
    const auto first = id();
    const auto second = id();
    const QVariantList copies{
        QVariantMap{{u"id"_s, first}, {u"name"_s, name}, {u"data"_s, QByteArray("first")}},
        QVariantMap{{u"id"_s, second}, {u"name"_s, name}, {u"data"_s, QByteArray("second")}}};
    const auto read = [&](const QString &filename) {
        QFile file(folder.filePath(filename));
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    EmailAttachments files;
    QVERIFY(files.restore(id(), id(), copies));
    QSignalSpy edits(&files, &EmailAttachments::edited);
    QSignalSpy conflicts(&files, &EmailAttachments::confirmExport);
    QCOMPARE(files.suggestedFile(second).fileName(), name);
    files.saveFile(second, destination);
    QTRY_VERIFY(!files.exporting());
    QVERIFY(!files.exportFailed());
    QCOMPARE(read(name), QByteArray("second"));
    files.saveAll(url);
    QTRY_COMPARE(conflicts.size(), 1);
    QCOMPARE(conflicts.first()[0].toStringList(), QStringList{name});
    QVERIFY(conflicts.first()[1].toBool());
    files.remove(first);
    QCOMPARE(files.items().size(), 2);
    files.cancelExport();
    files.resolveConflict(true);
    QVERIFY(!files.exporting());
    QCOMPARE(read(name), QByteArray("second"));
    QCOMPARE(QDir(folder.path()).entryList(QDir::Files), QStringList{name});
    files.saveAll(url);
    QTRY_COMPARE(conflicts.size(), 2);
    files.resolveConflict(false);
    QTRY_VERIFY(!files.exporting());
    QVERIFY(!files.exportFailed());
    QCOMPARE(read(u"notes ☕ (2).txt"_s), QByteArray("first"));
    QCOMPARE(read(u"notes ☕ (3).txt"_s), QByteArray("second"));
    files.saveFile(first, destination);
    QTRY_COMPARE(conflicts.size(), 3);
    files.resolveConflict(true);
    QTRY_VERIFY(!files.exporting());
    QCOMPARE(read(name), QByteArray("first"));
    files.saveAll(QUrl(u"https://example.test/"_s));
    QTRY_VERIFY(!files.exporting());
    QVERIFY(files.exportFailed());
    QVERIFY(!files.exportStatus().isEmpty());
    files.saveAll(url);
    QTRY_COMPARE(conflicts.size(), 4);
    files.begin(id(), id());
    files.resolveConflict(true);
    QVERIFY(!files.exporting());
    QVERIFY(files.exportStatus().isEmpty());
    QVERIFY(edits.isEmpty());
    QCOMPARE(QDir(folder.path()).entryList(QDir::Files).size(), 3);
}

void EmailDraftsTest::replyThroughReader_data()
{
    QTest::addColumn<bool>("snoozeFirst");
    QTest::newRow("inbox") << false;
    QTest::newRow("after-snooze") << true;
}

void EmailDraftsTest::replyThroughReader()
{
    QFETCH(bool, snoozeFirst);
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(temporary.isValid() && storage.open().ok());
    const EmailProfileBinding binding{
        .profileId = id(), .accountId = id(), .serviceConnectionId = id(),
        .providerId = u"google"_s, .displayName = u"me@example.test"_s,
        .adapterKind = u"gmail-api"_s, .bindingReceipt = id(),
        .bindingGeneration = 1, .activationState = u"active"_s};
    QVERIFY(storage.reconcileProfile(binding).ok());
    const DraftScope scope{binding.profileId, binding.bindingReceipt, 1};
    const auto primary = EmailIdentity::make(u"gmail", u"me@example.test", u"Me", true);
    const auto shop = EmailIdentity::make(u"gmail", u"shop@example.test", u"Shop");
    const auto work = EmailIdentity::make(u"gmail", u"work@example.test", u"Work");
    QVERIFY(primary && shop && work);
    QVERIFY(storage.replaceIdentities(scope, {*primary, *shop, *work}, true).ok());
    const ImapFolderInventoryEntry inbox{
        .folderId = id(), .serverIdentity = u"INBOX"_s, .delimiter = u"/"_s,
        .specialUse = u"inbox"_s, .uidValidity = 1, .uidNext = 2, .totalMessages = 1};
    const ImapMessageEnvelope message{
        .messageId = id(), .uid = 1, .internalDateUtcMs = 1725728376000LL, .rfcSize = 100,
        .rfcMessageId = u"<workshop@example.test>"_s, .sender = u"avery@example.test"_s,
        .recipients = {binding.displayName, u"morgan@example.test"_s}, .subject = u"Workshop"_s,
        .nativeId = u"opaque-mail-id"_s,
        .replyHeaders = ReplyHeaders{.to = {u"Shop <SHOP@example.test>"_s},
                                     .cc = {u"morgan@example.test"_s, primary->address, work->address}}};
    const ImapEnvelopeBatch batch{.folderId = inbox.folderId, .uidValidity = 1, .uidNext = 2,
                                  .messages = {message}, .firstUid = 1, .endUid = 2};
    QVERIFY(storage.applyImapSync(scope.profileId, scope.bindingReceipt, 1, {inbox}, batch).ok());
    const auto source = storage.readMessage(scope, inbox.folderId, message.messageId);
    QVERIFY(source.ok());
    QVERIFY(storage.cacheMessageText(scope, source.source, u"Saturday?").ok());

    auto backend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"reply-engine"_s);
    auto frontend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"reply-window"_s);
    EmailEngineService service(storage, nullptr, [&](const QString &peer) { return peer == frontend.baseService(); });
    QVERIFY(backend.registerObject(QString::fromLatin1(emailObjectPath), &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
    QVERIFY(frontend.registerService(u"org.hyprshelld.EmailApp1"_s));
    const auto release = qScopeGuard([&] {
        frontend.unregisterService(u"org.hyprshelld.EmailApp1"_s);
        backend.unregisterService(QString::fromLatin1(emailBusName));
    });
    EmailClient mail(frontend, nullptr, [&](const auto &, const QString &owner) { return owner == backend.baseService(); });
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral(HYPRSHELLD_DRAFT_IMPORTS));
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(HYPRSHELLD_DRAFT_VIEW)));
    const auto client = QVariant::fromValue(&mail);
    QQuickWindow window;
    window.resize(1180, 760);
    std::unique_ptr<QObject> view(component.createWithInitialProperties({{u"mail"_s, client}, {u"preferences"_s, client}}));
    QVERIFY2(view, qPrintable(component.errorString()));
    auto *item = qobject_cast<QQuickItem *>(view.get());
    QVERIFY(item);
    item->setParentItem(window.contentItem());
    item->setSize(window.size());
    window.show();
    mail.start();
    QTRY_COMPARE(mail.messages().size(), 1);
    QTRY_VERIFY(!mail.busy());
    if (snoozeFirst) {
        const auto control = [&](QStringView name) { return visualChild(window.contentItem(), name); };
        const auto active = [&](QStringView name) {
            auto *button = control(name);
            return button && button->isVisible() && button->isEnabled();
        };
        const auto click = [&](QStringView name) {
            return active(name) && QMetaObject::invokeMethod(control(name), "click");
        };
        // Follow an actual received message through the window, engine and
        // local mailbox. The account has no background access or network worker.
        QTRY_VERIFY(active(u"emailSnooze-0"));
        QVERIFY(click(u"emailSnooze-0"));
        QTRY_VERIFY(active(u"emailScheduleDate") && active(u"emailScheduleZone"));
        const auto date = QDateTime::currentDateTimeUtc().date().addDays(2);
        const auto utc = mail.sendTimeZones().indexOf(u"UTC"_s);
        QVERIFY(utc >= 0);
        QVERIFY(QMetaObject::invokeMethod(control(u"emailScheduleZone"), "activated", Q_ARG(int, int(utc))));
        QVERIFY(control(u"emailScheduleDate")->setProperty("text", date.toString(Qt::ISODate)));
        QVERIFY(control(u"emailScheduleTime")->setProperty("text", u"11:30"_s));
        QTRY_VERIFY(active(u"emailSnoozeConfirm"));
        QVERIFY(click(u"emailSnoozeConfirm"));
        QTRY_VERIFY(!mail.busy() && mail.messages().isEmpty());
        const auto due = QDateTime(date, QTime(11, 30), QTimeZone::UTC).toMSecsSinceEpoch();
        QCOMPARE(storage.reconcileSnoozes(scope).nextUtcMs, due);
        QTRY_VERIFY(active(u"emailProfile-unified-snoozed"));
        QVERIFY(click(u"emailProfile-unified-snoozed"));
        QTRY_VERIFY(!mail.busy() && active(u"emailSnoozeUntil-0"));
        QCOMPARE(mail.messages().first().toMap().value("snoozedUntilUtcMs").toLongLong(), due);
        QVERIFY(click(u"emailSnooze-0"));
        QTRY_VERIFY(active(u"emailScheduleTime"));
        QVERIFY(control(u"emailScheduleTime")->setProperty("text", u"12:15"_s));
        QTRY_VERIFY(active(u"emailSnoozeConfirm"));
        QVERIFY(click(u"emailSnoozeConfirm"));
        QTRY_VERIFY(!mail.busy() && active(u"emailReturnNow-0"));
        QVERIFY(storage.reconcileSnoozes(scope).nextUtcMs != due);
        QVERIFY(click(u"emailReturnNow-0"));
        QTRY_VERIFY(!mail.busy() && mail.messages().isEmpty());
        QCOMPARE(storage.reconcileSnoozes(scope).nextUtcMs, 0);
        QVERIFY(click(u"emailProfile-"_s + binding.profileId));
        QTRY_VERIFY(!mail.busy() && mail.messages().size() == 1);
        QCOMPARE(mail.messages().first().toMap().value("messageId"), message.messageId);
    }
    const auto account = [&] { return mail.profiles().first().toMap(); };
    QCOMPARE(account().value("suggestedIdentityId").toString(), primary->id);
    const auto draftScope = account().value("draftScope").toString();
    QSignalSpy defaults(&mail, &EmailClient::draftFinished);
    mail.requestDraft("defaultIdentity", draftScope, {{"identityId", work->id}});
    QTRY_COMPARE(defaults.size(), 1);
    QCOMPARE(defaults.last()[3].toString(), "");
    QCOMPARE(account().value("suggestedIdentityId").toString(), work->id);
    QCOMPARE(storage.readIdentities(scope).defaultId, work->id);

    // Save a multiline alias signature through the real Preferences UI and bus.
    const QVariantMap signature{{"text", u"Workshop 🌿\nStudio"_s}, {"newMessages", false},
                                {"replies", true}, {"placement", u"beforeQuote"_s}};
    auto *preferences = view->findChild<QObject *>(u"emailPreferences"_s);
    QVERIFY(preferences && QMetaObject::invokeMethod(preferences, "showPreferences"));
    QTRY_VERIFY(preferences->property("opened").toBool());
    const auto control = [&](QStringView name) { return visualChild(window.contentItem(), name); };
    auto *tab = control(u"emailSignaturesTab");
    QVERIFY(tab);
    QTRY_VERIFY(tab->isVisible() && tab->isEnabled() && tab->width() > 0);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, tab->mapToScene(tab->boundingRect().center()).toPoint());
    QTRY_VERIFY(tab->property("checked").toBool());
    auto *identity = control(u"emailSignatureIdentity");
    QVERIFY(identity && QMetaObject::invokeMethod(identity, "chosen", Q_ARG(QString, shop->id),
                                                  Q_ARG(QString, shop->address)));
    auto *editor = control(u"emailSignatureText");
    QVERIFY(editor);
    QTRY_VERIFY(editor->isVisible());
    QVERIFY(editor->setProperty("text", signature.value("text")));
    defaults.clear();
    for (const auto name : {u"emailSignatureNew", u"emailSignatureReplies", u"emailPreferencesSave"}) {
        auto *button = control(name);
        QVERIFY2(button && button->isEnabled(), qPrintable(QString::fromUtf16(name)));
        QVERIFY(QMetaObject::invokeMethod(button, "click"));
    }
    QTRY_COMPARE(defaults.size(), 1);
    QCOMPARE(defaults.last()[3].toString(), "");
    QCOMPARE(storage.readIdentities(scope).signatures.value(shop->id), signature);
    QTRY_VERIFY(!preferences->property("visible").toBool());

    auto workSignature = signature;
    workSignature["text"] = u"Work signature"_s;
    workSignature["placement"] = u"afterQuote"_s;
    defaults.clear();
    mail.requestDraft("signature", draftScope, {{"identityId", work->id}, {"signature", workSignature}});
    QTRY_COMPARE(defaults.size(), 1);
    QCOMPARE(defaults.last()[3].toString(), "");
    QVERIFY(QMetaObject::invokeMethod(view.get(), "selectMessage", Q_ARG(QVariant, QVariant(message.messageId))));
    QTRY_VERIFY(mail.reading().value("replyReady").toBool());
    defaults.clear();
    mail.requestDraft("forward", draftScope, {{"messageId", message.messageId}, {"fileIds", QVariantList{}}});
    QTRY_COMPARE(defaults.size(), 1);
    QCOMPARE(defaults.last()[3].toString(), "");
    const auto copy = storage.readDraft(scope, defaults.last()[2].toMap().value("draftId").toString());
    QVERIFY(copy.ok());
    QCOMPARE(copy.draft.identityId, work->id);
    QVERIFY(copy.draft.plainBody.endsWith(u"Saturday?\n\n-- \nWork signature"));
    QCOMPARE(copy.draft.signatureRange.value("start").toInt(), copy.draft.plainBody.indexOf(u"\n\n-- \n"));
    auto *reader = view->findChild<QObject *>(u"emailWideReader"_s);
    QVERIFY(reader);
    auto *action = reader->findChild<QQuickItem *>(u"emailRespond-replyAll"_s);
    QVERIFY(action);
    QTRY_VERIFY(action->isVisible() && action->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(action, "click"));
    auto *dialog = view->findChild<QObject *>(u"emailReplyDialog"_s);
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *create = dialog->findChild<QQuickItem *>(u"emailReplyCreate"_s);
    QVERIFY(create && create->isEnabled());
    QSignalSpy done(&mail, &EmailClient::draftFinished);
    QVERIFY(QMetaObject::invokeMethod(create, "click"));
    QTRY_VERIFY(!done.isEmpty());
    QCOMPARE(done.first().at(3).toString(), "");
    const auto draftId = done.first().at(2).toMap().value("draftId").toString();
    const auto saved = storage.readDraft(scope, draftId);
    QVERIFY(saved.ok() && saved.draft.interrupted);
    QCOMPARE(saved.draft.identityId, shop->id);
    QCOMPARE(saved.draft.identityAddress, shop->address);
    QVERIFY(saved.draft.plainBody.startsWith(u"\n\n-- \nWorkshop 🌿\nStudio\n\n"));
    QCOMPARE(saved.draft.plainBody.count(u"Workshop 🌿"), 1);
    QCOMPARE(saved.draft.signatureRange.value("start"), 0);
    QCOMPARE(saved.draft.to, message.sender);
    QCOMPARE(saved.draft.cc, "morgan@example.test");
    QVERIFY(saved.draft.bcc.isEmpty());
    QCOMPARE(saved.draft.inReplyTo, message.rfcMessageId);
    auto *body = view->findChild<QQuickItem *>(u"emailDraftBody"_s);
    QVERIFY(body && body->property("text").toString().endsWith("> Saturday?"));
    QCOMPARE(body->property("cursorPosition").toInt(), 0);
    const auto text = u"Yes!"_s + saved.draft.plainBody;
    QVERIFY(body->setProperty("text", text));
    QTRY_COMPARE(storage.readDraft(scope, draftId).draft.revision, 2);
    const auto edited = storage.readDraft(scope, draftId);
    QCOMPARE(edited.draft.plainBody, text);
    QCOMPARE(edited.draft.inReplyTo, message.rfcMessageId);
    QCOMPARE(edited.draft.identityId, shop->id);
    QCOMPARE(edited.draft.signatureRange.value("start"), 4);
    QCOMPARE(edited.draft.signatureRange.value("quote"), 4);
    QVERIFY(edited.draft.interrupted);

    // Revocation cannot silently substitute the account default on reopen.
    QVERIFY(storage.replaceIdentities(scope, {*primary, *work}, true).ok());
    storage.close();
    QVERIFY(storage.open().ok());
    mail.refresh();
    QTRY_VERIFY(!mail.busy());
    QCOMPARE(account().value("identities").toList().size(), 2);
    QCOMPARE(account().value("suggestedIdentityId").toString(), work->id);
    done.clear();
    mail.requestDraft("get", draftScope, {{"draftId", draftId}});
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(done.first().at(3).toString(), "");
    QCOMPARE(done.first()[2].toMap().value("identityAddress").toString(), shop->address);
    QCOMPARE(done.first()[2].toMap().value("identityId").toString(), shop->id);
    QCOMPARE(done.first()[2].toMap().value("plainBody").toString(), text);
    QCOMPARE(done.first()[2].toMap().value("signatureRange").toMap(), edited.draft.signatureRange);
    mail.requestDraft("defaultIdentity", draftScope, {{"identityId", QString{}}});
    QTRY_COMPARE(account().value("suggestedIdentityId").toString(), primary->id);
    QVERIFY(storage.readIdentities(scope).defaultId.isEmpty());
}

void EmailDraftsTest::scheduledThroughWindow()
{
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(temporary.isValid() && storage.open().ok());
    const EmailProfileBinding binding{
        .profileId = id(), .accountId = id(), .serviceConnectionId = id(),
        .providerId = u"google"_s, .displayName = u"me@example.test"_s,
        .adapterKind = u"gmail-api"_s, .bindingReceipt = id(),
        .bindingGeneration = 1, .activationState = u"active"_s, .backgroundEnabled = true};
    QVERIFY(storage.reconcileProfile(binding).ok());
    const DraftScope scope{binding.profileId, binding.bindingReceipt, 1};
    const auto primary = EmailIdentity::make(u"gmail", u"me@example.test", u"Me", true);
    QVERIFY(primary);
    QVERIFY(storage.replaceIdentities(scope, {*primary}, true).ok());

    const LocalDraft draft{.draftId = id(), .to = u"alex@example.test"_s, .bcc = u"private@example.test"_s,
        .subject = u"Workshop confirmation"_s, .plainBody = u"We will meet at the studio."_s,
        .identityId = primary->id, .identitySpecified = true};
    QVERIFY(storage.saveDraft(scope, draft).ok());
    const auto queued = storage.queueDraft(scope, {draft.draftId, 1});
    QVERIFY(queued.ok() && !queued.entry.outboxId.isEmpty());
    QFETCH(QString, disconnect);
    if (!disconnect.isEmpty()) {
        auto settings = storage.snapshot();
        settings.preferences.undoSendSeconds = 0;
        QVERIFY(storage.setPreferences(settings.revision, settings.preferences).ok());
    }
    int submissions = 0;
    auto backend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"scheduled-engine"_s);
    auto frontend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"scheduled-window"_s);
    EmailEngineService service(storage, nullptr, [&](const QString &peer) { return peer == frontend.baseService(); });
    service.setSyncRuntime([&](const EmailProfileBinding &, const MailboxTarget &target, auto) {
        if (!target.submission)
            return false;
        ++submissions;
        return !disconnect.isEmpty();  // Hold the send while access changes.
    }, {});
    QVERIFY(backend.registerObject(QString::fromLatin1(emailObjectPath), &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
    QVERIFY(frontend.registerService(u"org.hyprshelld.EmailApp1"_s));
    const auto release = qScopeGuard([&] {
        frontend.unregisterService(u"org.hyprshelld.EmailApp1"_s);
        backend.unregisterService(QString::fromLatin1(emailBusName));
    });
    EmailClient mail(frontend, nullptr, [&](const auto &, const QString &owner) { return owner == backend.baseService(); });
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral(HYPRSHELLD_DRAFT_IMPORTS));
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(HYPRSHELLD_DRAFT_VIEW)));
    const auto client = QVariant::fromValue(&mail);
    QQuickWindow window;
    window.resize(1180, 760);
    std::unique_ptr<QObject> view(component.createWithInitialProperties({{u"mail"_s, client}, {u"preferences"_s, client}}));
    QVERIFY2(view, qPrintable(component.errorString()));
    auto *item = qobject_cast<QQuickItem *>(view.get());
    QVERIFY(item);
    item->setParentItem(window.contentItem());
    item->setSize(window.size());
    window.show();

    const auto control = [&](QStringView name) { return visualChild(window.contentItem(), name); };
    const auto active = [&](QStringView name) {
        return control(name) && control(name)->isVisible() && control(name)->isEnabled();
    };
    const auto click = [&](QStringView name) {
        return active(name) && QMetaObject::invokeMethod(control(name), "click");
    };
    mail.start();
    QTRY_COMPARE(view->property("selectedProfileId").toString(), binding.profileId);
    QTRY_VERIFY(mail.available() && !mail.busy());
    QTRY_VERIFY(active(u"emailLocalOutbox"));
    QVERIFY(click(u"emailLocalOutbox"));
    QTRY_VERIFY(active(u"emailOutboxReview-0"));
    QVERIFY(click(u"emailOutboxReview-0"));
    if (!disconnect.isEmpty()) {
        QTRY_VERIFY(active(u"emailSendNow"));
        QVERIFY(click(u"emailSendNow"));
        QTRY_COMPARE(submissions, 1);
        QVERIFY(mail.submitting());
        if (disconnect == u"engine")
            QVERIFY(backend.unregisterService(QString::fromLatin1(emailBusName)));
        else
            service.setAuthorityAvailable(false);
        QTRY_VERIFY(!mail.available() && !mail.submitting());
        const auto warned = [&] {
            for (const auto label : {u"emailSubmissionNotice", u"emailOutboxError"}) {
                auto *item = control(label);
                if (item && item->isVisible() && item->property("text").toString().contains(u"Outbox and Sent"))
                    return true;
            }
            return false;
        };
        QTRY_VERIFY(warned());
        if (disconnect == u"engine")
            QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
        else
            service.setAuthorityAvailable(true);
        QTRY_VERIFY(mail.available() && !mail.busy());
        QTRY_VERIFY(warned());
        QCOMPARE(submissions, 1);
        return;
    }
    QTRY_VERIFY(active(u"emailSendLater"));
    QVERIFY(click(u"emailSendLater"));
    QTRY_VERIFY(active(u"emailScheduleDate") && active(u"emailScheduleTime") && active(u"emailScheduleZone"));
    const auto day = QDateTime::currentDateTimeUtc().date().addDays(2);
    const auto due = QDateTime(day, QTime(11, 30), QTimeZone::UTC).toMSecsSinceEpoch();
    const int utcIndex = mail.sendTimeZones().indexOf(u"UTC"_s);
    QVERIFY(utcIndex >= 0);
    QVERIFY(QMetaObject::invokeMethod(control(u"emailScheduleZone"), "activated", Q_ARG(int, utcIndex)));
    QVERIFY(control(u"emailScheduleDate")->setProperty("text", day.toString(Qt::ISODate)));
    QVERIFY(control(u"emailScheduleTime")->setProperty("text", u"11:30"_s));
    QTRY_VERIFY(active(u"emailScheduleConfirm"));
    QVERIFY(click(u"emailScheduleConfirm"));
    QTRY_VERIFY(active(u"emailOutboxSchedule-0") && active(u"emailOutboxReview-0"));
    const auto original = storage.nextScheduledSend(scope);
    QVERIFY(original.ok() && original.next);
    QCOMPARE(original.next->outboxId, queued.entry.outboxId);
    QCOMPARE(original.next->scheduledUtcMs, due);
    QCOMPARE(mail.sendCountdown(), 0);
    QVERIFY(!control(u"emailOutboxSchedule-0")->property("text").toString().contains(draft.bcc));

    // Replacing the schedule requires a new review of the exact approval.
    QVERIFY(click(u"emailOutboxReview-0"));
    QTRY_VERIFY(active(u"emailScheduleTime"));
    QCOMPARE(control(u"emailScheduleTime")->property("text").toString(), u"11:30"_s);
    QVERIFY(!active(u"emailScheduleConfirm"));
    QVERIFY(control(u"emailScheduleTime")->setProperty("text", u"11:45"_s));
    QTRY_VERIFY(active(u"emailScheduleConfirm"));
    QVERIFY(click(u"emailScheduleConfirm"));
    QTRY_VERIFY(active(u"emailOutboxCancel-0") && active(u"emailOutboxSchedule-0")
        && control(u"emailOutboxSchedule-0")->property("text").toString().contains(u"11:45"));
    const auto replacement = storage.nextScheduledSend(scope);
    QVERIFY(replacement.ok() && replacement.next);
    QCOMPARE(replacement.next->scheduledUtcMs, due + 15 * 60000);
    QVERIFY(replacement.next->scheduleId != original.next->scheduleId);
    QVERIFY(click(u"emailOutboxCancel-0"));
    QTRY_VERIFY(active(u"emailCancelScheduleConfirm"));
    QVERIFY(click(u"emailCancelScheduleConfirm"));
    QTRY_VERIFY(active(u"emailCompose"));
    const auto remaining = storage.nextScheduledSend(scope);
    QVERIFY(remaining.ok() && !remaining.next);
    const auto restored = storage.readDraft(scope, draft.draftId);
    QVERIFY(restored.ok());
    QCOMPARE(restored.draft.bcc, draft.bcc);
    QCOMPARE(restored.draft.plainBody, draft.plainBody);
    QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 0);
    QCOMPARE(submissions, 0);
}

void EmailDraftsTest::templatesThroughWindow()
{
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(temporary.isValid() && storage.open().ok());
    const EmailProfileBinding binding{
        .profileId = id(), .accountId = id(), .serviceConnectionId = id(),
        .providerId = u"google"_s, .displayName = u"me@example.test"_s,
        .adapterKind = u"gmail-api"_s, .bindingReceipt = id(),
        .bindingGeneration = 1, .activationState = u"active"_s};
    QVERIFY(storage.reconcileProfile(binding).ok());
    const DraftScope scope{binding.profileId, binding.bindingReceipt, 1};
    const auto primary = EmailIdentity::make(u"gmail", u"me@example.test", u"Me", true);
    QVERIFY(primary);
    QVERIFY(storage.replaceIdentities(scope, {*primary}, true).ok());

    QVERIFY(storage.setSignature(scope, primary->id, {{"text", u"Studio"_s},
        {"newMessages", true}, {"replies", false}, {"placement", u"beforeQuote"_s}}).ok());

    auto backend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"templates-engine"_s);
    auto frontend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"templates-window"_s);
    EmailEngineService service(storage, nullptr, [&](const QString &peer) { return peer == frontend.baseService(); });
    QVERIFY(backend.registerObject(QString::fromLatin1(emailObjectPath), &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
    QVERIFY(frontend.registerService(u"org.hyprshelld.EmailApp1"_s));
    const auto release = qScopeGuard([&] {
        frontend.unregisterService(u"org.hyprshelld.EmailApp1"_s);
        backend.unregisterService(QString::fromLatin1(emailBusName));
    });
    EmailClient mail(frontend, nullptr, [&](const auto &, const QString &owner) { return owner == backend.baseService(); });
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral(HYPRSHELLD_DRAFT_IMPORTS));
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(HYPRSHELLD_DRAFT_VIEW)));
    const auto client = QVariant::fromValue(&mail);
    QQuickWindow window;
    window.resize(1180, 760);
    std::unique_ptr<QObject> view(component.createWithInitialProperties({{u"mail"_s, client}, {u"preferences"_s, client}}));
    QVERIFY2(view, qPrintable(component.errorString()));
    auto *item = qobject_cast<QQuickItem *>(view.get());
    QVERIFY(item);
    item->setParentItem(window.contentItem());
    item->setSize(window.size());
    window.show();

    const auto control = [&](QStringView name) { return visualChild(window.contentItem(), name); };
    const auto active = [&](QStringView name) {
        return control(name) && control(name)->isVisible() && control(name)->isEnabled();
    };
    const auto click = [&](QStringView name) {
        return active(name) && QMetaObject::invokeMethod(control(name), "click");
    };
    mail.start();
    QTRY_COMPARE(view->property("selectedProfileId").toString(), binding.profileId);
    QTRY_VERIFY(mail.available() && !mail.busy());
    QVERIFY(QMetaObject::invokeMethod(view.get(), "selectLocalDrafts"));
    QTRY_VERIFY(active(u"emailDraftTemplates"));
    QVERIFY(click(u"emailDraftTemplates"));
    QTRY_VERIFY(active(u"emailTemplateFirst"));
    QVERIFY(click(u"emailTemplateFirst"));
    const auto subject = u"Saturday workshop"_s;
    const auto text = u"Hello,\n\nCafé & <b>proofs</b> 🌿"_s;
    QVERIFY(control(u"emailTemplateName")->setProperty("text", u"Welcome"_s));
    QVERIFY(control(u"emailTemplateSubject")->setProperty("text", subject));
    QVERIFY(control(u"emailTemplateBody")->setProperty("text", text));
    QVERIFY(click(u"emailTemplateSave"));
    QTRY_VERIFY(active(u"emailTemplateEdit"));
    QCOMPARE(storage.listTemplates(scope).templates.size(), 1);
    QVERIFY(storage.listDrafts(scope, 0, 50).drafts.isEmpty());
    QVERIFY(click(u"emailTemplateEdit"));
    QVERIFY(control(u"emailTemplateName")->setProperty("text", u"Studio welcome"_s));
    QVERIFY(click(u"emailTemplateSave"));
    QTRY_VERIFY(active(u"emailTemplateUse"));
    QCOMPARE(storage.listTemplates(scope).templates.first().revision, 2);
    QVERIFY(click(u"emailTemplateCancel"));
    QTRY_VERIFY(active(u"emailDraftTemplates"));
    QVERIFY(click(u"emailDraftTemplates"));
    QTRY_VERIFY(active(u"emailTemplateUse"));
    QCOMPARE(control(u"emailTemplatePicker")->property("currentText").toString(), u"Studio welcome"_s);
    QVERIFY(click(u"emailTemplateUse"));
    QTRY_VERIFY(active(u"emailDraftBody"));
    QTRY_COMPARE(storage.listDrafts(scope, 0, 50).drafts.size(), 1);
    const auto draftId = storage.listDrafts(scope, 0, 50).drafts.first().draftId;
    const auto saved = storage.readDraft(scope, draftId);
    QVERIFY(saved.ok() && saved.draft.interrupted);
    QCOMPARE(saved.draft.subject, subject);
    QCOMPARE(saved.draft.plainBody, text + u"\n\n-- \nStudio"_s);
    QCOMPARE(saved.draft.identityId, primary->id);
    QVERIFY(saved.draft.to.isEmpty() && saved.draft.cc.isEmpty() && saved.draft.bcc.isEmpty());
    QCOMPARE(saved.draft.attachmentCount, 0);
    auto *body = control(u"emailDraftBody");
    QVERIFY(active(u"emailDraftFormat"));
    body->forceActiveFocus();
    QVERIFY(QMetaObject::invokeMethod(body, "select", Q_ARG(int, 0), Q_ARG(int, 5)));
    QTest::keyClick(&window, Qt::Key_B, Qt::ControlModifier);
    QTRY_COMPARE(storage.readDraft(scope, draftId).draft.formatting, u"[[0,5,1]]"_s);
    QCOMPARE(storage.readDraft(scope, draftId).draft.plainBody, saved.draft.plainBody);
    QVERIFY(click(u"emailDraftDone"));
    QTRY_VERIFY(active(u"emailDraftTemplates"));
    QCOMPARE(storage.readDraft(scope, draftId).draft.formatting, u"[[0,5,1]]"_s);
    auto *drafts = control(u"emailDraftList");
    QTRY_COMPARE(drafts->property("count").toInt(), 1);
    drafts->setProperty("currentIndex", 0);
    drafts->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_Return);
    QTRY_VERIFY(active(u"emailDraftFormat"));
    QVERIFY(control(u"emailDraftFormat")->property("highlighted").toBool());
    body = control(u"emailDraftBody");
    body->forceActiveFocus();
    QVERIFY(QMetaObject::invokeMethod(body, "select", Q_ARG(int, 0), Q_ARG(int, 5)));
    QVERIFY(click(u"emailDraftFormat"));
    QTRY_VERIFY(active(u"emailStyleBold"));
    QTest::keyClick(&window, Qt::Key_Escape);
    QTRY_VERIFY(!active(u"emailStyleBold"));
    QVERIFY(active(u"emailDraftFormat"));
    body->forceActiveFocus();
    QTest::keyClick(&window, Qt::Key_U, Qt::ControlModifier);
    QTRY_COMPARE(storage.readDraft(scope, draftId).draft.formatting, u"[[0,5,5]]"_s);
    QVERIFY(click(u"emailDraftDone"));
    QTRY_VERIFY(active(u"emailDraftTemplates"));
    QVERIFY(click(u"emailDraftTemplates"));
    QTRY_VERIFY(active(u"emailTemplateDelete"));
    QVERIFY(click(u"emailTemplateDelete"));
    QVERIFY(click(u"emailTemplateConfirmAction"));
    QTRY_VERIFY(active(u"emailTemplateFirst"));
    QVERIFY(storage.listTemplates(scope).templates.isEmpty());
    QCOMPARE(storage.readDraft(scope, draftId).draft.plainBody, saved.draft.plainBody);
    QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 0);
}

void EmailDraftsTest::mailtoThroughWindow()
{
    QFETCH(bool, contact);
    const QByteArray card = "BEGIN:VCARD\r\nVERSION:4.0\r\nFN:Alex\r\nEND:VCARD\r\n";
    const QVariantMap share{{u"contact"_s, card}};
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(temporary.isValid() && storage.open().ok());
    const EmailProfileBinding binding{
        .profileId = id(), .accountId = id(), .serviceConnectionId = id(),
        .providerId = u"google"_s, .displayName = u"me@example.test"_s,
        .adapterKind = u"gmail-api"_s, .bindingReceipt = id(),
        .bindingGeneration = 1, .activationState = u"active"_s};
    QVERIFY(storage.reconcileProfile(binding).ok());
    const DraftScope scope{binding.profileId, binding.bindingReceipt, 1};
    const auto primary = EmailIdentity::make(u"gmail", u"me@example.test", u"Me", true);
    QVERIFY(primary);
    QVERIFY(storage.replaceIdentities(scope, {*primary}, true).ok());

    auto backend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, contact ? u"card-engine"_s : u"link-engine"_s);
    auto frontend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, contact ? u"card-window"_s : u"link-window"_s);
    EmailEngineService service(storage, nullptr, [&](const QString &peer) { return peer == frontend.baseService(); });
    QVERIFY(backend.registerObject(QString::fromLatin1(emailObjectPath), &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
    QVERIFY(frontend.registerService(u"org.hyprshelld.EmailApp1"_s));
    const auto release = qScopeGuard([&] {
        frontend.unregisterService(u"org.hyprshelld.EmailApp1"_s);
        backend.unregisterService(QString::fromLatin1(emailBusName));
    });
    EmailClient mail(frontend, nullptr, [&](const auto &, const QString &owner) { return owner == backend.baseService(); });
    QQmlEngine engine;
    engine.addImportPath(QStringLiteral(HYPRSHELLD_DRAFT_IMPORTS));
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(HYPRSHELLD_DRAFT_VIEW)));
    const auto client = QVariant::fromValue(&mail);
    QQuickWindow window;
    window.resize(1180, 760);
    std::unique_ptr<QObject> view(component.createWithInitialProperties({{u"mail"_s, client}, {u"preferences"_s, client}}));
    QVERIFY2(view, qPrintable(component.errorString()));
    auto *item = qobject_cast<QQuickItem *>(view.get());
    QVERIFY(item);
    item->setParentItem(window.contentItem());
    item->setSize(window.size());
    window.show();

    // Exercise the same typed window invocation as the verified launcher,
    // including a cold start before the first profile snapshot.
    const auto fields = MailtoLink::parse(u"mailto:alex+shop@example.test?cc=studio%40example.test"
        u"&subject=Caf%C3%A9%20%2B%20tea&body=First%20line%0D%0A%3Cb%3Eplain%3C%2Fb%3E"_s);
    QVERIFY(fields);
    const auto open = [&](const QVariant &payload) {
        bool accepted = false;
        const bool invoked = QMetaObject::invokeMethod(view.get(), "openMailto", Qt::DirectConnection,
            Q_RETURN_ARG(bool, accepted), Q_ARG(QVariant, payload));
        return invoked && accepted;
    };
    QVERIFY(open(contact ? share : *fields));
    QVERIFY(!open(share));
    QSignalSpy done(&mail, &EmailClient::draftFinished);
    mail.start();
    auto *create = view->findChild<QQuickItem *>(u"emailMailtoCreate"_s);
    QVERIFY(create);
    QTRY_VERIFY(create->isVisible() && create->isEnabled());
    QVERIFY(done.isEmpty());
    QVERIFY(storage.listDrafts(scope, 0, 50).drafts.isEmpty());
    QVERIFY(QMetaObject::invokeMethod(create, "click"));
    QTRY_COMPARE(storage.listDrafts(scope, 0, 50).drafts.size(), 1);
    QTRY_COMPARE(done.size(), 1);
    QCOMPARE(done.first().at(0).toString(), "save");
    QCOMPARE(done.first().at(3).toString(), "");
    const auto page = storage.listDrafts(scope, 0, 50);
    QVERIFY(page.ok() && page.drafts.size() == 1);
    const auto draftId = page.drafts.first().draftId;
    const auto saved = storage.readDraft(scope, draftId);
    QVERIFY(saved.ok());
    QVERIFY(saved.draft.interrupted);
    QCOMPARE(saved.draft.revision, 1);
    if (contact) {
        QVERIFY(saved.draft.to.isEmpty() && saved.draft.cc.isEmpty() && saved.draft.subject.isEmpty());
        QVERIFY(saved.draft.plainBody.isEmpty());
        QVERIFY(saved.draft.attachments && saved.draft.attachments->size() == 1);
        QCOMPARE(saved.draft.attachments->first().name, "contact.vcf");
        QCOMPARE(saved.draft.attachments->first().data.value(), card);
    } else {
        QCOMPARE(saved.draft.to, "alex+shop@example.test");
        QCOMPARE(saved.draft.cc, "studio@example.test");
        QCOMPARE(saved.draft.subject, u"Café + tea"_s);
        QCOMPARE(saved.draft.plainBody, u"First line\n<b>plain</b>"_s);
    }
    QVERIFY(saved.draft.bcc.isEmpty());
    QCOMPARE(saved.draft.identityId, primary->id);
    QCOMPARE(saved.draft.identityAddress, primary->address);
    QCOMPARE(saved.draft.attachmentCount, contact ? 1 : 0);
    auto *body = view->findChild<QQuickItem *>(u"emailDraftBody"_s);
    QVERIFY(body && body->setProperty("text", u"Unsaved work"_s));
    const auto next = MailtoLink::parse(u"mailto:other@example.test"_s);
    QVERIFY(next && !open(*next));
    QVERIFY(!open(share));
    QCOMPARE(body->property("text").toString(), u"Unsaved work"_s);
    QTRY_COMPARE(storage.readDraft(scope, draftId).draft.plainBody, u"Unsaved work"_s);
    QCOMPARE(storage.listDrafts(scope, 0, 50).drafts.size(), 1);
    QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 0);
}

void EmailDraftsTest::outboxAcrossWindows()
{
    QTemporaryDir temporary;
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(temporary.isValid() && storage.open().ok());
    const EmailProfileBinding binding{
        .profileId = id(), .accountId = id(), .serviceConnectionId = id(),
        .providerId = u"google"_s, .displayName = u"alex@example.test"_s,
        .adapterKind = u"gmail-api"_s, .bindingReceipt = id(),
        .bindingGeneration = 1, .activationState = u"active"_s};
    QVERIFY(storage.reconcileProfile(binding).ok());
    const DraftScope scope{binding.profileId, binding.bindingReceipt, 1};
    const auto sender = EmailIdentity::make(u"gmail", u"studio@example.test", u"Studio", true);
    QVERIFY(sender);
    QVERIFY(storage.replaceIdentities(scope, {*sender}, true).ok());

    // Model an earlier send without contacting a provider. Only the visible
    // address should reach the next composer, even when both names match.
    const LocalDraft earlier{.draftId = id(), .to = u"avery@example.test"_s,
        .bcc = u"avery-private@example.test"_s, .identityId = sender->id, .identitySpecified = true};
    QVERIFY(storage.saveDraft(scope, earlier).ok());
    const auto queued = storage.queueDraft(scope, {earlier.draftId, 1}).entry.outboxId;
    const auto attempt = storage.beginSubmission(scope, queued, true);
    QVERIFY(attempt.ok());
    QVERIFY(storage.checkpointSubmission(scope, queued, attempt.attemptId).ok());
    QVERIFY(storage.finishSubmission(scope, queued, attempt.attemptId,
                                    SubmissionOutcome::Accepted, false, u"1abc").ok());
    QVERIFY(storage.completeSubmission(scope, queued, attempt.attemptId).ok());

    auto backend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"outbox-engine"_s);
    auto frontend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"outbox-window"_s);
    EmailEngineService service(storage, nullptr, [&](const QString &peer) { return peer == frontend.baseService(); });
    QVERIFY(backend.registerObject(QString::fromLatin1(emailObjectPath), &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
    QVERIFY(frontend.registerService(u"org.hyprshelld.EmailApp1"_s));
    const auto release = qScopeGuard([&] {
        frontend.unregisterService(u"org.hyprshelld.EmailApp1"_s);
        backend.unregisterService(QString::fromLatin1(emailBusName));
    });

    const auto note = u"Meet at the studio at noon. I’ve attached the proof."_s;
    const auto signature = u"\n\n-- \nPrint studio"_s;
    const auto body = note + signature;
    QVERIFY(storage.setSignature(scope, sender->id, {{"text", u"Print studio"_s},
        {"newMessages", true}, {"replies", false}, {"placement", u"beforeQuote"_s}}).ok());
    const auto bcc = u"records@example.test"_s;
    const auto payload = QByteArray::fromHex("010002ff");
    QVariantMap selection;
    QString outboxId;
    for (const bool reopening : {false, true}) {
        if (reopening) {
            storage.close();
            QVERIFY(storage.open().ok());
            QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 1);
            // The sender directory is temporarily unavailable after restart.
            QVERIFY(storage.replaceIdentities(scope, {}, false).ok());
        }
        EmailClient mail(frontend, nullptr, [&](const auto &, const QString &owner) { return owner == backend.baseService(); });
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(HYPRSHELLD_DRAFT_IMPORTS));
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(HYPRSHELLD_DRAFT_VIEW)));
        const auto client = QVariant::fromValue(&mail);
        QQuickWindow window;
        window.resize(1180, 760);
        std::unique_ptr<QObject> view(component.createWithInitialProperties({{u"mail"_s, client}, {u"preferences"_s, client}}));
        QVERIFY2(view, qPrintable(component.errorString()));
        auto *item = qobject_cast<QQuickItem *>(view.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        item->setSize(window.size());
        window.show();
        mail.start();
        QTRY_COMPARE(view->property("selectedProfileId").toString(), binding.profileId);
        QTRY_VERIFY(mail.available() && !mail.busy());
        const auto draftScope = mail.profiles().first().toMap().value("draftScope").toString();
        QVERIFY(!draftScope.isEmpty());
        QSignalSpy replies(&mail, &EmailClient::draftFinished);
        const auto result = [&](QStringView operation) {
            for (auto it = replies.crbegin(); it != replies.crend(); ++it) {
                if (it->at(0).toString() == operation && it->at(3).toString().isEmpty())
                    return it->at(2).toMap();
            }
            return QVariantMap{};
        };
        const auto control = [&](QStringView name) { return visualChild(window.contentItem(), name); };
        const auto click = [&](QStringView name) {
            auto *button = control(name);
            return button && button->isVisible() && button->isEnabled() && QMetaObject::invokeMethod(button, "click");
        };
        if (!reopening) {
            QVERIFY(QMetaObject::invokeMethod(view.get(), "selectLocalDrafts"));
            QTRY_VERIFY(control(u"emailCompose") && control(u"emailCompose")->isEnabled());
            QVERIFY(click(u"emailCompose"));
            QVERIFY(control(u"emailDraftBody"));
            QTRY_COMPARE(control(u"emailDraftBody")->property("text").toString(), signature);
            QVERIFY(control(u"emailDraftSubject")->setProperty("text", u"Print workshop"_s));
            auto *input = control(u"emailDraftToInput");
            QVERIFY(input);
            window.requestActivate();
            input->forceActiveFocus();
            QTRY_VERIFY(input->hasActiveFocus());
            QTest::keyClick(&window, Qt::Key_A);
            QTRY_VERIFY(control(u"emailDraftTo")->property("suggestionsOpen").toBool());
            QCOMPARE(mail.recipientHistory().value("recipients").toStringList(), QStringList{earlier.to});
            QTest::keyClick(&window, Qt::Key_Down);
            QTest::keyClick(&window, Qt::Key_Return);
            QCOMPARE(control(u"emailDraftTo")->property("text").toString(), earlier.to);
            QVERIFY(click(u"emailDraftCopies"));
            QVERIFY(control(u"emailDraftCc")->setProperty("text", u"morgan@example.test"_s));
            QVERIFY(control(u"emailDraftBcc")->setProperty("text", bcc));
            QFile file(temporary.filePath(u"proof.bin"_s));
            QVERIFY(file.open(QFile::WriteOnly));
            QCOMPARE(file.write(payload), payload.size());
            file.close();
            auto *files = qobject_cast<EmailAttachments *>(mail.attachmentStore());
            QVERIFY(files);
            // Review the saved text without a file. The reminder opens the
            // normal attachment picker and never queues this first revision.
            const auto firstBody = note + u" First version."_s + signature;
            QVERIFY(control(u"emailDraftBody")->setProperty("text", firstBody));
            QVERIFY(click(u"emailReviewSend"));
            QTRY_VERIFY(control(u"emailReminderAttach") && control(u"emailReminderAttach")->isEnabled());
            QVERIFY(!control(u"emailQueueDraft")->isEnabled());
            QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 0);
            const auto firstReview = result(u"review");
            QCOMPARE(firstReview.value("plainBody").toString(), firstBody);
            QVERIFY(firstReview.value("attachments").toList().isEmpty());
            auto *picker = view->findChild<QObject *>(u"emailAttachmentPicker"_s);
            QVERIFY(picker);
            const auto url = QUrl::fromLocalFile(file.fileName());
            QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(temporary.path())));
            QVERIFY(picker->setProperty("selectedFile", url));
            QVERIFY(click(u"emailReminderAttach"));
            QTRY_VERIFY(picker->property("visible").toBool());
            QTRY_COMPARE(picker->property("selectedFiles").value<QList<QUrl>>(), QList<QUrl>{url});
            QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
            QTRY_COMPARE(files->items().size(), 1);
            QVERIFY(file.remove());
            replies.clear();
            // Request review in the same event turn as the edit, before autosave.
            QVERIFY(control(u"emailDraftBody")->setProperty("text", body));
            QVERIFY(view->property("unsavedChanges").toBool());
            QVERIFY(click(u"emailReviewSend"));
            QTRY_VERIFY(!result(u"review").isEmpty());
            const auto reviewed = result(u"review");
            QCOMPARE(reviewed.value("draftId"), firstReview.value("draftId"));
            QVERIFY(reviewed.value("revision").toULongLong() > firstReview.value("revision").toULongLong());
            QCOMPARE(reviewed.value("identityAddress").toString(), sender->address);
            QCOMPARE(reviewed.value("bcc").toString(), bcc);
            QCOMPARE(reviewed.value("plainBody").toString(), body);
            const auto attachments = reviewed.value("attachments").toList();
            QCOMPARE(attachments.size(), 1);
            QCOMPARE(attachments.first().toMap().value("name").toString(), "proof.bin");
            QCOMPARE(attachments.first().toMap().value("size").toInt(), payload.size());
            QVERIFY(!attachments.first().toMap().contains("data"));
            selection = {{"draftId", reviewed.value("draftId")}, {"revision", reviewed.value("revision")}};
            QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 0);
            auto *dialog = view->findChild<QObject *>(u"emailSendReview"_s);
            QVERIFY(dialog);
            QTRY_VERIFY(dialog->property("opened").toBool());
            QVERIFY(!dialog->property("missingAttachment").toBool());
            QVERIFY(control(u"emailReviewBcc") && control(u"emailReviewBcc")->isVisible());
            QCOMPARE(control(u"emailReviewBcc")->property("value").toString(), bcc);
            QVERIFY(click(u"emailQueueDraft"));
            QTRY_COMPARE(result(u"queue").value("state").toString(), "queued");
            QTRY_VERIFY(mail.recipientHistory().isEmpty());
            outboxId = result(u"queue").value("outboxId").toString();
            QVERIFY(!outboxId.isEmpty());
        } else {
            QVERIFY(click(u"emailLocalOutbox"));
        }
        QTRY_COMPARE(result(u"outbox").value("items").toList().size(), 1);
        const auto row = result(u"outbox").value("items").toList().first().toMap();
        QCOMPARE(row.value("outboxId").toString(), outboxId);
        QCOMPARE(row.value("draftId"), selection.value("draftId"));
        QCOMPARE(row.value("state").toString(), reopening ? u"retryable"_s : u"queued"_s);
        for (const auto key : {"bcc", "cc", "plainBody", "identityAddress", "attachments",
                               "signature", "signatureRange"})
            QVERIFY(!row.contains(key));
        const auto drafts = storage.listDrafts(scope, 0, 50);
        QVERIFY(drafts.ok() && drafts.drafts.isEmpty());
        QTRY_VERIFY(!mail.busy());
        const auto confirmSend = [&] {
            QTRY_VERIFY(control(u"emailOutboxReview-0") && control(u"emailOutboxReview-0")->isEnabled());
            QVERIFY(click(u"emailOutboxReview-0"));
            auto *confirm = view->findChild<QObject *>(u"emailConfirmSend"_s);
            QVERIFY(confirm);
            QTRY_VERIFY(confirm->property("opened").toBool());
            QVERIFY(click(u"emailSendNow"));
            QCOMPARE(mail.sendCountdown(), 10);
            QTRY_VERIFY(control(u"emailUndoSend") && control(u"emailUndoSend")->isVisible());
            QVERIFY(!control(u"emailSendCountdown")->property("text").toString().contains(bcc));
            QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 1);
        };
        if (!reopening) {
            // Replaying a request after losing the acknowledgement is idempotent.
            replies.clear();
            mail.requestDraft("queue", draftScope, selection);
            QTRY_COMPARE(result(u"queue").value("outboxId").toString(), outboxId);
            QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 1);
            // Interrupt the countdown by destroying the application window and
            // client. Reopening must leave a queued message for another review.
            confirmSend();
            continue;
        }

        QVERIFY(!row.value("issue").toString().isEmpty());
        QVERIFY(storage.replaceIdentities(scope, {*sender}, true).ok());
        QTRY_VERIFY(control(u"emailOutboxRetry-0"));
        QVERIFY(click(u"emailOutboxRetry-0"));
        QTRY_COMPARE(result(u"retryOutbox").value("state").toString(), "queued");
        QCOMPARE(result(u"retryOutbox").value("outboxId").toString(), outboxId);
        QTRY_VERIFY(!mail.busy() && control(u"emailOutboxCancel-0") && control(u"emailOutboxCancel-0")->isEnabled());
        QCOMPARE(mail.sendCountdown(), 0);
        confirmSend();
        QVERIFY(click(u"emailUndoSend"));
        QCOMPARE(mail.sendCountdown(), 0);
        QTRY_VERIFY(view->property("localDrafts").toBool());
        QVERIFY(result(u"sendOutbox").isEmpty());
        QTRY_COMPARE(result(u"list").value("drafts").toList().size(), 1);
        const auto saved = storage.readDraft(scope, selection.value("draftId").toString());
        QVERIFY(saved.ok());
        QVERIFY(saved.draft.revision > selection.value("revision").toULongLong());
        QCOMPARE(saved.draft.identityId, sender->id);
        QCOMPARE(saved.draft.plainBody, body);
        QCOMPARE(saved.draft.signatureRange.value("start").toInt(), note.size());
        QCOMPARE(saved.draft.signatureRange.value("length").toInt(), signature.size());
        QCOMPARE(saved.draft.bcc, bcc);
        QCOMPARE(saved.draft.cc, "morgan@example.test");
        QCOMPARE(saved.draft.attachmentCount, 1);
        QVERIFY(saved.draft.attachments && saved.draft.attachments->size() == 1);
        QCOMPARE(saved.draft.attachments->first().data.value(), payload);

        // An old confirmation arriving after cancellation cannot requeue it.
        QTRY_VERIFY(!mail.busy());
        replies.clear();
        mail.requestDraft("queue", draftScope, selection);
        QTRY_VERIFY(!replies.isEmpty());
        QCOMPARE(replies.first()[0].toString(), "queue");
        QVERIFY(!replies.first()[3].toString().isEmpty());
        QCOMPARE(storage.snapshot().profiles.first().queuedOutbox, 0);
        QCOMPARE(storage.listDrafts(scope, 0, 50).drafts.size(), 1);
    }
}

void EmailDraftsTest::recoverAcrossWindows()
{
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    EmailStorage storage(temporary.filePath(u"emaild"_s));
    QVERIFY(storage.open().ok());
    const EmailProfileBinding binding{
        .profileId = id(), .accountId = id(), .serviceConnectionId = id(),
        .providerId = u"fixture"_s, .displayName = u"Personal"_s,
        .adapterKind = u"imap-smtp"_s, .bindingReceipt = id(),
        .bindingGeneration = 1, .activationState = u"active"_s};
    QVERIFY(storage.reconcileProfile(binding).ok());
    const DraftScope scope{binding.profileId, binding.bindingReceipt, binding.bindingGeneration};

    // Only the installed peer identities are substituted. Use separate bus
    // connections, the real client and service, and a private on-disk profile.
    auto backend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"draft-engine"_s);
    auto frontend = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"draft-window"_s);
    const auto cleanup = qScopeGuard([&] {
        frontend.unregisterService(u"org.hyprshelld.EmailApp1"_s);
        backend.unregisterService(QString::fromLatin1(emailBusName));
    });
    EmailEngineService service(storage, nullptr, [&](const QString &peer) {
        return peer == frontend.baseService();
    });
    QVERIFY(backend.registerObject(QString::fromLatin1(emailObjectPath), &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
    QVERIFY(frontend.registerService(u"org.hyprshelld.EmailApp1"_s));

    const auto original = u"First line\n\n<hello> ☕"_s;
    const auto recipients = u"\"Brooks, Theo\" <theo@example.test>, writer@example.test, mara@"_s;
    const auto cc = u"Writer <WRITER@example.test>; guest@"_s;
    const auto bcc = u"private@example.test, unfinished@"_s;
    QString draftId;
    quint64 revision = 0;
    QFile notes(temporary.filePath(u"notes.txt"_s));
    QVERIFY(notes.open(QFile::WriteOnly));
    QCOMPARE(notes.write("Sunday at noon"), 14);
    notes.close();
    const auto photo = temporary.filePath(u"picture.png"_s);
    QImage thumbnail(128, 96, QImage::Format_RGB32);
    thumbnail.fill(Qt::cyan);
    QVERIFY(thumbnail.save(photo));
    for (const bool reopening : {false, true}) {
        EmailClient mail(frontend, nullptr, [&](const QDBusConnection &, const QString &owner) {
            return owner == backend.baseService();
        });
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(HYPRSHELLD_DRAFT_IMPORTS));
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(HYPRSHELLD_DRAFT_VIEW)));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const auto client = QVariant::fromValue(&mail);
        QQuickWindow window;
        window.resize(960, 640);
        std::unique_ptr<QObject> view(component.createWithInitialProperties({
            {u"mail"_s, client}, {u"preferences"_s, client}}));
        QVERIFY2(view, qPrintable(component.errorString()));
        auto *item = qobject_cast<QQuickItem *>(view.get());
        QVERIFY(item);
        item->setParentItem(window.contentItem());
        item->setSize(window.size());
        window.show();
        mail.start();
        QTRY_VERIFY(mail.available());
        QTRY_COMPARE(view->property("selectedProfileId").toString(), binding.profileId);
        QVERIFY(QMetaObject::invokeMethod(view.get(), "selectLocalDrafts"));
        QTRY_VERIFY(view->property("localDrafts").toBool());
        const auto control = [&](const char *name) {
            return view->findChild<QQuickItem *>(QString::fromLatin1(name));
        };
        auto *list = control("emailDraftList");
        auto *compose = control("emailCompose");
        QVERIFY(list && compose);
        QTRY_VERIFY(compose->isVisible() && compose->isEnabled());
        auto *files = qobject_cast<EmailAttachments *>(mail.attachmentStore());
        QVERIFY(files);
        if (!reopening) {
            QVERIFY(QMetaObject::invokeMethod(compose, "click"));
            auto *to = control("emailDraftTo");
            auto *input = control("emailDraftToInput");
            QVERIFY(to && input);
            // Only the offscreen plugin's process-local clipboard may be touched.
            if (QGuiApplication::platformName() == u"offscreen") {
                window.requestActivate();
                input->forceActiveFocus();
                QTRY_VERIFY(input->hasActiveFocus());
                auto *clipboard = QGuiApplication::clipboard();
                QVERIFY(clipboard);
                clipboard->setText(u"\"Brooks, Theo\" <theo@example.test>\r\nwriter@example.test;mara@"_s);
                QTest::keyClick(&window, Qt::Key_V, Qt::ControlModifier);
                clipboard->clear();
            } else {
                QVERIFY(to->setProperty("text", recipients));
            }
            QTRY_COMPARE(to->property("text").toString(), recipients);
            auto *picker = view->findChild<QObject *>(u"emailAttachmentPicker"_s);
            QVERIFY(picker);
            QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(temporary.path())));
            const auto selection = QUrl::fromLocalFile(notes.fileName());
            QVERIFY(picker->setProperty("selectedFile", selection));
            QSignalSpy accepted(picker, SIGNAL(accepted()));
            QVERIFY(QMetaObject::invokeMethod(control("emailAttachFiles"), "click"));
            QTRY_VERIFY(picker->property("visible").toBool());
            QTRY_COMPARE(picker->property("selectedFiles").value<QList<QUrl>>(), QList<QUrl>{selection});
            QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
            QCOMPARE(accepted.count(), 1);
            QCOMPARE(picker->property("selectedFiles").value<QList<QUrl>>(), QList<QUrl>{selection});
            QTRY_COMPARE(files->items().size(), 1);
            QVERIFY(QFile::remove(notes.fileName()));
            QMimeData dropData;
            dropData.setUrls({QUrl::fromLocalFile(photo)});
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
            const QPointF point(300, 300);
#else
            const QPoint point(300, 300);
#endif
            QDragEnterEvent enter(point, Qt::CopyAction, &dropData, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &enter);
            QVERIFY(enter.isAccepted());
            QDropEvent drop(point, Qt::CopyAction, &dropData, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &drop);
            QVERIFY(drop.isAccepted());
            QTRY_COMPARE(files->items().size(), 2);
            QVERIFY(QFile::remove(photo));
            QVERIFY(QMetaObject::invokeMethod(control("emailDraftCopies"), "click"));
            auto *ccField = control("emailDraftCc");
            auto *bccField = control("emailDraftBcc");
            auto *body = control("emailDraftBody");
            QVERIFY(ccField && bccField && body);
            // Plain strings from older drafts can contain noncanonical separators.
            QVERIFY(ccField->setProperty("text", cc));
            QVERIFY(bccField->setProperty("text", bcc));
            QVERIFY(body->setProperty("text", original));
            QTRY_VERIFY(!view->property("unsavedChanges").toBool());
            const auto page = storage.listDrafts(scope, 0, 50);
            QVERIFY(page.ok());
            QCOMPARE(page.drafts.size(), 1);
            draftId = page.drafts.front().draftId;
            revision = page.drafts.front().revision;
            QCOMPARE(page.drafts.front().to, recipients);
            QVERIFY(page.drafts.front().cc.isEmpty());
            QVERIFY(page.drafts.front().bcc.isEmpty());
            QCOMPARE(page.drafts.front().attachmentCount, 2);
            QVERIFY(page.drafts.front().interrupted);
            // Destroy the first window without its normal Save and close.
        } else {
            QTRY_COMPARE(list->property("count").toInt(), 1);
            list->setProperty("currentIndex", 0);
            list->forceActiveFocus();
            QTest::keyClick(&window, Qt::Key_Return);
            QTRY_VERIFY(control("emailDraftBody"));
            auto *body = control("emailDraftBody");
            QCOMPARE(body->property("text").toString(), original);
            QCOMPARE(control("emailDraftTo")->property("text").toString(), recipients);
            QCOMPARE(control("emailDraftCc")->property("text").toString(), cc);
            QCOMPARE(control("emailDraftBcc")->property("text").toString(), bcc);
            QVERIFY(control("emailDraftCc")->isVisible());
            QVERIFY(control("emailDraftBcc")->isVisible());
            QCOMPARE(files->items().size(), 2);
            QTemporaryDir exports;
            QVERIFY(exports.isValid());
            auto *reveal = control("emailDraftShowInFolder");
            QVERIFY(reveal && !reveal->isVisible());
            files->saveAll(QUrl::fromLocalFile(exports.path()));
            QTRY_VERIFY(!files->exporting());
            QVERIFY(!files->exportFailed());
            QTRY_VERIFY(reveal->isVisible() && reveal->isEnabled());
            QCOMPARE(QImage(exports.filePath(u"picture.png"_s)).pixelColor(0, 0), QColor(Qt::cyan));
            QFile exported(exports.filePath(u"notes.txt"_s));
            QVERIFY(exported.open(QFile::ReadOnly));
            QCOMPARE(exported.readAll(), QByteArray("Sunday at noon"));
            QVERIFY(!view->property("unsavedChanges").toBool());
            QSignalSpy previews(files, &EmailAttachments::previewReady);
            files->preview(files->items()[1].toMap().value(u"id"_s).toString());
            QTRY_COMPARE(previews.size(), 1);
            const auto data = previews.first()[1].toMap().value(u"image"_s).toString();
            QVERIFY(data.startsWith(u"data:image/png;base64,"));
            const auto pixels = QImage::fromData(QByteArray::fromBase64(data.section(u',', 1).toLatin1()));
            QCOMPARE(pixels.pixelColor(0, 0), QColor(Qt::cyan));
            files->remove(files->items()[1].toMap().value(u"id"_s).toString());
            QVERIFY(!reveal->isVisible());
            QVERIFY(body->setProperty("text", u"Completed edit"_s));
            QVERIFY(QMetaObject::invokeMethod(control("emailDraftDone"), "click"));
            QTRY_VERIFY(compose->isVisible() && !mail.busy());
            const auto saved = storage.readDraft(scope, draftId);
            QVERIFY(saved.ok());
            QCOMPARE(saved.draft.plainBody, u"Completed edit"_s);
            QCOMPARE(saved.draft.to, recipients);
            QCOMPARE(saved.draft.cc, cc);
            QCOMPARE(saved.draft.bcc, bcc);
            QVERIFY(!saved.draft.interrupted);
            QCOMPARE(saved.draft.revision, revision + 1);
            QCOMPARE(saved.draft.attachmentCount, 1);
            QCOMPARE(saved.draft.attachments->front().data.value(), QByteArray("Sunday at noon"));
            QVERIFY(files->items().isEmpty());

            auto *search = control("emailDraftSearch");
            auto *discard = control("emailDraftDiscardSelected");
            auto *confirm = view->findChild<QObject *>(u"emailDraftDiscardConfirm"_s);
            QVERIFY(search && discard && confirm);
            const auto other = id();
            QVERIFY(storage.saveDraft(scope, {.draftId = other, .subject = u"Private notes"_s}).ok());
            const auto keep = id();
            QVERIFY(storage.saveDraft(scope, {.draftId = keep, .plainBody = u"Private notes"_s}).ok());
            QSignalSpy replies(&mail, &EmailClient::draftFinished);
            for (const auto &term : {u"PRIVATE@"_s, u"NOTES.TXT"_s, u"notes"_s}) {
                replies.clear();
                QVERIFY(search->setProperty("text", term));
                QTRY_COMPARE(replies.size(), 1);
                QCOMPARE(replies.first()[0].toString(), "list");
                QCOMPARE(replies.first()[3].toString(), "");
                const auto rows = replies.first()[2].toMap().value("drafts").toList();
                QCOMPARE(rows.size(), term == u"notes" ? 2 : 1);
                const auto summary = rows.first().toMap();
                if (rows.size() == 1)
                    QCOMPARE(summary.value("draftId").toString(), draftId);
                QVERIFY(summary.value("createdUtcMs").toLongLong() > 0);
                QCOMPARE(summary.value("revision").metaType().id(), QMetaType::QString);
                for (const auto key : {"cc", "bcc", "plainBody", "attachments"})
                    QVERIFY(!summary.contains(key));
            }
            QCOMPARE(list->property("count").toInt(), 2);
            list->forceActiveFocus();
            QTest::keyClick(&window, Qt::Key_A, Qt::ControlModifier);
            QTRY_VERIFY(discard->isVisible() && discard->isEnabled());
            QTest::keyClick(&window, Qt::Key_Delete);
            QTRY_VERIFY(confirm->property("opened").toBool());
            QVERIFY(window.activeFocusItem());
            QCOMPARE(window.activeFocusItem()->property("text").toString(), "Cancel");
            QTest::keyClick(&window, Qt::Key_Tab);
            QVERIFY(window.activeFocusItem());
            QCOMPARE(window.activeFocusItem()->property("text").toString(), "Discard");
            QTest::keyClick(&window, Qt::Key_Space);
            QTRY_COMPARE(replies.size(), 3);
            QCOMPARE(replies.at(1)[0].toString(), "discardMany");
            QCOMPARE(replies.at(1)[3].toString(), "");
            QCOMPARE(list->property("count").toInt(), 0);
            const auto remaining = storage.listDrafts(scope, 0, 50);
            QVERIFY(remaining.ok());
            QCOMPARE(remaining.drafts.size(), 1);
            QCOMPARE(remaining.drafts.first().draftId, keep);

            // Copy the current edit through the real client, then modify the
            // copy and check both independent rows and their attachment data.
            QVERIFY(QMetaObject::invokeMethod(compose, "click"));
            QTRY_VERIFY(control("emailDraftBody"));
            QVERIFY(control("emailDraftSubject")->setProperty("text", u"Field notes"_s));
            QVERIFY(control("emailDraftTo")->setProperty("text", u"sam@example.test"_s));
            QVERIFY(control("emailDraftCc")->setProperty("text", u"kim@example.test"_s));
            QVERIFY(control("emailDraftBcc")->setProperty("text", u"hidden@example.test"_s));
            QVERIFY(control("emailDraftBody")->setProperty("text", u"Original text"_s));
            QVERIFY(notes.open(QFile::WriteOnly));
            const auto payload = QByteArray::fromHex("00ff616200");
            QCOMPARE(notes.write(payload), payload.size());
            notes.close();
            files->addFiles({QUrl::fromLocalFile(notes.fileName())});
            QTRY_COMPARE(files->items().size(), 1);
            const auto initialId = files->items().first().toMap().value("id").toString();
            QVERIFY(QFile::remove(notes.fileName()));
            replies.clear();
            window.requestActivate();
            control("emailDraftBody")->forceActiveFocus();
            QTest::keyClick(&window, Qt::Key_D, Qt::ControlModifier);
            QTRY_COMPARE(control("emailDraftTitle")->property("text").toString(), "Draft copy");
            QCOMPARE(replies.last()[0].toString(), "duplicate");
            const auto copy = replies.last()[2].toMap().value("draftId").toString();
            const auto matches = storage.listDrafts(scope, 0, 50, {.search = u"Field notes"_s});
            QVERIFY(matches.ok());
            QCOMPARE(matches.drafts.size(), 2);
            const auto originalId = matches.drafts[0].draftId == copy
                ? matches.drafts[1].draftId : matches.drafts[0].draftId;
            const auto originalRow = storage.readDraft(scope, originalId);
            const auto copyRow = storage.readDraft(scope, copy);
            QVERIFY(originalRow.ok() && copyRow.ok());
            QCOMPARE(originalRow.draft.bcc, u"hidden@example.test"_s);
            QCOMPARE(copyRow.draft.bcc, originalRow.draft.bcc);
            QCOMPARE(copyRow.draft.plainBody, originalRow.draft.plainBody);
            QCOMPARE(copyRow.draft.attachmentCount, 1);
            QCOMPARE(originalRow.draft.attachmentCount, 1);
            const auto copyFile = copyRow.draft.attachments->first();
            QVERIFY(copyFile.id != initialId);
            QCOMPARE(copyFile.data.value(), payload);
            QCOMPARE(originalRow.draft.attachments->first().id, initialId);
            QVERIFY(control("emailDraftBody")->setProperty("text", u"New text"_s));
            // The platform chooser owns its selection once opened. Supply a
            // temporary home first and accept only our proposed test path.
            const auto home = qgetenv("HOME");
            const auto restoreHome = qScopeGuard([&] { qputenv("HOME", home); });
            QVERIFY(qputenv("HOME", QFile::encodeName(temporary.path())));
            const auto output = temporary.filePath(u"Field notes.eml"_s);
            const auto url = QUrl::fromLocalFile(output);
            QCOMPARE(files->suggestedMessage(u"Field notes"_s), url);
            QTest::keyClick(&window, Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier);
            auto *review = view->findChild<QObject *>(u"emailDraftExportReview"_s);
            auto *destination = view->findChild<QObject *>(u"emailDraftExportFile"_s);
            QVERIFY(review && destination);
            QTRY_VERIFY(review->property("opened").toBool());
            QVERIFY(QMetaObject::invokeMethod(control("emailDraftExportChoose"), "click"));
            QTRY_VERIFY(destination->property("visible").toBool());
            QTRY_COMPARE(destination->property("selectedFile").toUrl(), url);
            QVERIFY(QMetaObject::invokeMethod(destination, "accept"));
            QCOMPARE(destination->property("selectedFile").toUrl(), url);
            QTRY_VERIFY(!files->exporting());
            QVERIFY2(!files->exportFailed(), qPrintable(files->exportStatus()));
            QCOMPARE(files->exportStatus(), u"Saved the .eml file."_s);
            QFile exportedCopy(output);
            QVERIFY(exportedCopy.open(QIODevice::ReadOnly));
            const auto wire = exportedCopy.readAll();
            QVERIFY(wire.contains("Subject: Field notes\r\n"));
            QVERIFY(wire.contains("To: sam@example.test\r\n"));
            QVERIFY(wire.contains("Cc: kim@example.test\r\n"));
            QVERIFY(!wire.contains("hidden@example.test") && !wire.contains("Bcc:"));
            QVERIFY(wire.contains(QByteArray("New text").toBase64()));
            QVERIFY(wire.contains(payload.toBase64()));
            files->remove(copyFile.id);
            QVERIFY(QMetaObject::invokeMethod(control("emailDraftDone"), "click"));
            QTRY_VERIFY(compose->isVisible() && !mail.busy());
            const auto changed = storage.readDraft(scope, copy);
            const auto untouched = storage.readDraft(scope, originalId);
            QVERIFY(changed.ok() && untouched.ok());
            QCOMPARE(changed.draft.plainBody, u"New text"_s);
            QCOMPARE(changed.draft.attachmentCount, 0);
            QCOMPARE(untouched.draft.plainBody, u"Original text"_s);
            QCOMPARE(untouched.draft.revision, originalRow.draft.revision);
            QCOMPARE(untouched.draft.attachments->first().data.value(), payload);

            // Opening an export is read-only. Exercise the chooser and a real
            // file drop, then remove the source before accepting the import.
            auto *opener = control("emailOpenMessage");
            auto *picker = view->findChild<QObject *>(u"emailMessagePicker"_s);
            auto *preview = qobject_cast<EmailMessagePreview *>(mail.messagePreview());
            QVERIFY(opener && picker && preview);
            QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(temporary.path())));
            QVERIFY(picker->setProperty("selectedFile", url));
            QVERIFY(QMetaObject::invokeMethod(opener, "click"));
            QTRY_VERIFY(picker->property("visible").toBool());
            QTRY_COMPARE(picker->property("selectedFile").toUrl(), url);
            QVERIFY(QMetaObject::invokeMethod(picker, "accept"));
            QTRY_VERIFY(control("emailMessageClose"));
            QTRY_VERIFY(!preview->loading());
            QCOMPARE(preview->fields().value("plainBody").toString(), "New text");
            QVERIFY(!preview->fields().contains("bcc"));
            QVERIFY(files->items().isEmpty());
            QVERIFY(QMetaObject::invokeMethod(control("emailMessageClose"), "click"));
            QTRY_VERIFY(preview->fields().isEmpty());
            QTRY_VERIFY(opener->isEnabled() && !mail.busy());
            QCOMPARE(storage.listDrafts(scope, 0, 50, {.search = u"Field notes"_s}).drafts.size(), 2);

            QMimeData messageDropData;
            messageDropData.setUrls({url});
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
            const QPointF point(300, 300);
#else
            const QPoint point(300, 300);
#endif
            QDragEnterEvent enter(point, Qt::CopyAction, &messageDropData, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &enter);
            QVERIFY(enter.isAccepted());
            QDropEvent drop(point, Qt::CopyAction, &messageDropData, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &drop);
            QVERIFY(drop.isAccepted());
            QTRY_VERIFY(control("emailImportDraft") && control("emailImportDraft")->isEnabled());
            QVERIFY(exportedCopy.remove());
            replies.clear();
            QVERIFY(QMetaObject::invokeMethod(control("emailImportDraft"), "click"));
            QTRY_VERIFY(control("emailDraftBody"));
            QCOMPARE(replies.first()[0].toString(), "import");
            const auto savedImport = replies.first()[2].toMap();
            const auto importedId = savedImport.value("draftId").toString();
            QVERIFY(!savedImport.contains("attachments"));
            QVERIFY(importedId != copy && importedId != originalId);
            QVERIFY(!opener->isVisible());
            QCOMPARE(control("emailDraftBody")->property("text").toString(), "New text");
            QCOMPARE(control("emailDraftTo")->property("text").toString(), "sam@example.test");
            QCOMPARE(control("emailDraftCc")->property("text").toString(), "kim@example.test");
            QCOMPARE(control("emailDraftBcc")->property("text").toString(), "");
            QCOMPARE(files->items().size(), 1);
            QVERIFY(control("emailDraftBody")->setProperty("text", u"Imported edit"_s));
            QVERIFY(QMetaObject::invokeMethod(control("emailDraftDone"), "click"));
            QTRY_VERIFY(compose->isVisible() && !mail.busy());
            const auto edited = storage.readDraft(scope, importedId);
            QVERIFY(edited.ok());
            QCOMPARE(edited.draft.revision, 2);
            QCOMPARE(edited.draft.plainBody, "Imported edit");
            QCOMPARE(edited.draft.attachmentCount, 1);
            QCOMPARE(edited.draft.attachments->first().data.value(), payload);
            QCOMPARE(storage.readDraft(scope, copy).draft.plainBody, "New text");
            QCOMPARE(storage.readDraft(scope, originalId).draft.revision, originalRow.draft.revision);
        }
    }
}

QTEST_MAIN(EmailDraftsTest)
#include "email_drafts_test.moc"
