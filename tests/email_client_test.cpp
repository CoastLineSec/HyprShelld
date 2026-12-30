#include "email_client.h"
#include "../src/application/mail_event_history.h"
#include "../src/application/mail_event.h"
#include "../src/application/mail_calendar_preferences.h"
#include <atomic>

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDateTime>
#include <QDesktopServices>
#include <QScopeGuard>
#include <QTimeZone>
#include <QFile>
#include <QSignalSpy>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QTest>
#include <QUuid>

using HyprShelld::EmailClient;
using HyprShelld::EmailAttachments;

namespace {

const auto profileId = QStringLiteral("11111111-1111-4111-8111-111111111111");
const auto accountId = QStringLiteral("22222222-2222-4222-8222-222222222222");
const auto connectionId = QStringLiteral("33333333-3333-4333-8333-333333333333");
const auto bindingReceipt = QStringLiteral("44444444-4444-4444-8444-444444444444");
const auto resourceId = QStringLiteral("55555555-5555-4555-8555-555555555555");
const auto identityId = QStringLiteral("66666666-6666-4666-8666-666666666666");

QVariantMap preferences()
{
    return {
        {QStringLiteral("backgroundEnabled"), true},
        {QStringLiteral("remoteImagesDefault"), false},
        {QStringLiteral("notificationPreview"), QStringLiteral("sender")},
        {QStringLiteral("messageListDensity"), QStringLiteral("comfortable")},
        {QStringLiteral("readingPane"), QStringLiteral("right")},
        {QStringLiteral("conversationView"), true},
        {QStringLiteral("undoSendSeconds"), 10},
        {QStringLiteral("attachmentReminders"), true},
    };
}

QVariantMap profile()
{
    return {
        {QStringLiteral("profileId"), profileId},
        {QStringLiteral("accountId"), accountId},
        {QStringLiteral("serviceConnectionId"), connectionId},
        {QStringLiteral("providerId"), QStringLiteral("fastmail")},
        {QStringLiteral("displayName"), QStringLiteral("Personal mail")},
        {QStringLiteral("adapterKind"), QStringLiteral("fastmail-jmap-mail")},
        {QStringLiteral("bindingReceipt"), bindingReceipt},
        {QStringLiteral("generation"), QVariant::fromValue<qulonglong>(4)},
        {QStringLiteral("activationState"), QStringLiteral("active")},
        {QStringLiteral("backgroundEnabled"), true},
        {QStringLiteral("allowedResourceIds"), QStringList{resourceId}},
        {QStringLiteral("sendingIdentityIds"), QStringList{identityId}},
        {QStringLiteral("storageHealth"), QStringLiteral("ready")},
        {QStringLiteral("dirtyDraftCount"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("queuedOutboxCount"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("unknownSubmissionCount"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("pendingMutationCount"), QVariant::fromValue<qulonglong>(0)},
    };
}

QVariantMap snapshot(const qulonglong revision = 7)
{
    return {
        {QStringLiteral("version"), 1u},
        {QStringLiteral("revision"), QVariant::fromValue<qulonglong>(revision)},
        {QStringLiteral("state"), QStringLiteral("ready")},
        {QStringLiteral("quiesceGeneration"), QVariant::fromValue<qulonglong>(0)},
        {QStringLiteral("mailState"), QStringLiteral("not-synchronized")},
        {QStringLiteral("preferences"), preferences()},
        {QStringLiteral("profiles"), QVariantList{profile()}},
    };
}

const auto inboxId = QStringLiteral("77777777-7777-4777-8777-777777777777");
const auto archiveId = QStringLiteral("88888888-8888-4888-8888-888888888888");
const auto messageId = QStringLiteral("99999999-9999-4999-8999-999999999999");

const auto trashId = QStringLiteral("aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa");
const auto projectsId = QStringLiteral("bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb");

QVariantList filingChoices()
{
    return {
        QVariantMap{{"folderId", inboxId}, {"name", "Inbox"}, {"role", "inbox"}},
        QVariantMap{{"folderId", archiveId}, {"name", "Archive"}, {"role", "archive"}},
        QVariantMap{{"folderId", trashId}, {"name", "Trash"}, {"role", "trash"}},
        QVariantMap{{"folderId", projectsId}, {"name", "Projects"}, {"role", "folder"}}
    };
}

QVariantMap imapSnapshot(int count = 1)
{
    auto value = snapshot();
    QVariantList profiles;
    for (int index = 0; index < count; ++index) {
        auto row = profile();
        row["adapterKind"] = "imap-smtp";
        if (index > 0) {
            row["profileId"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
            row["bindingReceipt"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
            row["displayName"] = QStringLiteral("Mailbox %1").arg(index);
        }
        profiles.append(row);
    }
    value["profiles"] = profiles;
    value["mailState"] = "metadata-available";
    return value;
}

QVariantMap cachedHeader()
{
    return {{"profileId", profileId}, {"folderId", inboxId}, {"messageId", messageId},
            {"sender", "Alex <alex@example.invalid>"}, {"subject", "Lunch plans"},
            {"recipients", "photos@example.invalid, friends@example.invalid"},
            {"receivedAtUtcMs", QVariant::fromValue(1725728376000LL)}, {"sizeBytes", QVariant::fromValue(123ULL)},
            {"unread", true}, {"flagged", false}, {"metadataOnly", true}, {"attachmentState", "unknown"}};
}

QVariantMap cachedMailbox(const QString &selected = inboxId)
{
    const auto folder = [](const QString &id, const QString &role) {
        return QVariantMap{{"profileId", profileId}, {"folderId", id}, {"name", role}, {"role", role},
            {"canIncludeInInbox", role == "folder"}, {"includedInInbox", role == "inbox"},
            {"selectable", true}, {"subscribed", true}, {"totalKnown", true}, {"total", QVariant::fromValue(1ULL)},
            {"unreadKnown", true}, {"unread", QVariant::fromValue(1ULL)}};
    };
    return {{"version", 1u}, {"profileId", profileId}, {"selectedFolderId", selected},
            {"state", "metadata-ready"}, {"errorCode", QString()}, {"hasMore", false}, {"canFetchOlder", false},
            {"folders", QVariantList{folder(inboxId, "inbox"), folder(archiveId, "archive")}},
            {"messages", selected == inboxId ? QVariantList{cachedHeader()} : QVariantList{}}};
}

QVariantMap mailboxPage()
{
    const QVariantList folders{
        QVariantMap{{"folderId", inboxId}, {"name", "Inbox"}, {"alias", ""}, {"muted", false}},
        QVariantMap{{"folderId", archiveId}, {"name", "Archive"}, {"alias", "Past"}, {"muted", true}}};
    return {{"profileId", profileId}, {"revision", 1ULL}, {"colorSlot", "auto"}, {"quietStart", -1},
            {"quietEnd", -1}, {"cacheLimit", 128}, {"cachedCount", 17}, {"folders", folders}};
}

QVariantMap mailboxEdits()
{
    return {{"colorSlot", "#79aBe0"}, {"quietStart", 1320.0}, {"quietEnd", 420.0},
            {"cacheLimit", 16.0}, {"clearCache", true},
            {"folders", QVariantList{QVariantMap{{"folderId", inboxId}, {"alias", "Today"}, {"muted", true}}}}};
}

QDBusConnection draftBus()
{
    return QDBusConnection::connectToBus(QDBusConnection::SessionBus, "draft-test-client");
}

bool testEngine(const QDBusConnection &, const QString &owner)
{
    return owner == QDBusConnection::sessionBus().baseService();
}

QVariantMap draftValues(const QString &id)
{
    return {{"draftId", id}, {"revision", "0"}, {"to", "first@example.test"},
            {"cc", "Partial entry"}, {"bcc", "private@example.test"}, {"subject", "✉"},
            {"plainBody", "Hello\n\t<b>plain text</b>"}, {"interrupted", true}};
}

QVariantMap storedDraft(const QString &id, const QVariantList &files)
{
    auto draft = draftValues(id);
    draft["revision"] = QVariant::fromValue<qulonglong>(1);
    draft["updatedUtcMs"] = QVariant::fromValue<qlonglong>(1720000000000);
    draft["attachmentCount"] = static_cast<uint>(files.size());
    draft["attachments"] = files;
    return draft;
}

class FakeEmailRuntime final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.hyprshelld.Email1")

public:
    explicit FakeEmailRuntime(QVariantMap value = snapshot())
        : snapshot_(std::move(value))
    {
    }

    ~FakeEmailRuntime() override { stop(); }

    bool start()
    {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerObject(QStringLiteral("/org/hyprshelld/Email1"), this,
                QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals))
            return false;
        if (!bus.registerService(QStringLiteral("org.hyprshelld.Email1"))) {
            bus.unregisterObject(QStringLiteral("/org/hyprshelld/Email1"));
            return false;
        }
        started_ = true;
        return true;
    }

    void stop()
    {
        if (!started_)
            return;
        auto bus = QDBusConnection::sessionBus();
        bus.unregisterObject(QStringLiteral("/org/hyprshelld/Email1"));
        bus.unregisterService(QStringLiteral("org.hyprshelld.Email1"));
        started_ = false;
    }

    void replaceSnapshot(QVariantMap value)
    {
        snapshot_ = std::move(value);
        emit SnapshotChanged(snapshot_.value(QStringLiteral("revision")).toULongLong());
    }

    QVariantMap syncStatus;
    QVariantMap optionsReply = mailboxPage();
    QVariantMap savedOptions;
    QVariantList optionsBinding;
    bool delayOptions = false;
    int optionsWrites = 0;
    QVariantMap lastPreferences;
    QString lastRequestId;
    qulonglong lastExpectedRevision = 0;
    int saveCount = 0;
    int readCount = 0;
    bool failSave = false;
    bool unchangedRevision = false;
    QVariantMap draft;
    QVariantList submittedFiles;
    QVariantMap page;
    QVariantMap lastQuery;
    QVariantMap discarded;
    QDBusMessage delayed;
    int draftCalls = 0;
    QList<QStringList> submissions;
    QList<QVariantList> scheduleCalls;
    QString scheduleError;
    QStringList checks;
    bool delaySave = false;
    bool conflict = false;
    bool badAck = false;
    bool delayMailbox = false;
    bool delayReading = false;
    QHash<QString, QVariantMap> directories;
    QStringList identityRequests;
    bool delayIdentities = false;
    QDBusMessage identityRead;
    QVariantMap bodyOverrides;
    QList<QVariantList> bodyRequests;
    QList<QVariantList> visibleRequests;
    QList<QVariantList> downloads;
    QStringList cancellations;
    QVariantMap fileOverrides;
    QVariantMap delayedFile;
    bool delayDownload = false;
    QVariantMap olderProfiles;
    QVariantMap inboxUnread;
    QStringList populateCombinedPage(const QVariantMap &second)
    {
        QStringList ids;
        for (int index = 0; index < 100; ++index) {
            ids.append(QUuid::createUuid().toString(QUuid::WithoutBraces));
            auto row = cachedHeader();
            row["messageId"] = ids.last();
            row["receivedAtUtcMs"] = 1000LL - index;
            row["accountName"] = "Personal mail";
            row["folderName"] = "Inbox";
            if (index == 51)
                row["folderId"] = archiveId;
            if (index >= 52) {
                row["profileId"] = second.value("profileId");
                row["accountName"] = second.value("displayName");
            }
            combinedMessages.append(row);
        }
        return ids;
    }

    static void filterPage(QVariantMap &result, qlonglong beforeDate, const QString &beforeId, uint limit)
    {
        auto rows = result.value("messages").toList();
        while (!beforeId.isEmpty() && !rows.isEmpty()) {
            const auto current = rows.first().toMap();
            const auto date = current.value("receivedAtUtcMs").toLongLong();
            if (date < beforeDate || (date == beforeDate && current.value("messageId").toString() > beforeId))
                break;
            rows.removeFirst();
        }
        result["hasMore"] = rows.size() > limit;
        result["messages"] = rows.mid(0, limit);
    }

    QVariantList combinedMessages;
    QVariantMap filingFolders;
    QList<QVariantList> moves;
    QList<QVariantMap> moveReplies;
    bool delayMove = false;
    QList<QVariantList> snoozeRequests;
    QVariantList snoozedMessages;
    bool delaySnooze = false;
    QList<QVariantList> flagRequests;
    QList<QVariantMap> flagReplies;
    bool delayFlags = false;
    QVariantMap mailbox;
    QStringList folderRequests;
    QStringList syncRequests;
    QStringList targets;
    QStringList roles;
    QStringList beforeIds;
    QList<qlonglong> beforeDates;
    QList<bool> olderRequests;
    QVariantMap nextMailbox;
    QStringList inclusions;
    int unifiedReads = 0;
    QVariantList smartRows;
    int smartReads = 0;
    int smartChanges = 0;
    bool delaySmart = false;
    QString smartError;
    QList<QVariantMap> searches;
    QVariantList searchRows;
    bool delaySearch = false;
    int cancelledSearches = 0;
    QVariantMap historyReply;
    bool delayRecipients = false;
    QStringList recipientReads;
    QVariantMap templateChange;
    QVariantMap templateOverrides;
    QString templateError;
    QVariantList templateRows;
    bool delayTemplates = false;

public slots:
    QVariantMap ListTemplates(const QString &id, const QString &receipt, qulonglong generation)
    {
        ++draftCalls;
        if (id != profileId || receipt != bindingReceipt || generation != 4)
            return {};
        if (delayTemplates) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        if (!templateError.isEmpty()) {
            sendErrorReply(QStringLiteral("org.hyprshelld.Email1.Error.") + templateError, "private engine detail");
            return {};
        }
        QVariantMap result{{"version", 1u}, {"profileId", id}, {"templates", templateRows}};
        result.insert(templateOverrides);
        return result;
    }

    QVariantMap SaveTemplate(const QString &id, const QString &receipt, qulonglong generation,
                             const QVariantMap &entry)
    {
        templateChange = entry;
        if (!badAck && templateError.isEmpty()) {
            auto saved = entry;
            saved["revision"] = entry.value("revision").toULongLong() + 1;
            templateRows = {saved};
        }
        return ListTemplates(id, receipt, generation);
    }

    QVariantMap DeleteTemplate(const QString &id, const QString &receipt, qulonglong generation,
                               const QString &key, qulonglong revision)
    {
        templateChange = {{"templateId", key}, {"revision", revision}};
        if (!badAck && templateError.isEmpty())
            templateRows.clear();
        return ListTemplates(id, receipt, generation);
    }

    QVariantMap GetRecipientHistory(const QString &id, const QString &, qulonglong)
    {
        recipientReads.append(id);
        if (delayRecipients) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        return historyReply;
    }

    QVariantMap GetIdentities(const QString &id, const QString &receipt, qulonglong generation)
    {
        identityRequests.append(id);
        if (delayIdentities) {
            identityRead = message();
            setDelayedReply(true);
            return {};
        }
        for (const auto &value : snapshot_.value("profiles").toList()) {
            const auto row = value.toMap();
            if (row.value("profileId") == id && row.value("bindingReceipt") == receipt
                && row.value("generation").toULongLong() == generation)
                return directories.value(id, {{"version", 1u}, {"profileId", id}, {"available", false},
                                               {"defaultId", QString{}}, {"identities", QVariantList{}}});
        }
        return {};
    }

    bool SetVisibleMessage(const QString &id, const QString &receipt, qulonglong generation,
                           const QString &folder, const QString &key)
    {
        visibleRequests.append(QVariantList{id, receipt, generation, folder, key});
        return true;
    }

    QVariantMap ReadMessage(const QString &id, const QString &receipt, qulonglong generation,
                            const QString &folder, const QString &messageId)
    {
        bodyRequests.append(QVariantList{id, receipt, generation, folder, messageId});
        if (delayReading) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        QVariantMap result{{"version", 1u}, {"profileId", id}, {"folderId", folder}, {"messageId", messageId},
                           {"state", "loaded"}, {"plainText", "Hi\n<img src='https://example.invalid/pixel'>"}};
        result.insert(bodyOverrides);
        return result;
    }

    QVariantMap CheckAttachments(const QString &id, const QString &receipt, qulonglong generation,
                                 const QString &folder, const QString &key)
    {
        return ReadMessage(id, receipt, generation, folder, key);
    }

    QVariantMap DownloadAttachment(const QString &request, const QString &id, const QString &receipt,
                                   qulonglong generation, const QString &folder, const QString &key,
                                   const QString &file)
    {
        downloads.append({request, id, receipt, generation, folder, key, file});
        QVariantMap reply{{"requestId", request}, {"profileId", id}, {"version", 1u}, {"folderId", folder},
                          {"messageId", key}, {"attachmentId", file}, {"state", "ready"}, {"data", QByteArray("abc")}};
        reply.insert(fileOverrides);
        if (delayDownload) {
            delayed = message();
            delayedFile = reply;
            setDelayedReply(true);
            return {};
        }
        return reply;
    }

    bool CancelAttachment(const QString &request)
    {
        cancellations.append(request);
        return true;
    }

    QVariantMap ListDrafts(const QString &id, const QString &receipt, qulonglong generation, uint offset)
    {
        ++draftCalls;
        if (id != profileId || receipt != bindingReceipt || generation != 4 || offset != 50)
            return {};
        return page;
    }

    QVariantMap ListOutbox(const QString &id, const QString &receipt, qulonglong generation, uint offset)
    {
        return ListDrafts(id, receipt, generation, offset);
    }

    QVariantMap ReviewOutbox(const QString &id, const QString &receipt, qulonglong generation,
                             const QString &outboxId)
    {
        return GetDraft(id, receipt, generation, outboxId);
    }

    bool ScheduleOutbox(const QString &id, const QString &receipt, qulonglong generation,
                        const QString &outboxId, const QString &confirmation, const QString &scheduleId,
                        qlonglong scheduledUtcMs, const QString &timeZone)
    {
        scheduleCalls.append({id, receipt, generation, outboxId, confirmation, scheduleId, scheduledUtcMs, timeZone});
        if (!scheduleError.isEmpty()) {
            sendErrorReply(QStringLiteral("org.hyprshelld.Email1.Error.") + scheduleError, "private engine detail");
            return false;
        }
        if (delaySave) {
            setDelayedReply(true);
            delayed = message();
        }
        return !badAck;
    }

    qulonglong CancelScheduledOutbox(const QString &id, const QString &receipt, qulonglong generation,
                                     const QString &outboxId, const QString &scheduleId)
    {
        scheduleCalls.append({id, receipt, generation, outboxId, scheduleId});
        return badAck ? 0 : 9007199254740993ULL;
    }

    QVariantMap SendOutbox(const QString &id, const QString &receipt, qulonglong generation,
                            const QString &outboxId, const QString &confirmation)
    {
        submissions.append({outboxId, confirmation});
        if (conflict) {
            sendErrorReply("org.hyprshelld.Email1.Error.InvalidRequest", "private blind copy");
            return {};
        }
        if (delaySave) {
            setDelayedReply(true);
            delayed = message();
            return {};
        }
        return GetDraft(id, receipt, generation, outboxId);
    }

    QVariantMap CheckSubmission(const QString &id, const QString &receipt, qulonglong generation,
                                 const QString &outboxId)
    {
        checks.append(outboxId);
        return GetDraft(id, receipt, generation, outboxId);
    }

    QVariantMap ReviewDraft(const QString &id, const QString &receipt, qulonglong generation,
                            const QString &draftId, qulonglong expected)
    {
        return expected == 9007199254740993ULL ? GetDraft(id, receipt, generation, draftId) : QVariantMap{};
    }

    QVariantMap QueueDraft(const QString &id, const QString &receipt, qulonglong generation,
                           const QString &draftId, qulonglong expected)
    {
        return ReviewDraft(id, receipt, generation, draftId, expected);
    }

    QVariantMap RetryOutbox(const QString &id, const QString &receipt, qulonglong generation,
                            const QString &outboxId)
    {
        return GetDraft(id, receipt, generation, outboxId);
    }

    QVariantMap QueryDrafts(const QString &id, const QString &receipt, qulonglong generation,
                            uint offset, const QVariantMap &query)
    {
        lastQuery = query;
        return ListDrafts(id, receipt, generation, offset);
    }

    bool DiscardDrafts(const QString &id, const QString &receipt, qulonglong generation,
                       const QVariantMap &revisions)
    {
        ++draftCalls;
        discarded = revisions;
        return id == profileId && receipt == bindingReceipt && generation == 4;
    }

    QVariantMap GetDraft(const QString &id, const QString &receipt, qulonglong generation,
                         const QString &)
    {
        ++draftCalls;
        return id == profileId && receipt == bindingReceipt && generation == 4 ? draft : QVariantMap{};
    }

    qulonglong SaveDraft(const QString &id, const QString &receipt, qulonglong generation,
                         const QString &draftId, qulonglong revision, const QVariantMap &fields)
    {
        ++draftCalls;
        if (id != profileId || receipt != bindingReceipt || generation != 4)
            return 0;
        submittedFiles.clear();
        if (fields.contains("attachments")) {
            const auto items = qdbus_cast<QVariantList>(fields.value("attachments"));
            for (const auto &item : items)
                submittedFiles.append(qdbus_cast<QVariantMap>(item));
        }
        if (delaySave) {
            setDelayedReply(true);
            delayed = message();
            return 0;
        }
        if (conflict) {
            sendErrorReply("org.hyprshelld.Email1.Error.RevisionConflict", "private engine detail");
            return 0;
        }
        draft = fields;
        draft["draftId"] = draftId;
        draft["revision"] = QVariant::fromValue(revision + 1);
        draft["updatedUtcMs"] = QVariant::fromValue<qlonglong>(1720000000000);
        return badAck ? revision : revision + 1;
    }

    bool DiscardDraft(const QString &id, const QString &receipt, qulonglong generation,
                      const QString &draftId, qulonglong revision)
    {
        ++draftCalls;
        return !badAck && id == profileId && receipt == bindingReceipt && generation == 4
            && draftId == draft.value("draftId").toString() && revision == draft.value("revision").toULongLong();
    }

    QVariantMap GetMailboxPage(const QString &id, const QString &folder, qlonglong beforeDate, const QString &beforeId, uint limit)
    {
        beforeIds.append(beforeId);
        beforeDates.append(beforeDate);
        folderRequests.append(folder);
        if (delayMailbox) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        if (id != profileId || !limit || limit > 100)
            return {};
        if (mailbox.value("messages").toList().size() > 100) {
            auto result = mailbox;
            filterPage(result, beforeDate, beforeId, limit);
            return result;
        }
        if (!beforeId.isEmpty()) {
            auto result = nextMailbox;
            filterPage(result, beforeDate, beforeId, limit);
            return result;
        }
        return mailbox.isEmpty() ? cachedMailbox(folder.isEmpty() ? inboxId : folder) : mailbox;
    }

    QVariantMap OrganizeMessages(const QString &id, const QString &receipt, qulonglong generation,
                                  const QString &folder, const QStringList &ids, const QString &action,
                                  const QString &destination, const QString &token)
    {
        moves.append(QVariantList{id, receipt, generation, folder, ids, action, destination, token});
        if (delayMove) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        if (!moveReplies.isEmpty())
            return moveReplies.takeFirst();
        return {{"state", "complete"}, {"confirmed", ids},
                {"undoToken", action == "undo" ? QString{} : QUuid::createUuid().toString(QUuid::WithoutBraces)}};
    }

    QVariantMap SetMessageFlags(const QString &id, const QString &receipt, qulonglong generation,
                                const QString &folder, const QStringList &ids, const QString &action)
    {
        flagRequests.append(QVariantList{id, receipt, generation, folder, ids, action});
        if (delayFlags) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        if (!flagReplies.isEmpty())
            return flagReplies.takeFirst();
        return {{"state", "complete"}, {"confirmed", ids}};
    }

    bool SetSnooze(const QString &id, const QString &receipt, qulonglong generation,
                    const QString &folder, const QString &key, qlonglong previous, qlonglong until)
    {
        snoozeRequests.append(QVariantList{id, receipt, generation, folder, key, previous, until});
        if (delaySnooze) {
            delayed = message();
            setDelayedReply(true);
            return false;
        }
        if (conflict) {
            sendErrorReply("org.hyprshelld.Email1.Error.RevisionConflict", "private engine detail");
            return false;
        }
        emit SnoozedChanged();
        return !badAck;
    }

    bool SetInboxFolder(const QString &id, const QString &receipt, qulonglong generation, const QString &folder, bool included)
    {
        if (id != profileId || receipt != bindingReceipt || generation != 4)
            return false;
        inclusions.append(folder);
        auto folders = mailbox.value("folders").toList();
        for (auto &value : folders) {
            auto entry = value.toMap();
            if (entry.value("folderId") == folder) {
                entry["includedInInbox"] = included;
                value = entry;
            }
        }
        mailbox["folders"] = folders;
        return !badAck;
    }

    QVariantMap ListSmartMailboxes()
    {
        ++smartReads;
        return {{"mailboxes", smartRows}};
    }

    QVariantMap SaveSmartMailbox(const QString &id, qulonglong revision, const QString &name, const QVariantMap &query)
    {
        ++smartChanges;
        if (delaySmart) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        if (!smartError.isEmpty()) {
            sendErrorReply(QStringLiteral("org.hyprshelld.Email1.Error.") + smartError, "private engine detail");
            return {};
        }
        const auto key = id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : id;
        if (!badAck)
            smartRows = {QVariantMap{{"id", key}, {"revision", revision + 1}, {"name", name}, {"query", query}}};
        return {{"mailboxes", smartRows}, {"savedId", key}};
    }

    QVariantMap DeleteSmartMailbox(const QString &id, qulonglong revision)
    {
        ++smartChanges;
        const auto row = smartRows.value(0).toMap();
        if (!badAck && row.value("id") == id && row.value("revision").toULongLong() == revision)
            smartRows.clear();
        return {{"mailboxes", smartRows}};
    }

    QVariantMap SearchMessages(const QVariantMap &query, qlonglong beforeDate, const QString &beforeId, uint limit)
    {
        searches.append(query);
        beforeIds.append(beforeId);
        beforeDates.append(beforeDate);
        if (delaySearch) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        if (limit != 100)
            return {};
        return {{"version", 1u}, {"state", "ready"}, {"errorCode", QString()},
                {"hasMore", searchRows.size() > 100}, {"filingFolders", filingFolders},
                {"messages", searchRows.mid(0, 100)}};
    }

    bool CancelSearch()
    {
        ++cancelledSearches;
        return true;
    }

    QVariantMap GetUnifiedPage(const QString &role, qlonglong beforeDate, const QString &beforeId, uint limit)
    {
        roles.append(role);
        beforeIds.append(beforeId);
        beforeDates.append(beforeDate);
        ++unifiedReads;
        if (!limit || limit > 100)
            return {};
        auto header = cachedHeader();
        header["accountName"] = "Personal mail";
        header["folderName"] = role;
        QVariantMap result{{"version", 1u}, {"state", "ready"}, {"errorCode", QString()},
                {"hasMore", false}, {"canFetchOlder", !olderProfiles.isEmpty()},
                {"olderProfiles", olderProfiles}, {"inboxUnread", inboxUnread},
                {"messages", combinedMessages.isEmpty() ? QVariantList{header} : combinedMessages}};
        if (role == "snoozed")
            result["messages"] = snoozedMessages;
        else if (!beforeId.isEmpty() || combinedMessages.size() > limit) {
            filterPage(result, beforeDate, beforeId, limit);
        }
        if (!filingFolders.isEmpty())
            result["filingFolders"] = filingFolders;
        return result;
    }

    QVariantMap RequestFolderSync(const QString &request, const QString &id, const QString &receipt,
                                  qulonglong generation, const QString &target, bool older)
    {
        if (QUuid(request).isNull())
            return {};
        for (const auto &value : snapshot_.value("profiles").toList()) {
            const auto row = value.toMap();
            if (row.value("profileId") == id && row.value("bindingReceipt") == receipt
                && row.value("generation").toULongLong() == generation) {
                syncRequests.append(id);
                targets.append(target);
                olderRequests.append(older);
                return {{"version", 1u}, {"requestId", badAck ? QString("private-error") : request},
                        {"profileId", id}, {"state", "queued"}};
            }
        }
        return {};
    }

    QVariantMap GetMailboxOptions(const QString &id, const QString &receipt, qulonglong generation)
    {
        optionsBinding = {id, receipt, generation};
        if (delayOptions) {
            delayed = message();
            setDelayedReply(true);
            return {};
        }
        return optionsReply;
    }

    QVariantMap SetMailboxOptions(const QString &id, const QString &receipt, qulonglong generation,
                                  qulonglong revision, const QVariantMap &options)
    {
        ++optionsWrites;
        savedOptions = options;
        if (conflict || revision != 1) {
            sendErrorReply("org.hyprshelld.Email1.Error.RevisionConflict", "private engine detail");
            return {};
        }
        auto row = snapshot_.value("profiles").toList().first().toMap();
        row["colorSlot"] = options.value("colorSlot");
        snapshot_["profiles"] = QVariantList{row};
        return GetMailboxOptions(id, receipt, generation);
    }

    QVariantMap GetInboxPreferences() { return syncStatus; }
    QVariantMap GetSnapshot()
    {
        ++readCount;
        return snapshot_;
    }

    qulonglong SetPreferences(const QString &requestId,
                             qulonglong expectedRevision,
                             const QVariantMap &nextPreferences)
    {
        ++saveCount;
        lastRequestId = requestId;
        lastExpectedRevision = expectedRevision;
        lastPreferences = nextPreferences;
        if (failSave)
            return 0;
        if (unchangedRevision)
            return expectedRevision;
        snapshot_.insert(QStringLiteral("preferences"), nextPreferences);
        const auto nextRevision = snapshot_.value(QStringLiteral("revision")).toULongLong() + 1;
        snapshot_.insert(QStringLiteral("revision"), QVariant::fromValue<qulonglong>(nextRevision));
        emit SnapshotChanged(nextRevision);
        return nextRevision;
    }

signals:
    void AttachmentProgress(const QString &request, int progress);
    void SyncStatusChanged();
    void OutboxChanged();
    void SnoozedChanged();
    void SnapshotChanged(qulonglong revision);
    void MailboxChanged(const QString &id, const QString &state, const QString &error);
    void AuthorityChanged(bool available);

private:
    QVariantMap snapshot_;
    bool started_ = false;
};

} // namespace

class LinkSink final : public QObject {
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void capture(const QUrl &url) { opened << url; }
};

class EmailClientTest final : public QObject {
    Q_OBJECT
    QTemporaryDir state_;

private slots:
    void initTestCase()
    {
        QVERIFY(state_.isValid());
        QVERIFY(qputenv("XDG_STATE_HOME", QFile::encodeName(state_.path())));
        QVERIFY(qputenv("XDG_CONFIG_HOME", QFile::encodeName(state_.path())));
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        const auto names = bus.interface()->activatableServiceNames();
        QVERIFY(names.isValid());
        QCOMPARE(names.value(), QStringList{QStringLiteral("org.freedesktop.DBus")});
    }

    void strictSnapshotProjectsPresentationOnly()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(client.density(), QStringLiteral("comfortable"));
        QCOMPARE(client.readingPane(), QStringLiteral("right"));
        QCOMPARE(client.profiles().size(), 6);
        QVERIFY(client.folders().isEmpty());
        QVERIFY(client.messages().isEmpty());
        const auto projected = client.profiles().first().toMap();
        QCOMPARE(projected.size(), 14);
        QCOMPARE(projected.value("colorSlot").toString(), "companion");
        QVERIFY(projected.value("conversationView").toBool());
        QVERIFY(projected.value("backgroundEnabled").toBool());
        QVERIFY(!projected.contains("syncInterval"));
        QCOMPARE(projected.value("sendingProvider").toString(), QStringLiteral("Fastmail"));
        QCOMPARE(projected.value("identityState").toString(), "unknown");
        QVERIFY(projected.value("syncEligible").toBool());
        QVERIFY(!projected.value("unified").toBool());
        QVERIFY(!projected.value("syncing").toBool());
        QVERIFY(!projected.value("draftScope").toString().isEmpty());
        QCOMPARE(projected.value(QStringLiteral("profileId")).toString(), profileId);
        QCOMPARE(projected.value(QStringLiteral("accountName")).toString(), QStringLiteral("Personal mail"));
        QCOMPARE(projected.value(QStringLiteral("statusText")).toString(),
            QStringLiteral("Ready to sync"));
        QVERIFY(!projected.contains(QStringLiteral("accountId")));
        QVERIFY(!projected.contains(QStringLiteral("serviceConnectionId")));
        QVERIFY(!projected.contains(QStringLiteral("bindingReceipt")));
        for (const auto &value : projected) {
            const auto text = value.toString();
            QVERIFY(!text.contains(accountId));
            QVERIFY(!text.contains(connectionId));
            QVERIFY(!text.contains(bindingReceipt));
        }
    }

    void mailboxOptionsProjectAndSaveScopedChanges()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy saved(&client, &EmailClient::mailboxOptionsSaved);
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        QCOMPARE(client.messages().first().toMap().value("accountColorSlot").toString(), "companion");
        QVERIFY(runtime.optionsBinding.isEmpty() && client.mailboxOptions().isEmpty());
        client.requestMailboxOptions(scope);
        QTRY_VERIFY(!client.mailboxOptionsBusy());
        QCOMPARE(runtime.optionsBinding, (QVariantList{profileId, bindingReceipt, 4ULL}));
        auto options = mailboxPage();
        options["scope"] = scope;
        QCOMPARE(client.mailboxOptions(), options);

        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        auto &reply = runtime.optionsReply;
        reply.insert(QVariantMap{{"revision", 2ULL}, {"colorSlot", "#79aBe0"}, {"cacheLimit", 16},
                                 {"cachedCount", 0}, {"quietStart", 1320}, {"quietEnd", 420}});
        auto folders = reply.value("folders").toList();
        auto inbox = folders.first().toMap();
        inbox["muted"] = true;
        inbox["alias"] = "Today";
        folders[0] = inbox;
        reply["folders"] = folders;
        runtime.mailbox = cachedMailbox();
        auto listed = runtime.mailbox.value("folders").toList();
        auto renamed = listed.first().toMap();
        renamed["name"] = "Today";
        listed[0] = renamed;
        runtime.mailbox["folders"] = listed;
        client.saveMailboxOptions(scope, 1, mailboxEdits());
        client.saveMailboxOptions(scope, 1, mailboxEdits());
        QTRY_VERIFY(!client.busy() && saved.size() == 1);
        QCOMPARE(runtime.optionsWrites, 1);
        QCOMPARE(runtime.savedOptions.value("quietStart").typeId(), QMetaType::Int);
        QCOMPARE(runtime.savedOptions.value("cacheLimit").toInt(), 16);
        QCOMPARE(runtime.optionsBinding, (QVariantList{profileId, bindingReceipt, 4ULL}));
        QCOMPARE(client.mailboxOptions().value("folders").toList(), folders);
        QCOMPARE(client.mailboxOptions().value("revision").toULongLong(), 2ULL);
        QCOMPARE(client.mailboxOptions().value("cachedCount").toInt(), 0);
        QVERIFY(client.mailboxOptionsError().isEmpty() && client.reading().isEmpty());
        QCOMPARE(client.profiles().first().toMap().value("colorSlot").toString(), "#79aBe0");
        QCOMPARE(client.messages().first().toMap().value("accountColorSlot").toString(), "#79aBe0");
        QCOMPARE(client.folders().first().toMap().value("name").toString(), "Today");
        QCOMPARE(client.activeFolder(), inboxId);
        QCOMPARE(runtime.bodyRequests.size(), 1);
        QVERIFY(runtime.moves.isEmpty() && runtime.syncRequests.isEmpty() && runtime.flagRequests.isEmpty());
        client.requestMailboxOptions({});
        QVERIFY(client.mailboxOptions().isEmpty());
    }

    void mailboxOptionsRejectInvalidChangesAndStaleReplies()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy saved(&client, &EmailClient::mailboxOptionsSaved);
        client.start();
        QTRY_VERIFY(client.available() && !client.busy());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        client.requestMailboxOptions("other");
        QVERIFY(!client.mailboxOptionsError().isEmpty() && runtime.optionsBinding.isEmpty());
        const auto original = mailboxPage();
        for (const auto &invalid : QList<QVariantMap>{{{"profileId", accountId}}, {{"revision", 0ULL}},
                 {{"private", true}}, {{"colorSlot", "#fff"}}, {{"quietStart", 0}}, {{"cachedCount", 129}}}) {
            runtime.optionsReply = original;
            runtime.optionsReply.insert(invalid);
            client.requestMailboxOptions(scope);
            QTRY_VERIFY(!client.mailboxOptionsBusy());
            QVERIFY(!client.mailboxOptionsError().isEmpty() && client.mailboxOptions().isEmpty());
        }
        runtime.optionsReply = original;
        client.requestMailboxOptions(scope);
        QTRY_VERIFY(!client.mailboxOptionsBusy() && client.mailboxOptionsError().isEmpty());
        const auto previous = client.mailboxOptions();
        client.saveMailboxOptions("other", 1, mailboxEdits());
        client.saveMailboxOptions(scope, 2, mailboxEdits());
        const auto edit = mailboxEdits().value("folders").toList().first().toMap();
        for (const auto &invalid : QList<QVariantMap>{{{"quietStart", 420}}, {{"quietEnd", 0.5}},
                 {{"colorSlot", "#123ABC00"}}, {{"cacheLimit", 10}}, {{"clearCache", "yes"}},
                 {{"folders", QVariantList{edit, edit}}},
                 {{"folders", QVariantList{QVariantMap{{"folderId", trashId}, {"alias", ""}, {"muted", true}}}}},
                 {{"folders", QVariantList{QVariantMap{{"folderId", inboxId}, {"alias", "a\nb"}, {"muted", true}}}}}}) {
            auto input = mailboxEdits();
            input.insert(invalid);
            client.saveMailboxOptions(scope, 1, input);
            QVERIFY(!client.mailboxOptionsBusy() && !client.mailboxOptionsError().isEmpty());
        }
        QCOMPARE(runtime.optionsWrites, 0);
        for (bool conflict : {true, false}) {
            runtime.conflict = conflict;
            client.saveMailboxOptions(scope, 1, mailboxEdits());
            QTRY_VERIFY(!client.mailboxOptionsBusy());
            QVERIFY(!client.mailboxOptionsError().isEmpty() && !client.mailboxOptionsError().contains("private"));
            QCOMPARE(client.mailboxOptions(), previous);
            QVERIFY(saved.isEmpty());
        }
        runtime.delayOptions = true;
        client.saveMailboxOptions(scope, 1, mailboxEdits());
        QTRY_COMPARE(runtime.optionsWrites, 3);
        auto replacement = imapSnapshot();
        auto account = replacement.value("profiles").toList().first().toMap();
        account["generation"] = 5ULL;
        account["bindingReceipt"] = identityId;
        replacement["profiles"] = QVariantList{account};
        replacement["revision"] = 8ULL;
        runtime.replaceSnapshot(replacement);
        QTRY_VERIFY(client.mailboxOptions().isEmpty() && !client.mailboxOptionsBusy());
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(original))));
        QTest::qWait(50);
        QVERIFY(client.mailboxOptions().isEmpty() && client.mailboxOptionsError().isEmpty() && saved.isEmpty());
        client.requestMailboxOptions(scope);
        QVERIFY(!client.mailboxOptionsError().isEmpty());
        emit runtime.AuthorityChanged(false);
        QTRY_VERIFY(!client.available());
        QVERIFY(client.mailboxOptions().isEmpty() && client.mailboxOptionsError().isEmpty());
    }

    void syncStatusStaysPrivateAndBoundToTheCurrentAccount()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        QVariantMap status{{"bindingReceipt", bindingReceipt}, {"generation", 4ULL},
            {"syncInterval", 15u}, {"allowMetered", false}, {"pauseOnBattery", true},
            {"notificationsEnabled", false}, {"notificationPreview", "count"},
            {"notificationsAvailable", true},
            {"backgroundState", "scheduled"}, {"lastSyncUtcMs", 1000LL}, {"newMessages", 3u}};
        runtime.syncStatus.insert(profileId, status);
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        const auto profile = [&] { return client.profiles().value(0).toMap(); };
        QTRY_COMPARE(profile().value("syncInterval").toUInt(), 15u);
        QCOMPARE(profile().value("newMessages").toUInt(), 3u);
        QVERIFY(!profile().contains("bindingReceipt"));
        QVERIFY(!profile().contains("generation"));
        // Returning the grant cannot briefly resurrect revoked settings
        // while the fresh preferences request is in flight.
        auto denied = imapSnapshot();
        auto deniedProfile = denied["profiles"].toList().first().toMap();
        deniedProfile["backgroundEnabled"] = false;
        denied["profiles"] = QVariantList{deniedProfile};
        denied["revision"] = 8ULL;
        runtime.replaceSnapshot(denied);
        QTRY_VERIFY(!profile().value("backgroundEnabled").toBool());
        bool stale = false;
        QObject observer;
        connect(&client, &EmailClient::changed, &observer, [&] {
            if (profile().value("syncInterval").toUInt() == 15u)
                stale = true;
        });
        status["syncInterval"] = 0u;
        status["backgroundState"] = "manual";
        runtime.syncStatus.insert(profileId, status);
        auto allowed = imapSnapshot();
        allowed["revision"] = 9ULL;
        runtime.replaceSnapshot(allowed);
        QTRY_COMPARE(profile().value("backgroundState").toString(), QString("manual"));
        QVERIFY(!stale);
        status.insert("generation", 5ULL);
        runtime.syncStatus.insert(profileId, status);
        emit runtime.SyncStatusChanged();
        QTRY_VERIFY(!profile().contains("syncInterval"));
        QSignalSpy failed(&client, &EmailClient::syncSettingsSaveFailed);
        client.saveSyncSettings(profileId, 5, false, false);
        QCOMPARE(failed.count(), 1);
        status.insert("generation", 4ULL);
        status.insert("privateField", "unexpected");
        runtime.syncStatus.insert(profileId, status);
        emit runtime.SyncStatusChanged();
        QTest::qWait(50);
        QVERIFY(!profile().contains("privateField"));
        QVERIFY(!profile().contains("newMessages"));
    }

    void lateOrMalformedRecipientHistoryStaysHidden()
    {
        const auto initial = imapSnapshot(2);
        const auto work = initial.value("profiles").toList().last().toMap().value("profileId").toString();
        FakeEmailRuntime runtime(initial);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.ready() && !client.busy());
        QVERIFY(runtime.recipientReads.isEmpty());
        const auto token = [&](const QString &id) {
            for (const auto &entry : client.profiles())
                if (entry.toMap().value("profileId") == id)
                    return entry.toMap().value("draftScope").toString();
            return QString{};
        };
        const auto personal = token(profileId);
        const auto studio = token(work);
        QVERIFY(!personal.isEmpty() && !studio.isEmpty() && studio != personal);
        const auto history = [](const QString &profile, const QStringList &rows) {
            return QVariantMap{{"profileId", profile}, {"version", 1u}, {"enabled", true}, {"recipients", rows}};
        };
        const auto rows = [&] { return client.recipientHistory().value("recipients").toStringList(); };
        runtime.delayRecipients = true;
        client.requestRecipientHistory(personal, "load", {});
        QTRY_COMPARE(runtime.recipientReads, QStringList{profileId});
        runtime.delayRecipients = false;
        const QStringList names{"avery@studio.test"};
        runtime.historyReply = history(work, names);
        client.requestRecipientHistory(studio, "load", {});
        QTRY_COMPARE(rows(), names);
        client.releaseRecipientHistory(personal);
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(
            QVariant(history(profileId, {"personal@example.test"})))));
        QTest::qWait(50);
        QCOMPARE(rows(), names);

        auto hidden = history(work, names);
        hidden["enabled"] = false;
        for (const auto &reply : {hidden, history(profileId, names), history(work, {"not an address"}),
                                   history(work, {"a@studio.test", "A@studio.test"}),
                                   history(work, {QString(512, 'x') + " <a@studio.test>"})}) {
            runtime.historyReply = reply;
            client.requestRecipientHistory(studio, "load", {});
            QVERIFY(rows().isEmpty());
            QTRY_VERIFY(!client.recipientHistory().value("error").toString().isEmpty());
            QVERIFY(rows().isEmpty());
        }
        client.releaseRecipientHistory(studio);
        QVERIFY(client.recipientHistory().isEmpty());
    }

    void visibleMessageTracksOnlyTheVerifiedReader()
    {
        const auto state = imapSnapshot(2);
        const auto work = state.value("profiles").toList().last().toMap();
        const auto workId = work.value("profileId").toString();
        FakeEmailRuntime runtime(state);
        auto hit = cachedHeader();
        hit.insert(QVariantMap{{"profileId", workId}, {"folderId", archiveId}, {"folderName", "Archive"},
                               {"accountName", "Work"}, {"searchSnippet", ""}, {"hasAttachments", false}});
        runtime.searchRows = {hit};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        client.searchMessages({{"text", "Lunch"}});
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        client.setVisibleMessage(messageId);
        client.selectMessage(messageId);
        client.setVisibleMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        QVERIFY(runtime.visibleRequests.isEmpty());

        client.setVisibleMessage(resourceId);
        client.setVisibleMessage(messageId);
        client.setVisibleMessage(messageId);
        client.setVisibleMessage({});
        client.setVisibleMessage({});
        client.setVisibleMessage(messageId);
        client.clearSearch();
        QTRY_COMPARE(runtime.visibleRequests.size(), 4);
        const QVariantList visible{workId, work.value("bindingReceipt"), 4ULL, archiveId, messageId};
        const QVariantList hidden{QString{}, QString{}, 0ULL, QString{}, QString{}};
        QCOMPARE(runtime.visibleRequests, (QList<QVariantList>{visible, hidden, visible, hidden}));

        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        client.setVisibleMessage(messageId);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        client.setVisibleMessage(messageId);
        emit runtime.AuthorityChanged(false);
        QTRY_COMPARE(runtime.visibleRequests.size(), 6);
        QCOMPARE(runtime.visibleRequests.at(4), (QVariantList{profileId, bindingReceipt, 4ULL, inboxId, messageId}));
        QCOMPARE(runtime.visibleRequests.at(5), hidden);
        QVERIFY(!client.available() && runtime.flagRequests.isEmpty() && runtime.syncRequests.isEmpty());
    }

    void crossAccountSearchRetainsPrivateActionTargets()
    {
        const auto state = imapSnapshot(2);
        const auto work = state.value("profiles").toList().last().toMap();
        const auto workId = work.value("profileId").toString();
        FakeEmailRuntime runtime(state);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        client.selectProfile(profileId);
        QTRY_VERIFY(!client.busy() && client.activeFolder() == inboxId);
        auto hit = cachedHeader();
        hit.insert(QVariantMap{{"profileId", workId}, {"folderId", archiveId}, {"folderName", "Archive"},
            {"accountName", "Work"}, {"searchSnippet", "Received Tuesday"}, {"hasAttachments", true}});
        runtime.searchRows = {hit};
        runtime.filingFolders = {{workId, QVariantList{
            QVariantMap{{"folderId", inboxId}, {"name", "Inbox"}, {"role", "inbox"}},
            QVariantMap{{"folderId", archiveId}, {"name", "Archive"}, {"role", "archive"}}}}};
        client.searchMessages({{"text", " Tuesday "}, {"unread", true}});
        QTRY_VERIFY(!client.searching());
        QVERIFY2(client.searchError().isEmpty(), qPrintable(client.searchError()));
        QCOMPARE(client.messages().size(), 1);
        const auto row = client.messages().first().toMap();
        QCOMPARE(row.value("profileId"), profileId);
        QCOMPARE(row.value("folderId"), inboxId);
        QCOMPARE(row.value("accountName").toString(), QStringLiteral("Work"));
        QCOMPARE(row.value("searchSnippet").toString(), QStringLiteral("Received Tuesday"));
        QCOMPARE(client.searchQuery().value("text").toString(), QStringLiteral("Tuesday"));
        QVERIFY(runtime.searches.last().value("includeBody").toBool());
        QVERIFY(runtime.syncRequests.isEmpty() && runtime.bodyRequests.isEmpty() && runtime.downloads.isEmpty());
        QVERIFY(!row.value("canSnooze").toBool());
        QVERIFY(!client.rememberSearches() && client.searchHistory().isEmpty());
        QCOMPARE(client.moveDestinations({messageId}).size(), 1);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), QStringLiteral("loaded"));
        QCOMPARE(runtime.bodyRequests.last(),
                 (QVariantList{workId, work.value("bindingReceipt"), 4ULL, archiveId, messageId}));
        runtime.searchRows.clear();
        client.setMessageFlag({messageId}, "read");
        QTRY_VERIFY(!client.busy() && runtime.searches.size() == 2);
        QCOMPARE(runtime.flagRequests.last(),
                 (QVariantList{workId, work.value("bindingReceipt"), 4ULL, archiveId, QStringList{messageId}, "read"}));
        QVERIFY(client.searchActive() && client.messages().isEmpty() && client.reading().isEmpty());
        runtime.filingFolders.clear();
        client.clearSearch();
        QTRY_VERIFY(!client.searchActive() && !client.busy() && client.messages().size() == 1);
        QVERIFY(!client.messages().first().toMap().contains("searchSnippet"));
    }

    void smartMailboxesReopenRefreshAndReturnToInbox()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        QString id;
        {
            EmailClient client(draftBus(), nullptr, testEngine);
            QSignalSpy saved(&client, &EmailClient::smartMailboxSaved);
            client.start();
            QTRY_VERIFY(client.available() && !client.smartMailboxBusy() && !client.busy());
            QCOMPARE(runtime.smartReads, 1);
            client.saveSmartMailbox({}, 0, "  Unread plans  ",
                                    {{"text", "  plans "}, {"profileId", profileId}, {"folderId", inboxId}, {"unread", true}});
            QTRY_COMPARE(saved.size(), 1);
            id = saved.first().first().toString();
            const auto row = client.smartMailboxes().value(0).toMap();
            QCOMPARE(row.value("id").toString(), id);
            QCOMPARE(row.value("revision").toULongLong(), 1ULL);
            QCOMPARE(row.value("name").toString(), "Unread plans");
            QCOMPARE(row.value("query").toMap().value("text").toString(), "plans");
            QVERIFY(client.searchHistory().isEmpty() && runtime.searches.isEmpty());
        }

        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.smartMailboxes().size() == 1 && !client.busy());
        client.setRememberSearches(true);
        client.selectProfile("unified-snoozed");
        QTRY_VERIFY(!client.busy() && runtime.roles.contains("snoozed"));
        QVERIFY(!client.openSmartMailbox(messageId));
        QVERIFY(client.openSmartMailbox(id));
        QTRY_VERIFY(!client.busy() && runtime.searches.size() == 1);
        QCOMPARE(client.activeSmartMailbox(), id);
        QCOMPARE(runtime.searches.first().value("profileId").toString(), profileId);
        QCOMPARE(runtime.searches.first().value("folderId").toString(), inboxId);
        QVERIFY(client.searchActive() && client.messages().isEmpty() && client.searchHistory().isEmpty());

        auto hit = cachedHeader();
        hit.insert(QVariantMap{{"accountName", "Personal"}, {"folderName", "Inbox"},
                               {"searchSnippet", "plans"}, {"hasAttachments", false}});
        runtime.searchRows = {hit};
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        QCOMPARE(client.messages().first().toMap().value("profileId").toString(), "unified-inbox");
        QVERIFY(client.messages().first().toMap().value("folderId").toString().isEmpty());
        runtime.searchRows.clear();
        client.setMessageFlag({messageId}, "read");
        QTRY_VERIFY(!client.busy() && runtime.searches.size() == 3);
        QCOMPARE(runtime.flagRequests.size(), 1);
        QCOMPARE(runtime.flagRequests.first().at(0).toString(), profileId);
        QCOMPARE(runtime.flagRequests.first().at(3).toString(), inboxId);
        QVERIFY(client.messages().isEmpty() && client.searchHistory().isEmpty());

        QSignalSpy saved(&client, &EmailClient::smartMailboxSaved);
        connect(&client, &EmailClient::smartMailboxSaved, &client, &EmailClient::openSmartMailbox);
        client.saveSmartMailbox(id, 1, "Starred", {{"starred", true}});
        QTRY_VERIFY(!client.busy() && saved.size() == 1);
        QCOMPARE(client.activeSmartMailbox(), id);
        QCOMPARE(client.smartMailboxes().first().toMap().value("revision").toULongLong(), 2ULL);
        QVERIFY(client.searchQuery().value("starred").toBool() && client.searchHistory().isEmpty());
        client.searchMessages({{"text", "ordinary"}});
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.activeSmartMailbox().isEmpty() && client.searchHistory().size() == 1);
        QVERIFY(client.openSmartMailbox(id));
        QTRY_VERIFY(!client.busy());
        QSignalSpy removed(&client, &EmailClient::smartMailboxDeleted);
        client.deleteSmartMailbox(id, 2);
        QTRY_VERIFY(!client.busy() && removed.size() == 1);
        QCOMPARE(removed.first().first().toString(), id);
        QVERIFY(client.smartMailboxes().isEmpty() && !client.searchActive() && client.activeSmartMailbox().isEmpty());
        QCOMPARE(runtime.roles.last(), "inbox");
        QVERIFY(runtime.syncRequests.isEmpty() && runtime.bodyRequests.isEmpty() && runtime.moves.isEmpty());
    }

    void smartMailboxesValidateEditsRepliesAndAuthority()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy saved(&client, &EmailClient::smartMailboxSaved);
        QSignalSpy removed(&client, &EmailClient::smartMailboxDeleted);
        client.start();
        QTRY_VERIFY(client.available() && !client.smartMailboxBusy() && !client.busy());
        const QVariantMap query{{"profileId", profileId}, {"unread", true}};
        client.saveSmartMailbox({}, 0, "Empty", {{"profileId", profileId}});
        client.saveSmartMailbox({}, 0, "Hidden", {{"profileId", accountId}, {"unread", true}});
        client.saveSmartMailbox({}, 0, "Bidi\u202e", query);
        client.saveSmartMailbox(messageId, 1, "Unknown", query);
        client.deleteSmartMailbox(messageId, 1);
        QCOMPARE(runtime.smartChanges, 0);
        QVERIFY(!client.smartMailboxError().isEmpty());
        client.saveSmartMailbox({}, 0, "Unread", query);
        QTRY_COMPARE(saved.size(), 1);
        const auto row = client.smartMailboxes().first().toMap();
        const auto id = row.value("id").toString();
        client.saveSmartMailbox(id, 2, "Stale", query);
        client.deleteSmartMailbox(id, 2);
        QCOMPARE(runtime.smartChanges, 1);
        QVERIFY(!client.smartMailboxError().isEmpty());
        for (const auto &error : {"DuplicateMailboxName", "Conflict", "MailboxLimit", "Unknown"}) {
            runtime.smartError = error;
            client.saveSmartMailbox(id, 1, "Renamed", query);
            QTRY_VERIFY(!client.smartMailboxBusy());
            QVERIFY(!client.smartMailboxError().isEmpty() && !client.smartMailboxError().contains("private"));
        }
        runtime.smartError.clear();
        runtime.badAck = true;
        client.saveSmartMailbox(id, 1, "Renamed", query);
        QTRY_VERIFY(!client.smartMailboxBusy());
        QVERIFY(!client.smartMailboxError().isEmpty() && saved.size() == 1);
        client.deleteSmartMailbox(id, 1);
        QTRY_VERIFY(!client.smartMailboxBusy());
        QVERIFY(!client.smartMailboxError().isEmpty() && removed.isEmpty());
        runtime.badAck = false;

        auto damaged = row;
        auto fields = row.value("query").toMap();
        fields.remove("profileId");
        damaged["query"] = fields;
        runtime.smartRows = {damaged};
        client.reloadSmartMailboxes();
        QTRY_VERIFY(!client.smartMailboxBusy());
        QVERIFY(!client.smartMailboxError().isEmpty());
        QCOMPARE(client.smartMailboxes(), QVariantList{row});
        runtime.smartRows = {row};
        QVERIFY(client.openSmartMailbox(id));
        QTRY_VERIFY(!client.busy() && runtime.searches.size() == 1);
        QCOMPARE(runtime.searches.first().value("profileId").toString(), profileId);
        runtime.delaySmart = true;
        client.saveSmartMailbox(id, 1, "Renamed", query);
        QTRY_COMPARE(runtime.delayed.type(), QDBusMessage::MethodCallMessage);
        emit runtime.AuthorityChanged(false);
        QTRY_VERIFY(!client.available());
        QVERIFY(client.smartMailboxes().isEmpty() && client.activeSmartMailbox().isEmpty()
                && !client.smartMailboxBusy() && !client.searchActive());
        QVERIFY(!client.openSmartMailbox(id));
        auto changed = row;
        changed["revision"] = 2ULL;
        changed["name"] = "Renamed";
        const QVariantMap reply{{"savedId", id}, {"mailboxes", QVariantList{changed}}};
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(reply))));
        auto replacement = imapSnapshot(2);
        replacement["profiles"] = QVariantList{replacement.value("profiles").toList().last()};
        replacement["revision"] = 8ULL;
        runtime.replaceSnapshot(replacement);
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.available() && !client.smartMailboxBusy() && runtime.smartReads >= 3);
        QVERIFY(client.smartMailboxes().isEmpty() && !client.openSmartMailbox(id));
        QCOMPARE(saved.size(), 1);
        QCOMPARE(runtime.searches.size(), 1);
    }

    void searchHistoryIsOptionalBoundedAndEphemeral()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        client.setRememberSearches(true);
        client.searchMessages({{"text", "x"}, {"unsafe", true}});
        client.searchMessages({{"unread", true}, {"profileId", client.newDraftId()}});
        client.searchMessages({{"fromDate", "2026-12-17"}, {"toDate", "2026-01-01"}});
        QVERIFY(!client.searchError().isEmpty() && client.searchHistory().isEmpty() && runtime.searches.isEmpty());
        for (int index = 0; index < 12; ++index)
            client.searchMessages({{"text", QString::number(index)}});
        client.searchMessages({{"text", " 5 "}});
        QTRY_VERIFY(!client.busy() && runtime.searches.size() == 13);
        QCOMPARE(client.searchHistory().size(), 10);
        QCOMPARE(client.searchHistory().first().toMap().value("text").toString(), QStringLiteral("5"));
        QCOMPARE(client.searchHistory().last().toMap().value("text").toString(), QStringLiteral("2"));
        client.removeSearch(-1);
        client.removeSearch(10);
        client.removeSearch(0);
        QCOMPARE(client.searchHistory().size(), 9);
        client.clearSearchHistory();
        QVERIFY(client.searchHistory().isEmpty());
        client.searchMessages({{"starred", true}});
        QTRY_VERIFY(!client.busy());
        QCOMPARE(client.searchHistory().size(), 1);
        client.setRememberSearches(false);
        QVERIFY(client.searchHistory().isEmpty());
        client.setRememberSearches(true);
        client.searchMessages({{"starred", true}});
        QTRY_VERIFY(!client.busy());
        emit runtime.AuthorityChanged(false);
        QTRY_VERIFY(!client.available());
        QVERIFY(client.searchHistory().isEmpty() && !client.searchActive() && client.searchQuery().isEmpty());
    }

    void searchRejectsStaleAndOutOfScopeResults()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        runtime.delaySearch = true;
        client.searchMessages({{"text", "Tuesday"}});
        QTRY_COMPARE(runtime.searches.size(), 1);
        QVERIFY(client.searching() && client.messages().isEmpty());
        client.selectFolder(profileId, inboxId);
        QTRY_VERIFY(!client.busy() && runtime.cancelledSearches == 1);
        QVERIFY(!client.searchActive());
        runtime.delaySearch = false;
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(QVariantMap{}))));
        QTest::qWait(50);
        QVERIFY(client.searchError().isEmpty() && client.messages().size() == 1);
        auto row = cachedHeader();
        row.insert(QVariantMap{{"accountName", "Personal"}, {"folderName", "Inbox"},
                               {"searchSnippet", "Tuesday"}, {"hasAttachments", false}});
        runtime.searchRows = {row};
        client.searchMessages({{"text", "Tuesday"}, {"includeBody", false}});
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.messages().isEmpty() && !client.searchError().isEmpty());
        client.searchMessages({{"text", "Tuesday"}, {"profileId", profileId}, {"folderId", archiveId}});
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.messages().isEmpty() && !client.searchError().isEmpty());
        row["searchSnippet"] = QString(321, 'x');
        runtime.searchRows = {row};
        client.searchMessages({{"text", "Tuesday"}});
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.messages().isEmpty() && !client.searchError().isEmpty());
        row["searchSnippet"] = "Tuesday";
        row["nativeId"] = "private";
        runtime.searchRows = {row};
        client.searchMessages({{"text", "Tuesday"}});
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.messages().isEmpty() && !client.searchError().isEmpty());
    }

    void mailboxIsLocalUntilExplicitSync()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        QCOMPARE(client.folders().size(), 2);
        QCOMPARE(client.profiles().first().toMap().value("unread").toUInt(), 1u);
        const auto first = client.messages().first().toMap();
        QCOMPARE(first.value("recipients").toString(), QStringLiteral("photos@example.invalid, friends@example.invalid"));
        QCOMPARE(first.value("senderName").toString(), QStringLiteral("Alex"));
        QCOMPARE(first.value("senderAddress").toString(), QStringLiteral("alex@example.invalid"));
        QCOMPARE(first.value("profileId").toString(), profileId);
        QVERIFY(first.value("metadataOnly").toBool());
        QVERIFY(!first.contains("sender"));
        client.selectMessage(messageId);
        client.selectFolder(profileId, messageId);
        QCOMPARE(runtime.folderRequests.size(), 1);
        client.selectFolder(profileId, archiveId);
        QVERIFY(client.messages().isEmpty());
        QTRY_VERIFY(!client.busy());
        QCOMPARE(runtime.folderRequests.last(), archiveId);
        client.refresh();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(runtime.folderRequests.last(), archiveId);
        QVERIFY(runtime.syncRequests.isEmpty());
        client.synchronize(profileId);
        client.synchronize(profileId);
        QTRY_COMPARE(runtime.syncRequests, QStringList{profileId});
        QCOMPARE(runtime.targets, QStringList{archiveId});
        QCOMPARE(runtime.olderRequests, QList<bool>{false});
        QVERIFY(client.profiles().first().toMap().value("syncing").toBool());
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(!client.profiles().first().toMap().value("syncing").toBool() && !client.busy());
        QCOMPARE(runtime.folderRequests.last(), archiveId);
        QVERIFY(client.messages().isEmpty());
        client.selectProfile(profileId);
        QTRY_COMPARE(client.messages().size(), 1);
        QVERIFY(client.errorMessage().isEmpty());
    }

    void readsOnlyOnExplicitSelectionUsingTheOriginalBinding()
    {
        const auto value = imapSnapshot(2);
        const auto second = value.value("profiles").toList().last().toMap();
        FakeEmailRuntime runtime(value);
        auto header = cachedHeader();
        header["profileId"] = second.value("profileId");
        header["folderId"] = archiveId;
        header["accountName"] = "Other";
        header["folderName"] = "Photos";
        runtime.combinedMessages = {header};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        const auto before = client.messages();
        client.selectMessage(connectionId);
        QVERIFY(runtime.bodyRequests.isEmpty());
        QVERIFY(client.reading().isEmpty());
        client.selectMessage(messageId);
        client.selectMessage(messageId);
        QCOMPARE(client.reading().value("state").toString(), "loading");
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        QCOMPARE(runtime.bodyRequests.size(), 1);
        QCOMPARE(runtime.bodyRequests.first(), (QVariantList{second.value("profileId"), second.value("bindingReceipt"),
                  second.value("generation"), archiveId, messageId}));
        QCOMPARE(client.reading().value("plainText").toString(), "Hi\n<img src='https://example.invalid/pixel'>");
        QCOMPARE(client.messages(), before);
        QVERIFY(runtime.syncRequests.isEmpty());
        client.refresh();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(runtime.bodyRequests.size(), 1);
        QCOMPARE(client.reading().value("state").toString(), "loaded");
        client.selectMessage({});
        QVERIFY(client.reading().isEmpty());
        LinkSink sink;
        QDesktopServices::setUrlHandler("https", &sink, "capture");
        const auto cleanup = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
        const auto links = QStringLiteral("[{\"label\":\"Site\",\"url\":\"https://example.test/path\"},{\"label\":\"other.test\",\"url\":\"https://example.test/\"}]");
        runtime.bodyOverrides = {{"state", "cached"}, {"htmlText", "<p>Formatted</p>"}, {"linksJson", links}};
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "cached");
        QCOMPARE(client.reading().value("htmlText").toString(), "<p>Formatted</p>");
        QCOMPARE(client.reading().value("links").toList().size(), 2);
        const auto url = QStringLiteral("https://example.test/path");
        QVERIFY(!client.openMessageLink(connectionId, 0, url));
        QVERIFY(!client.openMessageLink(messageId, -1, url));
        QVERIFY(!client.openMessageLink(messageId, 0, url + "/other"));
        QVERIFY(!client.openMessageLink(messageId, 1, "https://example.test/"));
        QVERIFY(sink.opened.isEmpty());
        QVERIFY(client.openMessageLink(messageId, 0, url));
        QCOMPARE(sink.opened, QList<QUrl>{QUrl(url)});
        header["folderId"] = inboxId;
        runtime.combinedMessages = {header};
        client.refresh();
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.reading().isEmpty());
        QCOMPARE(runtime.bodyRequests.size(), 2);
        QVERIFY(!client.openMessageLink(messageId, 0, url));
        QCOMPARE(sink.opened.size(), 1);
    }

    void replyIdentitiesAreAccountBoundAndExcludeAllActiveAliases_data()
    {
        QTest::addColumn<QString>("studioAdapter");
        QTest::newRow("fastmail") << QStringLiteral("fastmail-jmap-mail");
        QTest::newRow("graph") << QStringLiteral("microsoft-graph-mail");
        QTest::newRow("smtp") << QStringLiteral("imap-smtp");
        QTest::newRow("bridge") << QStringLiteral("proton-mail-bridge");
    }

    void replyIdentitiesAreAccountBoundAndExcludeAllActiveAliases()
    {
        QFETCH(QString, studioAdapter);
        auto initial = imapSnapshot(2);
        auto profiles = initial.value("profiles").toList();
        auto personal = profiles.first().toMap();
        personal["adapterKind"] = "gmail-api";
        auto studio = profiles.last().toMap();
        studio["adapterKind"] = studioAdapter;
        initial["profiles"] = QVariantList{personal, studio};
        const auto studioId = studio.value("profileId").toString();
        FakeEmailRuntime runtime(initial);
        const auto sender = [](const QString &id, const QString &address) {
            return QVariantMap{{"id", id}, {"address", address}, {"name", "From name"}, {"preferred", false}};
        };
        const auto directory = [](const QString &id, const QVariantList &entries, const QString &choice) {
            return QVariantMap{{"profileId", id}, {"version", 1u}, {"defaultId", choice},
                               {"available", true}, {"identities", entries}};
        };
        const auto primary = sender(accountId, "me@example.test");
        const auto alias = sender(identityId, "alias@example.test");
        const auto other = sender(resourceId, "work@example.test");
        runtime.directories[profileId] = directory(profileId, {primary, alias}, accountId);
        runtime.directories[studioId] = directory(studioId, {other}, {});
        const QVariantMap headers{{"sender", "outside@example.test"}, {"subject", "Lunch"},
            {"messageId", "<parent@example.test>"}, {"receivedAtUtcMs", 1725728376000LL}, {"sent", false},
            {"to", QStringList{"Shop <ALIAS@example.test>", "team@example.test"}},
            {"cc", QStringList{"me@example.test", "work@example.test", "colleague@example.test"}},
            {"replyTo", QStringList{}}, {"references", QStringList{}}};
        runtime.bodyOverrides = {{"replyHeaders", headers}, {"plainText", "Friday"}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        QTRY_VERIFY(!client.busy());
        QCOMPARE(runtime.identityRequests.size(), 2);
        const auto account = [&] {
            for (const auto &row : client.profiles())
                if (row.toMap().value("profileId") == profileId)
                    return row.toMap();
            return QVariantMap{};
        };
        const auto scope = account().value("draftScope").toString();
        QCOMPARE(account().value("suggestedIdentityId").toString(), accountId);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("replyIdentityId").toString(), identityId);
        QVariantMap request{{"messageId", messageId}, {"fileIds", QVariantList{}}};
        client.requestDraft("replyAll", scope, request);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last().at(3).toString(), "");
        QCOMPARE(done.last().at(2).toMap().value("identityAddress").toString(), "alias@example.test");
        QCOMPARE(runtime.draft.value("to").toString(), "outside@example.test, team@example.test");
        QCOMPARE(runtime.draft.value("cc").toString(), "colleague@example.test");
        QCOMPARE(runtime.draft.value("identityId").toString(), identityId);
        QVERIFY(!runtime.draft.contains("identityAddress"));
        client.requestDraft("forward", scope, request);
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(runtime.draft.value("identityId").toString(), accountId);
        request["identityId"] = accountId;
        client.requestDraft("reply", scope, request);
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(runtime.draft.value("identityId").toString(), accountId);
        request["identityId"] = resourceId;
        client.requestDraft("reply", scope, request);
        QCOMPARE(done.size(), 4);
        QVERIFY(!done.last().at(3).toString().isEmpty());
        QCOMPARE(runtime.draftCalls, 3);

        // A malformed directory for a different account must never be projected.
        runtime.directories[profileId] = runtime.directories.value(studioId);
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_COMPARE(account().value("identityState").toString(), "unavailable");
        QVERIFY(account().value("identities").toList().isEmpty());
        QVERIFY(client.reading().value("replyIdentityId").toString().isEmpty());
        runtime.delayIdentities = true;
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_COMPARE(runtime.identityRequests.size(), 4);
        emit runtime.AuthorityChanged(false);
        QTRY_VERIFY(!client.available());
        QVERIFY(QDBusConnection::sessionBus().send(runtime.identityRead.createReply(
            QVariant(directory(profileId, {primary, alias}, accountId)))));
        QTest::qWait(20);
        QVERIFY(account().value("identities").toList().isEmpty());
        QVERIFY(client.reading().isEmpty());
    }

    void combinedReplyUsesTheChosenAccountAndKeepsHeadersPrivate()
    {
        auto value = imapSnapshot(2);
        auto accounts = value.value("profiles").toList();
        auto second = accounts.last().toMap();
        second["displayName"] = "Me@example.test";
        accounts.last() = second;
        value["profiles"] = accounts;
        FakeEmailRuntime runtime(value);
        auto header = cachedHeader();
        header["profileId"] = second.value("profileId");
        header["folderId"] = archiveId;
        header["accountName"] = second.value("displayName");
        header["folderName"] = "Other";
        runtime.combinedMessages = {header};
        QVariantMap headers{{"sender", "alex@example.test"}, {"subject", "Lunch"},
            {"messageId", "<parent@example.test>"}, {"receivedAtUtcMs", 1725728376000LL}, {"sent", false},
            {"to", QStringList{"me@example.test", "team@example.test"}},
            {"cc", QStringList{"TEAM@example.test", "colleague@example.test"}},
            {"replyTo", QStringList{"organizer@example.test"}}, {"references", QStringList{"<root@example.test>"}}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        const auto profiles = client.profiles();
        QString scope, source;
        for (const auto &entry : profiles) {
            const auto row = entry.toMap();
            if (row.value("profileId") == profileId)
                scope = row.value("draftScope").toString();
            if (row.value("profileId") == second.value("profileId"))
                source = row.value("draftScope").toString();
        }
        QVERIFY(!scope.isEmpty() && !source.isEmpty() && scope != source);
        const QVariantMap request{{"messageId", messageId}, {"fileIds", QVariantList{}}};
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        QVERIFY(!client.reading().value("replyReady").toBool());
        client.requestDraft("replyAll", scope, request);
        QCOMPARE(runtime.draftCalls, 0);
        headers["bcc"] = QStringList{"secret@example.test"};
        runtime.bodyOverrides = {{"replyHeaders", headers}};
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        QVERIFY(!client.reading().value("replyReady").toBool());
        QVERIFY(!client.reading().contains("contactMailboxes"));
        headers.remove("bcc");
        runtime.bodyOverrides = {{"replyHeaders", headers}, {"plainText", "Private plain text"},
                                 {"htmlText", "<p>never quote HTML</p>"}, {"state", "cached"}};
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("replyReady").toBool());
        QCOMPARE(client.reading().value("sourceScope").toString(), source);
        QCOMPARE(client.reading().value("contactMailboxes").toStringList(),
                 QStringList({"alex@example.test", "me@example.test", "team@example.test", "colleague@example.test"}));
        QVERIFY(!client.reading().contains("replyHeaders"));
        QVERIFY(!client.messages().first().toMap().contains("replyTo"));
        client.requestDraft("replyAll", scope, {{"messageId", accountId}, {"fileIds", QVariantList{}}});
        client.requestDraft("reply", scope, {{"messageId", messageId}, {"fileIds", QVariantList{identityId}}});
        client.requestDraft("reply", scope, {{"messageId", messageId}, {"fileIds", QVariantList{}}, {"bcc", "hidden"}});
        QCOMPARE(runtime.draftCalls, 0);
        done.clear();
        client.requestDraft("replyAll", scope, request);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last().at(3).toString(), "");
        QCOMPARE(done.last().at(1).toString(), scope);
        auto result = done.last().at(2).toMap();
        QCOMPARE(result.value("to").toString(), "organizer@example.test, team@example.test");
        QCOMPARE(result.value("cc").toString(), "colleague@example.test");
        QCOMPARE(result.value("bcc").toString(), "");
        QVERIFY(result.value("interrupted").toBool());
        QVERIFY(result.value("plainBody").toString().contains("> Private plain text"));
        QVERIFY(!result.value("plainBody").toString().contains("HTML"));
        QVERIFY(!result.contains("references") && !result.contains("inReplyTo") && !result.contains("attachments"));
        QCOMPARE(runtime.draft.value("references").toString(), "<root@example.test> <parent@example.test>");
        QCOMPARE(runtime.draft.value("inReplyTo").toString(), "<parent@example.test>");
        const auto id = result.value("draftId");
        auto *store = static_cast<EmailAttachments *>(client.attachmentStore());
        store->clear();
        QVERIFY(store->thread().isEmpty());
        runtime.draft["attachmentCount"] = 0u;
        runtime.draft["attachments"] = QVariantList{};
        client.requestDraft("get", scope, {{"draftId", id}});
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last().at(3).toString(), "");
        QCOMPARE(done.last().at(2).toMap(), result);
        QCOMPARE(store->thread().value("inReplyTo").toString(), "<parent@example.test>");
        result["includeAttachments"] = true;
        result["interrupted"] = false;
        client.requestDraft("duplicate", scope, result);
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(done.last().at(3).toString(), "");
        QCOMPARE(runtime.draft.value("inReplyTo").toString(), "<parent@example.test>");
        QVERIFY(runtime.draft.value("draftId") != id);
        client.requestDraft("reply", scope, request);
        QTRY_COMPARE(done.size(), 4);
        QCOMPARE(done.last().at(3).toString(), "");
        QCOMPARE(runtime.draft.value("to").toString(), "organizer@example.test");
        QCOMPARE(runtime.draft.value("cc").toString(), "");
        QVERIFY(runtime.downloads.isEmpty());
    }

    void forwardingDownloadsOnlySelectedPartsAndCommitsOnce()
    {
        using namespace HyprShelld::Emaild;
        const auto first = receivedPart(u"one", u"same.txt", u"text/plain", 3);
        const auto second = receivedPart(u"two", u"same.txt", u"text/plain", 3);
        const auto other = receivedPart(u"three", u"unselected.txt", u"text/plain", 3);
        const auto large = receivedPart(u"four", u"large.txt", u"text/plain", 100000000);
        FakeEmailRuntime runtime(imapSnapshot());
        const QVariantMap headers{{"sender", "sam@example.test"}, {"to", QStringList{"visible@example.test"}},
            {"cc", QStringList{}}, {"replyTo", QStringList{}}, {"references", QStringList{}},
            {"messageId", "<source@example.test>"}, {"subject", "Photo"}, {"sent", false},
            {"receivedAtUtcMs", 1725728376000LL}};
        runtime.bodyOverrides = {{"replyHeaders", headers}, {"attachments", partList({first, second, other, large})}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("replyReady").toBool());
        const auto scope = client.reading().value("sourceScope").toString();
        const auto forward = [&](const QVariantList &ids) {
            client.requestDraft("forward", scope, {{"messageId", messageId}, {"fileIds", ids}});
        };
        forward({first.id, first.id});
        forward({first.id, large.id});
        forward({identityId});
        QCOMPARE(done.size(), 3);
        QVERIFY(runtime.downloads.isEmpty() && !runtime.draftCalls);
        done.clear();
        runtime.delayDownload = true;
        forward({first.id, second.id});
        QTRY_COMPARE(runtime.downloads.size(), 1);
        QCOMPARE(client.transfer().value("total").toInt(), 2);
        client.cancelAttachment();
        QTRY_COMPARE(runtime.cancellations.size(), 1);
        QCOMPARE(done.size(), 1);
        QVERIFY(!done.last().at(3).toString().isEmpty());
        QCOMPARE(runtime.draftCalls, 0);
        runtime.delayDownload = false;
        client.downloadAttachment(first.id);
        QTRY_COMPARE(client.transfer().value("state").toString(), "ready");
        runtime.fileOverrides = {{"data", QByteArray("wrong size")}};
        forward({first.id, second.id});
        QTRY_COMPARE(done.size(), 2);
        QVERIFY(!done.last().at(3).toString().isEmpty());
        QCOMPARE(runtime.draftCalls, 0);
        runtime.fileOverrides.clear();
        forward({first.id, second.id});
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(done.last().at(3).toString(), "");
        QCOMPARE(runtime.downloads.size(), 4);
        QCOMPARE(runtime.downloads.last().last().toString(), second.id);
        QCOMPARE(runtime.draftCalls, 1);
        QCOMPARE(runtime.submittedFiles.size(), 2);
        QSet<QString> copies;
        for (const auto &entry : runtime.submittedFiles) {
            const auto file = entry.toMap();
            const auto id = file.value("id").toString();
            QVERIFY(id != first.id && id != second.id);
            copies.insert(id);
            QCOMPARE(file.value("data").toByteArray(), "abc");
        }
        QCOMPARE(copies.size(), 2);
        for (const auto &key : {"to", "cc", "bcc"})
            QVERIFY(runtime.draft.value(key).toString().isEmpty());
        QVERIFY(!runtime.draft.contains("inReplyTo") && !runtime.draft.contains("references"));
        QVERIFY(runtime.draft.value("plainBody").toString().contains("To: visible@example.test"));
        QVERIFY(!done.last().at(2).toMap().contains("attachments"));
        forward({});
        QTRY_COMPARE(done.size(), 4);
        QCOMPARE(runtime.draftCalls, 2);
        QVERIFY(runtime.submittedFiles.isEmpty());
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("replyReady").toBool());
        runtime.delayDownload = true;
        forward({other.id});
        QTRY_COMPARE(runtime.downloads.size(), 5);
        client.selectMessage({});
        QTRY_COMPARE(runtime.cancellations.size(), 2);
        QCOMPARE(done.size(), 5);
        QVERIFY(!done.last().at(3).toString().isEmpty());
        QCOMPARE(runtime.draftCalls, 2);
    }

    void replyDraftUsesOnlyTheInvitedAddress()
    {
        using namespace HyprShelld::Emaild;
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        const auto sender = [](const QString &id, const QString &address) {
            return QVariantMap{{"id", id}, {"address", address}, {"name", "From name"}, {"preferred", false}};
        };
        const auto alias = sender(identityId, "me@example.test");
        runtime.directories[profileId] = QVariantMap{{"profileId", profileId}, {"version", 1u}, {"defaultId", accountId},
            {"available", true}, {"identities", QVariantList{sender(accountId, "other@example.test"), alias}}};
        const QByteArray bytes("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nMETHOD:REQUEST\r\nBEGIN:VEVENT\r\n"
            "UID:workshop@example.test\r\nSUMMARY:Workshop\r\nDTSTAMP:20270101T140000Z\r\nDTSTART:20270102T140000Z\r\n"
            "ORGANIZER:mailto:host@example.test\r\nATTENDEE;RSVP=TRUE:mailto:me@example.test\r\n"
            "ATTENDEE:mailto:bystander@example.test\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
        const auto part = receivedPart(u"one", u"invitation.ics", u"text/calendar", bytes.size());
        QVariantMap headers{{"sender", "Host <host@example.test>"}, {"subject", "Private subject"},
            {"messageId", "<invited@example.test>"}, {"receivedAtUtcMs", 1725728376000LL}, {"sent", false},
            {"to", QStringList{"me@example.test"}}, {"cc", QStringList{"bystander@example.test"}},
            {"replyTo", QStringList{"redirect@example.test"}}, {"references", QStringList{}}};
        runtime.bodyOverrides = {{"replyHeaders", headers}, {"plainText", "Private message"},
            {"attachments", partList({part})}};
        runtime.fileOverrides = {{"data", bytes}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        auto *files = static_cast<EmailAttachments *>(client.receivedStore());
        QSignalSpy preview(files, &EmailAttachments::previewReady);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("replyReady").toBool());
        client.downloadAttachment(part.id);
        QTRY_COMPARE(files->items().size(), 1);
        client.prepareCalendarReply(part.id, identityId, "accept");
        QCOMPARE(runtime.draftCalls, 0);
        files->preview(part.id);
        QTRY_COMPARE(preview.size(), 1);
        const auto card = preview.first().last().toMap();
        QVERIFY(!card.contains("attendees") && !card.contains("response"));
        const auto choices = card.value("replyIdentities").toList();
        QCOMPARE(choices.size(), 1);
        QCOMPARE(choices.first().toMap().value("id"), identityId);
        client.prepareCalendarReply(part.id, accountId, "accept");
        client.prepareCalendarReply(part.id, identityId, "forward");
        client.prepareCalendarReply(accountId, identityId, "accept");
        QCOMPARE(runtime.draftCalls, 0);
        done.clear();
        client.prepareCalendarReply(part.id, identityId, "tentative");
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last().at(0).toString(), "calendarReply");
        QCOMPARE(done.last().at(3).toString(), "");
        const auto draft = done.last().at(2).toMap();
        QCOMPARE(draft.value("to").toString(), "host@example.test");
        QCOMPARE(draft.value("identityAddress").toString(), "me@example.test");
        QVERIFY(draft.value("cc").toString().isEmpty() && draft.value("bcc").toString().isEmpty());
        QVERIFY(!draft.value("plainBody").toString().contains("Private"));
        QCOMPARE(runtime.submittedFiles.size(), 1);
        const auto ics = runtime.submittedFiles[0].toMap().value("data").toByteArray();
        QVERIFY(ics.contains("METHOD:REPLY") && ics.contains("PARTSTAT=TENTATIVE"));
        QVERIFY(!ics.contains("bystander") && !ics.contains("redirect"));
        headers["sender"] = "different@example.test";
        runtime.bodyOverrides["replyHeaders"] = headers;
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("replyReady").toBool());
        client.downloadAttachment(part.id);
        QTRY_COMPARE(files->items().size(), 1);
        files->preview(part.id);
        QTRY_COMPARE(preview.size(), 2);
        QVERIFY(preview.last().last().toMap().value("replyIdentities").toList().isEmpty());
        client.prepareCalendarReply(part.id, identityId, "accept");
        QCOMPARE(runtime.draftCalls, 1);
    }

    void calendarChoicesPersistAndFailClosed()
    {
        using namespace HyprShelld;
        const auto defaults = mailCalendarPreferences();
        QCOMPARE(defaults, (QVariantMap{{"detect", true}, {"suggest", true}, {"changes", true},
                                      {"automatic", false}, {"destination", "local"}}));
        const auto reset = qScopeGuard([&] { saveMailCalendarPreferences(defaults); });
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.available() && !client.busy());
        auto options = defaults;
        options["destination"] = accountId;
        QVERIFY(!client.saveCalendarPreferences(options));
        const QVariantMap source{{"sourceId", accountId}, {"accountName", "Studio"}, {"name", "Team"},
                                 {"status", "online"}, {"retained", false}, {"loginName", "private@example.test"}};
        auto paused = source;
        paused["status"] = "paused";
        auto retained = source;
        retained["retained"] = true;
        client.setCalendarDestinations({paused, retained, source});
        const auto choices = client.calendarDestinations();
        QCOMPARE(choices.size(), 2);
        QCOMPARE(choices.last().toMap(), (QVariantMap{{"id", accountId}, {"name", "Studio · Team"}}));
        QVERIFY(client.saveCalendarPreferences(options));
        client.setCalendarDestinations({});
        options["detect"] = false;
        QVERIFY(client.saveCalendarPreferences(options));
        EmailClient restarted(draftBus(), nullptr, testEngine);
        QCOMPARE(restarted.calendarPreferences(), options);
        options["automatic"] = true;
        QVERIFY(!client.saveCalendarPreferences(options));
        options["detect"] = true;
        QVERIFY(!client.saveCalendarPreferences(options));
        options["destination"] = "local";
        QVERIFY(client.saveCalendarPreferences(options));
        QVERIFY(automaticMailCalendarAllowed());
        for (const auto &invalid : {QVariant("yes"), QVariant(1), QVariant()}) {
            options["automatic"] = invalid;
            QVERIFY(!client.saveCalendarPreferences(options));
        }
        QVERIFY(automaticMailCalendarAllowed());
        QFile file(state_.filePath("hyprshelld/email-calendar.json"));
        QVERIFY(!(file.permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther)));
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        file.write("{\"automatic\":true}");
        file.close();
        QVERIFY(!automaticMailCalendarAllowed());
        QVERIFY(!mailCalendarPreferences().value("detect").toBool());
    }

    void automaticConfirmationRequiresVisibleMail()
    {
        using namespace HyprShelld;
        const auto defaults = mailCalendarPreferences();
        const auto reset = qScopeGuard([&] { saveMailCalendarPreferences(defaults); });
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        const QVariantMap headers{{"sender", "reservations@example.test"}, {"subject", "Dinner reservation confirmed"},
            {"messageId", "<booking@example.test>"}, {"receivedAtUtcMs", 1725728376000LL}, {"sent", false},
            {"to", QStringList{"guest@example.test"}}, {"cc", QStringList{}},
            {"replyTo", QStringList{}}, {"references", QStringList{}}};
        const auto body = QStringLiteral("Your reservation is confirmed.\nBooking #ABC123\nDate: January 15, 2090\n"
                                         "Time: 7:00 PM – 8:30 PM America/New_York\nLocation: The Oak Room");
        runtime.bodyOverrides = {{"replyHeaders", headers}, {"plainText", body}};
        QVERIFY(runtime.start());
        auto writes = std::make_shared<std::atomic<int>>(0);
        EmailClient client(draftBus(), nullptr, testEngine, [writes](const QVariantMap &event) {
            if (!validMailEvent(event) || event.size() != 12 || !event.contains("mailRevision")
                || event.value("timeZone") != "America/New_York")
                return QStringLiteral("Unexpected proposal");
            if (++*writes == 1)
                return QStringLiteral("Local calendar conflict");
            return recordMailEvent(event, false) ? QString{} : QStringLiteral("No receipt");
        });
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().contains("calendarSuggestion"));
        auto options = defaults;
        options["detect"] = false;
        QVERIFY(client.saveCalendarPreferences(options));
        QVERIFY(!client.reading().contains("calendarSuggestion"));
        options["detect"] = true;
        options["automatic"] = true;
        QVERIFY(client.saveCalendarPreferences(options));
        QTRY_VERIFY(client.reading().contains("calendarSuggestion"));
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().contains("calendarSuggestion"));
        QCOMPARE(writes->load(), 0);
        connect(&client, &EmailClient::readingChanged, this, [&] {
            if (client.reading().value("state") == "loaded")
                client.setVisibleMessage(messageId);
        });
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("calendarError").toString(), "Local calendar conflict");
        QCOMPARE(writes->load(), 1);
        QVERIFY(!client.reading().value("calendarSuggestion").toMap().value("added").toBool());
        options["suggest"] = false;
        QVERIFY(client.saveCalendarPreferences(options));
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("calendarStatus").toString(), "Added to the local calendar.");
        QVERIFY(client.reading().value("calendarEligible").toBool());
        QVERIFY(!client.reading().contains("calendarSuggestion"));
        QCOMPARE(writes->load(), 2);
        options["suggest"] = true;
        QVERIFY(client.saveCalendarPreferences(options));
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("calendarSuggestion").toMap().value("added").toBool());
        QCOMPARE(writes->load(), 2);
        runtime.bodyOverrides["plainText"] = "Date: January 15, 2090\nTime: 7:00 PM";
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("calendarSuggestion").toMap().value("estimatedEnd").toBool());
        QCOMPARE(writes->load(), 2);
    }

    void reviewedCalendarChangesNeedMatchingReferences()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        QVariantMap headers{{"sender", "dinner@example.test"}, {"subject", "Reservation canceled"},
            {"messageId", "<cancel@example.test>"}, {"receivedAtUtcMs", 1725728376000LL}, {"sent", false},
            {"to", QStringList{"guest@example.test"}}, {"cc", QStringList{}},
            {"replyTo", QStringList{}}, {"references", QStringList{}}};
        runtime.bodyOverrides = {{"replyHeaders", headers}, {"plainText", "Booking #AB-1234\nReservation canceled"}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("calendarSuggestion").toMap().value("action").toString(), "cancel");
        const auto defaults = client.calendarPreferences();
        const auto reset = qScopeGuard([&] { HyprShelld::saveMailCalendarPreferences(defaults); });
        auto options = defaults;
        options["changes"] = false;
        QVERIFY(client.saveCalendarPreferences(options));
        QVERIFY(!client.reading().contains("calendarSuggestion"));
        QTest::qWait(75);
        QVERIFY(!client.reading().contains("calendarSuggestion"));
        QVERIFY(client.saveCalendarPreferences(defaults));
        client.selectMessage({});
        headers["subject"] = "Your appointment was rescheduled";
        runtime.bodyOverrides = {{"replyHeaders", headers},
            {"plainText", "Booking #AB-1234\nNew date: January 15, 2027\nNew time: 7:00 PM"}};
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("calendarSuggestion").toMap().value("action").toString(), "update");
        QCOMPARE(runtime.draftCalls, 0);
    }

    void originalMailUsesSavedAccountAndMessage()
    {
        using namespace HyprShelld;
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        runtime.nextMailbox = runtime.mailbox;
        QSignalSpy opened(&client, &EmailClient::calendarMailReady);
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        QString scope;
        for (const auto &item : client.profiles())
            if (item.toMap().value("profileId") == profileId)
                scope = item.toMap().value("draftScope").toString();
        QVERIFY(validMailKey(scope));
        const auto key = QString(64, 'e');
        const QVariantMap draft{{"mailKey", key}, {"mailRevision", "1725728376000"}};
        QVERIFY(recordMailEvent(draft, true));
        rememberMailSource(key, scope, inboxId, messageId, 1725728376000LL);
        QVERIFY(!client.openCalendarMail(key));
        QVERIFY(recordMailEvent(draft, false));
        QVERIFY(staleMailChange(draft));
        QVERIFY(client.openCalendarMail(key));
        QTRY_COMPARE(opened.size(), 1);
        QCOMPARE(opened.first(), QVariantList({profileId, inboxId, messageId}));
        QVERIFY(recordMailEvent(draft, true));
        rememberMailSource(key, QString(64, 'b'), inboxId, messageId, 1725728376000LL);
        QVERIFY(recordMailEvent(draft, false));
        QVERIFY(!client.openCalendarMail(key));
        QVERIFY(recordMailEvent(draft, true));
        QVERIFY(!client.openCalendarMail(QStringLiteral("../../invalid")));
        const QVariantMap cancellation{{"mailKey", key}, {"invitationUid", ""},
            {"action", "cancel"}, {"sequence", 0}, {"mailRevision", "1725728377000"}};
        QVERIFY(validMailEvent(cancellation));
        const auto wire = QJsonDocument::fromVariant(cancellation).toJson();
        QVERIFY(validMailEvent(QJsonDocument::fromJson(wire).toVariant().toMap()));
        QVERIFY(!staleMailChange(cancellation));
        QVERIFY(personalCalendarFile(cancellation).isEmpty());
    }

    void localConfirmationSuggestion_data()
    {
        QTest::addColumn<QString>("role");
        QTest::addColumn<bool>("invitation");
        QTest::addColumn<bool>("suggest");
        QTest::newRow("inbox") << QString("inbox") << false << true;
        QTest::newRow("junk") << QString("junk") << false << false;
        QTest::newRow("structured-precedence") << QString("inbox") << true << false;
        QTest::newRow("gmail-archive") << QString("gmailArchive") << false << true;
    }

    void localConfirmationSuggestion()
    {
        QFETCH(QString, role);
        QFETCH(bool, invitation);
        QFETCH(bool, suggest);
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        auto folders = filingChoices();
        auto inbox = folders.first().toMap();
        inbox["role"] = role;
        folders[0] = inbox;
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, folders}};
        const QVariantMap headers{{"sender", "Reservations <reservations@example.test>"},
            {"subject", "Dinner reservation confirmed"}, {"messageId", "<dinner@example.test>"},
            {"receivedAtUtcMs", 1725728376000LL}, {"sent", false}, {"to", QStringList{"me@example.test"}},
            {"cc", QStringList{}}, {"replyTo", QStringList{}}, {"references", QStringList{}}};
        runtime.bodyOverrides = {{"replyHeaders", headers}, {"plainText",
            "Your reservation is confirmed.\nDate: January 15, 2027\nTime: 7:00 PM\nLocation: The Oak Room"}};
        if (invitation) {
            using namespace HyprShelld::Emaild;
            runtime.bodyOverrides["attachments"] = partList({receivedPart(u"cal", u"invite.ics", u"text/calendar", 320)});
        }
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        if (suggest) {
            // Invalidate the open reader before any queued worker result can
            // be applied and ensure a new read has its own generation.
            client.selectMessage({});
            QVERIFY(client.reading().isEmpty());
            bool switched = false;
            const auto watch = connect(&client, &EmailClient::readingChanged, this, [&] {
                if (!switched && client.reading().value("state") == QStringLiteral("loaded")) {
                    switched = true;
                    client.selectMessage({});
                }
            });
            client.selectMessage(messageId);
            QTRY_VERIFY(switched);
            disconnect(watch);
            QVERIFY(client.reading().isEmpty());
            client.selectMessage(messageId);
            QTRY_VERIFY(client.reading().contains("calendarSuggestion"));
            const auto card = client.reading().value("calendarSuggestion").toMap();
            QVERIFY(client.reading().value("calendarEligible").toBool());
            QVERIFY(card.value("when").toString().contains("2027"));
            QVERIFY(!card.contains("mailKey"));
            client.reviewCalendarSuggestion(identityId);
            client.dismissCalendarSuggestion(identityId);
            QVERIFY(!client.reading().contains("calendarBusy"));
            QVERIFY(client.reading().contains("calendarSuggestion"));
            client.dismissCalendarSuggestion(messageId);
            client.selectMessage(messageId);
            QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        }
        QTest::qWait(60);
        QVERIFY(!client.reading().contains("calendarSuggestion"));
        QCOMPARE(runtime.downloads.size(), 0);
        QCOMPARE(runtime.draftCalls, 0);
    }

    void receivedFilesStayBoundToTheOpenMessage()
    {
        using namespace HyprShelld::Emaild;
        const auto first = receivedPart(u"one", u"same.txt", u"text/plain", 3);
        const auto second = receivedPart(u"two", u"same.txt", u"text/plain", 6, true);
        const auto third = receivedPart(u"three", u"empty.txt", u"text/plain", 0);
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.bodyOverrides = {{"state", "cached"}, {"checkAttachments", true}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        auto *files = static_cast<EmailAttachments *>(client.receivedStore());
        const auto state = [&] { return client.transfer().value("state").toString(); };
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().value("checkAttachments").toBool());
        runtime.bodyOverrides = {{"state", "unavailable"}, {"plainText", ""}};
        client.checkAttachments();
        QTRY_VERIFY(client.reading().value("checkFailed").toBool());
        QVERIFY(!client.reading().value("plainText").toString().isEmpty());
        runtime.bodyOverrides = {{"attachments", partList({first, second, third})}};
        client.checkAttachments();
        QTRY_COMPARE(client.reading().value("attachments").toList().size(), 3);
        client.downloadAttachment(identityId);
        QVERIFY(runtime.downloads.isEmpty() && files->items().isEmpty());
        runtime.delayDownload = true;
        client.downloadAttachment(first.id);
        client.downloadAllAttachments();
        QTRY_COMPARE(runtime.downloads.size(), 1);
        QCOMPARE(runtime.downloads.first().mid(1), (QVariantList{profileId, bindingReceipt, 4ULL,
                                                                 inboxId, messageId, first.id}));
        const auto request = runtime.downloads.first().first().toString();
        emit runtime.AttachmentProgress(request, 45);
        QTRY_COMPARE(client.transfer().value("progress").toInt(), 45);
        emit runtime.AttachmentProgress(request, 5);
        emit runtime.AttachmentProgress(request, 101);
        emit runtime.AttachmentProgress(identityId, 75);
        QTest::qWait(30);
        QCOMPARE(client.transfer().value("progress").toInt(), 45);
        client.cancelAttachment();
        QTRY_COMPARE(runtime.cancellations, QStringList{request});
        QCOMPARE(state(), "cancelled");
        runtime.delayDownload = false;
        runtime.fileOverrides = {{"attachmentId", second.id}};
        client.downloadAttachment(first.id);
        QTRY_COMPARE(state(), "failed");
        QVERIFY(files->items().isEmpty());
        runtime.fileOverrides = {{"data", QByteArray("incomplete")}};
        client.downloadAttachment(first.id);
        QTRY_COMPARE(state(), "failed");
        runtime.fileOverrides.clear();
        client.downloadAttachment(first.id);
        QTRY_COMPARE(state(), "ready");
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(runtime.delayedFile))));
        QTest::qWait(30);
        QCOMPARE(files->items().size(), 1);
        QCOMPARE(files->totalBytes(), 3);
        QVERIFY(!files->items().first().toMap().contains("data"));
        QVERIFY(!client.reading().contains("data"));
        QVERIFY(static_cast<EmailAttachments *>(client.attachmentStore())->items().isEmpty());
        client.downloadAllAttachments();
        QTRY_COMPARE(state(), "failed");
        QCOMPARE(files->items().size(), 2);
        QCOMPARE(runtime.downloads.size(), 6);
        QCOMPARE(runtime.downloads.at(4).last().toString(), second.id);
        QCOMPARE(runtime.downloads.at(5).last().toString(), third.id);
        runtime.fileOverrides = {{"data", QByteArray()}};
        client.downloadAllAttachments();
        QTRY_COMPARE(state(), "ready");
        QCOMPARE(runtime.downloads.size(), 7);
        QCOMPARE(files->items().size(), 3);
        QCOMPARE(files->totalBytes(), 6);
        QCOMPARE(client.transfer().value("progress").toInt(), 100);
        QVERIFY(client.transfer().value("all").toBool());

        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const auto destination = QUrl::fromLocalFile(folder.filePath(first.name));
        QSignalSpy conflicts(files, &EmailAttachments::confirmExport);
        files->saveFile(first.id, destination);
        QTRY_VERIFY(!files->exporting());
        QVERIFY(!files->exportFailed());
        files->saveAll(QUrl::fromLocalFile(folder.path()));
        QTRY_COMPARE(conflicts.size(), 1);
        QCOMPARE(conflicts.first().first().toStringList(), QStringList{first.name});
        files->resolveConflict(false);
        QTRY_VERIFY(!files->exporting());
        QVERIFY(!files->exportFailed());
        for (const auto name : {"same.txt", "same (2).txt", "same (3).txt"}) {
            QFile saved(folder.filePath(name));
            QVERIFY(saved.open(QIODevice::ReadOnly));
            QCOMPARE(saved.readAll(), QByteArray("abc"));
        }
        files->saveFile(third.id, destination);
        QTRY_COMPARE(conflicts.size(), 2);
        files->resolveConflict(true);
        QTRY_VERIFY(!files->exporting());
        QVERIFY(!files->exportFailed());
        QCOMPARE(QFileInfo(destination.toLocalFile()).size(), 0);
        files->remove(third.id);
        runtime.delayDownload = true;
        client.downloadAttachment(third.id);
        QTRY_COMPARE(runtime.downloads.size(), 8);
        client.selectMessage({});
        QTRY_COMPARE(runtime.cancellations.size(), 2);
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(runtime.delayedFile))));
        QTest::qWait(30);
        QVERIFY(files->items().isEmpty() && client.transfer().isEmpty());
    }

    void receivedSizeLimitsApplyBeforeAndAfterDecoding()
    {
        using namespace HyprShelld::Emaild;
        const auto attachments = [](bool encoded) {
            QList<ReceivedPart> parts;
            for (const auto key : {u"one", u"two", u"three"})
                parts.append(receivedPart(key, u"f", u"application/octet-stream", 10 * 1024 * 1024, encoded));
            return partList(parts);
        };
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.bodyOverrides = {{"attachments", attachments(false)}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        auto *files = static_cast<EmailAttachments *>(client.receivedStore());
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().contains("attachments"));
        client.downloadAllAttachments();
        QCOMPARE(client.transfer().value("state").toString(), "limit");
        QVERIFY(runtime.downloads.isEmpty());
        runtime.bodyOverrides = {{"attachments", attachments(true)}};
        client.selectMessage(messageId);
        QTRY_VERIFY(client.reading().contains("attachments"));
        runtime.fileOverrides = {{"data", QByteArray(files->byteLimit() + 1, 'x')}};
        client.downloadAllAttachments();
        QTRY_COMPARE(client.transfer().value("state").toString(), "limit");
        QCOMPARE(runtime.downloads.size(), 1);
        QVERIFY(files->items().isEmpty());
        runtime.fileOverrides = {{"data", QByteArray(9 * 1024 * 1024, 'x')}};
        client.downloadAllAttachments();
        QTRY_COMPARE(client.transfer().value("state").toString(), "limit");
        QCOMPARE(files->items().size(), 2);
        QCOMPARE(files->totalBytes(), 18 * 1024 * 1024);
        emit runtime.AuthorityChanged(false);
        QTRY_VERIFY(!client.available());
        QVERIFY(files->items().isEmpty());
    }

    void rejectsMismatchedOrMalformedMessageBodies_data()
    {
        QTest::addColumn<QVariantMap>("overrides");
        QTest::newRow("account") << QVariantMap{{"profileId", accountId}};
        QTest::newRow("folder") << QVariantMap{{"folderId", archiveId}};
        QTest::newRow("message") << QVariantMap{{"messageId", connectionId}};
        QTest::newRow("version") << QVariantMap{{"version", 2u}};
        const auto file = HyprShelld::Emaild::receivedPart(u"part", u"file", u"text/plain", 4);
        auto invalid = HyprShelld::Emaild::partList({file}).first().toMap();
        invalid["name"] = "../file";
        QTest::newRow("unsafe name") << QVariantMap{{"attachments", QVariantList{invalid}}};
        QTest::newRow("duplicate file") << QVariantMap{{"attachments", HyprShelld::Emaild::partList({file, file})}};
        QTest::newRow("unexpected body") << QVariantMap{{"state", "too-large"}};
        QTest::newRow("extra field") << QVariantMap{{"html", "<img>"}};
        QTest::newRow("oversize markup") << QVariantMap{{"htmlText", QString(262145, QChar(0x00e9))}};
        QTest::newRow("invalid markup") << QVariantMap{{"htmlText", QByteArray("bytes")}};
        QTest::newRow("missing fallback") << QVariantMap{{"plainText", ""}, {"htmlText", "<p>yes</p>"}};
        QTest::newRow("binary") << QVariantMap{{"plainText", QByteArray("bytes")}};
        QTest::newRow("controls") << QVariantMap{{"plainText", "Text\x1b[3m"}};
        QTest::newRow("utf8 byte limit") << QVariantMap{{"plainText", QString(262145, QChar(0x00e9))}};
    }

    void rejectsMismatchedOrMalformedMessageBodies()
    {
        QFETCH(QVariantMap, overrides);
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.bodyOverrides = overrides;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "unavailable");
        QVERIFY(client.reading().value("plainText").toString().isEmpty());
        runtime.bodyOverrides = {{"state", "no-plain-text"}, {"plainText", QString()}};
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "no-plain-text");
        client.selectFolder(profileId, archiveId);
        QVERIFY(client.reading().isEmpty());
    }

    void lateBodyCannotReplaceAnotherMessageOrReopenAClosedReader()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        auto later = cachedHeader();
        later["messageId"] = connectionId;
        later["receivedAtUtcMs"] = 300LL;
        runtime.mailbox["messages"] = QVariantList{cachedHeader(), later};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 2);
        const QVariantMap reply{{"version", 1u}, {"profileId", profileId}, {"folderId", inboxId},
                                {"messageId", messageId}, {"state", "cached"}, {"plainText", "late reply"}};
        for (int step = 0; step < 4; ++step) {
            runtime.delayReading = true;
            const auto count = runtime.bodyRequests.size();
            client.selectMessage(messageId);
            QTRY_COMPARE(runtime.bodyRequests.size(), count + 1);
            QVERIFY(!client.busy());
            if (step == 0) {
                runtime.delayReading = false;
                client.selectMessage(connectionId);
                QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
            } else if (step == 1) {
                client.selectMessage({});
            } else if (step == 2) {
                auto value = imapSnapshot();
                value["revision"] = 8ULL;
                auto row = value.value("profiles").toList().first().toMap();
                row["generation"] = 5ULL;
                row["bindingReceipt"] = identityId;
                value["profiles"] = QVariantList{row};
                runtime.replaceSnapshot(value);
                QTRY_VERIFY(!client.busy() && client.reading().isEmpty() && client.messages().size() == 2);
            } else {
                emit runtime.AuthorityChanged(false);
                QTRY_VERIFY(!client.available());
            }
            QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(reply))));
            QTest::qWait(40);
            if (step == 0) {
                QCOMPARE(client.reading().value("messageId").toString(), connectionId);
                QVERIFY(!client.reading().value("plainText").toString().contains("late reply"));
            } else {
                QVERIFY(client.reading().isEmpty());
            }
        }
    }

    void unifiedInboxBoundsRequestsAndOmitsInactiveAccounts()
    {
        auto value = imapSnapshot(6);
        auto profiles = value.value("profiles").toList();
        auto paused = profiles.takeLast().toMap();
        paused["activationState"] = "paused";
        paused["backgroundEnabled"] = false;
        profiles.append(paused);
        value["profiles"] = profiles;
        FakeEmailRuntime runtime(value);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        QCOMPARE(runtime.unifiedReads, 1);
        const auto unified = client.profiles().first().toMap();
        QVERIFY(unified.value("unified").toBool());
        QVERIFY(unified.value("draftScope").toString().isEmpty());
        QCOMPARE(client.messages().first().toMap().value("profileId"), unified.value("profileId"));
        QCOMPARE(client.messages().first().toMap().value("accountName").toString(), QStringLiteral("Personal mail"));
        client.synchronize(paused.value("profileId").toString());
        client.synchronize("unified-inbox");
        QTRY_COMPARE(runtime.syncRequests.size(), 4);
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_COMPARE(runtime.syncRequests.size(), 5);
        QVERIFY(!runtime.syncRequests.contains(paused.value("profileId").toString()));
        for (int i = 1; i < 5; ++i)
            emit runtime.MailboxChanged(runtime.syncRequests.at(i), "metadata-ready", {});
        QTRY_VERIFY(!client.profiles().first().toMap().value("syncing").toBool() && !client.busy());
        QVERIFY(client.errorMessage().isEmpty());
    }

    void snoozeUsesRealSourcesAndLocalRefresh()
    {
        const auto state = imapSnapshot(2);
        const auto work = state.value("profiles").toList().last().toMap();
        const auto workId = work.value("profileId").toString();
        const QVariantList target{workId, work.value("bindingReceipt"), 4ULL, projectsId, messageId};
        const auto until = (QDateTime::currentMSecsSinceEpoch() / 60000 + 60) * 60000;
        auto header = cachedHeader();
        header.insert(QVariantMap{{"profileId", workId}, {"folderId", projectsId},
                                  {"folderName", "Projects"}, {"accountName", "Studio"}});
        FakeEmailRuntime runtime(state);
        runtime.combinedMessages = {header};
        runtime.filingFolders = {{workId, filingChoices()}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::snoozeFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        const auto row = [&] { return client.messages().value(0).toMap(); };
        QVERIFY(row().value("canSnooze").toBool());
        QVERIFY(!row().contains("snoozedUntilUtcMs"));
        client.setSnooze(messageId, until);
        QVERIFY(client.changingSnooze() && client.busy());
        client.setSnooze(messageId, until);
        client.selectProfile("unified-sent");
        QTRY_VERIFY(done.size() == 1 && !client.busy());
        QCOMPARE(client.activeFolder(), "unified-inbox");
        QCOMPARE(done.last(), (QVariantList{messageId, QString{}}));
        QCOMPARE(runtime.snoozeRequests.size(), 1);
        QCOMPARE(runtime.snoozeRequests.last(), target + QVariantList({0LL, until}));

        header["snoozedUntilUtcMs"] = until;
        runtime.snoozedMessages = {header};
        client.selectProfile("unified-snoozed");
        QTRY_VERIFY(client.activeFolder() == "unified-snoozed" && !client.busy());
        QCOMPARE(runtime.roles.last(), "snoozed");
        QCOMPARE(client.folders().first().toMap().value("name").toString(), "Snoozed");
        QCOMPARE(row().value("profileId").toString(), "unified-snoozed");
        QCOMPARE(row().value("folderId").toString(), "unified-snoozed");
        QCOMPARE(row().value("snoozedUntilUtcMs").toLongLong(), until);
        QVERIFY(row().value("canSnooze").toBool());
        QVERIFY(!client.canFetchOlder() && !client.canUndoOrganization());
        QVERIFY(client.moveDestinations({messageId}).isEmpty());
        QVERIFY(client.organizationActions({messageId}).isEmpty());
        client.organizeMessages({messageId}, "trash", {});
        client.setMessageFlag({messageId}, "read");
        client.searchMessages({{"text", "plans"}});
        client.olderMessages();
        const auto reads = runtime.unifiedReads;
        client.synchronize("unified-snoozed");
        QTRY_VERIFY(!client.busy() && runtime.unifiedReads == reads + 1);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        QCOMPARE(runtime.bodyRequests.last(), target);

        const auto replacement = until + 60000;
        header["snoozedUntilUtcMs"] = replacement;
        runtime.snoozedMessages = {header};
        client.setSnooze(messageId, replacement);
        QTRY_VERIFY(!client.busy() && done.size() == 2);
        QCOMPARE(runtime.snoozeRequests.last(), target + QVariantList({until, replacement}));
        QCOMPARE(row().value("snoozedUntilUtcMs").toLongLong(), replacement);
        runtime.snoozedMessages.clear();
        client.setSnooze(messageId, 0);
        QTRY_VERIFY(!client.busy() && done.size() == 3);
        QCOMPARE(runtime.snoozeRequests.last(), target + QVariantList({replacement, 0LL}));
        QVERIFY(client.messages().isEmpty() && client.reading().isEmpty());

        runtime.snoozedMessages = {header};
        emit runtime.SnoozedChanged();
        QTRY_COMPARE(client.messages().size(), 1);
        runtime.snoozedMessages.clear();
        emit runtime.SnoozedChanged();
        QTRY_VERIFY(client.messages().isEmpty() && !client.busy());
        QCOMPARE(runtime.snoozeRequests.size(), 3);
        QVERIFY(runtime.syncRequests.isEmpty() && runtime.searches.isEmpty());
        QVERIFY(runtime.moves.isEmpty() && runtime.flagRequests.isEmpty() && runtime.inclusions.isEmpty());
    }

    void snoozeRejectsStaleOrInvalidRequests()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::snoozeFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        QVERIFY(client.messages().first().toMap().value("canSnooze").toBool());
        const auto until = (QDateTime::currentMSecsSinceEpoch() / 60000 + 60) * 60000;
        client.setSnooze(messageId, 0);
        client.setSnooze(messageId, 60000);
        client.setSnooze(messageId, until + 1);
        client.setSnooze(resourceId, until);
        QCOMPARE(done.size(), 4);
        QVERIFY(!client.changingSnooze() && runtime.snoozeRequests.isEmpty());
        runtime.conflict = true;
        client.setSnooze(messageId, until);
        QTRY_VERIFY(done.size() == 5 && !client.busy());
        QVERIFY(!done.last().at(1).toString().isEmpty());
        QVERIFY(!done.last().at(1).toString().contains("private"));
        runtime.conflict = false;
        runtime.delaySnooze = true;
        client.setSnooze(messageId, until);
        QTRY_COMPARE(runtime.snoozeRequests.size(), 2);
        auto value = imapSnapshot();
        auto account = profile();
        account["generation"] = 5ULL;
        account["bindingReceipt"] = identityId;
        value["profiles"] = QVariantList{account};
        value["revision"] = 8ULL;
        runtime.replaceSnapshot(value);
        QTRY_VERIFY(!client.busy() && done.size() == 6);
        QVERIFY(!done.last().at(1).toString().isEmpty());
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(true))));
        QTest::qWait(50);
        QCOMPARE(done.size(), 6);
        QVERIFY(!client.changingSnooze() && runtime.syncRequests.isEmpty());
    }

    void snoozedPageRequiresValidDeadline()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        auto header = cachedHeader();
        header["accountName"] = "Studio";
        header["folderName"] = "Inbox";
        const auto until = (QDateTime::currentMSecsSinceEpoch() / 60000 + 60) * 60000;
        for (const auto &invalid : QVariantList{QString::number(until), double(until), 0LL, -60000LL, until + 1,
                                                 253402300800000LL, QVariant{}}) {
            if (invalid.isValid())
                header["snoozedUntilUtcMs"] = invalid;
            else
                header.remove("snoozedUntilUtcMs");
            runtime.snoozedMessages = {header};
            client.selectProfile("unified-snoozed");
            QTRY_VERIFY(!client.busy());
            QVERIFY(!client.errorMessage().isEmpty());
            QVERIFY(client.messages().isEmpty());
        }
        header["snoozedUntilUtcMs"] = until;
        runtime.snoozedMessages = {header};
        runtime.olderProfiles = {{profileId, 100LL}};
        client.selectProfile("unified-snoozed");
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.messages().isEmpty() && !client.canFetchOlder());
        runtime.olderProfiles.clear();
        runtime.combinedMessages = {header};
        client.selectProfile("unified-inbox");
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.errorMessage().isEmpty() && client.messages().isEmpty());
    }

    void unrelatedProfileChangeKeepsFolderAndPendingRequest()
    {
        auto value = imapSnapshot(2);
        FakeEmailRuntime runtime(value);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(runtime.unifiedReads, 1);
        client.selectProfile(profileId);
        QTRY_COMPARE(client.folders().size(), 2);
        client.selectFolder(profileId, archiveId);
        QTRY_VERIFY(!client.busy());
        client.synchronize(profileId);
        QTRY_COMPARE(runtime.syncRequests.size(), 1);
        value["profiles"] = QVariantList{value.value("profiles").toList().first()};
        value["revision"] = QVariant::fromValue(8ULL);
        runtime.replaceSnapshot(value);
        QTRY_VERIFY(client.profiles().size() == 6 && !client.busy());
        QCOMPARE(runtime.folderRequests.last(), archiveId);
        QVERIFY(client.profiles().first().toMap().value("syncing").toBool());
        client.synchronize(profileId);
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(!client.profiles().first().toMap().value("syncing").toBool() && !client.busy());
        QCOMPARE(runtime.syncRequests.size(), 1);
        QCOMPARE(runtime.folderRequests.last(), archiveId);
    }

    void unifiedRolesStayBoundAcrossProviderAndSelectionChanges()
    {
        auto value = imapSnapshot(5);
        auto rows = value.value("profiles").toList();
        const QStringList adapters{"imap-smtp", "proton-mail-bridge", "fastmail-jmap-mail", "gmail-api", "microsoft-graph-mail"};
        for (int i = 0; i < rows.size(); ++i) {
            auto entry = rows[i].toMap();
            entry["adapterKind"] = adapters.at(i);
            rows[i] = entry;
        }
        value["profiles"] = rows;
        FakeEmailRuntime runtime(value);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        const auto projected = client.profiles();
        QCOMPARE(projected.size(), 10);
        const QStringList providers{"", "", "", "", "", "SMTP", "Proton Mail Bridge", "Fastmail", "Gmail", "Microsoft"};
        for (int index = 0; index < providers.size(); ++index)
            QCOMPARE(projected.at(index).toMap().value("sendingProvider").toString(), providers.at(index));
        QCOMPARE(runtime.roles.last(), QStringLiteral("inbox"));
        client.selectProfile("unified-sent");
        QTRY_COMPARE(client.activeFolder(), QStringLiteral("unified-sent"));
        QCOMPARE(client.messages().first().toMap().value("folderName").toString(), QStringLiteral("sent"));
        client.synchronize("unified-sent");
        QTRY_COMPARE(runtime.syncRequests.size(), 4);
        client.selectProfile("unified-trash");
        QTRY_COMPARE(client.activeFolder(), QStringLiteral("unified-trash"));
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_COMPARE(runtime.syncRequests.size(), 5);
        QCOMPARE(runtime.targets.count("sent"), 5);
        for (int i = 1; i < 5; ++i)
            emit runtime.MailboxChanged(runtime.syncRequests.at(i), "metadata-ready", {});
        QTRY_VERIFY(!client.profiles().first().toMap().value("syncing").toBool() && !client.busy());
        QCOMPARE(client.messages().first().toMap().value("folderName").toString(), QStringLiteral("trash"));
        client.synchronize("unified-trash");
        QTRY_COMPARE(runtime.targets.count("trash"), 4);
        for (int i = 5; i < 10; ++i) {
            QTRY_VERIFY(runtime.syncRequests.size() > i);
            emit runtime.MailboxChanged(runtime.syncRequests.at(i), "metadata-ready", {});
        }
        QTRY_VERIFY(!client.profiles().first().toMap().value("syncing").toBool() && !client.busy());
        client.selectProfile("unified-junk");
        QTRY_COMPARE(client.activeFolder(), QStringLiteral("unified-junk"));
        QCOMPARE(client.messages().first().toMap().value("folderName").toString(), QStringLiteral("junk"));
        client.synchronize("unified-junk");
        QTRY_COMPARE(runtime.targets.count("junk"), 4);
        emit runtime.MailboxChanged(runtime.syncRequests.at(10), "metadata-ready", {});
        QTRY_COMPARE(runtime.targets.count("junk"), 5);
    }

    void customInboxesKeepSelectionAndHonorPermissions()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox(archiveId);
        auto folders = runtime.mailbox.value("folders").toList();
        auto alias = folders.last().toMap();
        alias["name"] = "Photos";
        alias["role"] = "folder";
        alias["canIncludeInInbox"] = true;
        auto header = cachedHeader();
        header["folderId"] = archiveId;
        runtime.mailbox["messages"] = QVariantList{header};
        folders.last() = alias;
        runtime.mailbox["folders"] = folders;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.activeFolder(), archiveId);
        QVERIFY(!client.messages().first().toMap().value("canSnooze").toBool());
        client.setInboxFolder(profileId, inboxId, true);
        client.setInboxFolder(accountId, archiveId, true);
        client.setInboxFolder(profileId, archiveId, false);
        client.setInboxFolder(profileId, archiveId, true);
        QTRY_COMPARE(runtime.inclusions, QStringList{archiveId});
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.folders().last().toMap().value("includedInInbox").toBool());
        QVERIFY(client.messages().first().toMap().value("canSnooze").toBool());
        QVERIFY(runtime.syncRequests.isEmpty());
        client.selectProfile("unified-inbox");
        QTRY_COMPARE(client.activeFolder(), QStringLiteral("unified-inbox"));
        client.selectProfile(profileId);
        QTRY_COMPARE(client.activeFolder(), archiveId);
        QCOMPARE(runtime.folderRequests.last(), archiveId);
        client.setInboxFolder(profileId, archiveId, false);
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.folders().last().toMap().value("includedInInbox").toBool());
    }

    void combinedFlagChangesRespectBindingsAndRetryOnlyFailures()
    {
        const auto value = imapSnapshot(2);
        const auto second = value.value("profiles").toList().last().toMap();
        FakeEmailRuntime runtime(value);
        const auto ids = runtime.populateCombinedPage(second);
        runtime.inboxUnread = {{profileId, 204ULL}, {second.value("profileId").toString(), 19ULL}};
        runtime.flagReplies.append(QVariantMap{{"state", "permission"}, {"confirmed", ids.mid(0, 49)}});
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy finished(&client, &EmailClient::messageFlagsFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 100 && !client.busy());
        const auto reads = runtime.unifiedReads;
        QCOMPARE(client.profiles().at(5).toMap().value("unread").toULongLong(), 204ULL);
        runtime.inboxUnread[profileId] = 155ULL;
        client.setMessageFlag(ids, "read");
        client.setMessageFlag(ids, "unread");
        QTRY_VERIFY(finished.size() == 1 && !client.busy());
        QCOMPARE(runtime.unifiedReads, reads + 1);
        QCOMPARE(client.profiles().at(5).toMap().value("unread").toULongLong(), 155ULL);
        QCOMPARE(client.profiles().at(6).toMap().value("unread").toULongLong(), 19ULL);
        QCOMPARE(runtime.flagRequests, (QList<QVariantList>{
            {profileId, bindingReceipt, 4ULL, inboxId, ids.mid(0, 50), "read"},
            {profileId, bindingReceipt, 4ULL, inboxId, ids.mid(50, 1), "read"},
            {profileId, bindingReceipt, 4ULL, archiveId, ids.mid(51, 1), "read"},
            {second.value("profileId"), second.value("bindingReceipt"), 4ULL, inboxId, ids.mid(52), "read"}}));
        QCOMPARE(finished.first().at(0).toString(), QStringLiteral("read"));
        const auto retry = finished.first().at(1).toStringList();
        QCOMPARE(retry, ids.mid(49, 1));
        QVERIFY(finished.first().at(2).toString().contains("permission"));

        client.setMessageFlag(retry, "read");
        QTRY_VERIFY(finished.size() == 2 && !client.busy());
        QCOMPARE(runtime.flagRequests.size(), 5);
        QCOMPARE(runtime.flagRequests.last(), (QVariantList{profileId, bindingReceipt, 4ULL, inboxId, retry, "read"}));
        QVERIFY(finished.last().at(1).toStringList().isEmpty());
        QVERIFY(finished.last().at(2).toString().isEmpty());
    }

    void combinedJunkUsesPerAccountPolicyAndNeverReplaysUncertainReports()
    {
        auto snapshot = imapSnapshot(2);
        auto profiles = snapshot.value("profiles").toList();
        auto first = profiles.first().toMap();
        auto second = profiles.last().toMap();
        first["adapterKind"] = "gmail-api";
        second["adapterKind"] = "microsoft-graph-mail";
        snapshot["profiles"] = QVariantList{first, second};
        const auto other = second.value("profileId").toString();
        FakeEmailRuntime runtime(snapshot);
        const auto ids = runtime.populateCombinedPage(second);
        const auto junkId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto boxes = filingChoices();
        boxes.append(QVariantMap{{"folderId", junkId}, {"name", "Spam"}, {"role", "junk"}});
        runtime.filingFolders = {{profileId, boxes}, {other, boxes}};
        const QList<QStringList> groups{ids.mid(0, 50), ids.mid(50, 1), ids.mid(51, 1), ids.mid(52)};
        for (const auto &group : groups) {
            const bool lost = group == groups.last();
            runtime.moveReplies.append(QVariantMap{{"state", lost ? "uncertain" : "complete"},
                {"confirmed", lost ? group.mid(0, 1) : group}, {"undoToken", QString{}}});
        }
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::organizationFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 100 && !client.busy());
        QCOMPARE(client.junkMethods(ids), QStringList({"gmail", "microsoft"}));
        QVERIFY(client.junkMethods({ids.first(), ids.first()}).isEmpty());
        QVERIFY(client.organizationActions(ids).contains("junk"));
        QVERIFY(!client.organizationActions(ids).contains("not-junk"));
        const auto before = runtime.combinedMessages;
        runtime.combinedMessages = before.mid(53);
        client.organizeMessages(ids, "junk", {});
        client.organizeMessages(ids, "junk", {});
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first().at(1).toStringList(), ids.mid(53));
        QCOMPARE(done.first().at(4).toInt(), 53);
        QVERIFY(done.first().at(2).toString().contains("uncertain"));
        QVERIFY(!done.first().at(3).toBool());
        QVERIFY(!client.canUndoOrganization());
        QCOMPARE(runtime.moves.size(), 4);
        for (int i = 0; i < groups.size(); ++i) {
            const auto &sent = runtime.moves.at(i);
            QCOMPARE(sent.at(0).toString(), i == 3 ? other : profileId);
            QCOMPARE(sent.at(4).toStringList(), groups.at(i));
            QCOMPARE(sent.at(5).toString(), "junk");
            QVERIFY(sent.at(6).toString().isEmpty() && sent.at(7).toString().isEmpty());
        }

        auto entry = before.first().toMap();
        entry["folderId"] = junkId;
        entry["folderName"] = "Spam";
        runtime.combinedMessages = {entry};
        client.selectProfile("unified-junk");
        QTRY_VERIFY(client.activeFolder() == "unified-junk" && !client.busy());
        const QStringList restore{ids.first()};
        QCOMPARE(client.organizationActions(restore), QStringList{"not-junk"});
        client.organizeMessages(restore, "move", inboxId);
        QCOMPARE(runtime.moves.size(), 4);
        runtime.moveReplies.append(QVariantMap{{"state", "complete"},
            {"confirmed", restore}, {"undoToken", QString{}}});
        client.organizeMessages(restore, "not-junk", {});
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(runtime.moves.size(), 5);
        QCOMPARE(runtime.moves.last().at(3).toString(), junkId);
        QCOMPARE(runtime.moves.last().at(5).toString(), "not-junk");
        QCOMPARE(done.last().at(4).toInt(), 1);
        QVERIFY(!client.canUndoOrganization());
    }

    void combinedMoveUndoUsesOnlyConfirmedRowsAndTheirOwnTokens()
    {
        const auto snapshot = imapSnapshot(2);
        const auto second = snapshot.value("profiles").toList().last().toMap();
        const auto other = second.value("profileId").toString();
        FakeEmailRuntime runtime(snapshot);
        const auto ids = runtime.populateCombinedPage(second);
        runtime.filingFolders = {{profileId, filingChoices()}, {other, filingChoices()}};
        const QList<QStringList> groups{ids.mid(0, 50), ids.mid(50, 1), ids.mid(51, 1), ids.mid(52)};
        QStringList tokens;
        for (const auto &group : groups) {
            tokens.append(QUuid::createUuid().toString(QUuid::WithoutBraces));
            const bool partial = group.size() == 50;
            runtime.moveReplies.append(QVariantMap{{"state", partial ? "permission" : "complete"},
                {"confirmed", partial ? group.mid(0, 49) : group}, {"undoToken", tokens.last()}});
        }
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::organizationFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 100 && !client.busy());
        QVERIFY(client.moveDestinations(ids).isEmpty());
        QCOMPARE(client.organizationActions(ids), QStringList{"trash"});
        client.organizeMessages(ids, "move", projectsId);
        QCOMPARE(done.size(), 1);
        QVERIFY(runtime.moves.isEmpty());
        done.clear();

        const auto page = runtime.combinedMessages;
        runtime.combinedMessages = QVariantList{page.at(49)};
        const auto reads = runtime.unifiedReads;
        client.organizeMessages(ids, "trash", {});
        QVERIFY(client.organizing());
        client.organizeMessages(ids, "trash", {});
        client.undoOrganization();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(runtime.unifiedReads, reads + 1);
        QCOMPARE(client.messages().size(), 1);
        QCOMPARE(done.first().at(1).toStringList(), ids.mid(49, 1));
        QVERIFY(done.first().at(2).toString().contains("permission"));
        QVERIFY(!done.first().at(3).toBool());
        QCOMPARE(done.first().at(4).toInt(), 99);
        QVERIFY(client.canUndoOrganization());
        QCOMPARE(runtime.moves.size(), 4);
        runtime.combinedMessages = page;
        client.undoOrganization();
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last().at(0).toString(), "undo");
        QVERIFY(done.last().at(1).toStringList().isEmpty());
        QCOMPARE(done.last().at(4).toInt(), 99);
        QCOMPARE(client.messages().size(), 100);
        QVERIFY(!client.canUndoOrganization());
        QCOMPARE(runtime.moves.size(), 8);
        for (int i = 0; i < groups.size(); ++i) {
            const QVariantList binding{i == 3 ? other : profileId,
                i == 3 ? second.value("bindingReceipt").toString() : bindingReceipt,
                4ULL, i == 2 ? archiveId : inboxId};
            QCOMPARE(runtime.moves.at(i), binding + QVariantList({groups.at(i), "trash", QString{}, QString{}}));
            const auto confirmed = i == 0 ? ids.mid(0, 49) : groups.at(i);
            QCOMPARE(runtime.moves.at(i + 4), binding + QVariantList({confirmed, "undo", QString{}, tokens.at(i)}));
        }
    }

    void moveRequiresAnExplicitListedFolderAndRetryableFailure()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        runtime.moveReplies.append(QVariantMap{{"state", "unconfirmed"}, {"confirmed", QStringList{}},
                                                {"undoToken", QString{}}});
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::organizationFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        const QStringList ids{messageId};
        QCOMPARE(client.moveDestinations(ids), QVariantList{filingChoices().last()});
        QVERIFY(!client.organizationActions(ids).contains("restore"));
        client.organizeMessages(ids, "move", inboxId);
        client.organizeMessages(ids, "move", accountId);
        client.organizeMessages(ids, "archive", projectsId);
        client.organizeMessages(ids, "delete", {});
        client.organizeMessages({messageId, messageId}, "move", projectsId);
        QCOMPARE(done.size(), 5);
        QVERIFY(runtime.moves.isEmpty());
        done.clear();

        client.organizeMessages(ids, "move", projectsId);
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(done.first().at(3).toBool());
        QVERIFY(!client.canUndoOrganization());
        QCOMPARE(client.messages().size(), 1);
        runtime.mailbox["messages"] = QVariantList{};
        client.organizeMessages(done.first().at(1).toStringList(), "move", projectsId);
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(runtime.moves.size(), 2);
        QCOMPARE(runtime.moves.first(), (QVariantList{profileId, bindingReceipt, 4ULL, inboxId,
                                                      ids, "move", projectsId, QString{}}));
        QCOMPARE(runtime.moves.last(), runtime.moves.first());
        QVERIFY(client.canUndoOrganization());
        QVERIFY(client.messages().isEmpty());
        emit runtime.AuthorityChanged(false);
        QTRY_VERIFY(!client.available());
        QVERIFY(!client.canUndoOrganization());
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.available() && !client.busy());
        QVERIFY(!client.canUndoOrganization());
        QCOMPARE(runtime.moves.size(), 2);
    }

    void refusedUndoKeepsOnlyUnchangedRowsForExplicitRetry()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        auto older = cachedHeader();
        older["messageId"] = archiveId;
        older["receivedAtUtcMs"] = 1LL;
        runtime.mailbox["messages"] = QVariantList{cachedHeader(), older};
        const QStringList ids{messageId, archiveId};
        const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
        runtime.moveReplies.append(QVariantMap{{"state", "complete"}, {"confirmed", ids},
                                                {"undoToken", identityId}});
        runtime.moveReplies.append(QVariantMap{{"state", "permission"}, {"confirmed", ids.mid(0, 1)},
                                                {"undoToken", token}});
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::organizationFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 2 && !client.busy());
        client.organizeMessages(ids, "archive", {});
        QTRY_COMPARE(done.size(), 1);
        client.undoOrganization();
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last().at(1).toStringList(), ids.mid(1));
        QCOMPARE(done.last().at(4).toInt(), 1);
        QVERIFY(client.canUndoOrganization());
        QCOMPARE(runtime.moves.size(), 2);
        client.undoOrganization();
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(runtime.moves.last().at(4).toStringList(), ids.mid(1));
        QCOMPARE(runtime.moves.last().last().toString(), token);
        QVERIFY(!client.canUndoOrganization());
    }

    void uncertainMovesDoNotAuthorizeRetryOrUndo_data()
    {
        QTest::addColumn<QVariantMap>("reply");
        QTest::newRow("lost confirmation") << QVariantMap{{"state", "uncertain"},
            {"confirmed", QStringList{}}, {"undoToken", QString{}}};
        QTest::newRow("unrelated confirmation") << QVariantMap{{"state", "complete"},
            {"confirmed", QStringList{accountId}}, {"undoToken", identityId}};
        QTest::newRow("invalid receipt") << QVariantMap{{"state", "complete"},
            {"confirmed", QStringList{messageId}}, {"undoToken", "invalid"}};
    }

    void uncertainMovesDoNotAuthorizeRetryOrUndo()
    {
        QFETCH(QVariantMap, reply);
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        runtime.moveReplies.append(reply);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::organizationFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        const auto before = client.messages();
        client.organizeMessages({messageId}, "archive", {});
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first().at(1).toStringList(), QStringList{messageId});
        QVERIFY(done.first().at(2).toString().contains("Sync"));
        QVERIFY(!done.first().at(3).toBool());
        QCOMPARE(done.first().at(4).toInt(), 0);
        QVERIFY(!client.canUndoOrganization());
        QCOMPARE(client.messages(), before);
        QCOMPARE(runtime.moves.size(), 1);
    }

    void lostAuthorityDropsDelayedMoveAndRemainingGroups()
    {
        const auto snapshot = imapSnapshot(2);
        const auto second = snapshot.value("profiles").toList().last().toMap();
        FakeEmailRuntime runtime(snapshot);
        const auto ids = runtime.populateCombinedPage(second);
        runtime.filingFolders = {{profileId, filingChoices()}, {second.value("profileId").toString(), filingChoices()}};
        runtime.delayMove = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::organizationFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 100 && !client.busy());
        client.organizeMessages(ids, "trash", {});
        QTRY_COMPARE(runtime.moves.size(), 1);
        emit runtime.AuthorityChanged(false);
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(!client.organizing());
        QCOMPARE(done.first().at(1).toStringList(), ids);
        QVERIFY(!done.first().at(3).toBool());
        const QVariantMap late{{"state", "complete"}, {"confirmed", ids.mid(0, 50)}, {"undoToken", identityId}};
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(late))));
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.messages().size() == 100 && !client.busy());
        QVERIFY(!client.canUndoOrganization());
        QCOMPARE(done.size(), 1);
        QCOMPARE(runtime.moves.size(), 1);
    }

    void invalidFlagRequestsAndUnrelatedAcknowledgementsKeepCachedState()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.flagReplies.append(QVariantMap{{"state", "complete"}, {"confirmed", QStringList{archiveId}}});
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy finished(&client, &EmailClient::messageFlagsFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        client.setMessageFlag({}, "star");
        client.setMessageFlag({messageId}, "toggle");
        client.setMessageFlag({messageId, messageId}, "read");
        client.setMessageFlag({messageId, archiveId}, "unread");
        QCOMPARE(finished.size(), 4);
        QVERIFY(runtime.flagRequests.isEmpty());

        const auto before = client.messages();
        client.setMessageFlag({messageId}, "read");
        QTRY_COMPARE(finished.size(), 5);
        QCOMPARE(runtime.flagRequests.size(), 1);
        QCOMPARE(finished.last().at(1).toStringList(), QStringList{messageId});
        QVERIFY(!finished.last().at(2).toString().isEmpty());
        QVERIFY(!client.busy());
        QCOMPARE(client.messages(), before);
    }

    void authorityLossCancelsPendingFlagChanges()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.delayFlags = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy finished(&client, &EmailClient::messageFlagsFinished);
        client.start();
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        client.setMessageFlag({messageId}, "read");
        QTRY_COMPARE(runtime.flagRequests.size(), 1);
        QVERIFY(client.changingFlags());
        emit runtime.AuthorityChanged(false);
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!client.changingFlags());
        QCOMPARE(finished.first().at(1).toStringList(), QStringList{messageId});
        QVERIFY(!finished.first().at(2).toString().isEmpty());
        const QVariantMap late{{"state", "complete"}, {"confirmed", QStringList{messageId}}};
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(late))));
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.messages().size() == 1 && !client.busy());
        QCOMPARE(finished.size(), 1);
        QCOMPARE(runtime.flagRequests.size(), 1);
    }

    void olderCombinedMailKeepsFailuresAndMergesInterleavedDates()
    {
        const auto snapshot = imapSnapshot(2);
        const auto quiet = snapshot.value("profiles").toList().last().toMap().value("profileId").toString();
        FakeEmailRuntime runtime(snapshot);
        const auto header = [](const QString &account, qlonglong date) {
            auto message = cachedHeader();
            message["accountName"] = "Personal mail";
            message["folderName"] = "Inbox";
            message["profileId"] = account;
            message["messageId"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
            message["receivedAtUtcMs"] = date;
            return message;
        };
        runtime.olderProfiles.insert(profileId, 900LL);
        runtime.combinedMessages = {header(profileId, 900), header(quiet, 100)};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.canFetchOlder());
        emit runtime.MailboxChanged(quiet, "degraded", "offline");
        QTRY_VERIFY(client.notice().contains("could not sync") && !client.busy());
        client.olderMessages();
        QTRY_COMPARE(runtime.syncRequests, QStringList{profileId});
        QCOMPARE(runtime.olderRequests, QList<bool>{true});
        runtime.combinedMessages.insert(1, header(profileId, 800));
        runtime.olderProfiles.clear();
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_COMPARE(client.messages().size(), 3);
        QCOMPARE(runtime.beforeDates.last(), 0LL);
        QCOMPARE(client.messages().at(1).toMap().value("receivedAtUtcMs").toLongLong(), 800LL);
        QVERIFY(client.notice().contains("could not sync"));
        QVERIFY(!client.canFetchOlder());
    }

    void olderMailFollowsLastVisibleMessage_data()
    {
        QTest::addColumn<bool>("combined");
        QTest::addColumn<bool>("calendar");
        QTest::addColumn<bool>("insert");
        QTest::newRow("single") << false << false << false;
        QTest::newRow("combined") << true << false << false;
        QTest::newRow("calendar") << false << true << false;
        QTest::newRow("single-interior") << false << false << true;
        QTest::newRow("combined-interior") << true << false << true;
        QTest::newRow("calendar-interior") << false << true << true;
    }

    void olderMailFollowsLastVisibleMessage()
    {
        using namespace HyprShelld;
        QFETCH(bool, combined);
        QFETCH(bool, calendar);
        QFETCH(bool, insert);
        const auto snapshot = imapSnapshot(combined ? 2 : 1);
        const auto other = snapshot.value("profiles").toList().last().toMap().value("profileId");
        FakeEmailRuntime runtime(snapshot);
        runtime.mailbox = cachedMailbox();
        runtime.mailbox["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        const auto row = [&](int position) {
            auto result = cachedHeader();
            result["messageId"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
            result["receivedAtUtcMs"] = 1725728376000LL - position;
            if (combined) {
                result["accountName"] = "Mail";
                result["folderName"] = "Inbox";
                if (position % 4)
                    result["profileId"] = other;
            }
            return result;
        };
        QVariantList rows;
        if (calendar)
            rows.append(row(-2));
        for (int i = 0; i < 250; ++i)
            rows.append(row(i * 2));
        const auto publish = [&](bool older) {
            runtime.mailbox["messages"] = rows;
            runtime.mailbox["canFetchOlder"] = older;
            runtime.combinedMessages = rows;
            if (older)
                runtime.olderProfiles = {{profileId, 1LL}};
            else
                runtime.olderProfiles.clear();
        };
        publish(true);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(!client.busy() && client.hasOlder());
        if (calendar) {
            QString scope;
            for (const auto &item : client.profiles())
                if (item.toMap().value("profileId") == profileId)
                    scope = item.toMap().value("draftScope").toString();
            QVERIFY(validMailKey(scope));
            const auto key = QString(64, 'd');
            const QVariantMap draft{{"mailKey", key}, {"mailRevision", "1725728376000"}};
            QVERIFY(recordMailEvent(draft, true));
            rememberMailSource(key, scope, inboxId, rows.at(1).toMap().value("messageId").toString(), 1725728376000LL);
            QVERIFY(recordMailEvent(draft, false));
            QSignalSpy opened(&client, &EmailClient::calendarMailReady);
            QVERIFY(client.openCalendarMail(key));
            QTRY_COMPARE(opened.size(), 1);
        }
        for (int i = 0; i < 2; ++i) {
            client.olderMessages();
            QTRY_VERIFY(!client.busy());
        }
        QCOMPARE(client.messages().size(), 50);
        client.olderMessages();
        QTRY_COMPARE(runtime.syncRequests.size(), 1);

        // Two rows disappear near the top, shifting a page boundary. Even
        // the old last row vanishes. The new arrival is above the visited range.
        rows.removeAt(40);
        rows.removeAt(20);
        rows.removeLast();
        if (insert)
            rows.insert(149 + int(calendar), row(301));
        rows.prepend(row(-4));
        const auto tail = row(500);
        rows.append(tail);
        const bool repeat = !insert && !calendar;
        publish(repeat);
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(!client.busy() && client.messages().size() != 50);
        const auto firstId = [&] { return client.messages().value(0).toMap().value("messageId"); };
        if (insert) {
            QCOMPARE(firstId(), rows.at(calendar ? 102 : 100).toMap().value("messageId"));
            QVERIFY(client.hasOlder());
        } else {
            QCOMPARE(firstId(), tail.value("messageId"));
            QCOMPARE(client.messages().size(), 1);
            QVERIFY(!client.hasOlder());
        }
        if (repeat) {
            client.olderMessages();
            QTRY_COMPARE(runtime.syncRequests.size(), 2);
            // This arrives below the previous arrival, still above the
            // original top, which has not been revisited via Newer.
            rows.insert(1, row(-1));
            const auto last = row(501);
            rows.append(last);
            publish(false);
            emit runtime.MailboxChanged(profileId, "metadata-ready", {});
            QTRY_VERIFY(!client.busy() && !client.canFetchOlder());
            QCOMPARE(firstId(), last.value("messageId"));
        }
        for (int i = 0; i < 4 && client.hasNewer(); ++i) {
            client.newerMessages();
            QTRY_VERIFY(!client.busy());
        }
        QVERIFY(!client.hasNewer());
        QCOMPARE(firstId(), rows.first().toMap().value("messageId"));
    }

    void olderMailRechecksRowsEvenWhenPageEndsDidNotMove()
    {
        const auto snapshot = imapSnapshot(2);
        FakeEmailRuntime runtime(snapshot);
        runtime.populateCombinedPage(snapshot.value("profiles").toList().last().toMap());
        auto tail = runtime.combinedMessages.first().toMap();
        tail["messageId"] = messageId;
        tail["receivedAtUtcMs"] = 500LL;
        runtime.combinedMessages.append(tail);
        runtime.olderProfiles = {{profileId, 1LL}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(!client.busy() && client.hasOlder());
        client.olderMessages();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        client.olderMessages();
        QTRY_COMPARE(runtime.syncRequests.size(), 1);
        auto replacement = runtime.combinedMessages.at(20).toMap();
        replacement["messageId"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
        runtime.combinedMessages[20] = replacement;
        tail["messageId"] = archiveId;
        tail["receivedAtUtcMs"] = 400LL;
        runtime.combinedMessages.append(tail);
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(!client.busy() && !client.profiles().first().toMap().value("syncing").toBool());
        QCOMPARE(client.messages().size(), 100);
        QCOMPARE(client.messages().at(20).toMap().value("messageId"), replacement.value("messageId"));
        client.olderMessages();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 2);
        client.olderMessages();
        QTRY_COMPARE(runtime.syncRequests.size(), 2);
        runtime.olderProfiles.clear(); // The last server page had no visible messages.
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(!client.busy() && !client.profiles().first().toMap().value("syncing").toBool());
        QVERIFY(client.hasNewer() && !client.hasOlder() && !client.canFetchOlder());
        QCOMPARE(client.messages().size(), 2);
        QCOMPARE(client.messages().first().toMap().value("messageId"), messageId);
    }

    void pageSavedHeadersThenFetchOlderOnExplicitRequest()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.mailbox = cachedMailbox();
        QVariantList rows;
        for (int index = 0; index < 100; ++index) {
            auto header = cachedHeader();
            header["messageId"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
            header["receivedAtUtcMs"] = QVariant::fromValue(1000LL - index);
            rows.append(header);
        }
        runtime.mailbox["messages"] = rows;
        runtime.mailbox["hasMore"] = true;
        auto older = cachedHeader();
        older["receivedAtUtcMs"] = QVariant::fromValue(900LL);
        runtime.nextMailbox = cachedMailbox();
        runtime.nextMailbox["messages"] = QVariantList{older};
        runtime.nextMailbox["canFetchOlder"] = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.hasOlder());
        client.olderMessages();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(runtime.beforeDates.last(), 901LL);
        QCOMPARE(runtime.beforeIds.last(), rows.last().toMap().value("messageId").toString());
        QVERIFY(client.hasNewer() && !client.hasOlder() && client.canFetchOlder());
        QVERIFY(runtime.syncRequests.isEmpty());
        client.newerMessages();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(runtime.beforeDates.last(), 0LL);
        QVERIFY(runtime.beforeIds.last().isEmpty());
        client.olderMessages();
        QTRY_VERIFY(!client.busy());
        client.olderMessages();
        QTRY_COMPARE(runtime.targets, QStringList{inboxId});
        QCOMPARE(runtime.olderRequests, QList<bool>{true});
        auto tail = older;
        tail["messageId"] = archiveId;
        tail["receivedAtUtcMs"] = QVariant::fromValue(899LL);
        runtime.nextMailbox["messages"] = QVariantList{older, tail};
        runtime.nextMailbox["canFetchOlder"] = false;
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_COMPARE(runtime.beforeDates.last(), 900LL);
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.canFetchOlder());
        QCOMPARE(client.messages().size(), 1);
        QCOMPARE(client.messages().first().toMap().value("receivedAtUtcMs").toLongLong(), 899LL);
        client.newerMessages();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(client.messages().size(), 1);
        QCOMPARE(client.messages().first().toMap().value("receivedAtUtcMs").toLongLong(), 900LL);
        QVERIFY(client.hasOlder());
        client.olderMessages();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(client.messages().size(), 1);
        QCOMPARE(client.messages().first().toMap().value("receivedAtUtcMs").toLongLong(), 899LL);
        client.selectFolder(profileId, archiveId);
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.hasNewer());
    }

    void malformedMailboxRepliesAreAtomic_data()
    {
        QTest::addColumn<QVariantMap>("value");
        auto box = cachedMailbox();
        auto header = cachedHeader();
        header["recipients"] = QStringLiteral("private-error\nsecond line");
        box["messages"] = QVariantList{header};
        QTest::newRow("invalid recipients") << box;
        header = cachedHeader();
        header["body"] = "private-error";
        box["messages"] = QVariantList{header};
        QTest::newRow("unrequested body") << box;
        header = cachedHeader();
        header["profileId"] = accountId;
        box["messages"] = QVariantList{header};
        QTest::newRow("foreign profile") << box;
        header = cachedHeader();
        header["folderId"] = archiveId;
        box["messages"] = QVariantList{header};
        QTest::newRow("foreign folder") << box;
        box["messages"] = QVariantList{cachedHeader(), cachedHeader()};
        QTest::newRow("duplicate message") << box;
        box["messages"] = QStringLiteral("private-error");
        QTest::newRow("invalid collection") << box;
        box = cachedMailbox();
        box["hasMore"] = true;
        QTest::newRow("impossible pagination") << box;
        box = cachedMailbox();
        auto folders = box.value("folders").toList();
        auto inbox = folders.first().toMap();
        inbox["selectable"] = false;
        folders[0] = inbox;
        box["folders"] = folders;
        QTest::newRow("unselectable folder") << box;
        box = cachedMailbox();
        box["filingFolders"] = QVariantMap{{accountId, filingChoices()}};
        QTest::newRow("another account's destinations") << box;
        box["filingFolders"] = QVariantMap{{profileId, filingChoices() + filingChoices()}};
        QTest::newRow("duplicate destinations") << box;
        box["filingFolders"] = QVariantMap{{profileId, filingChoices()}};
        auto member = cachedHeader();
        member["messageId"] = accountId;
        member["folderId"] = archiveId;
        const auto badHistory = [&](const char *label, const QVariantMap &row, QStringList anchors) {
            box["conversations"] = QVariantList{QVariantMap{
                {"anchors", anchors}, {"history", QVariantList{row}}, {"truncated", false}, {"preview", ""}}};
            QTest::newRow(label) << box;
        };
        badHistory("duplicate history", cachedHeader(), {messageId});
        badHistory("unknown conversation root", member, {projectsId});
        badHistory("repeated conversation root", member, {messageId, messageId});
        member["folderId"] = trashId;
        badHistory("trash in conversation", member, {messageId});
        member["folderId"] = archiveId;
        member["profileId"] = accountId;
        badHistory("mixed account conversation", member, {messageId});
        member["profileId"] = profileId;
        member["threadId"] = "private-error";
        badHistory("provider ID in conversation", member, {messageId});
    }

    void malformedMailboxRepliesAreAtomic()
    {
        QFETCH(QVariantMap, value);
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        runtime.mailbox = value;
        client.refresh();
        QTRY_VERIFY(!client.busy());
        QVERIFY(client.ready());
        QVERIFY(client.messages().isEmpty());
        QVERIFY(client.folders().isEmpty());
        QVERIFY(!client.errorMessage().isEmpty());
        QVERIFY(!client.errorMessage().contains("private-error"));
        QVERIFY(!client.profiles().first().toMap().value("draftScope").toString().isEmpty());
    }

    void unverifiedOwnerCannotReadOrSync()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, [](const auto &, const auto &) { return false; });
        client.start();
        QTRY_VERIFY(client.ready());
        client.synchronize(profileId);
        QVERIFY(!client.errorMessage().isEmpty());
        QVERIFY(runtime.folderRequests.isEmpty());
        QVERIFY(runtime.syncRequests.isEmpty());
    }

    void delayedMailboxCannotReappearAfterPause()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        runtime.delayMailbox = true;
        client.refresh();
        QTRY_COMPARE(runtime.folderRequests.size(), 2);
        auto paused = profile();
        paused["adapterKind"] = "imap-smtp";
        paused["activationState"] = "paused";
        paused["backgroundEnabled"] = false;
        auto value = snapshot(8);
        value["profiles"] = QVariantList{paused};
        runtime.replaceSnapshot(value);
        QTRY_VERIFY(!client.busy() && client.folders().isEmpty());
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(cachedMailbox()))));
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTest::qWait(100);
        QVERIFY(client.messages().isEmpty());
        QVERIFY(client.folders().isEmpty());
        client.synchronize(profileId);
        QVERIFY(runtime.syncRequests.isEmpty());
    }

    void partialSyncReloadsTheMailbox()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        const auto calls = runtime.folderRequests.size();
        client.synchronize(profileId);
        QTRY_COMPARE(runtime.syncRequests.size(), 1);
        emit runtime.MailboxChanged(profileId, "cancelled", "catching-up");
        QTRY_VERIFY(runtime.folderRequests.size() > calls && !client.busy());
        QVERIFY(!client.profiles().first().toMap().value("syncing").toBool());
        emit runtime.MailboxChanged(profileId, "cancelled", "more-mail");
        QTRY_VERIFY(runtime.folderRequests.size() > calls + 1 && !client.busy());
        QVERIFY(client.errorMessage().isEmpty());
        QVERIFY(client.notice().contains("More mail"));
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(!client.notice().contains("More mail"));
    }

    void catchUpLeavesTheOpenReaderInPlace()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        client.selectMessage(messageId);
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        QTRY_VERIFY(!client.busy());
        const auto calls = runtime.folderRequests.size();
        client.synchronize(profileId);
        QTRY_COMPARE(runtime.syncRequests.size(), 1);
        emit runtime.MailboxChanged(profileId, "cancelled", "catching-up");
        QTRY_VERIFY(!client.profiles().first().toMap().value("syncing").toBool());
        QTest::qWait(50);
        QCOMPARE(runtime.folderRequests.size(), calls);
        QCOMPARE(client.reading().value("state").toString(), "loaded");
        emit runtime.MailboxChanged(profileId, "metadata-ready", {});
        QTRY_VERIFY(runtime.folderRequests.size() > calls);
    }

    void invalidSyncAcknowledgementRetainsCache()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        runtime.badAck = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_COMPARE(client.messages().size(), 1);
        client.synchronize(profileId);
        QTRY_VERIFY(!client.errorMessage().isEmpty());
        QVERIFY(!client.errorMessage().contains("private-error"));
        QVERIFY(!client.profiles().first().toMap().value("syncing").toBool());
        QCOMPARE(client.messages().size(), 1);
        emit runtime.AuthorityChanged(false);
        QTRY_VERIFY(!client.available());
        QVERIFY(client.folders().isEmpty());
        QVERIFY(client.messages().isEmpty());
        const auto row = client.profiles().first().toMap();
        QVERIFY(!row.value("syncEligible").toBool());
        QVERIFY(!row.value("syncing").toBool());
        QCOMPARE(row.value("unread").toUInt(), 0u);
        emit runtime.AuthorityChanged(true);
        QTRY_COMPARE(client.messages().size(), 1);
        QCOMPARE(runtime.syncRequests.size(), 1);
    }

    void waitForExplicitStartup()
    {
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        runtime.replaceSnapshot(snapshot());
        QTest::qWait(100);
        QCOMPARE(runtime.readCount, 0);
        QVERIFY(!client.ready());
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(runtime.readCount, 1);
    }

    void profileProblemsAreNotReportedAsSuccess()
    {
        auto item = profile();
        item["activationState"] = "pause-unconfirmed";
        item["backgroundEnabled"] = false;
        auto value = snapshot();
        value["profiles"] = QVariantList{item};
        FakeEmailRuntime runtime(value);
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QVERIFY(client.notice().contains("attention"));
        QVERIFY(!client.notice().contains("is paused"));

        item = profile();
        item["storageHealth"] = "missing";
        value = snapshot(8);
        value["profiles"] = QVariantList{item};
        runtime.replaceSnapshot(value);
        QTRY_COMPARE_WITH_TIMEOUT(client.profiles().first().toMap().value("statusText").toString(),
            QStringLiteral("Local mail storage needs attention"), 3000);
        QVERIFY(client.notice().contains("attention"));
        QVERIFY(!client.notice().contains("is ready"));
        QVERIFY(client.profiles().first().toMap().value("draftScope").toString().isEmpty());
    }

    void authorityLossMakesPreferencesReadOnly()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.available(), 3000);
        emit runtime.AuthorityChanged(false);
        runtime.replaceSnapshot(snapshot(8));
        QTRY_VERIFY_WITH_TIMEOUT(runtime.readCount >= 2 && !client.busy(), 3000);
        QVERIFY(!client.available());
        QCOMPARE(client.profiles().size(), 1);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QCOMPARE(runtime.saveCount, 0);
        emit runtime.AuthorityChanged(true);
        runtime.replaceSnapshot(snapshot(9));
        QTRY_VERIFY_WITH_TIMEOUT(client.available() && !client.busy(), 3000);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_COMPARE_WITH_TIMEOUT(runtime.saveCount, 1, 3000);
        QCOMPARE(runtime.lastExpectedRevision, 9);
    }

    void pausedProfileProjectsTruthfulState()
    {
        auto pausedProfile = profile();
        pausedProfile.insert(QStringLiteral("activationState"), QStringLiteral("paused"));
        pausedProfile.insert(QStringLiteral("backgroundEnabled"), false);
        auto pausedSnapshot = snapshot();
        pausedSnapshot.insert(QStringLiteral("profiles"), QVariantList{pausedProfile});
        FakeEmailRuntime runtime(pausedSnapshot);
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(client.profiles().size(), 1);
        QCOMPARE(client.profiles().first().toMap()
                     .value(QStringLiteral("statusText")).toString(),
            QStringLiteral("Paused in Online Accounts"));
        QVERIFY(client.notice().contains(QStringLiteral("paused")));
        QVERIFY(client.profiles().first().toMap().value("draftScope").toString().isEmpty());
    }

    void templatesRoundTripOnlyTheirOwnFields()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        QCOMPARE(runtime.draftCalls, 0);
        QVariantMap values{{"templateId", QString{}}, {"revision", "0"}, {"name", "Workshop"},
                           {"subject", "Print 📅"}, {"plainBody", "Hello,\n\t<b>Plain text</b>"}};
        client.requestDraft("saveTemplate", scope, values);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last()[3].toString(), "");
        const auto result = done.last()[2].toMap();
        const auto id = result.value("savedId").toString();
        QVERIFY(!QUuid(id).isNull());
        values["templateId"] = id;
        values["revision"] = 0ULL;
        QCOMPARE(runtime.templateChange, values);
        QCOMPARE(runtime.templateChange.value("revision").typeId(), QMetaType::ULongLong);
        values["revision"] = "1";
        QCOMPARE(result.value("templates").toList(), QVariantList{values});
        QCOMPARE(result.size(), 2);

        // Use revisions above JavaScript's safe integer range.
        auto entry = runtime.templateRows.first().toMap();
        entry["revision"] = 9007199254740993ULL;
        runtime.templateRows = {entry};
        client.requestDraft("templates", scope, {});
        QTRY_COMPARE(done.size(), 2);
        values["revision"] = "9007199254740993";
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(done.last()[2].toMap().value("templates").toList(), QVariantList{values});
        QCOMPARE(done.last()[2].toMap().size(), 1);
        values["name"] = "New workshop";
        values["plainBody"] = QString{};
        client.requestDraft("saveTemplate", scope, values);
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(runtime.templateChange.value("revision").toULongLong(), 9007199254740993ULL);
        values["revision"] = "9007199254740994";
        QCOMPARE(done.last()[2].toMap().value("templates").toList(), QVariantList{values});
        const QVariantMap selection{{"templateId", id}, {"revision", values.value("revision")}};
        client.requestDraft("deleteTemplate", scope, selection);
        QTRY_COMPARE(done.size(), 4);
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(runtime.templateChange.value("templateId").toString(), id);
        QCOMPARE(runtime.templateChange.value("revision").toULongLong(), 9007199254740994ULL);
        QCOMPARE(done.last()[2].toMap(), QVariantMap({{"templates", QVariantList{}}}));
        QVERIFY(runtime.draft.isEmpty());
        QVERIFY(runtime.submissions.isEmpty());
    }

    void templatesRejectInvalidRequestsAndReplies()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const QVariantMap values{{"templateId", messageId}, {"revision", "1"}, {"name", "Meeting"},
                                 {"subject", ""}, {"plainBody", "Agenda"}};
        const QVariantMap selection{{"templateId", messageId}, {"revision", "1"}};
        const auto reject = [&](const QString &operation, const QVariantMap &fields) {
            done.clear();
            client.requestDraft(operation, scope, fields);
            QTRY_COMPARE(done.size(), 1);
            QVERIFY(!done.last()[3].toString().isEmpty());
            QVERIFY(!done.last()[3].toString().contains("private engine detail"));
            QCOMPARE(done.last()[2].toMap().value("templates"), QVariant{});
        };
        for (const auto &extra : {"to", "cc", "bcc", "attachments", "identityId", "signatureRange", "draftId"}) {
            auto invalid = values;
            invalid.insert(extra, "unexpected");
            reject("saveTemplate", invalid);
        }
        for (const auto &change : QList<QVariantMap>{{{"revision", "0"}}, {{"revision", 1}}, {{"revision", "01"}},
                {{"templateId", QString{}}}, {{"name", " Meeting"}}, {{"name", QString(81, 'n')}},
                {{"subject", "Subject\nline"}}, {{"subject", QString(999, 's')}}, {{"plainBody", "  \n"}},
                {{"plainBody", QString(32769, 'b')}}}) {
            auto invalid = values;
            invalid.insert(change);
            reject("saveTemplate", invalid);
        }
        reject("templates", selection);
        reject("deleteTemplate", values);
        reject("deleteTemplate", {{"templateId", messageId}, {"revision", "0"}});
        QCOMPARE(runtime.draftCalls, 0);

        auto row = values;
        row["revision"] = 1ULL;
        runtime.templateRows = {row};
        runtime.badAck = true;
        reject("saveTemplate", values);
        reject("deleteTemplate", selection);
        runtime.templateOverrides = {{"profileId", accountId}};
        reject("templates", {});
        runtime.templateOverrides.clear();
        auto duplicate = row;
        duplicate["templateId"] = accountId;
        duplicate["name"] = "MEETING";
        auto extra = row;
        extra["bcc"] = "hidden@example.test";
        for (const auto &bad : QList<QVariantList>{{values}, {extra}, {row, row}, {row, duplicate}}) {
            runtime.templateRows = bad;
            reject("templates", {});
        }
        for (const auto &error : {"DuplicateTemplateName", "TemplateLimit", "ProfileUnavailable", "RevisionConflict"}) {
            runtime.templateError = error;
            reject("saveTemplate", values);
            QCOMPARE(done.last()[2].toMap().value("conflict").toBool(), runtime.templateError == "RevisionConflict");
        }
    }

    void templateResultsAreDroppedAfterRebinding()
    {
        FakeEmailRuntime runtime;
        runtime.delayTemplates = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        client.requestDraft("templates", scope, {});
        QTRY_COMPARE(runtime.draftCalls, 1);
        auto changed = snapshot(8);
        auto item = profile();
        item["generation"] = 5ULL;
        changed["profiles"] = QVariantList{item};
        runtime.replaceSnapshot(changed);
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(!done.last()[3].toString().isEmpty());
        QVERIFY(done.last()[2].toMap().isEmpty());
        client.requestDraft("templates", scope, {});
        QCOMPARE(done.size(), 2);
        QCOMPARE(runtime.draftCalls, 1);
        const QVariantMap row{{"templateId", messageId}, {"revision", 1ULL}, {"name", "Personal"},
                              {"subject", "Private"}, {"plainBody", ""}};
        const QVariantMap late{{"version", 1u}, {"profileId", profileId}, {"templates", QVariantList{row}}};
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(late))));
        client.refresh();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(done.size(), 2);
    }

    void draftRoundTripRetainsExactRevisionAndLimitsSummary()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        QVERIFY(!QUuid(id).isNull());
        auto values = draftValues(id);
        values["revision"] = "9007199254740992";
        client.requestDraft("save", scope, values);
        QVERIFY(client.busy());
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last()[0].toString(), "save");
        QCOMPARE(done.last()[1].toString(), scope);
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(done.last()[2].toMap().value("revision").toString(), "9007199254740993");
        QVERIFY(!client.busy());
        values["revision"] = "9007199254740993";

        auto summary = runtime.draft;
        summary.remove("plainBody");
        summary.remove("cc");
        summary.remove("bcc");
        runtime.page = {{"items", QVariantList{summary}}, {"hasMore", false}};
        client.requestDraft("list", scope, {{"offset", 50.0}});
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last()[3].toString(), "");
        summary.remove("revision");
        QCOMPARE(done.last()[2].toMap().value("drafts").toList(), QVariantList{summary});
        client.requestDraft("get", scope, {{"draftId", id}});
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(done.last()[2].toMap(), values);
        client.requestDraft("discard", scope, {{"draftId", id}, {"revision", values.value("revision")}});
        QTRY_COMPARE(done.size(), 4);
        QVERIFY(done.last()[2].toMap().isEmpty());
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(runtime.draftCalls, 4);
    }

    void outboxAcknowledgementsAreBoundAndPrivate()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        const auto key = client.newDraftId();
        const QVariantMap selection{{"draftId", id}, {"revision", "9007199254740993"}};
        const QVariantMap action{{"outboxId", key}};
        const QVariantMap page{{"offset", 50}};
        const auto request = [&](const QString &op, const QVariantMap &values, bool success) {
            done.clear();
            client.requestDraft(op, scope, values);
            QTRY_COMPARE(done.size(), 1);
            QCOMPARE(done.first().at(3).toString().isEmpty(), success);
        };
        request("queue", {{"draftId", id}, {"revision", "0"}}, false);
        request("review", {{"draftId", id}, {"revision", 1}}, false);
        request("outbox", {{"offset", -1}}, false);
        request("cancelOutbox", {{"outboxId", "bad"}}, false);
        request("retryOutbox", {{"outboxId", key}, {"state", "queued"}}, false);
        QCOMPARE(runtime.draftCalls, 0);

        const QVariantMap file{{"name", "proof.pdf"}, {"size", 13U}};
        runtime.draft = {{"draftId", id}, {"revision", 9007199254740993ULL},
                         {"identityAddress", "me@example.test"}, {"to", "to@example.test"},
                         {"cc", ""}, {"bcc", "blind@example.test"}, {"subject", "Subject"},
                         {"plainBody", "Body"}, {"attachments", QVariantList{file}}};
        request("review", selection, true);
        QCOMPARE(done.first()[2].toMap().value("revision").toString(), "9007199254740993");
        runtime.draft["draftId"] = client.newDraftId();
        request("review", selection, false);
        runtime.draft["draftId"] = id;
        runtime.draft["attachments"] = QVariantList{QVariantMap{{"name", "file"}, {"size", 1U}, {"data", "private"}}};
        request("review", selection, false);
        QVERIFY(done.first()[2].toMap().isEmpty());
        runtime.draft = {{"issue", "duplicate-recipient"}};
        request("queue", selection, false);
        QVERIFY(done.first()[3].toString().contains("duplicate"));
        runtime.draft = {{"outboxId", key}, {"state", "sent"}, {"issue", ""}};
        request("queue", selection, false);
        QVERIFY(done.first()[2].toMap().value("unconfirmed").toBool());
        runtime.draft["state"] = "user-action";
        runtime.draft["issue"] = "changed-binding";
        request("retryOutbox", {{"outboxId", client.newDraftId()}}, false);
        for (const auto *reason : {"changed-binding", "changed-message", "submission-rejected"}) {
            runtime.draft["issue"] = QString::fromLatin1(reason);
            request("retryOutbox", action, true);
            const auto row = done.first()[2].toMap();
            QVERIFY(!row.value("canRetry").toBool());
            QVERIFY(row.value("canCancel").toBool());
            QVERIFY(row.value("issue").toString().contains("drafts"));
        }
        runtime.draft["state"] = "retryable";
        runtime.draft["issue"] = "submission-temporary";
        request("retryOutbox", action, true);
        QVERIFY(done.first()[2].toMap().value("canRetry").toBool());
        runtime.draft["state"] = "unknown";
        runtime.draft["issue"] = "";
        request("retryOutbox", action, true);
        QVERIFY(!done.first()[2].toMap().value("canRetry").toBool());
        QVERIFY(!done.first()[2].toMap().value("canCancel").toBool());

        auto summary = storedDraft(id, {});
        for (const auto field : {"plainBody", "cc", "bcc", "attachments"})
            summary.remove(field);
        summary.insert(runtime.draft);
        runtime.page = {{"items", QVariantList{summary}}, {"hasMore", false}};
        request("outbox", page, true);
        runtime.page["items"] = QVariantList{summary, summary};
        request("outbox", page, false);
        summary["bcc"] = "private@example.test";
        runtime.page["items"] = QVariantList{summary};
        request("outbox", page, false);
        QVERIFY(done.first()[2].toMap().isEmpty());
        QVERIFY(!done.first()[3].toString().contains("private"));
    }

    void submissionNeedsExplicitConfirmationAndBoundResults_data()
    {
        QTest::addColumn<QString>("adapter");
        QTest::addColumn<QString>("provider");
        QTest::newRow("fastmail") << QStringLiteral("fastmail-jmap-mail") << QStringLiteral("Fastmail");
        QTest::newRow("gmail") << QStringLiteral("gmail-api") << QStringLiteral("Gmail");
        QTest::newRow("graph") << QStringLiteral("microsoft-graph-mail") << QStringLiteral("Microsoft");
        QTest::newRow("smtp") << QStringLiteral("imap-smtp") << QStringLiteral("SMTP");
        QTest::newRow("bridge") << QStringLiteral("proton-mail-bridge") << QStringLiteral("Proton Mail Bridge");
    }

    void submissionNeedsExplicitConfirmationAndBoundResults()
    {
        QFETCH(QString, adapter);
        QFETCH(QString, provider);
        auto account = profile();
        account["adapterKind"] = adapter;
        auto accounts = snapshot();
        accounts["profiles"] = QVariantList{account};
        auto options = preferences();
        options["undoSendSeconds"] = 0;
        accounts["preferences"] = options;
        FakeEmailRuntime runtime(accounts);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto key = client.newDraftId();
        const auto token = client.newDraftId();
        QCOMPARE(client.profiles().first().toMap().value("sendingProvider").toString(), provider);
        const QVariantMap action{{"outboxId", key}};
        const QVariantMap send{{"outboxId", key}, {"confirmation", token}};
        const auto request = [&](const QString &op, const QVariantMap &values, bool success) {
            done.clear();
            client.requestDraft(op, scope, values);
            QTRY_COMPARE(done.size(), 1);
            QCOMPARE(done.first().at(3).toString().isEmpty(), success);
            if (!success) {
                QVERIFY(done.first().at(2).toMap().isEmpty());
                QVERIFY(!done.first().at(3).toString().contains("blind"));
            }
        };
        request("sendOutbox", {{"outboxId", key}, {"confirmation", token}, {"bcc", "blind@example.test"}}, false);
        request("sendOutbox", action, false);
        request("sendOutbox", {{"outboxId", key}, {"confirmation", "invalid"}}, false);
        request("reviewOutbox", send, false);
        request("checkSubmission", send, false);
        QCOMPARE(runtime.draftCalls, 0);

        const QVariantMap review{{"outboxId", key}, {"confirmation", token}, {"identityAddress", "alias@example.test"},
            {"to", ""}, {"cc", ""}, {"bcc", "blind@example.test"}, {"subject", "Subject"}, {"attachmentCount", 2u}};
        for (const auto &[field, value] : QVariantMap{{"outboxId", client.newDraftId()}, {"identityAddress", "*@example.test"},
                 {"confirmation", ""}, {"to", "blind@example.test"}, {"attachmentCount", 400u}, {"secret", "blind"}}.asKeyValueRange()) {
            runtime.draft = review;
            runtime.draft[field] = value;
            request("reviewOutbox", action, false);
        }
        runtime.draft = review;
        request("reviewOutbox", action, true);
        QCOMPARE(done.first()[2].toMap(), review);
        QVERIFY(runtime.submissions.isEmpty());
        runtime.draft = {{"outboxId", key}, {"state", "accepted"}};
        request("sendOutbox", send, true);
        QCOMPARE(runtime.submissions.size(), 1);
        QCOMPARE(runtime.submissions.first(), QStringList({key, token}));
        for (const auto *state : {"unknown", "accepted", "retryable", "user-action", "delivery-failed", "complete"}) {
            runtime.draft["state"] = QString::fromLatin1(state);
            request("checkSubmission", action, true);
            QCOMPARE(done.first()[2].toMap(), runtime.draft);
            QCOMPARE(runtime.checks.last(), key);
        }
        runtime.draft["state"] = "delivered";
        request("checkSubmission", action, false);
        runtime.draft = {{"outboxId", client.newDraftId()}, {"state", "complete"}};
        request("checkSubmission", action, false);
        runtime.draft = {{"outboxId", key}, {"state", "complete"}, {"bcc", "blind@example.test"}};
        request("checkSubmission", action, false);
        QCOMPARE(runtime.submissions.size(), 1);

        auto row = storedDraft(client.newDraftId(), {});
        for (const auto field : {"plainBody", "cc", "bcc", "attachments"})
            row.remove(field);
        row.insert(QVariantMap{{"outboxId", key}, {"state", "queued"}, {"issue", ""}, {"canSend", true}, {"canCheck", false}});
        const auto read = [&](bool success) {
            runtime.page = {{"items", QVariantList{row}}, {"hasMore", false}};
            request("outbox", {{"offset", 50}}, success);
        };
        read(true);
        row["canSend"] = "true";
        read(false);
        row["canSend"] = true;
        row["state"] = "unknown";
        read(false);
        row["canSend"] = false;
        row["activity"] = "invalid";
        read(false);
        for (const auto *activity : {"sending", "checking"}) {
            row["activity"] = QString::fromLatin1(activity);
            read(true);
            const auto item = done.value(0).value(2).toMap().value("items").toList().value(0).toMap();
            QCOMPARE(item["activity"], row["activity"]);
            QVERIFY(!item["canCheck"].toBool());
        }
        row.remove("activity");
        row["canCheck"] = true;
        read(true);
        row["state"] = "accepted";
        row["issue"] = "delivery-failed";
        read(true);
        const auto accepted = done.first()[2].toMap().value("items").toList().first().toMap();
        QVERIFY(accepted.value("canCheck").toBool());
        QVERIFY(accepted.value("deliveryFailed").toBool());
        QVERIFY(!accepted.value("canRetry").toBool());
        QVERIFY(!accepted.value("canCancel").toBool());
        QCOMPARE(runtime.submissions.size(), 1);
        runtime.conflict = true;
        request("sendOutbox", send, false);
        QVERIFY(done.first()[3].toString().contains("expired"));
    }

    void scheduleTimeZonesAndClockChanges()
    {
        EmailClient client(draftBus(), nullptr, testEngine);
        const auto zones = client.sendTimeZones();
        QVERIFY(zones.contains("UTC") && zones.contains("America/New_York") && zones.contains("Asia/Kathmandu"));
        const auto system = QString::fromLatin1(QTimeZone::systemTimeZoneId());
        if (zones.contains(system))
            QCOMPARE(zones.first(), system);
        const auto fields = client.scheduleFields(0, {});
        QCOMPARE(fields.value("timeZone").toString(), zones.first());
        QCOMPARE(fields.value("date").toString().size(), 10);
        QCOMPARE(fields.value("time").toString().size(), 5);
        const int year = QDateTime::currentDateTimeUtc().date().year() + 1;
        const QDate day(year, 1, 15);
        const auto date = day.toString(Qt::ISODate);
        const auto scheduled = client.scheduleTime(date, "08:30", "Asia/Kathmandu");
        const auto utc = QDateTime(day, QTime(2, 45), QTimeZone::UTC).toMSecsSinceEpoch();
        QCOMPARE(scheduled.value("scheduledUtcMs").toLongLong(), utc);
        const auto label = scheduled.value("label").toString();
        QVERIFY(label.contains("Asia/Kathmandu") && label.contains("+05:45"));
        QCOMPARE(client.scheduleFields(utc, "Asia/Kathmandu").value("label"), scheduled.value("label"));
        QCOMPARE(client.scheduleFields(utc, "UTC").value("time").toString(), "02:45");
        QVERIFY(client.scheduleFields(utc, "Not/AZone").isEmpty());
        const auto invalid = [&](const QString &dayText, const QString &time, const QString &zone) {
            const auto result = client.scheduleTime(dayText, time, zone);
            QVERIFY(!result.value("error").toString().isEmpty());
            QVERIFY(!result.contains("scheduledUtcMs"));
        };
        invalid("2001-01-01", "10:00", "UTC");
        invalid("invalid", "12:01", "UTC");
        invalid(date, "24:00", "UTC");
        invalid(date, "01:02:03", "UTC");
        invalid(date, "01:02", "Not/AZone");
        invalid(date, "01:02", "");
        const auto sunday = [](QDate d) { return d.addDays(7 - d.dayOfWeek()).toString(Qt::ISODate); };
        const auto spring = sunday(QDate(year, 3, 8));
        const auto autumn = sunday(QDate(year, 11, 1));
        invalid(spring, "02:30", "America/New_York");
        invalid(autumn, "01:30", "America/New_York");
        QVERIFY(client.scheduleTime(spring, "03:30", "America/New_York").contains("scheduledUtcMs"));
        QVERIFY(client.scheduleTime(autumn, "02:30", "America/New_York").contains("scheduledUtcMs"));
    }

    void scheduleOperationsAreBoundAndExplicit()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        QSignalSpy updates(&client, &EmailClient::outboxChanged);
        client.start();
        QTRY_VERIFY(client.available() && !client.busy());
        emit runtime.OutboxChanged();
        QTRY_COMPARE(updates.size(), 1);
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto key = client.newDraftId();
        const auto token = client.newDraftId();
        const auto approval = client.newDraftId();
        const qint64 due = (QDateTime::currentMSecsSinceEpoch() / 60000 + 60) * 60000;
        const QVariantMap schedule{{"outboxId", key}, {"confirmation", token}, {"scheduleId", QString{}},
                                   {"scheduledUtcMs", double(due)}, {"timeZone", "UTC"}};
        const QVariantMap cancel{{"outboxId", key}, {"scheduleId", approval}};
        const auto request = [&](const QString &operation, const QVariantMap &values, bool success) {
            done.clear();
            client.requestDraft(operation, scope, values);
            QTRY_COMPARE(done.size(), 1);
            QCOMPARE(done.first()[3].toString().isEmpty(), success);
            QVERIFY(!done.first()[3].toString().contains("private"));
            QCOMPARE(client.sendCountdown(), 0);
        };
        const QVariantMap bad{{"scheduledUtcMs", double(due) + 0.25}, {"scheduleId", "abc"},
                              {"confirmation", ""}, {"bcc", "private"}, {"timeZone", "Not/AZone"}};
        for (const auto &[field, value] : bad.asKeyValueRange()) {
            auto changed = schedule;
            changed[field] = value;
            request("scheduleOutbox", changed, false);
        }
        for (const auto &stamp : QVariantList{due + 1, 60000LL, QString::number(due), 253402300800000LL}) {
            auto changed = schedule;
            changed["scheduledUtcMs"] = stamp;
            request("scheduleOutbox", changed, false);
        }
        request("cancelSchedule", {{"outboxId", key}}, false);
        request("cancelSchedule", schedule, false);
        QVERIFY(runtime.scheduleCalls.isEmpty());
        request("scheduleOutbox", schedule, true);
        QCOMPARE(done.first()[2].toMap().value("outboxId"), key);
        QCOMPARE(runtime.scheduleCalls.first(), QVariantList({profileId, bindingReceipt, 4ULL, key, token, QString{}, due, "UTC"}));
        auto again = schedule;
        again["scheduleId"] = approval;
        again["scheduledUtcMs"] = due + 60000;
        request("scheduleOutbox", again, true);
        QCOMPARE(runtime.scheduleCalls.last().at(5), approval);
        QCOMPARE(runtime.scheduleCalls.last().at(6).toLongLong(), due + 60000);
        request("cancelSchedule", cancel, true);
        QCOMPARE(runtime.scheduleCalls.last(), QVariantList({profileId, bindingReceipt, 4ULL, key, approval}));
        QCOMPARE(done.first()[2].toMap().value("revision").toString(), "9007199254740993");
        runtime.badAck = true;
        request("cancelSchedule", cancel, false);
        request("scheduleOutbox", schedule, false);
        QVERIFY(done.first()[2].toMap().value("unconfirmed").toBool());
        runtime.scheduleError = "BackgroundUnavailable";
        request("scheduleOutbox", schedule, false);
        QVERIFY(done.first()[3].toString().contains("background"));
        runtime.scheduleError = "InvalidRequest";
        request("scheduleOutbox", schedule, false);
        QVERIFY(done.first()[3].toString().contains("expired"));
        QVERIFY(runtime.submissions.isEmpty());
    }

    void scheduledOutboxRejectsPartialAndStaleMetadata()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto key = client.newDraftId();
        const auto token = client.newDraftId();
        const auto approval = client.newDraftId();
        const qint64 due = (QDateTime::currentMSecsSinceEpoch() / 60000 + 60) * 60000;
        const QVariantMap schedule{{"scheduleId", approval}, {"scheduledUtcMs", due},
                                   {"timeZone", "UTC"}, {"scheduleHeld", false}};
        const QVariantMap review{{"outboxId", key}, {"confirmation", token}, {"identityAddress", "alias@example.test"},
                                 {"to", ""}, {"cc", ""}, {"bcc", "blind@example.test"}, {"subject", "Subject"}, {"attachmentCount", 2u}};
        auto row = storedDraft(client.newDraftId(), {});
        for (const auto field : {"plainBody", "cc", "bcc", "attachments"})
            row.remove(field);
        row.insert(QVariantMap{{"outboxId", key}, {"state", "queued"}, {"issue", ""}, {"canSend", true}, {"canCheck", false}});
        const auto request = [&](const QString &operation, const QVariantMap &values, bool success) {
            done.clear();
            client.requestDraft(operation, scope, values);
            QTRY_COMPARE(done.size(), 1);
            QCOMPARE(done.first()[3].toString().isEmpty(), success);
        };
        const auto read = [&](const QVariantMap &meta, bool success) {
            auto item = row;
            item.insert(meta);
            runtime.page = {{"items", QVariantList{item}}, {"hasMore", false}};
            request("outbox", {{"offset", 50}}, success);
            if (success) {
                const auto entry = done.first()[2].toMap().value("items").toList().first().toMap();
                QCOMPARE(entry.value("scheduleId"), approval);
                QCOMPARE(entry.value("scheduledUtcMs").toLongLong(), due);
                QVERIFY(!entry.contains("bcc") && !entry.value("canRetry").toBool() && entry.value("canCancel").toBool());
            }
            runtime.draft = review;
            runtime.draft.insert(meta);
            request("reviewOutbox", {{"outboxId", key}}, success);
        };
        auto running = row;
        running.insert(schedule);
        running["activity"] = "sending";
        running["canSend"] = false;
        runtime.page = {{"items", QVariantList{running}}, {"hasMore", false}};
        request("outbox", {{"offset", 50}}, true);
        const auto item = done.value(0).value(2).toMap().value("items").toList().value(0).toMap();
        QCOMPARE(item["activity"], QStringLiteral("sending"));
        QVERIFY(!item["canCancel"].toBool() && !item["canSend"].toBool());
        read(schedule, true);
        for (const auto &field : schedule.keys()) {
            auto bad = schedule;
            bad.remove(field);
            read(bad, false);
        }
        auto bad = schedule;
        bad["scheduledUtcMs"] = double(due);
        read(bad, false);
        bad = schedule;
        bad["timeZone"] = "unknown/zone";
        read(bad, false);
        row["state"] = "user-action";
        row["issue"] = "changed-binding";
        row["canSend"] = false;
        auto held = schedule;
        held["scheduleHeld"] = true;
        read(held, true);

        runtime.delaySave = true;
        done.clear();
        const QVariantMap change{{"outboxId", key}, {"confirmation", token}, {"scheduleId", approval},
                                 {"scheduledUtcMs", due}, {"timeZone", "UTC"}};
        client.requestDraft("scheduleOutbox", scope, change);
        client.requestDraft("scheduleOutbox", scope, change);
        QTRY_COMPARE(runtime.scheduleCalls.size(), 1);
        QVERIFY(done.isEmpty());
        emit runtime.AuthorityChanged(false);
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(done.first()[2].toMap().value("unconfirmed").toBool());
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(true))));
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.available() && !client.busy());
        QCOMPARE(done.size(), 1);
        QVERIFY(runtime.submissions.isEmpty());
    }

    void undoSendDefersExactlyOneSubmission()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available() && !client.busy());
        QCOMPARE(client.undoSendSeconds(), 10);
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto key = client.newDraftId();
        const auto token = client.newDraftId();
        const QVariantMap send{{"outboxId", key}, {"confirmation", token}};
        client.save(client.density(), client.readingPane(), {}, 5, client.attachmentReminders());
        QTRY_VERIFY(!client.busy() && client.undoSendSeconds() == 5);
        QCOMPARE(runtime.lastPreferences.value("undoSendSeconds").toInt(), 5);
        runtime.draft = {{"outboxId", key}, {"state", "accepted"}};

        QElapsedTimer elapsed;
        elapsed.start();
        client.requestDraft("sendOutbox", scope, send);
        QCOMPARE(client.sendCountdown(), 5);
        QVERIFY(client.busy());
        client.requestDraft("sendOutbox", scope, send);
        QTRY_COMPARE_WITH_TIMEOUT(client.sendCountdown(), 4, 2000);
        QVERIFY(runtime.submissions.isEmpty() && done.isEmpty());
        QVERIFY(client.stopPendingSend());
        QVERIFY(!client.stopPendingSend());
        QCOMPARE(client.sendCountdown(), 0);
        QVERIFY(!client.busy());

        // The old deadline must not dispatch either intent.
        elapsed.restart();
        client.requestDraft("sendOutbox", scope, send);
        QTRY_COMPARE_WITH_TIMEOUT(client.sendCountdown(), 1, 5000);
        QVERIFY(runtime.submissions.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 2500);
        QVERIFY(elapsed.elapsed() >= 5000);
        QCOMPARE(client.sendCountdown(), 0);
        QVERIFY(!client.stopPendingSend());
        QCOMPARE(runtime.submissions.size(), 1);
        QCOMPARE(runtime.submissions.first(), QStringList({key, token}));
        QCOMPARE(done.first()[2].toMap(), runtime.draft);
    }

    void undoSendLosesIntentOnInterruption()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const QVariantMap send{{"outboxId", client.newDraftId()}, {"confirmation", client.newDraftId()}};
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.requestDraft("sendOutbox", scope, send);
        QCOMPARE(client.sendCountdown(), 10);
        emit runtime.AuthorityChanged(false);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(client.sendCountdown(), 0);
        QVERIFY(!done.first()[3].toString().isEmpty());
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.available() && !client.busy());
        client.requestDraft("sendOutbox", scope, send);
        QCOMPARE(client.sendCountdown(), 10);
        runtime.stop();
        QTRY_VERIFY(!client.available());
        QCOMPARE(client.sendCountdown(), 0);
        QCOMPARE(done.size(), 2);
        QVERIFY(runtime.start());
        QTRY_VERIFY(client.available() && !client.busy());
        QCOMPARE(client.sendCountdown(), 0);
        QVERIFY(!client.stopPendingSend());
        QVERIFY(runtime.submissions.isEmpty());
    }

    void sendingLeavesDraftsAndOutboxAvailable()
    {
        auto state = snapshot();
        auto options = preferences();
        options["undoSendSeconds"] = 0;
        state["preferences"] = options;
        FakeEmailRuntime runtime(state);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available() && !client.busy());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto key = client.newDraftId();
        const QVariantMap send{{"outboxId", key}, {"confirmation", client.newDraftId()}};
        runtime.delaySave = true;
        client.requestDraft("sendOutbox", scope, send);
        QTRY_COMPARE(runtime.submissions.size(), 1);
        const auto delivery = runtime.delayed;
        runtime.delaySave = false;
        QVERIFY(!client.busy());
        QVERIFY(client.busyForLifecycle());
        client.requestDraft("sendOutbox", scope, send);
        const auto draft = client.newDraftId();
        client.requestDraft("save", scope, draftValues(draft));
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(done.first()[3].toString().isEmpty());
        QCOMPARE(runtime.draft["draftId"], draft);
        runtime.page = {{"items", QVariantList{}}, {"hasMore", false}};
        client.requestDraft("outbox", scope, {{"offset", 50}});
        QTRY_COMPARE(done.size(), 2);
        QVERIFY(done.last()[3].toString().isEmpty());
        const QVariantMap reply{{"outboxId", key}, {"state", "complete"}};
        QVERIFY(QDBusConnection::sessionBus().send(delivery.createReply(QVariant(reply))));
        QTRY_COMPARE(done.size(), 3);
        QVERIFY(!client.busyForLifecycle());
        QCOMPARE(done.last()[2].toMap(), reply);
        QCOMPARE(runtime.submissions.size(), 1);
    }

    void waitingReadAllowsOtherAccountChanges_data()
    {
        QTest::addColumn<bool>("overlap");
        QTest::addColumn<bool>("search");
        QTest::newRow("move-and-undo") << false << false;
        QTest::newRow("send-finishes-during-move") << true << false;
        QTest::newRow("search-move-and-undo") << false << true;
        QTest::newRow("search-send-finishes-during-move") << true << true;
    }

    void waitingReadAllowsOtherAccountChanges()
    {
        QFETCH(bool, overlap);
        auto state = imapSnapshot(2);
        auto options = preferences();
        options["undoSendSeconds"] = 0;
        state["preferences"] = options;
        const auto second = state.value("profiles").toList().last().toMap();
        const auto other = second.value("profileId").toString();
        FakeEmailRuntime runtime(state);
        const auto ids = runtime.populateCombinedPage(second);
        const QStringList target{ids.last()};
        const QStringList mixed{ids.last(), ids.first()};
        runtime.filingFolders = {{profileId, filingChoices()}, {other, filingChoices()}};
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy flags(&client, &EmailClient::messageFlagsFinished);
        QSignalSpy moves(&client, &EmailClient::organizationFinished);
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == ids.size());

        QFETCH(bool, search);
        if (search) {
            for (const auto &value : std::as_const(runtime.combinedMessages)) {
                auto hit = value.toMap();
                hit.insert("searchSnippet", "Received");
                hit.insert("hasAttachments", false);
                runtime.searchRows.append(hit);
            }
            client.searchMessages({{"text", "Received"}});
            QTRY_VERIFY(!client.busy() && client.messages().size() == ids.size());
            QVERIFY(client.searchActive());
        }

        // Undo must refuse the whole previous operation, including the
        // otherwise available second account, while the first one sends.
        client.organizeMessages(mixed, "trash", {});
        QTRY_COMPARE(moves.size(), 1);
        QVERIFY(client.canUndoOrganization());
        QCOMPARE(runtime.moves.size(), 2);
        runtime.moves.clear();
        moves.clear();

        QString scope;
        for (const auto &value : client.profiles())
            if (value.toMap().value("profileId") == profileId)
                scope = value.toMap().value("draftScope").toString();
        QVERIFY(!scope.isEmpty());
        const auto key = client.newDraftId();
        runtime.delaySave = true;
        client.requestDraft("sendOutbox", scope, {{"outboxId", key}, {"confirmation", client.newDraftId()}});
        QTRY_COMPARE(runtime.submissions.size(), 1);
        const auto delivery = runtime.delayed;
        runtime.delayReading = true;
        client.selectMessage(ids.first());
        QTRY_COMPARE(runtime.bodyRequests.size(), 1);
        const auto read = runtime.delayed;
        const auto waiting = [&] {
            return client.reading().value("waitingForSend").toBool()
                && client.reading().value("messageId") == ids.first() && runtime.bodyRequests.size() == 1;
        };
        QVERIFY(waiting());
        client.undoOrganization();
        client.organizeMessages(mixed, "trash", {});
        client.setMessageFlag(mixed, "star");
        const auto busy = QStringLiteral("This account is busy sending or checking mail.");
        QCOMPARE(moves.size(), 2);
        QCOMPARE(moves.first().at(2).toString(), busy);
        QCOMPARE(moves.last().at(2).toString(), busy);
        QCOMPARE(flags.size(), 1);
        QCOMPARE(flags.first().at(2).toString(), busy);
        QVERIFY(runtime.flagRequests.isEmpty() && runtime.moves.isEmpty());
        moves.clear();

        for (const auto &action : {QStringLiteral("star"), QStringLiteral("read")}) {
            flags.clear();
            const auto count = runtime.flagRequests.size();
            client.setMessageFlag(target, action);
            QTRY_VERIFY(flags.size() == 1 && !client.busy());
            QVERIFY(flags.first().at(2).toString().isEmpty());
            QCOMPARE(runtime.flagRequests.size(), count + 1);
            QCOMPARE(runtime.flagRequests.last().first().toString(), other);
            QVERIFY(waiting());
        }

        runtime.delayMove = overlap;
        client.organizeMessages(target, "trash", {});
        QTRY_COMPARE(runtime.moves.size(), 1);
        if (!overlap) {
            QTRY_COMPARE(moves.size(), 1);
            QVERIFY(client.canUndoOrganization() && waiting());
            client.undoOrganization();
            QTRY_COMPARE(moves.size(), 2);
            QVERIFY(moves.last().at(2).toString().isEmpty());
            QCOMPARE(runtime.moves.size(), 2);
            QCOMPARE(runtime.moves.last().at(5).toString(), "undo");
        }
        QVERIFY(waiting());
        const QVariantMap sent{{"outboxId", key}, {"state", "complete"}};
        QVERIFY(QDBusConnection::sessionBus().send(delivery.createReply(QVariant(sent))));
        QTRY_VERIFY(!client.submitting());
        QVERIFY(!client.reading().value("waitingForSend").toBool());
        if (overlap) {
            QVERIFY(client.organizing());
            const QVariantMap moved{{"state", "complete"}, {"confirmed", target}, {"undoToken", identityId}};
            QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(moved))));
            QTRY_COMPARE(moves.size(), 1);
            QVERIFY(moves.first().at(2).toString().isEmpty());
        }
        // Once the read is actually running, even unrelated changes wait.
        flags.clear();
        client.setMessageFlag(target, "unread");
        QCOMPARE(flags.size(), 1);
        QVERIFY(!flags.first().at(2).toString().isEmpty());
        QCOMPARE(runtime.flagRequests.size(), 2);
        const QVariantMap body{{"version", 1u}, {"profileId", profileId}, {"folderId", inboxId},
                               {"messageId", ids.first()}, {"state", "loaded"}, {"plainText", "test"}};
        QVERIFY(QDBusConnection::sessionBus().send(read.createReply(QVariant(body))));
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
        QCOMPARE(client.reading().value("messageId").toString(), ids.first());
        QCOMPARE(runtime.bodyRequests.size(), 1);
    }

    void busySenderYieldsToOtherProfilesAndQueuesReads()
    {
        auto state = imapSnapshot(2);
        auto options = preferences();
        options["undoSendSeconds"] = 0;
        state["preferences"] = options;
        FakeEmailRuntime runtime(state);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(!client.busy() && client.messages().size() == 1);
        QString scope;
        for (const auto &value : client.profiles())
            if (value.toMap().value("profileId") == profileId)
                scope = value.toMap().value("draftScope").toString();
        QVERIFY(!scope.isEmpty());
        const auto key = client.newDraftId();
        runtime.delaySave = true;
        client.requestDraft("sendOutbox", scope, {{"outboxId", key}, {"confirmation", client.newDraftId()}});
        QTRY_COMPARE(runtime.submissions.size(), 1);
        const auto delivery = runtime.delayed;
        QVERIFY(client.submitting());
        QSignalSpy flags(&client, &EmailClient::messageFlagsFinished);
        client.setMessageFlag({messageId}, "star");
        QCOMPARE(flags.size(), 1);
        QVERIFY(flags.first().last().toString().contains("busy"));
        QVERIFY(runtime.flagRequests.isEmpty());
        client.synchronize("unified-inbox");
        QTRY_COMPARE(runtime.syncRequests.size(), 1);
        QVERIFY(!runtime.syncRequests.contains(profileId));
        runtime.delayReading = true;
        client.selectMessage(messageId);
        QTRY_COMPARE(runtime.bodyRequests.size(), 1);
        QVERIFY(client.reading().value("waitingForSend").toBool());
        const QVariantMap sent{{"outboxId", key}, {"state", "complete"}};
        QVERIFY(QDBusConnection::sessionBus().send(delivery.createReply(QVariant(sent))));
        QTRY_VERIFY(!client.submitting());
        QVERIFY(!client.reading().value("waitingForSend").toBool());
        const QVariantMap body{{"version", 1u}, {"profileId", profileId}, {"folderId", inboxId},
                               {"messageId", messageId}, {"state", "loaded"}, {"plainText", "test"}};
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(body))));
        QTRY_COMPARE(client.reading().value("state").toString(), "loaded");
    }

    void unconfirmedSubmission_data()
    {
        QTest::addColumn<QString>("answer");
        for (const auto *name : {"error", "malformed", "other-entry", "expired", "retryable"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }

    void unconfirmedSubmission()
    {
        QFETCH(QString, answer);
        auto state = snapshot();
        auto options = preferences();
        options["undoSendSeconds"] = 0;
        state["preferences"] = options;
        FakeEmailRuntime runtime(state);
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available() && !client.busy());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto key = client.newDraftId();
        runtime.delaySave = true;
        client.requestDraft("sendOutbox", scope, {{"outboxId", key}, {"confirmation", client.newDraftId()}});
        QTRY_COMPARE(runtime.submissions.size(), 1);

        const QVariantMap result{{"outboxId", answer == "other-entry" ? client.newDraftId() : key},
                                 {"state", answer == "malformed" ? "invalid" : "retryable"}};
        const auto reply = answer == "error" ? runtime.delayed.createErrorReply(QDBusError::NoReply, "No reply")
            : answer == "expired" ? runtime.delayed.createErrorReply("org.hyprshelld.Email1.Error.InvalidRequest", "Expired")
            : runtime.delayed.createReply(QVariant(result));
        QVERIFY(QDBusConnection::sessionBus().send(reply));
        QTRY_COMPARE(done.size(), 1);
        const auto fields = done.first()[2].toMap();
        const auto warning = done.first()[3].toString();
        if (answer == "retryable") {
            QCOMPARE(fields, result);
            QVERIFY(warning.isEmpty());
        } else {
            QVERIFY(fields.isEmpty());
            if (answer == "expired")
                QVERIFY(warning.contains("confirmation expired or changed"));
            else
                QVERIFY(warning.contains("Outbox and Sent"));
            QVERIFY(!warning.contains("not sent", Qt::CaseInsensitive));
        }
        QCOMPARE(runtime.submissions.size(), 1);
    }

    void sendingRejectsUnknownScopesAndLateResults()
    {
        FakeEmailRuntime runtime(imapSnapshot());
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto key = client.newDraftId();
        const QVariantMap send{{"outboxId", key}, {"confirmation", client.newDraftId()}};
        client.requestDraft("sendOutbox", client.newDraftId(), send);
        QCOMPARE(done.size(), 1);
        QVERIFY(!done.first()[3].toString().isEmpty());
        QVERIFY(runtime.submissions.isEmpty());

        auto updated = snapshot(8);
        auto options = preferences();
        options["undoSendSeconds"] = 0;
        updated["preferences"] = options;
        runtime.replaceSnapshot(updated);
        QTRY_COMPARE(client.profiles().first().toMap().value("sendingProvider").toString(), QStringLiteral("Fastmail"));
        runtime.delaySave = true;
        client.requestDraft("sendOutbox", scope, send);
        QTRY_COMPARE(runtime.submissions.size(), 1);
        emit runtime.AuthorityChanged(false);
        QTRY_COMPARE(done.size(), 2);
        QVERIFY(done.last()[3].toString().contains("Outbox"));
        QVERIFY(!client.available());
        QVERIFY(client.profiles().first().toMap().value("sendingProvider").toString().isEmpty());
        const QVariantMap reply{{"outboxId", key}, {"state", "complete"}};
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant(reply))));
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.available() && !client.busy());
        QCOMPARE(done.size(), 2);
        QCOMPARE(runtime.submissions.size(), 1);
    }

    void draftQueriesKeepExactRevisionsForBulkDiscard()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        const qulonglong revision = 9007199254740993ULL;
        auto summary = storedDraft(id, {});
        for (const auto key : {"plainBody", "cc", "bcc", "attachments"})
            summary.remove(key);
        summary["revision"] = QVariant::fromValue(revision);
        summary["createdUtcMs"] = QVariant::fromValue<qlonglong>(1710000000000);
        runtime.page = {{"items", QVariantList{summary}}, {"hasMore", false}};
        QVariantMap query{{"offset", 50}, {"search", "Q1 %"}, {"created", true},
                          {"recovered", false}, {"attachments", false}};
        client.requestDraft("list", scope, query);
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last()[3].toString(), "");
        auto criteria = query;
        criteria.remove("offset");
        QCOMPARE(runtime.lastQuery, criteria);
        summary["revision"] = QString::number(revision);
        QCOMPARE(done.last()[2].toMap().value("drafts").toList(), QVariantList{summary});
        const QVariantMap selection{{id, summary["revision"]}, {client.newDraftId(), "1"}};
        client.requestDraft("discardMany", scope, {{"revisions", selection}});
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(runtime.discarded.size(), 2);
        QCOMPARE(runtime.discarded.value(id).metaType().id(), QMetaType::ULongLong);
        QCOMPARE(runtime.discarded.value(id).toULongLong(), revision);

        summary["revision"] = QVariant::fromValue(revision);
        summary["createdUtcMs"] = "invalid";
        runtime.page["items"] = QVariantList{summary};
        client.requestDraft("list", scope, query);
        QTRY_COMPARE(done.size(), 3);
        QVERIFY(!done.last()[3].toString().isEmpty());
        for (const auto &bad : QVariantList{1, "0", "01", "9223372036854775808", "x"}) {
            client.requestDraft("discardMany", scope, {{"revisions", QVariantMap{{id, bad}}}});
            QVERIFY(!done.last()[3].toString().isEmpty());
        }
        query["search"] = QString(257, 'a');
        client.requestDraft("list", scope, query);
        query["search"] = "";
        query["created"] = 1;
        client.requestDraft("list", scope, query);
        QCOMPARE(done.size(), 10);
        QCOMPARE(runtime.draftCalls, 3);
    }

    void importRetriesUseOneIdAndNeverTrustSenderOrBcc()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        auto *preview = static_cast<HyprShelld::EmailMessagePreview *>(client.messagePreview());
        client.requestDraft("import", scope, {});
        QCOMPARE(runtime.draftCalls, 0);
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        QFile file(folder.filePath("letter.eml"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("From: alex@example.test\nBcc: hidden@example.test\nSubject: Test\n\nMessage https://example.test/page") > 0);
        file.close();
        preview->openMessage(QUrl::fromLocalFile(file.fileName()));
        QTRY_VERIFY(!preview->loading());
        done.clear();
        runtime.badAck = true;
        client.requestDraft("import", scope, {});
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(done.last()[3].toString().contains("Local drafts"));
        const auto id = runtime.draft.value("draftId").toString();
        QVERIFY(!QUuid(id).isNull());
        QVERIFY(!runtime.draft.contains("from"));
        QVERIFY(runtime.draft.value("bcc").toString().isEmpty());
        runtime.badAck = false;
        client.requestDraft("import", scope, {});
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(done.last()[2].toMap().value("draftId").toString(), id);
        QCOMPARE(runtime.draft.value("draftId").toString(), id);
        QCOMPARE(runtime.draft.value("revision").toULongLong(), 1);
        preview->openMessage(QUrl::fromLocalFile(file.fileName()));
        QTRY_VERIFY(!preview->loading());
        QVERIFY(preview->draftId() != id);
        QCOMPARE(preview->fields().value("links").toList().size(), 1);
        QVERIFY(!runtime.draft.contains("links"));
        QVERIFY(!preview->openMessageLink(id, 0, "https://example.test/page"));
    }

    void duplicateKeepsOriginalFilesUntilCreationIsConfirmed()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto source = client.newDraftId();
        const auto fileId = client.newDraftId();
        const auto bytes = QByteArray::fromHex("0041ff");
        const QVariantMap file{{"id", fileId}, {"name", "Postcard.bin"}, {"data", bytes}};
        runtime.draft = storedDraft(source, {file});
        client.requestDraft("get", scope, {{"draftId", source}});
        QTRY_COMPARE(done.size(), 1);
        auto values = done.last()[2].toMap();
        values["includeAttachments"] = true;
        values["interrupted"] = false;
        values["bcc"] = "private@example.test";
        auto *store = static_cast<EmailAttachments *>(client.attachmentStore());
        runtime.badAck = true;
        client.requestDraft("duplicate", scope, values);
        QTRY_COMPARE(done.size(), 2);
        QVERIFY(!done.last()[3].toString().isEmpty());
        QCOMPARE(store->items().first().toMap().value("id").toString(), fileId);
        QVERIFY(store->forSave(scope, source).has_value());
        runtime.badAck = false;
        client.requestDraft("duplicate", scope, values);
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(done.last()[3].toString(), "");
        const auto result = done.last()[2].toMap();
        const auto copy = result.value("draftId").toString();
        QVERIFY(!QUuid(copy).isNull() && copy != source);
        QCOMPARE(result.value("revision").toString(), "1");
        QCOMPARE(runtime.draft.value("draftId").toString(), copy);
        QCOMPARE(runtime.draft.value("bcc"), values.value("bcc"));
        QCOMPARE(runtime.submittedFiles.size(), 1);
        const auto saved = runtime.submittedFiles.first().toMap();
        QCOMPARE(saved.value("data").toByteArray(), bytes);
        QVERIFY(saved.value("id").toString() != fileId);
        QVERIFY(!store->items().first().toMap().contains("data"));
        const QVariantMap reference{{"id", saved.value("id")}};
        QVERIFY(store->forSave(scope, copy).has_value());
        QCOMPARE(*store->forSave(scope, copy), QVariantList{reference});
        client.requestDraft("duplicate", scope, values);
        QCOMPARE(done.size(), 4);
        QVERIFY(!done.last()[3].toString().isEmpty());
        QCOMPARE(runtime.draftCalls, 3);
    }

    void attachmentBytesStayPrivateAndOnlyNewFilesTravelOnSave()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        const auto fileId = client.newDraftId();
        const auto bytes = QByteArray::fromHex("4100ff4200");
        const QVariantMap file{{"id", fileId}, {"name", "Tide chart.bin"}, {"data", bytes}};
        runtime.draft = storedDraft(id, {file});
        auto summary = runtime.draft;
        for (const auto &field : {"plainBody", "cc", "bcc", "attachments"})
            summary.remove(field);
        runtime.page = {{"items", QVariantList{summary}}, {"hasMore", false}};
        client.requestDraft("list", scope, {{"offset", 50}});
        QTRY_COMPARE(done.size(), 1);
        summary.remove("revision");
        QCOMPARE(done.last()[2].toMap().value("drafts").toList(), QVariantList{summary});

        client.requestDraft("get", scope, {{"draftId", id}});
        QTRY_COMPARE(done.size(), 2);
        QCOMPARE(done.last()[3].toString(), "");
        auto values = draftValues(id);
        values["revision"] = "1";
        QCOMPARE(done.last()[2].toMap(), values);
        auto *store = static_cast<EmailAttachments *>(client.attachmentStore());
        const QVariantMap metadata{{"id", fileId}, {"name", "Tide chart.bin"}, {"size", bytes.size()}};
        QCOMPARE(store->items(), QVariantList{metadata});
        values["includeAttachments"] = true;
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(done.size(), 3);
        QVERIFY(!runtime.draft.contains("includeAttachments"));
        const QVariantMap reference{{"id", fileId}};
        QCOMPARE(runtime.submittedFiles, QVariantList{reference});

        // Saving a conflict as a copy needs the full bytes once, even after
        // a failed reply. Only the confirmed revision can reuse references.
        const auto copy = client.newDraftId();
        store->copyTo(copy);
        values["draftId"] = copy;
        values["revision"] = "0";
        runtime.badAck = true;
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(done.size(), 4);
        QVERIFY(!done.last()[3].toString().isEmpty());
        QCOMPARE(runtime.submittedFiles.size(), 1);
        QCOMPARE(runtime.submittedFiles.first().toMap().value("data").toByteArray(), bytes);
        runtime.badAck = false;
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(done.size(), 5);
        QCOMPARE(runtime.submittedFiles.size(), 1);
        QCOMPARE(runtime.submittedFiles.first().toMap().value("data").toByteArray(), bytes);
        values["revision"] = "1";
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(done.size(), 6);
        const auto copyId = store->items().first().toMap().value("id").toString();
        const QVariantMap copyReference{{"id", copyId}};
        QCOMPARE(runtime.submittedFiles, QVariantList{copyReference});
        store->remove(copyId);
        values["revision"] = "2";
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(done.size(), 7);
        QVERIFY(runtime.draft.contains("attachments"));
        QVERIFY(runtime.submittedFiles.isEmpty());
        QCOMPARE(done.last()[3].toString(), "");
    }

    void attachmentSubmissionRequiresCurrentEditorAndTrustedEngine()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        int verifications = 0;
        EmailClient client(draftBus(), nullptr, [&](const auto &, const QString &) {
            ++verifications;
            return false;
        });
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        auto values = draftValues(id);
        values["includeAttachments"] = true;
        auto *store = static_cast<EmailAttachments *>(client.attachmentStore());
        store->begin(scope, client.newDraftId());
        client.requestDraft("save", scope, values);
        store->begin("retired", id);
        client.requestDraft("save", scope, values);
        store->begin(scope, id);
        values["includeAttachments"] = "true";
        client.requestDraft("save", scope, values);
        values.remove("includeAttachments");
        values["attachments"] = QVariantList{};
        client.requestDraft("save", scope, values);
        // The initial local mailbox read already verified the service once.
        QCOMPARE(verifications, 1);
        values.remove("attachments");
        values["includeAttachments"] = true;
        client.requestDraft("save", scope, values);
        QCOMPARE(verifications, 2);
        QCOMPARE(done.size(), 5);
        for (const auto &reply : done)
            QVERIFY(!reply[3].toString().isEmpty());
        QCOMPARE(runtime.draftCalls, 0);
    }

    void malformedAttachmentRepliesAreRejected()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        const QVariantMap file{{"id", client.newDraftId()}, {"name", "Empty.txt"}, {"data", QByteArray{}}};
        const auto check = [&](const QVariantMap &draft) {
            runtime.draft = draft;
            done.clear();
            client.requestDraft("get", scope, {{"draftId", id}});
            QTRY_COMPARE(done.size(), 1);
            QVERIFY(!done.last()[3].toString().isEmpty());
            QVERIFY(done.last()[2].toMap().isEmpty());
        };
        auto bad = storedDraft(id, {file});
        bad.remove("attachmentCount");
        check(bad);
        bad = storedDraft(id, {file});
        bad.remove("attachments");
        check(bad);
        bad = storedDraft(id, {file});
        bad["attachmentCount"] = 1;
        check(bad);
        bad["attachmentCount"] = 0u;
        check(bad);
        bad["attachments"] = QStringList{};
        check(bad);
        check(storedDraft(id, {file, file}));
        for (const auto &entry : QList<QVariantMap>{
                 {{"name", "folder/name"}}, {{"id", "not-a-uuid"}}, {{"data", "text"}}, {{"extra", true}}}) {
            auto altered = file;
            altered.insert(entry);
            check(storedDraft(id, {altered}));
        }
        runtime.draft = storedDraft(id, {file});
        done.clear();
        client.requestDraft("get", scope, {{"draftId", id}});
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.last()[3].toString(), "");
        QCOMPARE(static_cast<EmailAttachments *>(client.attachmentStore())->items().size(), 1);
    }

    void invalidDraftRequestsStayLocal()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        const QVariantMap badFields{
            {"draftId", "invalid"}, {"to", "line\nbreak"}, {"cc", QString(4097, u'a')},
            {"bcc", "bad\u2028line"}, {"subject", QString(999, u'a')},
            {"plainBody", QString(1024 * 1024 + 1, u'a')}, {"interrupted", 1},
            {"revision", "0001"}, {"extra", true}};
        for (auto it = badFields.cbegin(); it != badFields.cend(); ++it) {
            auto values = draftValues(id);
            values[it.key()] = it.value();
            client.requestDraft("save", scope, values);
        }
        client.requestDraft("list", scope, {{"offset", -1}});
        client.requestDraft("list", scope, {{"offset", 1.5}});
        client.requestDraft("discard", scope, {{"draftId", id}, {"revision", "0"}});
        client.requestDraft("save", profileId, draftValues(id));
        QCOMPARE(done.size(), badFields.size() + 4);
        for (const auto &reply : done)
            QVERIFY(!reply[3].toString().isEmpty());
        QCOMPARE(runtime.draftCalls, 0);
        QVERIFY(!client.busy());
    }

    void badDraftRepliesCannotConfirmOrExposeWork()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        runtime.badAck = true;
        client.requestDraft("save", scope, draftValues(id));
        QTRY_COMPARE(done.size(), 1);
        client.requestDraft("discard", scope, {{"draftId", id}, {"revision", "1"}});
        QTRY_COMPARE(done.size(), 2);
        client.requestDraft("get", scope, {{"draftId", client.newDraftId()}});
        QTRY_COMPARE(done.size(), 3);
        runtime.page = {{"items", QVariantList{runtime.draft}}, {"hasMore", false}};
        client.requestDraft("list", scope, {{"offset", 50}});
        QTRY_COMPARE(done.size(), 4);
        for (const auto &reply : done) {
            QVERIFY(!reply[3].toString().isEmpty());
            QVERIFY(reply[2].toMap().isEmpty());
        }
        runtime.conflict = true;
        client.requestDraft("save", scope, draftValues(id));
        QTRY_COMPARE(done.size(), 5);
        QVERIFY(done.last()[2].toMap().value("conflict").toBool());
        QVERIFY(!done.last()[3].toString().contains("private engine detail"));
    }

    void engineReplacementRequiresFreshVerification()
    {
        FakeEmailRuntime runtime;
        runtime.delaySave = true;
        QVERIFY(runtime.start());
        int verifications = 0;
        EmailClient client(draftBus(), nullptr, [&](const auto &bus, const QString &owner) {
            return ++verifications == 1 && testEngine(bus, owner);
        });
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto values = draftValues(client.newDraftId());
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(runtime.draftCalls, 1);
        QVERIFY(client.busy());
        runtime.stop();
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(!done.first()[3].toString().isEmpty());
        QVERIFY(!client.busy());
        QVERIFY(runtime.start());
        QTRY_VERIFY(client.available());
        QCOMPARE(client.profiles().first().toMap().value("draftScope").toString(), scope);
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant::fromValue<qulonglong>(1))));
        client.requestDraft("save", scope, values);
        // Initial mailbox access, then a fresh check for the replacement
        // service on both its rejected mailbox read and draft save.
        QCOMPARE(verifications, 3);
        QVERIFY(!done.last()[3].toString().isEmpty());
        client.refresh();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(done.size(), 2);
        QCOMPARE(runtime.draftCalls, 1);
    }

    void changedBindingCancelsPendingDraftAndRejectsOldScope()
    {
        FakeEmailRuntime runtime;
        runtime.delaySave = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto id = client.newDraftId();
        auto values = draftValues(id);
        values["includeAttachments"] = true;
        auto *store = static_cast<EmailAttachments *>(client.attachmentStore());
        const QVariantMap file{{"id", client.newDraftId()}, {"name", "notes.txt"}, {"data", QByteArray("notes")}};
        QVERIFY(store->restore(scope, client.newDraftId(), {file}));
        store->copyTo(id);
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(runtime.draftCalls, 1);
        auto changed = snapshot(8);
        auto item = profile();
        item["generation"] = QVariant::fromValue<qulonglong>(5);
        changed["profiles"] = QVariantList{item};
        runtime.replaceSnapshot(changed);
        QTRY_COMPARE(done.size(), 1);
        const auto next = client.profiles().first().toMap().value("draftScope").toString();
        QVERIFY(!next.isEmpty() && next != scope);
        QVERIFY(!done.first()[3].toString().isEmpty());
        client.requestDraft("save", scope, values);
        QCOMPARE(done.size(), 2);
        QVERIFY(!done.last()[3].toString().isEmpty());
        client.requestDraft("save", next, values);
        QCOMPARE(done.size(), 3);
        QVERIFY(!done.last()[3].toString().isEmpty());
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant::fromValue<qulonglong>(1))));
        client.refresh();
        QTRY_VERIFY(!client.busy());
        QCOMPARE(done.size(), 3);
        const auto pending = store->forSave(scope, id);
        QVERIFY(pending && pending->size() == 1);
        QVERIFY(pending->first().toMap().contains("data"));
        QCOMPARE(runtime.draftCalls, 1);
    }

    void draftAuthorityLossProtectsThePendingSave()
    {
        FakeEmailRuntime runtime;
        runtime.delaySave = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy done(&client, &EmailClient::draftFinished);
        client.start();
        QTRY_VERIFY(client.available());
        const auto scope = client.profiles().first().toMap().value("draftScope").toString();
        const auto values = draftValues(client.newDraftId());
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(runtime.draftCalls, 1);
        emit runtime.AuthorityChanged(false);
        QTRY_COMPARE(done.size(), 1);
        QVERIFY(!client.busy());
        QVERIFY(!client.available());
        QVERIFY(!done.last()[3].toString().isEmpty());
        client.requestDraft("save", scope, values);
        QCOMPARE(done.size(), 2);
        QCOMPARE(runtime.draftCalls, 1);
        QVERIFY(!done.last()[3].toString().isEmpty());
        QVERIFY(QDBusConnection::sessionBus().send(runtime.delayed.createReply(QVariant::fromValue<qulonglong>(1))));
        runtime.delaySave = false;
        emit runtime.AuthorityChanged(true);
        QTRY_VERIFY(client.available() && !client.busy());
        client.requestDraft("save", scope, values);
        QTRY_COMPARE(done.size(), 3);
        QCOMPARE(runtime.draftCalls, 2);
        QCOMPARE(done.last()[3].toString(), "");
    }

    void preferenceSavePreservesCompletePrivatePolicy()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy saved(&client, &EmailClient::saved);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_COMPARE_WITH_TIMEOUT(saved.size(), 1, 3000);
        QCOMPARE(runtime.saveCount, 1);
        QCOMPARE(runtime.lastExpectedRevision, 7);
        QCOMPARE(runtime.lastRequestId.size(), 36);
        QCOMPARE(runtime.lastPreferences.size(), 8);
        QCOMPARE(runtime.lastPreferences.value("attachmentReminders"), QVariant(true));
        QCOMPARE(runtime.lastPreferences.value("undoSendSeconds").toInt(), 10);
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("messageListDensity")).toString(),
            QStringLiteral("compact"));
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("readingPane")).toString(),
            QStringLiteral("hidden"));
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("backgroundEnabled")).toBool(), true);
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("remoteImagesDefault")).toBool(), false);
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("notificationPreview")).toString(),
            QStringLiteral("sender"));
        QCOMPARE(runtime.lastPreferences.value(QStringLiteral("conversationView")).toBool(), true);
        QCOMPARE(client.density(), QStringLiteral("compact"));
        QCOMPARE(client.readingPane(), QStringLiteral("hidden"));
    }

    void attachmentReminderChoiceSurvivesLayoutChanges()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        client.start();
        QTRY_VERIFY(client.available() && !client.busy());
        QVERIFY(client.attachmentReminders());
        client.save(client.density(), client.readingPane(), {}, 20, false);
        QTRY_VERIFY(!client.busy() && !client.attachmentReminders());
        QCOMPARE(runtime.lastPreferences.value("attachmentReminders"), QVariant(false));
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_VERIFY(!client.busy() && client.readingPane() == QStringLiteral("hidden"));
        QVERIFY(!client.attachmentReminders());
        QCOMPARE(client.undoSendSeconds(), 20);
        runtime.failSave = true;
        client.save(client.density(), client.readingPane(), {}, client.undoSendSeconds(), true);
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.attachmentReminders());
    }

    void invalidPreferenceNeverCrossesTheBus()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy failed(&client, &EmailClient::saveFailed);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(client.density(), client.readingPane(), {}, 15, client.attachmentReminders());
        QCOMPARE(failed.size(), 1);
        QCOMPARE(client.undoSendSeconds(), 10);
        failed.clear();
        client.save(QStringLiteral("spacious"), QStringLiteral("right"));
        QCOMPARE(failed.size(), 1);
        QCOMPARE(runtime.saveCount, 0);
        QVERIFY(client.errorMessage().contains(QStringLiteral("kept")));
    }

    void changedPreferencesRequireANewRevision()
    {
        FakeEmailRuntime runtime;
        runtime.unchangedRevision = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy failed(&client, &EmailClient::saveFailed);
        QSignalSpy saved(&client, &EmailClient::saved);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(client.density(), client.readingPane());
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QCOMPARE(saved.size(), 1);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QCOMPARE(saved.size(), 1);
        QCOMPARE(failed.size(), 1);
        QCOMPARE(client.density(), QStringLiteral("comfortable"));
    }

    void failedPreferenceSaveSurvivesStatusReload()
    {
        FakeEmailRuntime runtime;
        runtime.failSave = true;
        QVERIFY(runtime.start());
        EmailClient client(draftBus(), nullptr, testEngine);
        QSignalSpy failed(&client, &EmailClient::saveFailed);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        client.save(QStringLiteral("compact"), QStringLiteral("hidden"));
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QVERIFY(client.errorMessage().contains(QStringLiteral("kept")));
        QCOMPARE(client.density(), QStringLiteral("comfortable"));
        QCOMPARE(client.readingPane(), QStringLiteral("right"));
    }

    void malformedReplacementFailsClosed()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        auto malformed = snapshot(8);
        malformed.remove(QStringLiteral("mailState"));
        runtime.replaceSnapshot(malformed);
        QTRY_VERIFY_WITH_TIMEOUT(!client.ready(), 3000);
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(client.errorMessage().contains(QStringLiteral("incompatible")));
    }

    void inconsistentSnapshots_data()
    {
        QTest::addColumn<QVariantMap>("value");
        auto value = snapshot();
        value["profiles"] = QStringLiteral("no profiles");
        QTest::newRow("wrong profile type") << value;
        value["profiles"] = QVariantMap{};
        QTest::newRow("map instead of list") << value;
        QTest::newRow("zero revision") << snapshot(0);
        QTest::newRow("older revision") << snapshot(6);
        value = snapshot(8);
        auto options = preferences();
        options["undoSendSeconds"] = 7;
        value["preferences"] = options;
        QTest::newRow("invalid send delay") << value;
        options["undoSendSeconds"] = QStringLiteral("0");
        value["preferences"] = options;
        QTest::newRow("non-integer send delay") << value;
        options = preferences();
        options["attachmentReminders"] = 0;
        value["preferences"] = options;
        QTest::newRow("non-boolean attachment reminders") << value;
        value = snapshot(8);
        value["quiesceGeneration"] = QVariant::fromValue<qulonglong>(9);
        QTest::newRow("ready with disable generation") << value;
        value = snapshot(8);
        value["state"] = "quiesced";
        QTest::newRow("quiesced without disable generation") << value;
        value = snapshot(8);
        auto item = profile();
        item["generation"] = QVariant::fromValue<qulonglong>(0);
        value["profiles"] = QVariantList{item};
        QTest::newRow("zero profile generation") << value;
        item = profile();
        item["activationState"] = "paused";
        value["profiles"] = QVariantList{item};
        QTest::newRow("paused with background access") << value;
    }

    void inconsistentSnapshots()
    {
        QFETCH(QVariantMap, value);
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        runtime.replaceSnapshot(value);
        QTRY_VERIFY_WITH_TIMEOUT(runtime.readCount >= 2 && !client.busy(), 3000);
        QVERIFY(!client.ready());
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(client.errorMessage().contains("incompatible"));
        runtime.replaceSnapshot(snapshot(8));
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
    }

    void refreshBurstCoalesces()
    {
        FakeEmailRuntime runtime;
        QVERIFY(runtime.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        for (int i = 0; i < 10000; ++i)
            client.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QVERIFY(client.ready());
        QCOMPARE(runtime.readCount, 2);
    }

    void ownerLossAndReplacementInvalidateImmediately()
    {
        FakeEmailRuntime first;
        QVERIFY(first.start());
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        first.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!client.ready(), 3000);
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(!client.errorMessage().isEmpty());

        auto replacementSnapshot = snapshot(19);
        auto replacementPreferences = preferences();
        replacementPreferences.insert(QStringLiteral("messageListDensity"), QStringLiteral("compact"));
        replacementSnapshot.insert(QStringLiteral("preferences"), replacementPreferences);
        FakeEmailRuntime replacement(replacementSnapshot);
        QVERIFY(replacement.start());
        QTRY_VERIFY_WITH_TIMEOUT(client.ready(), 3000);
        QCOMPARE(client.density(), QStringLiteral("compact"));
        QCOMPARE(client.profiles().size(), 6);
    }

    void missingServiceDoesNotInventAvailability()
    {
        EmailClient client(QDBusConnection::sessionBus(), nullptr);
        client.start();
        QTRY_VERIFY_WITH_TIMEOUT(!client.busy(), 3000);
        QVERIFY(!client.ready());
        QVERIFY(!client.available());
        QVERIFY(client.profiles().isEmpty());
        QVERIFY(!client.errorMessage().isEmpty());
    }
};

QTEST_GUILESS_MAIN(EmailClientTest)
#include "email_client_test.moc"
