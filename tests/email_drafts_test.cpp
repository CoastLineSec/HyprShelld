#include "email/email_client.h"
#include "emaild/email_engine_service.h"

#include <QDBusConnection>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace HyprShelld;
using namespace HyprShelld::Emaild;
using namespace Qt::StringLiterals;

namespace {

QString id()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

} // namespace

class EmailDraftsTest final : public QObject {
    Q_OBJECT

private slots:
    void recoverAcrossWindows();
};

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
    EmailEngineService service(storage, nullptr, [&](const QString &peer) {
        return peer == frontend.baseService();
    });
    QVERIFY(backend.registerObject(QString::fromLatin1(emailObjectPath), &service,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));
    QVERIFY(backend.registerService(QString::fromLatin1(emailBusName)));
    QVERIFY(frontend.registerService(u"org.hyprshelld.EmailApp1"_s));

    const auto original = u"First line\n\n<hello> ☕"_s;
    QString draftId;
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
        const auto control = [&](const char *name) {
            return view->findChild<QQuickItem *>(QString::fromLatin1(name));
        };
        auto *list = control("emailDraftList");
        auto *compose = control("emailCompose");
        QVERIFY(list && compose);
        QTRY_VERIFY(compose->isVisible() && compose->isEnabled());
        if (!reopening) {
            QVERIFY(QMetaObject::invokeMethod(compose, "click"));
            auto *to = control("emailDraftTo");
            auto *body = control("emailDraftBody");
            QVERIFY(to && body);
            QVERIFY(to->setProperty("text", u"writer@example.test"_s));
            QVERIFY(body->setProperty("text", original));
            QTRY_VERIFY(!view->property("unsavedChanges").toBool());
            const auto page = storage.listDrafts(scope, 0, 50);
            QVERIFY(page.ok());
            QCOMPARE(page.drafts.size(), 1);
            draftId = page.drafts.front().draftId;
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
            QCOMPARE(control("emailDraftTo")->property("text").toString(), u"writer@example.test"_s);
            QVERIFY(body->setProperty("text", u"Completed edit"_s));
            QVERIFY(QMetaObject::invokeMethod(control("emailDraftDone"), "click"));
            QTRY_VERIFY(compose->isVisible() && !mail.busy());
            const auto saved = storage.readDraft(scope, draftId);
            QVERIFY(saved.ok());
            QCOMPARE(saved.draft.plainBody, u"Completed edit"_s);
            QVERIFY(!saved.draft.interrupted);
            QCOMPARE(saved.draft.revision, 2);
        }
    }
}

QTEST_MAIN(EmailDraftsTest)
#include "email_drafts_test.moc"
