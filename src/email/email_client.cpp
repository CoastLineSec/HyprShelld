#include "email_client.h"
#include "email_html.h"
#include "email_format_editor.h"
#include "email_formatting.h"
#include "email_spelling.h"
#include "message_link.h"
#include "confirmation_event.h"
#include "attachment_calendar.h"
#include "email_rsvp.h"
#include "application/mail_event.h"
#include "application/mail_calendar_preferences.h"
#include <QJsonDocument>
#include <QJsonObject>
#include "application/mail_event_history.h"
#include <QGuiApplication>
#include "application/calendar_app_preference.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QLocale>

#include "application/session_bus_peer.h"
#include "email_attachment.h"
#include "email_flags.h"
#include "email_search.h"
#include "email_mailbox_options.h"
#include "email_organization.h"
#include "email_identity.h"
#include "email_signature.h"
#include "email_recipients.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QProcess>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QSet>
#include <QTimer>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <chrono>
#include <limits>
#include <optional>
#include <utility>

namespace HyprShelld {
using namespace Qt::StringLiterals;
namespace {

constexpr auto service = "org.hyprshelld.Email1";
constexpr auto path = "/org/hyprshelld/Email1";
constexpr auto interface = "org.hyprshelld.Email1";
constexpr auto timeout = 5000;
constexpr auto readTimeout = 145000;
// Allow for authentication, a bounded upload, the SMTP acknowledgement
// and a separate Sent filing operation before reporting a lost reply.
constexpr auto submissionTimeout = 20 * 60 * 1000;
constexpr auto maximumBodyBytes = Emaild::maximumPlainBodyBytes;
constexpr uint mailboxPageSize = 100;
constexpr QStringView snoozedMailbox = u"unified-snoozed";

QString unifiedRole(const QString &id)
{
    if (id == u"unified-inbox")
        return u"inbox"_s;
    if (id == u"unified-sent")
        return u"sent"_s;
    if (id == u"unified-junk")
        return u"junk"_s;
    if (id == u"unified-trash")
        return u"trash"_s;
    if (id == snoozedMailbox)
        return u"snoozed"_s;
    return {};
}

bool isUnified(const QString &id)
{
    return !unifiedRole(id).isEmpty();
}

QVariant unwrap(const QVariant &value)
{
    if (value.metaType().id() == qMetaTypeId<QDBusVariant>())
        return qvariant_cast<QDBusVariant>(value).variant();
    return value;
}

QVariantMap variantMap(const QVariant &value)
{
    const auto unwrapped = unwrap(value);
    if (unwrapped.metaType().id() == QMetaType::QVariantMap)
        return unwrapped.toMap();
    if (unwrapped.metaType().id() == qMetaTypeId<QDBusArgument>()
        && unwrapped.value<QDBusArgument>().currentSignature() == QStringLiteral("a{sv}"))
        return qdbus_cast<QVariantMap>(unwrapped);
    return {};
}

std::optional<QVariantList> variantList(const QVariant &value)
{
    const auto unwrapped = unwrap(value);
    if (unwrapped.metaType().id() == QMetaType::QVariantList)
        return unwrapped.toList();
    if (unwrapped.metaType().id() == qMetaTypeId<QDBusArgument>()
        && unwrapped.value<QDBusArgument>().currentSignature() == QStringLiteral("av"))
        return qdbus_cast<QVariantList>(unwrapped);
    return std::nullopt;
}

bool hasExactKeys(const QVariantMap &map, const QSet<QString> &keys)
{
    if (map.size() != keys.size())
        return false;
    for (auto iterator = map.cbegin(); iterator != map.cend(); ++iterator)
        if (!keys.contains(iterator.key()))
            return false;
    return true;
}

bool boundedText(const QVariant &candidate, qsizetype maximum, bool allowEmpty = true)
{
    const auto value = unwrap(candidate);
    if (value.metaType().id() != QMetaType::QString)
        return false;
    const auto text = value.toString();
    return text.size() <= maximum && (allowEmpty || !text.isEmpty())
        && !text.contains(QChar::Null) && QString::fromUtf8(text.toUtf8()) == text;
}

bool boolean(const QVariant &candidate)
{
    return unwrap(candidate).metaType().id() == QMetaType::Bool;
}

bool unsignedInteger(const QVariant &candidate)
{
    return unwrap(candidate).metaType().id() == QMetaType::ULongLong;
}

bool validUuid(const QVariant &candidate)
{
    if (!boundedText(candidate, 36, false))
        return false;
    const auto text = unwrap(candidate).toString();
    const QUuid uuid(text);
    return text == text.toLower() && !uuid.isNull()
        && uuid.toString(QUuid::WithoutBraces) == text;
}

bool boundedOpaqueIdList(const QVariant &candidate)
{
    const auto value = unwrap(candidate);
    if (value.metaType().id() != QMetaType::QStringList)
        return false;
    const auto values = value.toStringList();
    if (values.size() > 256)
        return false;
    QSet<QString> ids;
    for (const auto &id : values) {
        if (!validUuid(id) || ids.contains(id))
            return false;
        ids.insert(id);
    }
    return true;
}

bool validUndoSeconds(int seconds)
{
    return seconds == 0 || seconds == 5 || seconds == 10 || seconds == 20 || seconds == 30;
}

bool validPreferences(const QVariantMap &preferences)
{
    static const QSet<QString> keys{
        QStringLiteral("backgroundEnabled"), QStringLiteral("remoteImagesDefault"),
        QStringLiteral("notificationPreview"), QStringLiteral("messageListDensity"),
        QStringLiteral("readingPane"), QStringLiteral("conversationView"),
        QStringLiteral("undoSendSeconds"), QStringLiteral("attachmentReminders")};
    const auto delay = preferences.value(u"undoSendSeconds"_s);
    if (!hasExactKeys(preferences, keys)
        || delay.typeId() != QMetaType::Int || !validUndoSeconds(delay.toInt())
        || !boolean(preferences.value(u"attachmentReminders"_s))
        || !boolean(preferences.value(QStringLiteral("backgroundEnabled")))
        || !boolean(preferences.value(QStringLiteral("remoteImagesDefault")))
        || !boolean(preferences.value(QStringLiteral("conversationView")))
        || !boundedText(preferences.value(QStringLiteral("notificationPreview")), 32, false)
        || !boundedText(preferences.value(QStringLiteral("messageListDensity")), 32, false)
        || !boundedText(preferences.value(QStringLiteral("readingPane")), 32, false))
        return false;
    return QStringList{QStringLiteral("count"), QStringLiteral("sender"),
               QStringLiteral("sender-subject")}
            .contains(unwrap(preferences.value(QStringLiteral("notificationPreview"))).toString())
        && QStringList{QStringLiteral("comfortable"), QStringLiteral("compact")}
               .contains(unwrap(preferences.value(QStringLiteral("messageListDensity"))).toString())
        && QStringList{QStringLiteral("right"), QStringLiteral("hidden")}
               .contains(unwrap(preferences.value(QStringLiteral("readingPane"))).toString());
}

QString accountColor(const QString &id, const QString &slot)
{
    if (slot != u"auto")
        return slot;
    // The opaque profile ID remains stable when accounts are renamed or reordered.
    static const QStringList colors{u"primary"_s, u"companion"_s, u"secondary"_s, u"tertiary"_s};
    return colors.at(QUuid(id).data1 % colors.size());
}

bool validProfile(const QVariantMap &profile)
{
    static const QSet<QString> keys{
        QStringLiteral("profileId"), QStringLiteral("accountId"),
        QStringLiteral("serviceConnectionId"), QStringLiteral("providerId"),
        QStringLiteral("displayName"), QStringLiteral("adapterKind"),
        QStringLiteral("bindingReceipt"), QStringLiteral("generation"),
        QStringLiteral("activationState"), QStringLiteral("backgroundEnabled"),
        QStringLiteral("allowedResourceIds"), QStringLiteral("sendingIdentityIds"),
        QStringLiteral("storageHealth"), QStringLiteral("dirtyDraftCount"),
        QStringLiteral("queuedOutboxCount"), QStringLiteral("unknownSubmissionCount"),
        QStringLiteral("pendingMutationCount")};
    auto fields = keys;
    if (profile.contains(u"colorSlot"_s)) {
        const auto slot = profile.value(u"colorSlot"_s);
        if (slot.typeId() != QMetaType::QString || !MailboxOptions::validColor(slot.toString()))
            return false;
        fields.insert(u"colorSlot"_s);
    }
    if (profile.contains(u"conversationView"_s)) {
        if (!boolean(profile.value(u"conversationView"_s)))
            return false;
        fields.insert(u"conversationView"_s);
    }
    if (!hasExactKeys(profile, fields)
        || !validUuid(profile.value(QStringLiteral("profileId")))
        || !validUuid(profile.value(QStringLiteral("accountId")))
        || !validUuid(profile.value(QStringLiteral("serviceConnectionId")))
        || !validUuid(profile.value(QStringLiteral("bindingReceipt")))
        || !boundedText(profile.value(QStringLiteral("providerId")), 64, false)
        || !boundedText(profile.value(QStringLiteral("displayName")), 256, false)
        || !boundedText(profile.value(QStringLiteral("adapterKind")), 64, false)
        || !boundedText(profile.value(QStringLiteral("activationState")), 32, false)
        || !boundedText(profile.value(QStringLiteral("storageHealth")), 32, false)
        || !unsignedInteger(profile.value(QStringLiteral("generation")))
        || !unsignedInteger(profile.value(QStringLiteral("dirtyDraftCount")))
        || !unsignedInteger(profile.value(QStringLiteral("queuedOutboxCount")))
        || !unsignedInteger(profile.value(QStringLiteral("unknownSubmissionCount")))
        || !unsignedInteger(profile.value(QStringLiteral("pendingMutationCount")))
        || !boolean(profile.value(QStringLiteral("backgroundEnabled")))
        || !boundedOpaqueIdList(profile.value(QStringLiteral("allowedResourceIds")))
        || !boundedOpaqueIdList(profile.value(QStringLiteral("sendingIdentityIds"))))
        return false;
    const auto generation = profile.value(QStringLiteral("generation")).toULongLong();
    const auto activation = profile.value(QStringLiteral("activationState")).toString();
    if (!generation || generation > std::numeric_limits<quint32>::max()
        || (activation != QStringLiteral("active")
            && profile.value(QStringLiteral("backgroundEnabled")).toBool()))
        return false;
    return QStringList{QStringLiteral("imap-smtp"), QStringLiteral("proton-mail-bridge"),
               QStringLiteral("gmail-api"), QStringLiteral("microsoft-graph-mail"),
               QStringLiteral("fastmail-jmap-mail")}
            .contains(unwrap(profile.value(QStringLiteral("adapterKind"))).toString())
        && QStringList{QStringLiteral("active"), QStringLiteral("paused"),
               QStringLiteral("pause-unconfirmed")}
               .contains(activation)
        && QStringList{QStringLiteral("ready"), QStringLiteral("missing"),
               QStringLiteral("corrupt"), QStringLiteral("unsupported"),
               QStringLiteral("unsafe")}
               .contains(unwrap(profile.value(QStringLiteral("storageHealth"))).toString());
}

QVariantMap normalizedMap(const QVariantMap &map)
{
    QVariantMap result;
    for (auto iterator = map.cbegin(); iterator != map.cend(); ++iterator)
        result.insert(iterator.key(), unwrap(iterator.value()));
    return result;
}

QVariantMap smartMailbox(const QVariantList &mailboxes, const QString &id)
{
    for (const auto &item : mailboxes)
        if (item.toMap().value(u"id"_s) == id)
            return item.toMap();
    return {};
}

std::optional<QVariantList> smartMailboxPage(const QVariantMap &page, const QHash<QString, QString> &scopes,
                                             const QVariantList &arguments)
{
    const auto entries = variantList(page.value(u"mailboxes"_s));
    const bool saving = arguments.size() == 4;
    if (!entries || entries->size() > MailSearch::maximumMailboxes || page.size() != (saving ? 2 : 1))
        return {};

    QSet<QString> ids, names;
    QVariantList rows;
    for (const auto &entry : *entries) {
        auto row = normalizedMap(variantMap(entry));
        const auto id = row.value(u"id"_s);
        const auto revision = row.value(u"revision"_s);
        const auto name = row.value(u"name"_s);
        const auto key = name.toString().normalized(QString::NormalizationForm_C).toCaseFolded();
        const auto query = normalizedMap(variantMap(row.value(u"query"_s)));
        const auto parsed = MailSearch::parse(query);
        const auto profile = query.value(u"profileId"_s).toString();
        // Require every normalized field, including the account and folder.
        // An incomplete reply must never become a wider saved search.
        if (row.size() != 4 || !validUuid(id) || ids.contains(id.toString()) || !unsignedInteger(revision)
            || !revision.toULongLong() || revision.toULongLong() > std::numeric_limits<qint64>::max()
            || name.typeId() != QMetaType::QString || !MailSearch::validName(name.toString())
            || names.contains(key) || !parsed || parsed->fields != query)
            return {};
        ids.insert(id.toString());
        names.insert(key);
        if (!profile.isEmpty() && !scopes.contains(profile))
            continue;
        row.insert(u"query"_s, query);
        rows.append(row);
    }

    const auto target = arguments.value(0).toString();
    if (saving) {
        const auto savedId = page.value(u"savedId"_s);
        const auto saved = smartMailbox(rows, savedId.toString());
        if (!validUuid(savedId) || (!target.isEmpty() && target != savedId.toString())
            || saved.value(u"revision"_s).toULongLong() != arguments.at(1).toULongLong() + 1
            || saved.value(u"name"_s) != arguments.at(2) || saved.value(u"query"_s) != arguments.at(3))
            return {};
    } else if (ids.contains(target)) {
        return {};
    }
    return rows;
}

bool normalizeMailboxOptions(QVariantMap &options, bool saving)
{
    const auto color = options.value(u"colorSlot"_s);
    const auto folders = variantList(options.value(u"folders"_s));
    if (options.size() != (saving ? 6 : 8) || color.typeId() != QMetaType::QString
        || !MailboxOptions::validColor(color.toString()) || !folders || folders->size() > 512)
        return false;
    for (const auto &key : {u"cacheLimit"_s, u"quietStart"_s, u"quietEnd"_s}) {
        const auto value = options.value(key);
        if (value.typeId() == QMetaType::Int)
            continue;
        // A JavaScript object can supply an integral number as a double.
        if (!saving || value.typeId() != QMetaType::Double || value.toDouble() != value.toInt())
            return false;
        options.insert(key, value.toInt());
    }
    const auto limit = options.value(u"cacheLimit"_s).toInt();
    if (!MailboxOptions::validLimit(limit)
        || !MailboxOptions::validHours(options.value(u"quietStart"_s).toInt(), options.value(u"quietEnd"_s).toInt()))
        return false;
    if (saving) {
        if (!boolean(options.value(u"clearCache"_s)))
            return false;
    } else {
        const auto count = options.value(u"cachedCount"_s);
        const auto revision = options.value(u"revision"_s);
        if (!validUuid(options.value(u"profileId"_s)) || !unsignedInteger(revision)
            || !revision.toULongLong() || revision.toULongLong() > std::numeric_limits<qint64>::max()
            || count.typeId() != QMetaType::Int || count.toInt() < 0 || count.toInt() > limit)
            return false;
    }

    QVariantList rows;
    QSet<QString> known;
    for (const auto &item : *folders) {
        const auto row = normalizedMap(variantMap(item));
        const auto id = row.value(u"folderId"_s);
        const auto alias = row.value(u"alias"_s);
        if (row.size() != (saving ? 3 : 4) || !validUuid(id) || known.contains(id.toString())
            || alias.typeId() != QMetaType::QString || !MailboxOptions::validAlias(alias.toString())
            || !boolean(row.value(u"muted"_s)) || (!saving && !boundedText(row.value(u"name"_s), 1024, false)))
            return false;
        known.insert(id.toString());
        rows.append(row);
    }
    options.insert(u"folders"_s, rows);
    return true;
}

bool matchesMailboxOptions(const QVariantMap &page, const QVariantMap &changes, bool checkValues)
{
    if (checkValues) {
        for (const auto &key : {u"colorSlot"_s, u"cacheLimit"_s, u"quietStart"_s, u"quietEnd"_s})
            if (changes.value(key) != page.value(key))
                return false;
        if (changes.value(u"clearCache"_s).toBool() && page.value(u"cachedCount"_s).toInt() != 0)
            return false;
    }
    QHash<QString, QVariantMap> folders;
    const auto all = page.value(u"folders"_s).toList();
    for (const auto &item : all) {
        auto row = item.toMap();
        row.remove(u"name"_s);
        folders.insert(row.value(u"folderId"_s).toString(), row);
    }
    const auto edits = changes.value(u"folders"_s).toList();
    for (const auto &item : edits) {
        const auto row = item.toMap();
        const auto id = row.value(u"folderId"_s).toString();
        if (!folders.contains(id) || (checkValues && folders.value(id) != row))
            return false;
    }
    return true;
}

bool validRecipientHistory(const QVariantMap &history, const QString &profile,
                           const QString &action, const QString &address)
{
    const auto entries = history.value(u"recipients"_s);
    const auto enabled = history.value(u"enabled"_s);
    if (history.size() != 4 || history.value(u"version"_s).typeId() != QMetaType::UInt
        || history.value(u"version"_s).toUInt() != 1 || history.value(u"profileId"_s) != profile
        || !boolean(enabled) || entries.typeId() != QMetaType::QStringList)
        return false;
    const auto recipients = entries.toStringList();
    if (recipients.size() > EmailRecipients::maximumRecipientHistory
        || ((!enabled.toBool() || action == u"clear") && !recipients.isEmpty())
        || (action == u"disable" && enabled.toBool()) || (action == u"enable" && !enabled.toBool()))
        return false;
    const auto forgotten = EmailRecipients::mailbox(address).key;
    QSet<QString> keys;
    for (const auto &text : recipients) {
        const auto entry = EmailRecipients::mailbox(text);
        if (text.size() > EmailRecipients::maximumRecipientText || entry.key.isEmpty()
            || entry.key == forgotten || keys.contains(entry.key))
            return false;
        keys.insert(entry.key);
    }
    return true;
}

QString draftScope(const QString &profileId, const QString &receipt, quint64 generation)
{
    const auto binding = profileId.toLatin1() + ':' + receipt.toLatin1() + ':'
        + QByteArray::number(generation);
    return QString::fromLatin1(QCryptographicHash::hash(binding, QCryptographicHash::Sha256).toHex());
}

bool draftText(const QVariant &value, qsizetype limit, bool multiline = false)
{
    if (value.metaType().id() != QMetaType::QString)
        return false;
    const auto text = value.toString();
    if (text.size() > limit || !text.isValidUtf16())
        return false;
    for (const auto ch : text) {
        if (multiline && (ch == u'\n' || ch == u'\r' || ch == u'\t'))
            continue;
        if (ch.category() == QChar::Other_Control
            || (!multiline && (ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)))
            return false;
    }
    return true;
}

bool templateOperation(QStringView operation)
{
    return operation == u"templates" || operation == u"saveTemplate" || operation == u"deleteTemplate";
}

bool templateContent(const QVariantMap &entry)
{
    const auto name = entry.value(u"name"_s);
    const auto subject = entry.value(u"subject"_s);
    const auto body = entry.value(u"plainBody"_s);
    return entry.size() == 5 && draftText(name, 80) && !name.toString().isEmpty()
        && name.toString() == name.toString().trimmed() && draftText(subject, 998)
        && draftText(body, 32768, true)
        && (!subject.toString().trimmed().isEmpty() || !body.toString().trimmed().isEmpty());
}

QVariantMap templatePage(const QVariant &value, const QString &profile, const QVariantMap &change)
{
    const auto page = normalizedMap(variantMap(value));
    const auto entries = variantList(page.value(u"templates"_s));
    if (page.size() != 3 || page.value(u"version"_s).typeId() != QMetaType::UInt
        || page.value(u"version"_s).toUInt() != 1 || !validUuid(page.value(u"profileId"_s))
        || page.value(u"profileId"_s) != profile || !entries || entries->size() > 64)
        return {};

    // A save must return the submitted text at the next revision. A deleted
    // entry must be absent. Never forward a partial or mismatched page to QML.
    const auto target = change.value(u"templateId"_s).toString();
    const bool saving = change.contains(u"name"_s);
    QSet<QString> ids, names;
    QVariantList rows;
    for (const auto &item : *entries) {
        auto row = normalizedMap(variantMap(item));
        const auto revision = row.value(u"revision"_s);
        if (!templateContent(row) || !validUuid(row.value(u"templateId"_s)) || !unsignedInteger(revision)
            || !revision.toULongLong() || revision.toULongLong() > std::numeric_limits<qint64>::max())
            return {};
        const auto id = row.value(u"templateId"_s).toString();
        const auto name = row.value(u"name"_s).toString().toCaseFolded();
        if (ids.contains(id) || names.contains(name))
            return {};
        if (id == target) {
            if (!saving)
                return {};
            auto expected = change;
            expected.insert(u"revision"_s, change.value(u"revision"_s).toULongLong() + 1);
            if (row != expected)
                return {};
        }
        ids.insert(id);
        names.insert(name);
        row.insert(u"revision"_s, revision.toString());
        rows.append(row);
    }
    QVariantMap result{{u"templates"_s, rows}};
    if (saving) {
        if (!ids.contains(target))
            return {};
        result.insert(u"savedId"_s, target);
    }
    return result;
}

bool validErrorCode(const QVariant &candidate, const bool allowEmpty = true)
{
    if (!boundedText(candidate, 64, allowEmpty))
        return false;
    const auto value = unwrap(candidate).toString();
    return std::ranges::all_of(value, [](const QChar character) {
        const auto code = character.unicode();
        return (code >= 'a' && code <= 'z') || (code >= '0' && code <= '9')
            || character == u'-';
    });
}

bool validFolder(const QVariantMap &folder, const QString &profileId)
{
    static const QSet<QString> keys{
        u"profileId"_s, u"folderId"_s,
        u"name"_s, u"role"_s,
        u"selectable"_s, u"subscribed"_s,
        u"totalKnown"_s, u"total"_s,
        u"unreadKnown"_s, u"unread"_s,
        u"canIncludeInInbox"_s, u"includedInInbox"_s};
    if (!hasExactKeys(folder, keys)
        || !validUuid(folder.value(u"profileId"_s))
        || folder.value(u"profileId"_s).toString() != profileId
        || !validUuid(folder.value(u"folderId"_s))
        || !draftText(folder.value(u"name"_s), 1024) || folder.value(u"name"_s).toString().isEmpty()
        || !boundedText(folder.value(u"role"_s), 16, false)
        || !boolean(folder.value(u"selectable"_s))
        || !boolean(folder.value(u"canIncludeInInbox"_s))
        || !boolean(folder.value(u"includedInInbox"_s))
        || (folder.value(u"canIncludeInInbox"_s).toBool() && !folder.value(u"selectable"_s).toBool())
        || !boolean(folder.value(u"subscribed"_s))
        || !boolean(folder.value(u"totalKnown"_s))
        || !unsignedInteger(folder.value(u"total"_s))
        || !boolean(folder.value(u"unreadKnown"_s))
        || !unsignedInteger(folder.value(u"unread"_s)))
        return false;
    const auto role = folder.value(u"role"_s).toString();
    if (folder.value(u"canIncludeInInbox"_s).toBool() && role != u"folder")
        return false;
    if (!QStringList{u"folder"_s, u"inbox"_s,
            u"all"_s, u"archive"_s,
            u"drafts"_s, u"flagged"_s,
            u"important"_s, u"junk"_s,
            u"sent"_s, u"trash"_s}.contains(role))
        return false;
    const auto totalKnown = folder.value(u"totalKnown"_s).toBool();
    const auto total = folder.value(u"total"_s).toULongLong();
    const auto unreadKnown = folder.value(u"unreadKnown"_s).toBool();
    const auto unread = folder.value(u"unread"_s).toULongLong();
    return (totalKnown || total == 0) && (unreadKnown || unread == 0)
        && (!totalKnown || !unreadKnown || unread <= total)
        && total <= static_cast<qulonglong>(std::numeric_limits<qlonglong>::max())
        && unread <= static_cast<qulonglong>(std::numeric_limits<qlonglong>::max());
}

bool validMessage(const QVariantMap &message, const bool unified,
                  const QString &profileId, const QString &folderId)
{
    QSet<QString> keys{
        u"profileId"_s, u"folderId"_s,
        u"messageId"_s, u"sender"_s, u"recipients"_s,
        u"subject"_s, u"receivedAtUtcMs"_s,
        u"sizeBytes"_s, u"unread"_s,
        u"flagged"_s, u"metadataOnly"_s,
        u"attachmentState"_s};
    if (unified) {
        keys.insert(u"accountName"_s);
        keys.insert(u"folderName"_s);
    }
    if (!hasExactKeys(message, keys)
        || !validUuid(message.value(u"profileId"_s))
        || (!profileId.isEmpty()
            && message.value(u"profileId"_s).toString() != profileId)
        || !validUuid(message.value(u"folderId"_s))
        || (!folderId.isEmpty()
            && message.value(u"folderId"_s).toString() != folderId)
        || !validUuid(message.value(u"messageId"_s))
        || !draftText(message.value(u"sender"_s), 8192)
        || !draftText(message.value(u"recipients"_s), 8192)
        || !draftText(message.value(u"subject"_s), 8192)
        || message.value(u"receivedAtUtcMs"_s).metaType().id() != QMetaType::LongLong
        || message.value(u"receivedAtUtcMs"_s).toLongLong() < 0
        || !unsignedInteger(message.value(u"sizeBytes"_s))
        || message.value(u"sizeBytes"_s).toULongLong() > (quint64{1} << 40U)
        || !boolean(message.value(u"unread"_s))
        || !boolean(message.value(u"flagged"_s))
        || !boolean(message.value(u"metadataOnly"_s))
        || !message.value(u"metadataOnly"_s).toBool()
        || !boundedText(message.value(u"attachmentState"_s), 16, false)
        || message.value(u"attachmentState"_s).toString()
            != u"unknown"_s)
        return false;
    return !unified
        || (boundedText(message.value(u"accountName"_s), 256, false)
            && boundedText(message.value(u"folderName"_s), 1024, false));
}

QVariantMap identityRow(const QVariantMap &directory, const QString &id)
{
    for (const auto &entry : directory.value(u"identities"_s).toList()) {
        const auto item = entry.toMap();
        if (item.value(u"id"_s) == id)
            return item;
    }
    return {};
}

QString identityAddress(const QVariantMap &directory, const QString &id)
{
    return identityRow(directory, id).value(u"address"_s).toString();
}

QVariantMap identityDirectory(const QVariant &value, const QString &profile)
{
    const auto result = normalizedMap(variantMap(value));
    const auto available = result.value(u"available"_s);
    const auto entries = variantList(result.value(u"identities"_s));
    const auto chosen = result.value(u"defaultId"_s);
    if (result.size() != 5 || result.value(u"version"_s).typeId() != QMetaType::UInt
        || result.value(u"version"_s).toUInt() != 1 || !validUuid(result.value(u"profileId"_s))
        || result.value(u"profileId"_s) != profile || !boolean(available)
        || !entries || entries->size() > 100 || !boundedText(chosen, 36))
        return {};
    QList<SendingIdentity> identities;
    QVariantList rows;
    QString suggested;
    for (const auto &entry : *entries) {
        auto item = normalizedMap(variantMap(entry));
        const bool signedAddress = item.contains(u"signature"_s);
        if (signedAddress) {
            const auto signature = normalizedMap(variantMap(item.value(u"signature"_s)));
            if (!EmailSignature::valid(signature) || signature.value(u"text"_s).toString().isEmpty())
                return {};
            item.insert(u"signature"_s, signature);
        }
        if (item.size() != (signedAddress ? 5 : 4) || !validUuid(item.value(u"id"_s))
            || !boundedText(item.value(u"address"_s), 254, false)
            || !boundedText(item.value(u"name"_s), 256) || !boolean(item.value(u"preferred"_s)))
            return {};
        const auto &sender = identities.emplaceBack(SendingIdentity{item.value(u"id"_s).toString(),
            item.value(u"address"_s).toString(), item.value(u"name"_s).toString(),
            item.value(u"preferred"_s).toBool()});
        if (suggested.isEmpty() || sender.preferred)
            suggested = sender.id;
        rows.append(item);
    }
    if (!EmailIdentity::valid(identities) || (!available.toBool() && !rows.isEmpty()))
        return {};
    if (!chosen.toString().isEmpty()) {
        if (std::ranges::none_of(identities, [&](const auto &entry) { return entry.id == chosen.toString(); }))
            return {};
        suggested = chosen.toString();
    }
    return {{u"identityState"_s, available.toBool() ? u"ready"_s : u"unavailable"_s},
            {u"identities"_s, rows}, {u"defaultIdentityId"_s, chosen}, {u"suggestedIdentityId"_s, suggested}};
}

QString writeLocalConfirmation(const QVariantMap &event)
{
    if (!automaticMailCalendarAllowed() || !calendardIsDefault())
        return EmailClient::tr("Check your calendar preferences before adding this event.");
    const auto request = QJsonDocument(QJsonObject{{u"action"_s, u"addMail"_s},
        {u"event"_s, QJsonObject::fromVariantMap(event)}}).toJson(QJsonDocument::Compact);
    QProcess writer;
    writer.setStandardErrorFile(QProcess::nullDevice());
    writer.start(QStringLiteral(HYPRSHELLD_AGENDA_EDITOR), QStringList{});
    if (!writer.waitForStarted(3000))
        return EmailClient::tr("The calendar editor could not start. Review the event in Calendard.");
    writer.write(request);
    writer.closeWriteChannel();
    const auto uncertain = EmailClient::tr("Couldn’t confirm the addition. Check Calendard before trying again.");
    if (!writer.waitForFinished(20000)) {
        writer.kill();
        writer.waitForFinished(1000);
        return uncertain;
    }
    const auto result = QJsonDocument::fromJson(writer.read(4096)).object();
    if (writer.exitStatus() != QProcess::NormalExit || writer.exitCode() != 0 || !result.value(u"ok"_s).isBool())
        return uncertain;
    const auto error = result.value(u"error"_s).toString();
    return result.value(u"ok"_s).toBool() ? QString{} : error.isEmpty() ? uncertain : error;
}

bool isResponse(QStringView operation)
{
    return operation == u"reply" || operation == u"replyAll" || operation == u"forward" || operation == u"calendarReply";
}

std::optional<ReplyMessage::Source> replySource(const QVariant &headers, const QString &body)
{
    const auto fields = normalizedMap(variantMap(headers));
    if (fields.size() != 9 || !draftText(fields.value(u"sender"_s), 8192)
        || !draftText(fields.value(u"subject"_s), 8192) || !draftText(fields.value(u"messageId"_s), 8192)
        || fields.value(u"receivedAtUtcMs"_s).typeId() != QMetaType::LongLong
        || !boolean(fields.value(u"sent"_s)))
        return {};
    qsizetype total = 0;
    for (const auto &key : {u"to"_s, u"cc"_s, u"replyTo"_s, u"references"_s}) {
        const auto list = fields.value(key);
        if (list.typeId() != QMetaType::QStringList || list.toStringList().size() > (key == u"references" ? 32 : 256))
            return {};
        for (const auto &value : list.toStringList()) {
            total += value.size();
            if (total > 32 * 1024 || value.isEmpty() || !draftText(value, key == u"references" ? 998 : 8192))
                return {};
        }
    }
    return ReplyMessage::Source{
        fields.value(u"sender"_s).toString(), fields.value(u"to"_s).toStringList(),
        fields.value(u"cc"_s).toStringList(), fields.value(u"replyTo"_s).toStringList(),
        fields.value(u"references"_s).toStringList(), fields.value(u"messageId"_s).toString(),
        fields.value(u"subject"_s).toString(), body, fields.value(u"receivedAtUtcMs"_s).toLongLong(),
        fields.value(u"sent"_s).toBool()};
}

QVariantMap readResult(const QDBusMessage &reply, const QString &profileId,
                       const QString &folderId, const QString &messageId,
                       std::optional<ReplyMessage::Source> &source)
{
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1)
        return {};
    auto result = normalizedMap(variantMap(reply.arguments().first()));
    const auto headers = result.take(u"replyHeaders"_s);
    const auto html = result.take(u"htmlText"_s);
    const auto links = result.take(u"linksJson"_s);
    const auto attachments = result.take(u"attachments"_s);
    const auto more = result.take(u"moreAttachments"_s);
    const auto check = result.take(u"checkAttachments"_s);
    static const QSet<QString> keys{u"version"_s, u"profileId"_s, u"folderId"_s,
        u"messageId"_s, u"state"_s, u"plainText"_s};
    const auto version = result.value(u"version"_s);
    const auto state = result.value(u"state"_s);
    const auto body = result.value(u"plainText"_s);
    if (!hasExactKeys(result, keys) || version.metaType().id() != QMetaType::UInt || version.toUInt() != 1
        || !validUuid(result.value(u"profileId"_s)) || result.value(u"profileId"_s).toString() != profileId
        || !validUuid(result.value(u"folderId"_s)) || result.value(u"folderId"_s).toString() != folderId
        || !validUuid(result.value(u"messageId"_s)) || result.value(u"messageId"_s).toString() != messageId
        || !boundedText(state, 24, false) || !draftText(body, maximumBodyBytes, true)
        || body.toString().toUtf8().size() > maximumBodyBytes)
        return {};
    if (html.isValid() && (!draftText(html, Emaild::maximumHtmlBodyBytes, true)
        || html.toString().toUtf8().size() > Emaild::maximumHtmlBodyBytes
        || body.toString().isEmpty()))
        return {};
    if (state.toString() != u"loaded" && state.toString() != u"cached"
        && (!body.toString().isEmpty() || !QStringList{u"no-plain-text"_s, u"too-large"_s,
            u"unavailable"_s, u"busy"_s, u"needs-sync"_s, u"cancelled"_s}.contains(state.toString())))
        return {};
    QVariantMap reading{{u"messageId"_s, messageId}, {u"state"_s, state}, {u"plainText"_s, body}};
    if (html.isValid())
        reading.insert(u"htmlText"_s, html);
    if (links.isValid()) {
        if (links.metaType().id() != QMetaType::QString || body.toString().isEmpty()
            || (state.toString() != u"loaded" && state.toString() != u"cached"))
            return {};
        const auto rows = Emaild::reviewLinks(links.toString());
        if (rows.isEmpty())
            return {};
        reading.insert(u"links"_s, rows);
    }
    if (check.isValid()) {
        if (!boolean(check) || !check.toBool() || state.toString() != u"cached" || attachments.isValid())
            return {};
        reading.insert(u"checkAttachments"_s, true);
    }
    if (attachments.isValid() || more.isValid()) {
        const auto items = variantList(attachments);
        if (!items || items->isEmpty() || items->size() > EmailAttachment::maxFiles
            || (more.isValid() && !boolean(more))
            || !QStringList{u"loaded"_s, u"cached"_s, u"too-large"_s, u"no-plain-text"_s}.contains(state.toString()))
            return {};
        QVariantList files;
        for (const auto &item : *items)
            files.append(normalizedMap(variantMap(item)));
        if (!Emaild::parseParts(files))
            return {};
        reading.insert(u"attachments"_s, files);
        reading.insert(u"moreAttachments"_s, more.toBool());
    }
    if (headers.isValid() && (state == u"loaded"_s || state == u"cached"_s
        || state == u"no-plain-text"_s || state == u"too-large"_s))
        source = replySource(headers, body.toString());
    return reading;
}

bool validSyncAcknowledgement(const QDBusMessage &reply,
                              const QString &requestId,
                              const QString &profileId)
{
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1)
        return false;
    const auto acknowledgement = normalizedMap(variantMap(reply.arguments().first()));
    static const QSet<QString> keys{
        u"version"_s, u"requestId"_s,
        u"profileId"_s, u"state"_s};
    const auto version = unwrap(acknowledgement.value(u"version"_s));
    return hasExactKeys(acknowledgement, keys)
        && version.metaType().id() == QMetaType::UInt && version.toUInt() == 1
        && validUuid(acknowledgement.value(u"requestId"_s))
        && acknowledgement.value(u"requestId"_s).toString() == requestId
        && validUuid(acknowledgement.value(u"profileId"_s))
        && acknowledgement.value(u"profileId"_s).toString() == profileId
        && boundedText(acknowledgement.value(u"state"_s), 24, false)
        && QStringList{u"queued"_s, u"already-running"_s}
            .contains(acknowledgement.value(u"state"_s).toString());
}


QVariantMap projectMessage(QVariantMap message, const QString &profileId)
{
    const auto sender = message.take(u"sender"_s).toString().trimmed();
    const auto start = sender.lastIndexOf(u'<');
    const bool hasAddress = start >= 0 && sender.endsWith(u'>');
    const auto address = hasAddress ? sender.mid(start + 1, sender.size() - start - 2).trimmed() : sender;
    const auto name = hasAddress ? sender.left(start).trimmed() : QString{};
    message.insert(u"senderName"_s, name.isEmpty() ? address : name);
    message.insert(u"senderAddress"_s, address);
    if (isUnified(profileId)) {
        message.insert(u"profileId"_s, profileId);
        message.insert(u"folderId"_s, profileId);
    }
    return message;
}

bool validFormatting(const QVariantMap &values)
{
    const auto formatting = values.value(u"formatting"_s);
    return !formatting.isValid() || (formatting.typeId() == QMetaType::QString
        && !formatting.toString().isEmpty()
        && EmailFormatting::valid(values.value(u"plainBody"_s).toString(), formatting.toString()));
}

bool draftFields(const QVariantMap &values, bool full)
{
    return draftText(values.value(u"to"_s), 4096)
        && draftText(values.value(u"subject"_s), 998)
        && values.value(u"interrupted"_s).metaType().id() == QMetaType::Bool
        && (!full || (validFormatting(values) && draftText(values.value(u"cc"_s), 4096)
                      && draftText(values.value(u"bcc"_s), 4096)
                      && draftText(values.value(u"plainBody"_s), 1024 * 1024, true)));
}

bool validDraftTime(const QVariant &timestamp)
{
    return timestamp.metaType().id() == QMetaType::LongLong && timestamp.toLongLong() > 0
        && timestamp.toLongLong() <= 8640000000000000LL;
}

bool validDraft(const QVariantMap &values, bool full)
{
    const auto revision = values.value(u"revision"_s);
    const auto timestamp = values.value(u"updatedUtcMs"_s);
    const auto count = values.constFind(u"attachmentCount"_s);
    int fields = full ? 9 + int(values.contains(u"formatting"_s)) : 6;
    if (count != values.cend()) {
        if (count->metaType().id() != QMetaType::UInt || count->toUInt() > EmailAttachment::maxFiles)
            return false;
        ++fields;
    }
    return values.size() == fields && validUuid(values.value(u"draftId"_s))
        && draftFields(values, full) && unsignedInteger(revision)
        && revision.toULongLong() > 0 && revision.toULongLong() <= std::numeric_limits<qint64>::max()
        && validDraftTime(timestamp);
}

constexpr qint64 minuteMs = 60'000;
constexpr qint64 lastScheduleMs = 253402300799999LL; // Last millisecond of year 9999.

const QStringList &scheduleZones()
{
    static const auto zones = [] {
        QStringList result{u"UTC"_s};
        for (const auto &id : QTimeZone::availableTimeZoneIds()) {
            if (!id.isEmpty() && id.size() <= 128 && id != "UTC" && !id.contains(':'))
                result.append(QString::fromLatin1(id));
        }
        return result;
    }();
    return zones;
}

bool validSchedule(const QVariantMap &entry)
{
    const auto stamp = entry.value(u"scheduledUtcMs"_s);
    const auto zone = entry.value(u"timeZone"_s);
    return validUuid(entry.value(u"scheduleId"_s)) && validDraftTime(stamp)
        && stamp.toLongLong() <= lastScheduleMs && stamp.toLongLong() % minuteMs == 0
        && boundedText(zone, 128, false) && scheduleZones().contains(zone.toString())
        && boolean(entry.value(u"scheduleHeld"_s));
}

QString scheduleLabel(const QDateTime &when, const QString &zone)
{
    return EmailClient::tr("%1 · %2 (UTC%3)")
        .arg(when.toString(u"yyyy-MM-dd HH:mm"_s), zone, when.toString(u"ttt"_s));
}

QString outboxIssue(const QString &code)
{
    if (code == u"missing-recipients")
        return EmailClient::tr("Add at least one recipient in To, Cc or Bcc.");
    if (code == u"invalid-recipient")
        return EmailClient::tr("Complete or correct all addresses in To, Cc and Bcc.");
    if (code == u"duplicate-recipient")
        return EmailClient::tr("Remove duplicate addresses from To, Cc and Bcc.");
    if (code == u"missing-identity")
        return EmailClient::tr("Choose a From address for this account.");
    if (code == u"unavailable-identity")
        return EmailClient::tr("Sync this account to check the From address, then retry.");
    if (code == u"invalid-identity")
        return EmailClient::tr("This From address is no longer available. Return to drafts to choose another.");
    if (code == u"changed-binding")
        return EmailClient::tr("Account access changed. Return to drafts and review the sender again.");
    if (code == u"invalid-message")
        return EmailClient::tr("Check the addresses and attachments. Emaild couldn’t prepare this message.");
    if (code == u"changed-message")
        return EmailClient::tr("Return to drafts to review this message and its files again.");
    if (code == u"submission-temporary")
        return EmailClient::tr("The message was not accepted. Retry to recheck the saved message.");
    if (code == u"submission-rejected")
        return EmailClient::tr("Delivery was rejected. Return to drafts and review the addresses and content.");
    if (code == u"delivery-failed")
        return EmailClient::tr("Some recipients may not have received this message. Check your account before sending a new copy.");
    if (code == u"invalid-calendar-reply")
        return EmailClient::tr("Keep the original RSVP file, invited From address and organizer as the only recipient, or remove the RSVP file.");
    if (code == u"invalid-attachments")
        return EmailClient::tr("Check the saved attachments before trying again.");
    return EmailClient::tr("Check this message in Local drafts or the Outbox before trying again.");
}

std::optional<QVariantMap> outboxStatus(QVariantMap status, bool sendingEnabled = false)
{
    const auto state = status.value(u"state"_s);
    const auto issue = status.value(u"issue"_s);
    const auto send = status.take(u"canSend"_s);
    const auto check = status.take(u"canCheck"_s);
    if (status.size() != 3 || !validUuid(status.value(u"outboxId"_s))
        || !boundedText(state, 16, false) || !validErrorCode(issue)
        || !QStringList{u"queued"_s, u"retryable"_s, u"user-action"_s, u"unknown"_s, u"accepted"_s}.contains(state.toString())
        || (state == u"queued"_s && !issue.toString().isEmpty())
        || (issue == u"delivery-failed"_s && state != u"accepted"_s)
        || (send.isValid() && !boolean(send)) || (check.isValid() && !boolean(check))
        || (send.toBool() && (!sendingEnabled || state != u"queued"_s))
        || (check.toBool() && (!sendingEnabled || (state != u"unknown"_s && state != u"accepted"_s))))
        return std::nullopt;
    const bool canCancel = state != u"unknown"_s && state != u"accepted"_s;
    status.insert(u"canSend"_s, send.toBool());
    status.insert(u"canCheck"_s, check.toBool());
    status.insert(u"deliveryFailed"_s, issue == u"delivery-failed"_s);
    status.insert(u"canCancel"_s, canCancel);
    status.insert(u"canRetry"_s, canCancel && issue != u"changed-binding"_s
                  && issue != u"changed-message"_s && issue != u"submission-rejected"_s);
    if (!issue.toString().isEmpty())
        status[u"issue"_s] = outboxIssue(issue.toString());
    return status;
}

std::optional<QVariantMap> reviewedDraft(QVariantMap review, const QVariant &id, quint64 expected)
{
    const auto revision = review.value(u"revision"_s);
    const auto address = review.value(u"identityAddress"_s);
    const auto files = variantList(review.value(u"attachments"_s));
    if (review.size() != 9 + int(review.contains(u"formatting"_s)) || !validFormatting(review)
        || !validUuid(review.value(u"draftId"_s)) || review.value(u"draftId"_s) != id
        || !unsignedInteger(revision) || revision.toULongLong() != expected
        || !boundedText(address, 254) || (!address.toString().isEmpty() && !EmailIdentity::validAddress(address.toString()))
        || !draftText(review.value(u"subject"_s), 998) || !draftText(review.value(u"plainBody"_s), 1024 * 1024, true)
        || !draftText(review.value(u"to"_s), 4096) || !draftText(review.value(u"cc"_s), 4096)
        || !draftText(review.value(u"bcc"_s), 4096) || !files || files->size() > EmailAttachment::maxFiles
        || !EmailRecipients::validate(review.value(u"to"_s).toString(), review.value(u"cc"_s).toString(),
                                      review.value(u"bcc"_s).toString()).isEmpty())
        return std::nullopt;
    QVariantList attachments;
    uint total = 0;
    for (const auto &item : *files) {
        const auto file = normalizedMap(variantMap(item));
        const auto size = file.value(u"size"_s);
        const auto name = file.value(u"name"_s);
        if (file.size() != 2 || !boundedText(name, 255, false) || !EmailAttachment::validName(name.toString())
            || size.metaType().id() != QMetaType::UInt || size.toUInt() > EmailAttachment::maxFileBytes)
            return std::nullopt;
        total += size.toUInt();
        if (total > EmailAttachment::maxTotalBytes)
            return std::nullopt;
        attachments.append(file);
    }
    const auto body = review.value(u"plainBody"_s).toString();
    if (review.contains(u"formatting"_s) && body.size() <= 2048)
        review[u"styledPreview"_s] = EmailFormatting::render(body, review.value(u"formatting"_s).toString());
    review[u"attachments"_s] = attachments;
    review[u"revision"_s] = QString::number(expected);
    return review;
}

bool validSendReview(const QVariantMap &review, const QVariant &id)
{
    const auto count = review.value(u"attachmentCount"_s);
    const auto address = review.value(u"identityAddress"_s);
    const bool scheduled = review.contains(u"scheduleId"_s);
    return review.size() == (scheduled ? 12 : 8) && (!scheduled || validSchedule(review))
        && validUuid(review.value(u"outboxId"_s)) && review.value(u"outboxId"_s) == id
        && validUuid(review.value(u"confirmation"_s))
        && boundedText(address, 254, false) && EmailIdentity::validAddress(address.toString())
        && draftText(review.value(u"subject"_s), 998) && draftText(review.value(u"to"_s), 4096)
        && draftText(review.value(u"cc"_s), 4096) && draftText(review.value(u"bcc"_s), 4096)
        && count.metaType().id() == QMetaType::UInt && count.toUInt() <= EmailAttachment::maxFiles
        && EmailRecipients::validate(review.value(u"to"_s).toString(), review.value(u"cc"_s).toString(),
                                     review.value(u"bcc"_s).toString()).isEmpty();
}

bool submissionRequest(QStringView operation)
{
    return operation == u"sendOutbox" || operation == u"checkSubmission";
}

enum class DraftPage { Legacy, Query, Outbox };

std::optional<QVariantMap> draftPage(const QVariantMap &page, DraftPage kind, bool sendingEnabled)
{
    const auto items = variantList(page.value(u"items"_s));
    const auto more = page.value(u"hasMore"_s);
    if (page.size() != 2 || !items || items->size() > 50 || !boolean(more)
        || (more.toBool() && items->size() != 50))
        return std::nullopt;
    const bool queried = kind == DraftPage::Query;
    QVariantList drafts;
    QSet<QString> ids, outboxIds;
    for (const auto &item : *items) {
        auto summary = normalizedMap(variantMap(item));
        const auto id = summary.value(u"draftId"_s).toString();
        const auto created = queried ? summary.take(u"createdUtcMs"_s) : QVariant{};
        if (queried && (!validDraftTime(created) || !summary.contains(u"attachmentCount"_s)))
            return std::nullopt;
        std::optional<QVariantMap> status;
        if (kind == DraftPage::Outbox) {
            status = outboxStatus({{u"outboxId"_s, summary.take(u"outboxId"_s)},
                                   {u"state"_s, summary.take(u"state"_s)},
                                   {u"issue"_s, summary.take(u"issue"_s)},
                                   {u"canSend"_s, summary.take(u"canSend"_s)},
                                   {u"canCheck"_s, summary.take(u"canCheck"_s)}}, sendingEnabled);
            if (!status || !summary.contains(u"attachmentCount"_s))
                return std::nullopt;
            if (summary.contains(u"scheduleId"_s)) {
                if (!validSchedule(summary) || !status->value(u"canCancel"_s).toBool()
                    || (status->value(u"state"_s) != u"queued"_s && !summary.value(u"scheduleHeld"_s).toBool()))
                    return std::nullopt;
                for (const auto &key : {u"scheduleId"_s, u"scheduledUtcMs"_s, u"timeZone"_s, u"scheduleHeld"_s})
                    status->insert(key, summary.take(key));
                status->insert(u"canRetry"_s, false);
            }
            if (summary.contains(u"activity"_s)) {
                const auto activity = summary.take(u"activity"_s);
                if (!boundedText(activity, 8, false) || (activity != u"sending"_s && activity != u"checking"_s)
                    || status->value(u"canCheck"_s).toBool() || status->value(u"canSend"_s).toBool())
                    return std::nullopt;
                status->insert(u"activity"_s, activity);
                status->insert(u"canRetry"_s, false);
                status->insert(u"canCancel"_s, false);
            }
            const auto entry = status->value(u"outboxId"_s).toString();
            if (outboxIds.contains(entry))
                return std::nullopt;
            outboxIds.insert(entry);
        }
        if (!validDraft(summary, false) || ids.contains(id))
            return std::nullopt;
        ids.insert(id);
        const auto revision = summary.take(u"revision"_s);
        if (queried)
            summary.insert(u"createdUtcMs"_s, created);
        if (kind != DraftPage::Legacy)
            summary.insert(u"revision"_s, revision.toString());
        if (status)
            summary.insert(*status);
        drafts.append(summary);
    }
    return QVariantMap{{kind == DraftPage::Outbox ? u"items"_s : u"drafts"_s, drafts}, {u"hasMore"_s, more}};
}

std::optional<QVariantMap> selectedRevisions(const QVariant &selection)
{
    if (selection.metaType().id() != QMetaType::QVariantMap)
        return std::nullopt;
    auto revisions = selection.toMap();
    if (revisions.isEmpty() || revisions.size() > 50)
        return std::nullopt;
    for (auto it = revisions.begin(); it != revisions.end(); ++it) {
        const auto revision = it->toULongLong();
        if (!validUuid(it.key()) || it->metaType().id() != QMetaType::QString
            || !revision || revision > std::numeric_limits<qint64>::max()
            || it->toString() != QString::number(revision))
            return std::nullopt;
        it.value() = QVariant::fromValue(revision);
    }
    return revisions;
}

// QML represents offsets as JavaScript numbers. Use exact integers on the wire.
bool normalizeSignatureRange(QVariantMap &fields)
{
    if (!fields.contains(u"signatureRange"_s))
        return true;
    auto range = variantMap(fields.value(u"signatureRange"_s));
    for (auto &value : range) {
        if (value.typeId() == QMetaType::Double && value.toDouble() == value.toInt())
            value = value.toInt();
    }
    if (!validUuid(fields.value(u"identityId"_s))
        || !EmailSignature::validRange(range, fields.value(u"plainBody"_s).toString()))
        return false;
    fields.insert(u"signatureRange"_s, range);
    return true;
}

std::optional<QVariantMap> openDraft(EmailAttachments &attachments, const QString &scope,
                                     const QString &draftId, const QVariant &reply)
{
    auto draft = normalizedMap(variantMap(reply));
    // Older engines omit both fields. A partial response must never turn
    // into a successful edit of a draft with its attachments stripped.
    if (draft.contains(u"attachments"_s) != draft.contains(u"attachmentCount"_s))
        return std::nullopt;
    QVariantMap thread;
    if (draft.contains(u"inReplyTo"_s) || draft.contains(u"references"_s)) {
        thread.insert(u"inReplyTo"_s, draft.take(u"inReplyTo"_s));
        thread.insert(u"references"_s, draft.take(u"references"_s));
    }
    const auto marker = draft.take(u"signatureRange"_s);
    const auto range = normalizedMap(variantMap(marker));
    if (marker.isValid() && (!validUuid(draft.value(u"identityId"_s))
        || !EmailSignature::validRange(range, draft.value(u"plainBody"_s).toString())))
        return std::nullopt;
    const auto identity = draft.take(u"identityId"_s);
    const auto address = draft.take(u"identityAddress"_s);
    if ((identity.isValid() || address.isValid()) &&
        (!validUuid(identity) || !boundedText(address, 254, false) || !EmailIdentity::validAddress(address.toString())))
        return std::nullopt;
    const auto payload = draft.take(u"attachments"_s);
    if (!validDraft(draft, true) || draft.value(u"draftId"_s).toString() != draftId)
        return std::nullopt;
    QVariantList files;
    if (draft.contains(u"attachmentCount"_s)) {
        const auto items = variantList(payload);
        if (!items || items->size() != draft.take(u"attachmentCount"_s).toUInt())
            return std::nullopt;
        for (const auto &item : *items)
            files.append(normalizedMap(variantMap(item)));
    }
    if (!attachments.restore(scope, draftId, files, thread))
        return std::nullopt;
    if (identity.isValid()) {
        draft.insert(u"identityId"_s, identity);
        draft.insert(u"identityAddress"_s, address);
    }
    if (marker.isValid())
        draft.insert(u"signatureRange"_s, range);
    draft.remove(u"updatedUtcMs"_s);
    draft[u"revision"_s] = QString::number(draft.value(u"revision"_s).toULongLong());
    return draft;
}

} // namespace

EmailClient::EmailClient(QObject *parent)
    : EmailClient(QDBusConnection::sessionBus(), parent)
{
}

EmailClient::EmailClient(QDBusConnection connection, QObject *parent, EngineVerifier verifyEngine,
                         CalendarWriter calendarWriter)
    : QObject(parent), connection_(std::move(connection)), verifyEngine_(std::move(verifyEngine))
{
    calendarPreferences_ = mailCalendarPreferences();
    calendarWriter_ = calendarWriter ? std::move(calendarWriter) : writeLocalConfirmation;
    setCalendarDestinations({});
    received_.setReplyIdentities([this](const QString &message, const QVariantMap &options) {
        return invitedIdentities(message, options);
    });
    received_.setCalendarBinding([this](const QVariantMap &event, const QString &id, bool external) {
        return bindCalendarProposal(event, id, external);
    });
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state != Qt::ApplicationActive)
                return;
            received_.refreshCalendarStatus();
            if (!calendarDraft_.isEmpty())
                emit readingChanged();
        });
    }
    sendTimer_.setSingleShot(true);
    sendTimer_.setTimerType(Qt::PreciseTimer);
    connect(&sendTimer_, &QTimer::timeout, this, &EmailClient::updateSendCountdown);
    if (!verifyEngine_) {
        verifyEngine_ = [](const QDBusConnection &bus, const QString &owner) {
            return isSessionBusPeer(bus, owner, "hyprshelld-emaild.service", HYPRSHELLD_EMAILD_INSTALL_PATH);
        };
    }
}

void EmailClient::start()
{
    if (started_)
        return;
    started_ = true;
    // The application checks component availability before calling start().
    // Engine owner changes must not trigger a read while that check is pending.
    auto *watcher = new QDBusServiceWatcher(QString::fromLatin1(service), connection_,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &owner) {
            ++ownerGeneration_;
            ++refreshSerial_;
            const bool failedSave = saving_;
            refreshing_ = false;
            refreshQueued_ = false;
            saving_ = false;
            preserveSaveError_ = false;
            available_ = false;
            authorityAvailable_ = true;
            state_.clear();
            revision_ = 0;
            preferences_.clear();
            profiles_.clear();
            draftBindings_.clear();
            verifiedOwner_.clear();
            clearMail();
            notice_.clear();
            error_ = owner.isEmpty()
                ? tr("Emaild is unavailable. Reload status when it reconnects.")
                : QString();
            cancelUnavailableDraft();
            emit changed();
            if (failedSave)
                emit saveFailed();
            if (!owner.isEmpty())
                refresh();
        });
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), QStringLiteral("SyncStatusChanged"),
        this, SLOT(loadSyncStatus()));
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), QStringLiteral("SnapshotChanged"),
        this, SLOT(snapshotChanged(qulonglong)));
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), u"OutboxChanged"_s, this, SLOT(outboxUpdated(QDBusMessage)));
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), u"SnoozedChanged"_s, this, SLOT(snoozedUpdated(QDBusMessage)));
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), QStringLiteral("AuthorityChanged"),
        this, SLOT(authorityChanged(bool)));
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), QStringLiteral("MailboxChanged"),
        this, SLOT(mailboxChanged(QString,QString,QString)));
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), u"AttachmentProgress"_s,
        this, SLOT(attachmentProgress(QString,int)));
    refresh();
}

QObject *EmailClient::spelling()
{
    if (!spelling_)
        spelling_ = new EmailSpelling(this);
    return spelling_;
}

QString EmailClient::density() const
{
    return preferences_.value(QStringLiteral("messageListDensity"),
        QStringLiteral("comfortable")).toString();
}

QString EmailClient::readingPane() const
{
    return preferences_.value(QStringLiteral("readingPane"),
        QStringLiteral("right")).toString();
}

int EmailClient::undoSendSeconds() const
{
    return preferences_.value(u"undoSendSeconds"_s, 10).toInt();
}

bool EmailClient::attachmentReminders() const
{
    return preferences_.value(u"attachmentReminders"_s, true).toBool();
}

QString EmailClient::notice() const
{
    if (ready() && !authorityAvailable_)
        return tr("Emaild is read-only until the configuration service reconnects.");
    if (isUnified(selectedProfileId_) && selectedProfileId_ != snoozedMailbox
        && syncStates_.values().contains(u"degraded"_s))
        return tr("Some accounts could not sync. Check the affected connections in Online Accounts.");
    const auto hasState = [&](const QString &state) {
        return isUnified(selectedProfileId_) ? syncStates_.values().contains(state)
                                             : syncStates_.value(selectedProfileId_) == state;
    };
    if (hasState(u"more-mail"_s))
        return tr("More mail remains to be fetched. The next check will continue.");
    if (hasState(u"catching-up"_s))
        return tr("Checking more mail…");
    return notice_.isEmpty() ? mailboxNotice_ : notice_;
}

void EmailClient::refresh()
{
    if (!started_)
        return;
    if (refreshing_ || saving_ || syncSave_) {
        refreshQueued_ = true;
        return;
    }
    refreshQueued_ = false;
    refreshing_ = true;
    if (!preserveSaveError_)
        error_.clear();
    emit changed();
    const auto ownerGeneration = ownerGeneration_;
    const auto requestSerial = ++refreshSerial_;
    auto call = QDBusMessage::createMethodCall(QString::fromLatin1(service),
        QString::fromLatin1(path), QString::fromLatin1(interface),
        QStringLiteral("GetSnapshot"));
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, ownerGeneration, requestSerial] {
            const auto reply = watcher->reply();
            watcher->deleteLater();
            refreshFinished(reply, ownerGeneration, requestSerial);
        });
}

void EmailClient::refreshFinished(const QDBusMessage &reply,
                                  const quint64 ownerGeneration,
                                  const quint64 requestSerial)
{
    if (ownerGeneration != ownerGeneration_ || requestSerial != refreshSerial_)
        return;
    refreshing_ = false;
    if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().size() != 1) {
        invalidate(tr("Emaild is unavailable. Reload status when it reconnects."));
    } else {
        const auto snapshot = variantMap(reply.arguments().first());
        if (!applySnapshot(snapshot))
            invalidate(tr("Emaild returned incompatible status. Update the application and background service together."));
    }
    cancelUnavailableDraft();
    emit changed();
    if (refreshQueued_) {
        refreshQueued_ = false;
        refresh();
    }
}

bool EmailClient::applySnapshot(const QVariantMap &snapshot)
{
    static const QSet<QString> keys{
        QStringLiteral("version"), QStringLiteral("revision"), QStringLiteral("state"),
        QStringLiteral("quiesceGeneration"), QStringLiteral("mailState"),
        QStringLiteral("preferences"), QStringLiteral("profiles")};
    const auto version = unwrap(snapshot.value(QStringLiteral("version")));
    const auto revision = unwrap(snapshot.value(QStringLiteral("revision")));
    const auto state = unwrap(snapshot.value(QStringLiteral("state")));
    const auto quiesceGeneration = unwrap(snapshot.value(QStringLiteral("quiesceGeneration")));
    const auto mailState = unwrap(snapshot.value(QStringLiteral("mailState")));
    const auto preferences = normalizedMap(variantMap(snapshot.value(QStringLiteral("preferences"))));
    const auto profileValues = variantList(snapshot.value(QStringLiteral("profiles")));
    if (!hasExactKeys(snapshot, keys)
        || version.metaType().id() != QMetaType::UInt || version.toUInt() != 1
        || revision.metaType().id() != QMetaType::ULongLong
        || revision.toULongLong() == 0 || revision.toULongLong() < revision_
        || quiesceGeneration.metaType().id() != QMetaType::ULongLong
        || state.metaType().id() != QMetaType::QString
        || !QStringList{QStringLiteral("ready"), QStringLiteral("quiesced")}.contains(state.toString())
        || (state.toString() == QStringLiteral("quiesced")) != (quiesceGeneration.toULongLong() != 0)
        || mailState.metaType().id() != QMetaType::QString
        || !QStringList{u"not-synchronized"_s, u"synchronizing"_s, u"metadata-available"_s}.contains(mailState.toString())
        || !validPreferences(preferences) || !profileValues || profileValues->size() > 64)
        return false;

    QHash<QString, QVariantMap> directories;
    QVariantList projectedProfiles;
    QHash<QString, QVariantList> draftBindings;
    QHash<QString, QString> mailboxScopes;
    projectedProfiles.reserve(profileValues->size());
    QSet<QString> ids;
    bool hasActiveProfile = false;
    bool needsAttention = false;
    for (const auto &value : *profileValues) {
        const auto profile = normalizedMap(variantMap(value));
        if (!validProfile(profile))
            return false;
        const auto profileId = profile.value(QStringLiteral("profileId")).toString();
        if (ids.contains(profileId))
            return false;
        ids.insert(profileId);
        const auto health = profile.value(QStringLiteral("storageHealth")).toString();
        const auto activation = profile.value(QStringLiteral("activationState")).toString();
        hasActiveProfile = hasActiveProfile || activation == QStringLiteral("active");
        needsAttention = needsAttention || health != QStringLiteral("ready")
            || activation == QStringLiteral("pause-unconfirmed");
        const auto status = health != QStringLiteral("ready")
            ? tr("Local mail storage needs attention")
            : activation == QStringLiteral("paused")
            ? tr("Paused in Online Accounts")
            : activation == QStringLiteral("pause-unconfirmed")
            ? tr("Pause needs attention")
            : !authorityAvailable_ ? tr("Waiting for service")
            : tr("Ready to sync");
        QString scope;
        if (state.toString() == u"ready" && activation == u"active" && health == u"ready") {
            const auto receipt = profile.value(u"bindingReceipt"_s).toString();
            const auto generation = profile.value(u"generation"_s);
            scope = draftScope(profileId, receipt, generation.toULongLong());
            draftBindings.insert(scope, {profileId, receipt, generation});
        }
        const bool syncEligible = !scope.isEmpty() && authorityAvailable_;
        if (syncEligible)
            mailboxScopes.insert(profileId, scope);
        // The mailbox scope survives a revoked background grant. Discard
        // its old schedule and any in-flight pre-revocation status.
        if (syncEligible && !profile.value(u"backgroundEnabled"_s).toBool()) {
            syncStatus_.remove(scope);
            syncStatusCall_ = nullptr;
        }
        const auto adapter = profile.value(u"adapterKind"_s).toString();
        if (syncEligible && EmailIdentity::supported(adapter))
            directories.insert(scope, directories_.value(scope));
        const auto sendingProvider = !syncEligible ? QString{}
            : adapter == u"imap-smtp" ? u"SMTP"_s
            : adapter == u"proton-mail-bridge" ? u"Proton Mail Bridge"_s
            : adapter == u"microsoft-graph-mail" ? u"Microsoft"_s
            : adapter == u"gmail-api" ? u"Gmail"_s
            : adapter == u"fastmail-jmap-mail" ? u"Fastmail"_s : QString{};
        projectedProfiles.push_back(QVariantMap{
            {u"unified"_s, false}, {u"syncEligible"_s, syncEligible}, {u"syncing"_s, false},
            {QStringLiteral("profileId"), profileId},
            {u"colorSlot"_s, accountColor(profileId, profile.value(u"colorSlot"_s, u"auto"_s).toString())},
            {QStringLiteral("draftScope"), scope},
            {u"sendingProvider"_s, sendingProvider},
            {u"conversationView"_s, profile.value(u"conversationView"_s, preferences.value(u"conversationView"_s))},
            {u"junkMethod"_s, adapter == u"gmail-api" ? u"gmail"_s
                : adapter == u"fastmail-jmap-mail" ? u"fastmail"_s
                : adapter == u"microsoft-graph-mail" ? u"microsoft"_s : u"move"_s},
            {u"backgroundEnabled"_s, syncEligible && profile.value(u"backgroundEnabled"_s).toBool()},
            {QStringLiteral("accountName"), profile.value(QStringLiteral("displayName"))},
            {QStringLiteral("statusText"), status},
            {QStringLiteral("unread"), 0}});
    }
    if (!mailboxScopes.isEmpty()) {
        const auto master = [](const QString &role, const QString &title) {
            return QVariantMap{
                {u"profileId"_s, u"unified-"_s + role}, {u"accountName"_s, title},
                {u"draftScope"_s, QString{}}, {u"statusText"_s, QString{}},
                {u"unified"_s, true}, {u"role"_s, role},
                {u"syncEligible"_s, role != u"snoozed"}, {u"syncing"_s, false}, {u"unread"_s, 0}};
        };
        const QVariantList combined{master(u"inbox"_s, tr("All Inboxes")),
            master(u"sent"_s, tr("All Sent")), master(u"trash"_s, tr("All Trash")),
            master(u"junk"_s, tr("All Junk")), master(u"snoozed"_s, tr("Snoozed"))};
        // A single account still opens directly, including its local drafts.
        if (mailboxScopes.size() == 1)
            projectedProfiles.append(combined);
        else
            projectedProfiles = combined + projectedProfiles;
    }
    // Retain selection across preference and draft updates, never across
    // account replacement or loss of the exact authorization generation.
    const bool scopesChanged = mailboxScopes_ != mailboxScopes;
    if (scopesChanged) {
        if (!mailboxOptionsScope_.isEmpty() && !mailboxScopes.values().contains(mailboxOptionsScope_))
            resetMailboxOptions();
        resetSmartMailboxes();
        syncStatus_.clear();
        syncStatusCall_ = nullptr;
        loadSearchFolders({});
        searchHistory_.clear();
        undoGroups_.clear();
        for (auto it = mailboxScopes_.cbegin(); it != mailboxScopes_.cend(); ++it) {
            if (mailboxScopes.value(it.key()) != it.value()) {
                syncQueue_.removeIf([&](const auto &job) { return job.profile == it.key(); });
                lastFolders_.remove(it.key());
                syncRequests_.remove(it.key());
                syncStates_.remove(it.key());
            }
        }
        if (searchActive() || isUnified(selectedProfileId_)
            || mailboxScopes_.value(selectedProfileId_) != mailboxScopes.value(selectedProfileId_))
            clearSelection();
    }
    if (!ids.contains(selectedProfileId_) && !(isUnified(selectedProfileId_) && !mailboxScopes.isEmpty()))
        selectedProfileId_ = projectedProfiles.value(0).toMap().value(u"profileId"_s).toString();
    mailboxScopes_ = std::move(mailboxScopes);
    const auto recentScope = recipientHistory_.value(u"scope"_s).toString();
    if (!recentScope.isEmpty() && !mailboxScopes_.values().contains(recentScope))
        releaseRecipientHistory(recentScope);
    available_ = true;
    state_ = state.toString();
    revision_ = revision.toULongLong();
    preferences_ = preferences;
    profiles_ = std::move(projectedProfiles);
    draftBindings_ = std::move(draftBindings);
    directories_ = std::move(directories);
    identityCalls_.removeIf([&](auto it) { return !directories_.contains(it.key()); });
    dispatchSync();
    if (!preserveSaveError_)
        error_.clear();
    if (!ready())
        notice_ = tr("Emaild is preparing to turn off. Local mail is unchanged.");
    else if (needsAttention)
        notice_ = tr("One or more accounts need attention. Check each account’s status.");
    else if (profiles_.isEmpty() || hasActiveProfile)
        notice_.clear();
    else
        notice_ = tr("Email access is paused in Online Accounts. Resume access to view saved mail.");
    const bool readable = mailboxScopes_.contains(selectedProfileId_) || isUnified(selectedProfileId_);
    const bool activeReader = !reading_.isEmpty() && (isUnified(selectedProfileId_)
        ? syncStates_.values().contains(u"catching-up"_s)
        : syncStates_.value(selectedProfileId_) == u"catching-up");
    if (available() && !awaitingOlder_ && readable && !activeReader)
        loadMailbox(selectedFolderId_);
    // A paused selection need not prevent loading another active account's
    // preferences. A failed verification on a readable mailbox still wins.
    if (available() && !mailboxScopes_.isEmpty() && (!verifiedOwner_.isEmpty() || (!readable && verifyOwner()))) {
        for (const auto &scope : directories_.keys())
            loadIdentities(scope);
        if (scopesChanged)
            reloadSmartMailboxes();
    }
    loadSyncStatus();
    return true;
}

QVariantList EmailClient::profiles() const
{
    auto result = profiles_;
    for (auto &entry : result) {
        auto profile = entry.toMap();
        if (profile.value(u"unified"_s).toBool())
            continue;
        const auto scope = profile.value(u"draftScope"_s).toString();
        profile.insert(u"identityState"_s, directories_.contains(scope) ? u"unknown"_s : u"unsupported"_s);
        profile.insert(directories_.value(scope));
        if (profile.value(u"backgroundEnabled"_s).toBool())
            profile.insert(syncStatus_.value(scope));
        entry = profile;
    }
    return result;
}

void EmailClient::loadSyncStatus()
{
    if (!available() || !authorityAvailable_ || syncSave_
        || !std::ranges::any_of(profiles_, [](const QVariant &item) {
            return item.toMap().value(u"backgroundEnabled"_s).toBool();
        }) || verifiedOwner_.isEmpty())
        return;
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"GetInboxPreferences"_s);
    call.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    syncStatusCall_ = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        watcher->deleteLater();
        if (syncStatusCall_ != watcher)
            return;
        syncStatusCall_ = nullptr;
        QHash<QString, QVariantMap> status;
        QStringList open;
        QString openProfile;
        const auto reply = watcher->reply();
        const auto rows = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            ? variantMap(reply.arguments().first()) : QVariantMap{};
        for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
            auto row = normalizedMap(variantMap(it.value()));
            const auto scope = mailboxScopes_.value(it.key());
            const auto binding = draftBindings_.value(scope);
            const auto receipt = row.take(u"bindingReceipt"_s);
            const auto generation = row.take(u"generation"_s);
            const auto request = row.take(u"openRequest"_s);
            const auto interval = row.value(u"syncInterval"_s);
            if (scope.isEmpty() || binding.size() != 3 || binding.at(1) != receipt
                || generation.typeId() != QMetaType::ULongLong || binding.at(2) != generation
                || row.size() != 9 || interval.typeId() != QMetaType::UInt
                || !QList<uint>{0, 5, 15, 30, 60}.contains(interval.toUInt())
                || !boolean(row.value(u"allowMetered"_s)) || !boolean(row.value(u"pauseOnBattery"_s))
                || !boolean(row.value(u"notificationsEnabled"_s))
                || !boolean(row.value(u"notificationsAvailable"_s))
                || !QStringList{u"count"_s, u"sender"_s, u"subject"_s, u"message"_s}
                        .contains(row.value(u"notificationPreview"_s).toString())
                || row.value(u"newMessages"_s).typeId() != QMetaType::UInt
                || row.value(u"lastSyncUtcMs"_s).typeId() != QMetaType::LongLong
                || !boundedText(row.value(u"backgroundState"_s), 32, false))
                continue;
            if (row.value(u"notificationsEnabled"_s).toBool() && boundedOpaqueIdList(request)
                && request.toStringList().size() == 3) {
                open = request.toStringList();
                openProfile = it.key();
            }
            status.insert(scope, row);
        }
        if (status != syncStatus_) {
            syncStatus_ = std::move(status);
            emit changed();
        }
        if (!open.isEmpty() && open.first() != handledNotification_) {
            handledNotification_ = open.first();
            emit notificationRequested(openProfile, mailboxScopes_.value(openProfile),
                                       open.at(1), open.at(2));
        }
    });
}

void EmailClient::resetMailboxOptions()
{
    mailboxOptionsCall_ = nullptr;
    mailboxOptionsScope_.clear();
    mailboxOptions_.clear();
    mailboxOptionsError_.clear();
    emit mailboxOptionsChanged();
}

void EmailClient::requestMailboxOptions(const QString &scope)
{
    if (mailboxOptionsBusy() && !mailboxOptions_.isEmpty())
        return;
    if (scope.isEmpty()) {
        resetMailboxOptions();
        return;
    }
    mailboxOptionsCall_ = nullptr;
    mailboxOptions_.clear();
    submitMailboxOptions(scope, 0, {});
}

void EmailClient::saveMailboxOptions(const QString &scope, qulonglong revision, const QVariantMap &options)
{
    if (mailboxOptionsBusy())
        return;
    auto changes = options;
    if (scope != mailboxOptionsScope_ || !revision || revision >= std::numeric_limits<qint64>::max()
        || mailboxOptions_.value(u"revision"_s).toULongLong() != revision
        || !normalizeMailboxOptions(changes, true) || !matchesMailboxOptions(mailboxOptions_, changes, false)) {
        mailboxOptionsError_ = tr("Check the account, folders and mailbox settings before saving.");
        emit mailboxOptionsChanged();
        return;
    }
    submitMailboxOptions(scope, revision, changes);
}

void EmailClient::submitMailboxOptions(const QString &scope, qulonglong revision, const QVariantMap &changes)
{
    const auto binding = draftBindings_.value(scope);
    mailboxOptionsScope_ = scope;
    if (!available() || binding.size() != 3 || mailboxScopes_.value(binding.first().toString()) != scope
        || !verifyOwner()) {
        mailboxOptionsError_ = tr("Mailbox settings are unavailable. Check account access.");
        emit mailboxOptionsChanged();
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), revision ? u"SetMailboxOptions"_s : u"GetMailboxOptions"_s);
    call.setArguments(revision ? binding + QVariantList{revision, changes} : binding);
    call.setAutoStartService(false);
    mailboxOptionsError_.clear();
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    mailboxOptionsCall_ = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, scope, binding, revision, changes] {
        watcher->deleteLater();
        if (mailboxOptionsCall_ != watcher)
            return;
        mailboxOptionsCall_ = nullptr;
        if (!available() || draftBindings_.value(scope) != binding) {
            resetMailboxOptions();
            return;
        }
        const auto reply = watcher->reply();
        auto page = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            ? normalizedMap(variantMap(reply.arguments().first())) : QVariantMap{};
        if (!normalizeMailboxOptions(page, false) || page.value(u"profileId"_s) != binding.first()
            || (revision && (page.value(u"revision"_s).toULongLong() != revision + 1
                             || !matchesMailboxOptions(page, changes, true)))) {
            if (reply.errorName() == u"org.hyprshelld.Email1.Error.RevisionConflict")
                mailboxOptionsError_ = tr("The account or folders changed. Reopen mailbox options before saving.");
            else
                mailboxOptionsError_ = revision ? tr("Could not confirm the changes. Reopen mailbox options to check.")
                    : tr("Could not load mailbox settings. Try again.");
            emit mailboxOptionsChanged();
            return;
        }
        page.insert(u"scope"_s, scope);
        mailboxOptions_ = std::move(page);
        if (changes.value(u"clearCache"_s).toBool()
            && messageSources_.value(reading_.value(u"messageId"_s).toString()).profile == binding.first().toString())
            clearReading();
        emit mailboxOptionsChanged();
        if (revision) {
            emit mailboxOptionsSaved();
            refresh();
        }
    });
    emit mailboxOptionsChanged();
}

void EmailClient::failSyncSettings()
{
    syncSettingsError_ = tr("Could not save this schedule. Check background access and try again.");
    emit changed();
    emit syncSettingsSaveFailed();
}

void EmailClient::saveSyncSettings(const QString &profileId, int interval,
                                   bool allowMetered, bool pauseOnBattery,
                                   bool notificationsEnabled, const QString &notificationPreview)
{
    const auto scope = mailboxScopes_.value(profileId);
    const auto binding = draftBindings_.value(scope);
    if (!available() || !authorityAvailable_ || syncSave_ || refreshing_ || saving_
        || (notificationsEnabled && !interval)
        || !QStringList{u"count"_s, u"sender"_s, u"subject"_s, u"message"_s}.contains(notificationPreview)
        || !syncStatus_.contains(scope) || !QList<int>{0, 5, 15, 30, 60}.contains(interval)
        || binding.size() != 3 || !verifyOwner()) {
        failSyncSettings();
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"SetInboxPreferences"_s);
    call.setAutoStartService(false);
    call.setArguments(binding + QVariantList{uint(interval), allowMetered, pauseOnBattery,
                                            notificationsEnabled, notificationPreview});
    syncStatusCall_ = nullptr;
    syncSettingsError_.clear();
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    syncSave_ = watcher;
    emit changed();
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, scope, binding, interval, allowMetered, pauseOnBattery,
             notificationsEnabled, notificationPreview] {
        watcher->deleteLater();
        if (syncSave_ != watcher)
            return;
        syncSave_ = nullptr;
        const auto reply = watcher->reply();
        const auto next = reply.arguments().value(0);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
            || next.typeId() != QMetaType::ULongLong || next.toULongLong() < revision_
            || binding != draftBindings_.value(scope)) {
            failSyncSettings();
        } else {
            revision_ = next.toULongLong();
            auto &status = syncStatus_[scope];
            status.insert(u"syncInterval"_s, uint(interval));
            status.insert(u"allowMetered"_s, allowMetered);
            status.insert(u"pauseOnBattery"_s, pauseOnBattery);
            status.insert(u"notificationsEnabled"_s, notificationsEnabled);
            status.insert(u"notificationPreview"_s, notificationPreview);
            emit changed();
            emit syncSettingsSaved();
        }
        refresh();
    });
}

void EmailClient::releaseRecipientHistory(const QString &scope)
{
    if (recipientHistory_.isEmpty() || recipientHistory_.value(u"scope"_s) != scope)
        return;
    recipientCall_ = nullptr;
    recipientHistory_.clear();
    emit recipientHistoryChanged();
}

void EmailClient::requestRecipientHistory(const QString &scope, const QString &action, const QString &address)
{
    // Only the active composer or management dialog holds a list. Matching
    // happens locally, so neither typed text nor exclusions cross the bus.
    const auto binding = draftBindings_.value(scope);
    const bool reading = action == u"load";
    const bool forget = action == u"forget";
    const bool valid = forget ? !address.isEmpty() && EmailRecipients::mailbox(address).address == address
        : address.isEmpty() && (reading || action == u"clear" || action == u"enable" || action == u"disable");
    if (!reading && (recipientCall_ || recipientHistory_.value(u"scope"_s) != scope))
        return;
    recipientCall_ = nullptr;
    recipientHistory_ = {{u"scope"_s, scope}, {u"enabled"_s, false}, {u"recipients"_s, QStringList{}},
                         {u"busy"_s, false}, {u"error"_s, QString{}}};
    if (!valid || !available() || binding.size() != 3 || mailboxScopes_.value(binding[0].toString()) != scope
        || !verifyOwner()) {
        recipientHistory_[u"error"_s] = tr("Recent recipients are unavailable. Check the selected account.");
        emit recipientHistoryChanged();
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), reading ? u"GetRecipientHistory"_s : u"UpdateRecipientHistory"_s);
    call.setAutoStartService(false);
    call.setArguments(reading ? binding : binding + QVariantList{action, address});
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    recipientCall_ = watcher;
    recipientHistory_[u"busy"_s] = true;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, scope, binding, action, address] {
        watcher->deleteLater();
        if (recipientCall_ != watcher)
            return;
        recipientCall_ = nullptr;
        if (!available() || draftBindings_.value(scope) != binding) {
            releaseRecipientHistory(scope);
            return;
        }
        const auto reply = watcher->reply();
        const auto history = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            ? normalizedMap(variantMap(reply.arguments().first())) : QVariantMap{};
        recipientHistory_[u"busy"_s] = false;
        if (validRecipientHistory(history, binding.first().toString(), action, address)) {
            recipientHistory_[u"enabled"_s] = history.value(u"enabled"_s);
            recipientHistory_[u"recipients"_s] = history.value(u"recipients"_s);
        } else {
            recipientHistory_[u"error"_s] = action == u"load"
                ? tr("Couldn’t load recent recipients. Try again.")
                : tr("Couldn’t confirm the change. Reload recent recipients before trying again.");
        }
        emit recipientHistoryChanged();
    });
    emit recipientHistoryChanged();
}

void EmailClient::loadIdentities(const QString &scope)
{
    if (!available() || !directories_.contains(scope) || verifiedOwner_.isEmpty())
        return;
    const auto binding = draftBindings_.value(scope);
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"GetIdentities"_s);
    call.setAutoStartService(false);
    call.setArguments(binding);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    identityCalls_.insert(scope, watcher);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, scope, binding, watcher] {
        watcher->deleteLater();
        if (identityCalls_.value(scope) != watcher)
            return;
        identityCalls_.remove(scope);
        if (!available() || draftBindings_.value(scope) != binding || !directories_.contains(scope))
            return;
        const auto reply = watcher->reply();
        auto directory = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            ? identityDirectory(reply.arguments().first(), binding.first().toString()) : QVariantMap{};
        if (directory.isEmpty())
            directory.insert(u"identityState"_s, u"unavailable"_s);
        directories_.insert(scope, directory);
        if (reading_.value(u"sourceScope"_s) == scope)
            emit readingChanged();
        emit changed();
    });
}

QString EmailClient::replyIdentityId() const
{
    if (!replySource_)
        return {};
    const auto directory = directories_.value(reading_.value(u"sourceScope"_s).toString());
    QHash<QString, QString> ids;
    for (const auto &entry : directory.value(u"identities"_s).toList()) {
        const auto sender = entry.toMap();
        ids.insert(sender.value(u"address"_s).toString().toLower(), sender.value(u"id"_s).toString());
    }
    return ids.value(ReplyMessage::matchingAddress(*replySource_, ids.keys()),
                     directory.value(u"suggestedIdentityId"_s).toString());
}

void EmailClient::setCalendarDestinations(const QVariantList &sources)
{
    QVariantList destinations{QVariantMap{{u"id"_s, u"local"_s}, {u"name"_s, tr("On this computer")}}};
    for (const auto &item : sources) {
        const auto source = item.toMap();
        const auto id = source.value(u"sourceId"_s).toString();
        if (!validUuid(id) || source.value(u"retained"_s).toBool() || source.value(u"status"_s) != u"online"_s)
            continue;
        const auto name = tr("%1 · %2").arg(source.value(u"accountName"_s).toString(), source.value(u"name"_s).toString());
        destinations.append(QVariantMap{{u"id"_s, id}, {u"name"_s, name}});
    }
    if (destinations != calendarDestinations_) {
        calendarDestinations_ = std::move(destinations);
        emit calendarDestinationsChanged();
    }
}

bool EmailClient::saveCalendarPreferences(const QVariantMap &options)
{
    const auto id = options.value(u"destination"_s);
    if (!available() || (id != calendarPreferences_.value(u"destination"_s)
        && std::ranges::none_of(calendarDestinations_, [&](const QVariant &row) {
            return row.toMap().value(u"id"_s) == id;
        })) || !saveMailCalendarPreferences(options))
        return false;
    calendarPreferences_ = options;
    ++calendarGeneration_;
    calendarDraft_.clear();
    reading_.remove(u"calendarSuggestion"_s);
    reading_.remove(u"calendarBusy"_s);
    reading_.remove(u"calendarError"_s);
    reading_.remove(u"calendarStatus"_s);
    emit calendarPreferencesChanged();
    emit readingChanged();
    // Enabling automatic additions never acts on the message behind Preferences.
    detectCalendarSuggestion(false);
    return true;
}

bool EmailClient::calendarEligible(const MessageSource &source) const
{
    const auto folders = filingFolders_.value(source.profile);
    for (const auto &entry : folders) {
        const auto folder = entry.toMap();
        if (folder.value(u"folderId"_s) == source.folder) {
            const auto role = folder.value(u"role"_s).toString();
            return Organization::allows(u"junk", role, u"junk");
        }
    }
    return false;
}

bool EmailClient::readingWaitsForSend() const
{
    return reading_.value(u"state"_s) == u"loading"_s
        && sendingOn(messageSources_.value(reading_.value(u"messageId"_s).toString()).profile);
}

QVariantMap EmailClient::reading() const
{
    auto result = reading_;
    if (readingWaitsForSend())
        result.insert(u"waitingForSend"_s, true);
    if (result.contains(u"attachments"_s) || result.contains(u"calendarSuggestion"_s) || result.contains(u"calendarStatus"_s))
        result.insert(u"calendarEligible"_s, calendarEligible(messageSources_.value(result.value(u"messageId"_s).toString())));
    if (result.contains(u"calendarSuggestion"_s)) {
        auto card = result.value(u"calendarSuggestion"_s).toMap();
        card.insert(u"added"_s, !card.value(u"external"_s).toBool() && savedMailEvent(calendarDraft_.value(u"mailKey"_s).toString()));
        result.insert(u"calendarSuggestion"_s, card);
    }
    if (replySource_)
        result.insert(u"replyIdentityId"_s, replyIdentityId());
    return result;
}

bool EmailClient::verifyOwner()
{
    if (!verifiedOwner_.isEmpty())
        return true;
    auto lookup = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s,
        u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"GetNameOwner"_s);
    lookup << QString::fromLatin1(service);
    const QDBusReply<QString> owner = connection_.call(lookup, QDBus::Block, 1000);
    if (!owner.isValid() || !owner.value().startsWith(u':') || !verifyEngine_(connection_, owner.value()))
        return false;
    verifiedOwner_ = owner.value();
    return true;
}

QStringList EmailClient::sendTimeZones() const
{
    auto zones = scheduleZones();
    const auto local = zones.indexOf(QString::fromLatin1(QTimeZone::systemTimeZoneId()));
    if (local > 0)
        zones.move(local, 0);
    return zones;
}

QVariantMap EmailClient::scheduleFields(qint64 utcMs, const QString &timeZone) const
{
    const auto zone = timeZone.isEmpty() ? sendTimeZones().first() : timeZone;
    if (!scheduleZones().contains(zone) || utcMs < 0 || utcMs > lastScheduleMs)
        return {};
    if (!utcMs)
        utcMs = (QDateTime::currentMSecsSinceEpoch() / minuteMs + 60) * minuteMs;
    const auto when = QDateTime::fromMSecsSinceEpoch(utcMs, QTimeZone(zone.toLatin1()));
    if (!when.isValid())
        return {};
    return {{u"date"_s, when.date().toString(Qt::ISODate)}, {u"time"_s, when.time().toString(u"HH:mm"_s)},
            {u"timeZone"_s, zone}, {u"label"_s, scheduleLabel(when, zone)}};
}

QVariantMap EmailClient::scheduleTime(const QString &date, const QString &time, const QString &timeZone) const
{
    const auto day = QDate::fromString(date, Qt::ISODate);
    const auto clock = QTime::fromString(time, u"HH:mm"_s);
    if (!day.isValid() || day.toString(Qt::ISODate) != date || !clock.isValid() || clock.toString(u"HH:mm"_s) != time)
        return {{u"error"_s, tr("Enter a date as YYYY-MM-DD and a 24-hour time as HH:mm.")}};
    if (!scheduleZones().contains(timeZone))
        return {{u"error"_s, tr("Choose an available time zone.")}};
    // Neither a skipped minute nor a repeated minute identifies one delivery time.
    const QDateTime when(day, clock, QTimeZone(timeZone.toLatin1()), QDateTime::TransitionResolution::Reject);
    if (!when.isValid())
        return {{u"error"_s, tr("This time is skipped or repeated by a clock change. Choose another time.")}};
    const auto utcMs = when.toMSecsSinceEpoch();
    if (utcMs <= QDateTime::currentMSecsSinceEpoch() || utcMs > lastScheduleMs)
        return {{u"error"_s, tr("Choose an upcoming date and time.")}};
    return {{u"scheduledUtcMs"_s, utcMs}, {u"label"_s, scheduleLabel(when, timeZone)}};
}

QObject *EmailClient::attachFormatting(QObject *editorDocument, const QString &formatting)
{
    auto *editor = qobject_cast<QQuickTextDocument *>(editorDocument);
    auto *doc = editor ? editor->textDocument() : nullptr;
    if (!doc || !EmailFormatting::valid(doc->toPlainText(), formatting))
        return nullptr;
    return new EmailFormatEditor(doc, formatting, editor);
}

QString EmailClient::newDraftId() const
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QVariantList EmailClient::invitedIdentities(const QString &message, const QVariantMap &options) const
{
    const auto source = messageSources_.value(message);
    const auto scope = reading_.value(u"sourceScope"_s).toString();
    const auto organizer = options.value(u"organizer"_s).toString();
    if (!available() || !replySource_ || replySource_->sent || !calendarEligible(source)
        || reading_.value(u"messageId"_s) != message || mailboxScopes_.value(source.profile) != scope
        || !draftBindings_.contains(scope) || organizer.isEmpty()
        || EmailRecipients::mailbox(replySource_->sender).address.compare(organizer, Qt::CaseInsensitive))
        return {};
    const auto attendees = options.value(u"attendees"_s).toStringList();
    const auto directory = directories_.value(scope);
    QVariantList matches;
    for (const auto &entry : directory.value(u"identities"_s).toList()) {
        const auto row = entry.toMap();
        const auto address = row.value(u"address"_s).toString();
        if (attendees.contains(address, Qt::CaseInsensitive))
            matches.append(QVariantMap{{u"id"_s, row.value(u"id"_s)}, {u"address"_s, address}});
    }
    return matches;
}

void EmailClient::prepareCalendarReply(const QString &fileId, const QString &identityId, const QString &decision)
{
    requestDraft(u"calendarReply"_s, reading_.value(u"sourceScope"_s).toString(),
        {{u"messageId"_s, reading_.value(u"messageId"_s)}, {u"fileId"_s, fileId},
         {u"identityId"_s, identityId}, {u"decision"_s, decision}});
}

ReplyMessage::Result EmailClient::calendarResponse(const QString &scope, const QVariantMap &values) const
{
    const auto id = values.value(u"messageId"_s).toString();
    const auto choice = values.value(u"decision"_s).toString();
    const auto identity = values.value(u"identityId"_s).toString();
    const auto data = received_.invitationBytes(scope, id, values.value(u"fileId"_s).toString());
    if (values.size() != 4 || data.isEmpty() || scope != reading_.value(u"sourceScope"_s))
        return {{}, tr("Reopen the invitation and select your response.")};
    const auto options = calendarReplyOptions(data);
    const auto identities = invitedIdentities(id, options);
    const auto selected = std::ranges::find_if(identities, [&](const QVariant &entry) {
        return entry.toMap().value(u"id"_s) == identity;
    });
    if (selected == identities.end())
        return {{}, tr("Check that your invited address is still verified for this account.")};
    const auto address = selected->toMap().value(u"address"_s).toString();
    const auto organizer = options.value(u"organizer"_s).toString();
    const auto bytes = calendarReply(data, address, choice);
    if (bytes.isEmpty() || !EmailRsvp::matches(bytes, address, organizer, QString{}, QString{}))
        return {{}, tr("This invitation cannot be answered safely.")};

    const auto response = choice == u"accept" ? tr("Accepted") : choice == u"tentative" ? tr("Tentative") : tr("Declined");
    const auto title = calendarPreview(data).value(u"title"_s).toString();
    const auto text = tr("%1 — %2").arg(response, title);
    const auto file = QVariantMap{{u"id"_s, EmailRsvp::attachmentId(bytes)},
        {u"name"_s, EmailRsvp::fileName.toString()}, {u"data"_s, bytes}};
    // A scheduling reply goes only to the organizer. Do not reuse the
    // message's Reply-To, other attendees, signature or quoted conversation.
    return {{{u"to"_s, organizer}, {u"cc"_s, QString{}}, {u"bcc"_s, QString{}},
             {u"subject"_s, text}, {u"plainBody"_s, text}, {u"interrupted"_s, true},
             {u"attachments"_s, QVariantList{file}}}, {}};
}

ReplyMessage::Result EmailClient::responseDraft(const QString &operation, const QString &scope,
                                                 const QVariantMap &values)
{
    const auto message = values.value(u"messageId"_s);
    const auto messageId = message.toString();
    const auto sourceScope = reading_.value(u"sourceScope"_s).toString();
    if (!replySource_ || !validUuid(message) || message != reading_.value(u"messageId"_s)
        || sourceScope.isEmpty() || mailboxScopes_.value(messageSources_.value(messageId).profile) != sourceScope
        || !mailboxScopes_.values().contains(scope) || readCall_ || !pendingFiles_.isEmpty())
        return {{}, tr("Reopen the message and choose an active account.")};

    if (operation == u"calendarReply")
        return calendarResponse(scope, values);

    // The UI supplies only opaque IDs. Neither recipients nor quoted text
    // can be supplied by a message's HTML or a stale combined mailbox row.
    const auto files = values.value(u"fileIds"_s);
    const auto selection = files.toList();
    if (values.size() != (values.contains(u"identityId"_s) ? 3 : 2)
        || (files.typeId() != QMetaType::QVariantList && files.typeId() != QMetaType::QStringList)
        || selection.size() > EmailAttachment::maxFiles || (!selection.isEmpty() && operation != u"forward"))
        return {{}, tr("Review the selected attachments.")};
    QStringList ids;
    for (const auto &id : selection) {
        if (!validUuid(id) || ids.contains(id.toString()))
            return {{}, tr("Review the selected attachments.")};
        ids.append(id.toString());
    }

    QStringList own;
    for (const auto &entry : std::as_const(profiles_)) {
        const auto profile = entry.toMap();
        if (!profile.value(u"syncEligible"_s).toBool() || profile.value(u"unified"_s).toBool())
            continue;
        const auto senders = directories_.value(profile.value(u"draftScope"_s).toString())
                                 .value(u"identities"_s).toList();
        // Keep account-address fallback for providers without an identity API.
        if (senders.isEmpty())
            own.append(profile.value(u"accountName"_s).toString());
        for (const auto &sender : senders)
            own.append(sender.toMap().value(u"address"_s).toString());
    }
    auto draft = ReplyMessage::build(operation, *replySource_, own);
    if (!draft.error.isEmpty())
        return draft;
    draft.fields.insert(u"interrupted"_s, true);
    if (!draftFields(draft.fields, true))
        return {{}, tr("This message exceeds the local draft limits.")};

    QVariantList attachments;
    if (!ids.isEmpty()) {
        const auto parts = Emaild::parseParts(reading_.value(u"attachments"_s).toList());
        if (!parts || received_.exporting())
            return {{}, tr("Attachments are unavailable. Try again when file operations have finished.")};
        for (const auto &id : ids) {
            if (std::ranges::none_of(*parts, [&](const auto &part) { return part.id == id && part.downloadable; }))
                return {{}, tr("An attachment is unavailable or too large. Review the selection.")};
        }
        const auto copies = received_.selectedCopies(sourceScope, messageId, ids);
        if (!copies) {
            // Resume with the original selection only after every requested
            // file is ready. Revalidate both account bindings before saving.
            pendingResponse_ = PendingResponse{operation, scope, values};
            startTransfer(ids, false);
            return {};
        }
        attachments = *copies;
    }
    draft.fields.insert(u"attachments"_s, attachments);
    return draft;
}

QString EmailClient::sendingProvider(const QString &scope) const
{
    for (const auto &entry : profiles_) {
        const auto profile = entry.toMap();
        if (profile.value(u"draftScope"_s) == scope)
            return profile.value(u"sendingProvider"_s).toString();
    }
    return {};
}

bool EmailClient::stopPendingSend()
{
    if (!pendingSend_)
        return false;
    sendTimer_.stop();
    pendingSend_.reset();
    sendCountdown_ = 0;
    emit sendCountdownChanged();
    emit changed();
    return true;
}

void EmailClient::updateSendCountdown()
{
    if (!pendingSend_)
        return;
    // A monotonic deadline keeps a slow event loop or clock adjustment from
    // shortening the cancellation window. Only the app owns this intent.
    const auto ms = pendingSend_->deadline.remainingTime();
    if (ms > 0) {
        const int seconds = static_cast<int>((ms + 999) / 1000);
        sendTimer_.start(static_cast<int>(ms - 1000 * (seconds - 1)));
        if (sendCountdown_ != seconds) {
            sendCountdown_ = seconds;
            emit sendCountdownChanged();
        }
        return;
    }

    // Consume the intent before dispatch. No restart can replay it and a late
    // Undo cannot race the engine's one-use confirmation.
    const auto send = std::exchange(pendingSend_, std::nullopt);
    sendCountdown_ = 0;
    emit sendCountdownChanged();
    processDraft(u"sendOutbox"_s, send->scope, send->request, true);
    emit changed();
}

void EmailClient::requestDraft(const QString &operation, const QString &scope,
                               const QVariantMap &values)
{
    processDraft(operation, scope, values, false);
}

void EmailClient::processDraft(const QString &operation, const QString &scope,
                               const QVariantMap &values, bool afterDelay)
{
    if (submitting() && submissionRequest(operation))
        return;
    if (submitting() && scope == submissionScope_ && values.value(u"outboxId"_s) == submissionId_) {
        emit draftFinished(operation, scope, {}, tr("Wait for this Outbox message to finish."));
        return;
    }
    if ((operation == u"sendOutbox" && pendingSend_)
        || ((operation == u"sendOutbox" || operation == u"scheduleOutbox" || operation == u"cancelSchedule")
            && draftOperation_ == operation))
        return;
    if (pendingSend_ || draftCall_ || pendingResponse_) {
        emit draftFinished(operation, scope, {}, tr("Wait for the current draft operation to finish."));
        return;
    }
    auto arguments = draftBindings_.value(scope);
    if (!available() || arguments.isEmpty()) {
        emit draftFinished(operation, scope, {}, tr("Local drafts are unavailable. Check account access and reload status."));
        return;
    }

    const auto draftId = values.value(u"draftId"_s);
    const auto outboxId = values.value(u"outboxId"_s);
    const auto provider = operation == u"outbox" || operation == u"reviewOutbox" || operation == u"scheduleOutbox"
        || submissionRequest(operation) ? sendingProvider(scope) : QString{};
    const bool sendingEnabled = !provider.isEmpty();
    const auto revision = values.value(u"revision"_s);
    const auto expected = revision.toULongLong();
    const bool duplicating = operation == u"duplicate";
    const bool importing = operation == u"import" && values.isEmpty();
    const bool responding = isResponse(operation);
    const bool choosingDefault = operation == u"defaultIdentity";
    const bool settingSignature = operation == u"signature";
    const auto signature = values.value(u"signature"_s).toMap();
    const bool explicitSender = values.contains(u"identityId"_s);
    const auto selected = values.value(u"identityId"_s);
    const auto directory = directories_.value(scope);
    auto sender = selected.toString();
    if (!explicitSender && (responding || importing)) {
        sender = (operation == u"reply" || operation == u"replyAll") && reading_.value(u"sourceScope"_s) == scope
            ? replyIdentityId() : directory.value(u"suggestedIdentityId"_s).toString();
    }
    const auto address = identityAddress(directory, sender);
    // Updating a draft may preserve a withdrawn sender. Only storage can
    // compare it with the previous revision. A new choice must be current.
    const bool updating = operation == u"save" && expected > 0;
    if ((explicitSender && (!validUuid(selected) && !(choosingDefault && boundedText(selected, 0))))
        || (!sender.isEmpty() && address.isEmpty() && !updating)
        || (choosingDefault && (!explicitSender || values.size() != 1 || !directories_.contains(scope)))
        || (explicitSender && !choosingDefault && !settingSignature && !responding && !duplicating && operation != u"save")) {
        emit draftFinished(operation, scope, {}, tr("Choose an available From address for this account."));
        return;
    }
    const auto copyId = importing ? preview_.draftId() : (duplicating || responding) ? newDraftId() : QString{};
    QVariantMap imported, thread;
    const auto include = values.value(u"includeAttachments"_s);
    const bool withFiles = include.metaType().id() == QMetaType::Bool && include.toBool();
    std::optional<QVariantList> submittedFiles;
    QString method;
    QVariantMap templateChange;
    if (templateOperation(operation)) {
        const auto id = values.value(u"templateId"_s);
        if (operation == u"templates" && values.isEmpty()) {
            method = u"ListTemplates"_s;
        } else if (revision.typeId() == QMetaType::QString && revision.toString() == QString::number(expected)
                   && expected <= std::numeric_limits<qint64>::max()) {
            if (operation == u"saveTemplate" && templateContent(values)
                && expected < std::numeric_limits<qint64>::max()
                && (expected ? validUuid(id) : draftText(id, 0))) {
                method = u"SaveTemplate"_s;
                templateChange = values;
                if (!expected)
                    templateChange.insert(u"templateId"_s, newDraftId());
                templateChange.insert(u"revision"_s, expected);
                arguments.append(templateChange);
            } else if (operation == u"deleteTemplate" && values.size() == 2 && validUuid(id) && expected) {
                method = u"DeleteTemplate"_s;
                templateChange = values;
                arguments << id << expected;
            }
        }
        if (method.isEmpty()) {
            emit draftFinished(operation, scope, {}, tr("Check the template name, subject and message before trying again."));
            return;
        }
    } else if (settingSignature) {
        if (!explicitSender || address.isEmpty() || values.size() != 2 || !EmailSignature::valid(signature)) {
            emit draftFinished(operation, scope, {}, tr("Check the signature and choose a verified From address."));
            return;
        }
        method = u"SetSignature"_s;
        arguments << sender << signature;
    } else if (choosingDefault) {
        method = u"SetDefaultIdentity"_s;
        arguments.append(sender);
    } else if (sendingEnabled && validUuid(outboxId) && values.size() == 1
               && (operation == u"reviewOutbox" || operation == u"checkSubmission")) {
        method = operation == u"reviewOutbox" ? u"ReviewOutbox"_s : u"CheckSubmission"_s;
        arguments.append(outboxId);
    } else if (operation == u"scheduleOutbox") {
        const auto confirmation = values.value(u"confirmation"_s);
        const auto schedule = values.value(u"scheduleId"_s);
        const auto stamp = values.value(u"scheduledUtcMs"_s);
        const auto zone = values.value(u"timeZone"_s);
        // QML forwards epoch milliseconds as JavaScript numbers. Never round
        // them or accept a string that would change the approved instant.
        const auto due = stamp.toLongLong();
        if (!sendingEnabled || values.size() != 5 || !validUuid(outboxId) || !validUuid(confirmation)
            || !(draftText(schedule, 0) || validUuid(schedule))
            || (stamp.typeId() != QMetaType::LongLong && stamp.typeId() != QMetaType::Double)
            || due <= QDateTime::currentMSecsSinceEpoch() || due > lastScheduleMs || due % minuteMs != 0
            || stamp.toDouble() != static_cast<double>(due)
            || !boundedText(zone, 128, false) || !scheduleZones().contains(zone.toString())) {
            emit draftFinished(operation, scope, {}, tr("Review the message and choose a future time and time zone."));
            return;
        }
        method = u"ScheduleOutbox"_s;
        arguments << outboxId << confirmation << schedule << due << zone;
    } else if (operation == u"cancelSchedule" && values.size() == 2 && validUuid(outboxId)
               && validUuid(values.value(u"scheduleId"_s))) {
        method = u"CancelScheduledOutbox"_s;
        arguments << outboxId << values.value(u"scheduleId"_s);
    } else if (sendingEnabled && operation == u"sendOutbox" && validUuid(outboxId) && values.size() == 2
               && validUuid(values.value(u"confirmation"_s))) {
        method = u"SendOutbox"_s;
        arguments.append(outboxId);
        arguments.append(values.value(u"confirmation"_s));
    } else if ((operation == u"retryOutbox" || operation == u"cancelOutbox")
               && values.size() == 1 && validUuid(outboxId)) {
        method = operation == u"retryOutbox" ? u"RetryOutbox"_s : u"CancelOutbox"_s;
        arguments.append(outboxId);
    } else if (operation == u"list" || (operation == u"outbox" && values.size() == 1)) {
        const auto offset = values.value(u"offset"_s);
        const auto type = offset.metaType().id();
        if ((type == QMetaType::Int || type == QMetaType::UInt || type == QMetaType::Double)
            && offset.toDouble() >= 0 && offset.toDouble() <= std::numeric_limits<uint>::max()
            && offset.toDouble() == offset.toUInt()) {
            arguments.append(offset.toUInt());
            if (values.size() == 1) {
                method = operation == u"outbox" ? u"ListOutbox"_s : u"ListDrafts"_s;
            } else if (values.size() == 5 && draftText(values.value(u"search"_s), 256)
                       && boolean(values.value(u"recovered"_s)) && boolean(values.value(u"attachments"_s))
                       && boolean(values.value(u"created"_s))) {
                method = u"QueryDrafts"_s;
                auto query = values;
                query.remove(u"offset"_s);
                arguments.append(query);
            }
        }
    } else if (operation == u"discardMany" && values.size() == 1) {
        if (const auto selected = selectedRevisions(values.value(u"revisions"_s))) {
            method = u"DiscardDrafts"_s;
            arguments.append(*selected);
        }
    } else if (importing || responding) {
        // Bind the reviewed snapshot to this exact account generation.
        std::optional<QVariantMap> draft;
        if (responding) {
            auto selection = values;
            if (!sender.isEmpty())
                selection.insert(u"identityId"_s, sender);
            auto response = responseDraft(operation, scope, selection);
            if (!response.error.isEmpty()) {
                emit draftFinished(operation, scope, {}, response.error);
                return;
            }
            if (response.fields.isEmpty())
                return; // Waiting for selected files, or already cancelled.
            draft = std::move(response.fields);
            // Persist the visible signature with the first recovery checkpoint.
            // Imported messages and copies already contain their complete text.
            const auto settings = identityRow(directory, sender).value(u"signature"_s).toMap();
            if (operation != u"calendarReply" && settings.value(u"replies"_s).toBool()) {
                auto body = draft->value(u"plainBody"_s).toString();
                const int start = settings.value(u"placement"_s) == u"beforeQuote"_s ? 0 : int(body.size());
                const auto block = EmailSignature::separator.toString() + settings.value(u"text"_s).toString();
                body.insert(start, block);
                draft->insert(u"plainBody"_s, body);
                draft->insert(u"signatureRange"_s, QVariantMap{
                    {u"start"_s, start}, {u"length"_s, int(block.size())}, {u"quote"_s, 0}});
            }
            const auto parent = draft->take(u"inReplyTo"_s);
            const auto references = draft->take(u"references"_s);
            if (!parent.toString().isEmpty()) {
                thread = {{u"inReplyTo"_s, parent}, {u"references"_s, references}};
                draft->insert(thread);
            }
        } else {
            draft = preview_.draft();
        }
        if (draft && draftFields(*draft, true)) {
            method = u"SaveDraft"_s;
            if (!sender.isEmpty())
                draft->insert(u"identityId"_s, sender);
            arguments << copyId << QVariant::fromValue(0ULL) << *draft;
            imported = *draft;
            if (!sender.isEmpty())
                imported.insert(u"identityAddress"_s, address);
            imported.remove(u"inReplyTo"_s);
            imported.remove(u"references"_s);
            submittedFiles = imported.take(u"attachments"_s).toList();
        }
    } else if (validUuid(draftId)) {
        arguments.append(duplicating ? QVariant(copyId) : draftId);
        if (operation == u"get" && values.size() == 1) {
            method = u"GetDraft"_s;
        } else if (revision.metaType().id() == QMetaType::QString
                   && revision.toString() == QString::number(expected)
                   && expected <= std::numeric_limits<qint64>::max()) {
            // Preserve 64-bit revisions as decimal strings across the JavaScript boundary.
            arguments.append(QVariant::fromValue(duplicating ? 0ULL : expected));
            if ((operation == u"review" || operation == u"queue") && values.size() == 2 && expected > 0) {
                method = operation == u"review" ? u"ReviewDraft"_s : u"QueueDraft"_s;
            } else if (operation == u"discard" && values.size() == 2 && expected > 0) {
                method = u"DiscardDraft"_s;
            } else if (values.size() == (withFiles ? 9 : 8) + (explicitSender ? 1 : 0)
                                          + int(values.contains(u"signatureRange"_s))
                                          + int(values.contains(u"formatting"_s)) && draftFields(values, true)
                       && ((operation == u"save" && expected < std::numeric_limits<qint64>::max())
                           || (duplicating && expected && withFiles && !values.value(u"interrupted"_s).toBool()))) {
                method = u"SaveDraft"_s;
                if (duplicating && explicitSender)
                    imported = {{u"identityId"_s, sender}, {u"identityAddress"_s, address}};
                auto fields = values;
                fields.remove(u"draftId"_s);
                fields.remove(u"revision"_s);
                if (!normalizeSignatureRange(fields)) {
                    emit draftFinished(operation, scope, {}, tr("Review the signature before saving this draft."));
                    return;
                }
                if (withFiles) {
                    submittedFiles = duplicating ? attachments_.forCopy(scope, draftId.toString())
                                                 : attachments_.forSave(scope, draftId.toString());
                    if (!submittedFiles) {
                        emit draftFinished(operation, scope, {},
                            tr("The attachments are unavailable. Check this draft and try again."));
                        return;
                    }
                    fields.remove(u"includeAttachments"_s);
                    fields.insert(u"attachments"_s, *submittedFiles);
                    if (duplicating || !expected) {
                        thread = attachments_.thread();
                        fields.insert(thread);
                    }
                }
                arguments.append(fields);
            }
        }
    }
    if (method.isEmpty()) {
        QString error = tr("The draft request is invalid. Reload your drafts and try again.");
        if (operation == u"save") {
            if (!draftText(values.value(u"subject"_s), 998))
                error = tr("Use one line of up to 998 characters for the subject.");
            else if (!draftText(values.value(u"plainBody"_s), 1024 * 1024, true))
                error = tr("The message is too long or contains unsupported control characters.");
            else if (!draftFields(values, true))
                error = tr("Use one line of up to 4,096 characters for each recipient field.");
        }
        emit draftFinished(operation, scope, {}, error);
        return;
    }

    // Address the verified unique owner directly, so a name handoff cannot
    // redirect a pending save. The service watcher drops this pin on handoff.
    if (!verifyOwner()) {
        emit draftFinished(operation, scope, {}, tr("Could not verify the local Emaild service."));
        return;
    }
    if (!afterDelay && operation == u"sendOutbox" && undoSendSeconds() > 0) {
        // Keep only the scoped Outbox ID and confirmation in memory. The
        // queued draft remains untouched until Undo or the actual handoff.
        pendingSend_ = PendingSend{scope, provider, values,
            QDeadlineTimer(undoSendSeconds() * 1000, Qt::PreciseTimer)};
        updateSendCountdown();
        emit changed();
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), method);
    call.setAutoStartService(false);
    call.setArguments(arguments);
    if (submissionRequest(operation)) {
        // Submission is owned by the window, independent of the current
        // draft editor, selection or account displayed during the upload.
        submissionOperation_ = operation;
        submissionScope_ = scope;
        submissionId_ = outboxId.toString();
        submissionCall_ = new QDBusPendingCallWatcher(connection_.asyncCall(call, submissionTimeout), this);
        connect(submissionCall_, &QDBusPendingCallWatcher::finished, this,
            [this, outboxId](QDBusPendingCallWatcher *watcher) {
                if (watcher != submissionCall_)
                    return;
                const auto reply = watcher->reply();
                const auto name = reply.errorName();
                const auto fields = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
                    ? normalizedMap(variantMap(reply.arguments().first())) : QVariantMap{};
                if (submissionOperation_ == u"sendOutbox" && name == u"org.hyprshelld.Email1.Error.InvalidRequest") {
                    finishSubmission({}, tr("This confirmation expired or changed. Review the Outbox message again."));
                    return;
                }
                const auto state = fields.value(u"state"_s);
                if (fields.size() == 2 && validUuid(fields.value(u"outboxId"_s)) && fields.value(u"outboxId"_s) == outboxId
                    && boundedText(state, 16, false)
                    && QStringList{u"complete"_s, u"accepted"_s, u"unknown"_s, u"retryable"_s,
                                   u"user-action"_s, u"delivery-failed"_s}.contains(state.toString()))
                    finishSubmission(fields, {});
                else
                    finishSubmission({}, tr("Couldn’t confirm the result. Check the Outbox and Sent before sending again."));
            });
        updateSyncStatus();
        emit changed();
        return;
    }
    draftOperation_ = operation;
    draftScope_ = scope;
    draftCall_ = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    connect(draftCall_, &QDBusPendingCallWatcher::finished, this,
        [this, draftId, outboxId, expected, copyId, submittedFiles, imported, thread, sender, signature,
         templateChange, sendingEnabled, queried = method == u"QueryDrafts"](QDBusPendingCallWatcher *watcher) {
            if (watcher != draftCall_)
                return;
            const auto reply = watcher->reply();
            if (templateOperation(draftOperation_)) {
                finishTemplates(reply, templateChange);
                return;
            }
            const auto name = reply.errorName();
            if (draftOperation_ == u"scheduleOutbox" || draftOperation_ == u"cancelSchedule") {
                const auto value = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
                    ? reply.arguments().first() : QVariant{};
                if (draftOperation_ == u"scheduleOutbox" && value.typeId() == QMetaType::Bool && value.toBool())
                    finishDraft({{u"outboxId"_s, outboxId}}, {});
                else if (draftOperation_ == u"cancelSchedule" && unsignedInteger(value) && value.toULongLong()
                         && value.toULongLong() <= std::numeric_limits<qint64>::max())
                    finishDraft({{u"revision"_s, value.toString()}}, {});
                else if (name == u"org.hyprshelld.Email1.Error.BackgroundUnavailable")
                    finishDraft({}, tr("Enable background access for this email account before scheduling delivery."));
                else if (name == u"org.hyprshelld.Email1.Error.InvalidRequest"
                         || name == u"org.hyprshelld.Email1.Error.RevisionConflict"
                         || name == u"org.hyprshelld.Email1.Error.NotFound")
                    finishDraft({}, tr("This approval expired or the schedule changed. Review the Outbox again."));
                else
                    finishDraft({{u"unconfirmed"_s, true}},
                                tr("Couldn’t confirm the schedule change. Check the Outbox and Local drafts before trying again."));
                return;
            }
            if (draftOperation_ == u"reviewOutbox") {
                const auto fields = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
                    ? normalizedMap(variantMap(reply.arguments().first())) : QVariantMap{};
                if (validSendReview(fields, outboxId))
                    finishDraft(fields, {});
                else
                    finishDraft({}, tr("Cannot review this message. Sync your account or return to drafts to check the From address."));
                return;
            }
            if (name == u"org.hyprshelld.Email1.Error.RevisionConflict"
                || name == u"org.hyprshelld.Email1.Error.NotFound") {
                if (draftOperation_ == u"import") {
                    finishDraft({}, tr("This message may already be saved. Check Local drafts."));
                    return;
                }
                finishDraft({{u"conflict"_s, true}}, draftOperation_ == u"discardMany"
                    ? tr("A selected draft changed or was removed. Nothing was discarded. Review the list and try again.")
                    : tr("This draft changed or was removed elsewhere."));
                return;
            }
            if (draftOperation_ == u"defaultIdentity" || draftOperation_ == u"signature") {
                const auto profile = draftBindings_.value(draftScope_).value(0).toString();
                const auto result = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
                    ? identityDirectory(reply.arguments().first(), profile) : QVariantMap{};
                const auto row = identityRow(result, sender);
                const bool savingSignature = draftOperation_ == u"signature";
                const bool confirmed = savingSignature
                    ? !row.isEmpty() && (signature.value(u"text"_s).toString().isEmpty()
                        ? !row.contains(u"signature"_s) : row.value(u"signature"_s).toMap() == signature)
                    : result.value(u"defaultIdentityId"_s) == sender;
                if (!result.isEmpty() && confirmed && directories_.contains(draftScope_)) {
                    identityCalls_.remove(draftScope_);
                    directories_.insert(draftScope_, result);
                    emit changed();
                    if (reading_.value(u"sourceScope"_s) == draftScope_)
                        emit readingChanged();
                    finishDraft({}, {});
                } else {
                    loadIdentities(draftScope_);
                    finishDraft({}, savingSignature
                        ? tr("Could not confirm the saved signature. Review the address and try again.")
                        : tr("Could not save the default From address. Review the available addresses."));
                }
                return;
            }
            if (!sender.isEmpty() && name == u"org.hyprshelld.Email1.Error.InvalidRequest") {
                loadIdentities(draftScope_);
                finishDraft({}, tr("Check the From address and draft details before saving again."));
                return;
            }
            if (name == u"org.hyprshelld.Email1.Error.ProfileUnavailable") {
                finishDraft({}, tr("Draft access changed. Reload the account status and try again."));
                return;
            }
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1) {
                const auto value = reply.arguments().first();
                std::optional<QVariantMap> result;
                if (draftOperation_ == u"list" || draftOperation_ == u"outbox") {
                    const auto kind = draftOperation_ == u"outbox" ? DraftPage::Outbox
                        : queried ? DraftPage::Query : DraftPage::Legacy;
                    result = draftPage(normalizedMap(variantMap(value)), kind, sendingEnabled);
                } else if (draftOperation_ == u"review" || draftOperation_ == u"queue"
                           || draftOperation_ == u"retryOutbox") {
                    const auto fields = normalizedMap(variantMap(value));
                    if (fields.size() == 1 && validErrorCode(fields.value(u"issue"_s), false)) {
                        finishDraft({}, outboxIssue(fields.value(u"issue"_s).toString()));
                        return;
                    }
                    if (draftOperation_ == u"review")
                        result = reviewedDraft(fields, draftId, expected);
                    else if (draftOperation_ == u"queue" || fields.value(u"outboxId"_s) == outboxId)
                        result = outboxStatus(fields);
                } else if (draftOperation_ == u"cancelOutbox" && unsignedInteger(value)
                           && value.toULongLong() && value.toULongLong() <= std::numeric_limits<qint64>::max()) {
                    result = QVariantMap{{u"revision"_s, value.toString()}};
                } else if (draftOperation_ == u"get") {
                    result = openDraft(attachments_, draftScope_, draftId.toString(), value);
                } else if ((draftOperation_ == u"duplicate" || draftOperation_ == u"import" || isResponse(draftOperation_))
                           && value.metaType().id() == QMetaType::ULongLong
                           && value.toULongLong() == 1 && submittedFiles) {
                    // Switch the editor only after the independent copy is committed.
                    if (attachments_.restore(draftScope_, copyId, *submittedFiles, thread)) {
                        result = imported;
                        result->insert(u"draftId"_s, copyId);
                        result->insert(u"revision"_s, u"1"_s);
                    }
                } else if (draftOperation_ == u"save" && value.metaType().id() == QMetaType::ULongLong
                           && value.toULongLong() == expected + 1) {
                    if (submittedFiles)
                        attachments_.saved(draftScope_, draftId.toString(), *submittedFiles);
                    result = QVariantMap{{u"revision"_s, QString::number(expected + 1)}};
                } else if ((draftOperation_ == u"discard" || draftOperation_ == u"discardMany")
                           && value.metaType().id() == QMetaType::Bool && value.toBool()) {
                    result = QVariantMap{};
                }
                if (result) {
                    finishDraft(*result, {});
                    return;
                }
            }
            if (draftOperation_ == u"queue" || draftOperation_ == u"retryOutbox" || draftOperation_ == u"cancelOutbox") {
                finishDraft({{u"unconfirmed"_s, true}},
                            tr("Emaild couldn’t confirm the change. Check the Outbox and Local drafts before trying again."));
                return;
            }
            finishDraft({}, draftOperation_ == u"import"
                ? tr("Emaild couldn’t confirm the import. Check Local drafts before trying again.")
                : tr("Emaild couldn’t confirm the draft operation. Check local storage and try again."));
        });
    emit changed();
}

void EmailClient::finishTemplates(const QDBusMessage &reply, const QVariantMap &change)
{
    const auto name = reply.errorName();
    const auto profile = draftBindings_.value(draftScope_).value(0).toString();
    if (!available() || profile.isEmpty() || name == u"org.hyprshelld.Email1.Error.ProfileUnavailable"
        || name == u"org.hyprshelld.Email1.Error.NotAuthorized" || name == u"org.hyprshelld.Email1.Error.AuthorityUnavailable") {
        finishDraft({}, tr("Template access changed. Check this account and try again."));
    } else if (name == u"org.hyprshelld.Email1.Error.RevisionConflict" || name == u"org.hyprshelld.Email1.Error.NotFound") {
        finishDraft({{u"conflict"_s, true}}, tr("This template changed or was removed elsewhere. Reload your templates."));
    } else if (name == u"org.hyprshelld.Email1.Error.DuplicateTemplateName") {
        finishDraft({}, tr("This account already has a template with that name. Choose a different name."));
    } else if (name == u"org.hyprshelld.Email1.Error.TemplateLimit") {
        finishDraft({}, tr("This account has 64 templates. Delete a template before adding another."));
    } else {
        const auto result = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            ? templatePage(reply.arguments().first(), profile, change) : QVariantMap{};
        if (!result.isEmpty())
            finishDraft(result, {});
        else
            finishDraft({}, change.isEmpty() ? tr("Could not load templates for this account. Try again.")
                : tr("Could not confirm the change. Reload templates before trying again."));
    }
}

bool EmailClient::sendingOn(const QString &profile) const
{
    return submitting() && mailboxScopes_.value(profile) == submissionScope_;
}

void EmailClient::finishSubmission(const QVariantMap &result, const QString &error)
{
    submissionCall_->deleteLater();
    submissionCall_ = nullptr;
    const auto operation = std::exchange(submissionOperation_, {});
    const auto scope = std::exchange(submissionScope_, {});
    submissionId_.clear();
    updateSyncStatus();
    emit draftFinished(operation, scope, result, error);
    if (readCall_)
        emit readingChanged();
    emit changed();
}

void EmailClient::finishDraft(const QVariantMap &result, const QString &error)
{
    draftCall_->deleteLater();
    draftCall_ = nullptr;
    const auto operation = std::exchange(draftOperation_, {});
    const auto scope = std::exchange(draftScope_, {});
    emit draftFinished(operation, scope, result, error);
    emit changed();
}

void EmailClient::cancelUnavailableDraft()
{
    if (submitting() && (!available() || !draftBindings_.contains(submissionScope_)))
        finishSubmission({}, tr("Account access changed. Check the Outbox and Sent before sending again."));
    if (pendingSend_ && (!available() || !draftBindings_.contains(pendingSend_->scope)
        || sendingProvider(pendingSend_->scope) != pendingSend_->provider)) {
        const auto scope = pendingSend_->scope;
        stopPendingSend();
        emit draftFinished(u"sendOutbox"_s, scope, {}, tr("Send stopped. Review the message in the Outbox again."));
    }
    if (pendingResponse_ && (!available() || !mailboxScopes_.values().contains(pendingResponse_->scope)
        || !mailboxScopes_.values().contains(reading_.value(u"sourceScope"_s).toString())))
        cancelAttachment();
    if (draftCall_ && (!available() || !draftBindings_.contains(draftScope_))) {
        if (templateOperation(draftOperation_))
            finishDraft({}, tr("Template access changed. Check this account and try again."));
        else if (draftOperation_ == u"scheduleOutbox" || draftOperation_ == u"cancelSchedule")
            finishDraft({{u"unconfirmed"_s, true}}, tr("Account access changed. Check the Outbox before scheduling again."));
        else if (draftOperation_ == u"queue")
            finishDraft({{u"unconfirmed"_s, true}}, tr("Access changed before Emaild confirmed the move. Check the Outbox and Local drafts."));
        else
            finishDraft({}, tr("Emaild or account access changed. Check your local drafts before retrying."));
    }
}

void EmailClient::save(const QString &nextDensity, const QString &nextReadingPane,
                       const QVariantMap &conversationChanges, int undoSeconds, bool reminders)
{
    // Draft scopes identify the exact binding the user saw when editing.
    // Only the engine's local profile IDs belong in the revisioned update.
    QVariantMap edits;
    for (auto it = conversationChanges.cbegin(); it != conversationChanges.cend(); ++it) {
        const auto profile = mailboxScopes_.key(it.key());
        if (profile.isEmpty() || !boolean(it.value())) {
            error_ = tr("The account changed. Reopen Preferences to review conversation settings.");
            emit changed();
            emit saveFailed();
            return;
        }
        edits.insert(profile, it.value());
    }
    if (!available() || busy() || !validUndoSeconds(undoSeconds) || !verifyOwner()
        || !QStringList{QStringLiteral("comfortable"), QStringLiteral("compact")}.contains(nextDensity)
        || !QStringList{QStringLiteral("right"), QStringLiteral("hidden")}.contains(nextReadingPane)) {
        error_ = tr("Preferences cannot be saved right now. Your choices have been kept.");
        emit changed();
        emit saveFailed();
        return;
    }
    auto requested = preferences_;
    requested.insert(QStringLiteral("messageListDensity"), nextDensity);
    requested.insert(QStringLiteral("readingPane"), nextReadingPane);
    requested.insert(u"undoSendSeconds"_s, undoSeconds);
    requested.insert(u"attachmentReminders"_s, reminders);
    saving_ = true;
    preserveSaveError_ = false;
    error_.clear();
    emit changed();
    const auto ownerGeneration = ownerGeneration_;
    auto call = QDBusMessage::createMethodCall(verifiedOwner_,
        QString::fromLatin1(path), QString::fromLatin1(interface),
        QStringLiteral("SetPreferences"));
    auto update = requested;
    if (!edits.isEmpty())
        update.insert(u"conversationChanges"_s, edits);
    call.setArguments({QUuid::createUuid().toString(QUuid::WithoutBraces),
        QVariant::fromValue<qulonglong>(revision_), update});
    call.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, ownerGeneration, requested] {
            const auto reply = watcher->reply();
            watcher->deleteLater();
            saveFinished(reply, ownerGeneration, requested);
        });
}

void EmailClient::saveFinished(const QDBusMessage &reply,
                               const quint64 ownerGeneration,
                               QVariantMap requestedPreferences)
{
    if (ownerGeneration != ownerGeneration_)
        return;
    saving_ = false;
    const auto revision = unwrap(reply.arguments().value(0));
    const bool validReply = reply.type() == QDBusMessage::ReplyMessage
        && reply.arguments().size() == 1
        && revision.metaType().id() == QMetaType::ULongLong
        && (revision.toULongLong() > revision_
            || (revision.toULongLong() == revision_ && requestedPreferences == preferences_));
    if (!validReply) {
        error_ = reply.errorName() == QStringLiteral("org.hyprshelld.Email1.Error.RevisionConflict")
            ? tr("Preferences changed elsewhere. They were refreshed; review your choices before saving again.")
            : tr("Preferences could not be saved. Your choices have been kept.");
        preserveSaveError_ = true;
        emit changed();
        emit saveFailed();
        refreshQueued_ = true;
        refresh();
        return;
    }
    revision_ = revision.toULongLong();
    preferences_ = std::move(requestedPreferences);
    preserveSaveError_ = false;
    error_.clear();
    emit changed();
    emit saved();
    refreshQueued_ = true;
    refresh();
}

void EmailClient::snapshotChanged(qulonglong)
{
    refresh();
}

void EmailClient::outboxUpdated(const QDBusMessage &message)
{
    if (available() && message.arguments().isEmpty() && verifyOwner() && message.service() == verifiedOwner_)
        emit outboxChanged();
}

void EmailClient::snoozedUpdated(const QDBusMessage &message)
{
    // The reply to our own change reloads the same page. A timer wake also
    // affects Inbox badges and might return a message to an empty folder.
    if (available() && !changingSnooze() && !searchActive() && !awaitingOlder_
        && (isUnified(selectedProfileId_) || mailboxScopes_.contains(selectedProfileId_))
        && message.arguments().isEmpty() && verifyOwner() && message.service() == verifiedOwner_) {
        loadMailbox(selectedFolderId_);
        emit changed();
    }
}

void EmailClient::authorityChanged(bool available)
{
    if (authorityAvailable_ == available)
        return;
    authorityAvailable_ = available;
    if (!available) {
        const auto selection = selectedProfileId_;
        clearMail();
        selectedProfileId_ = selection;
        for (auto &entry : profiles_) {
            auto row = entry.toMap();
            if (!row.value(u"syncEligible"_s).toBool())
                continue;
            row[u"statusText"_s] = tr("Waiting for service");
            row[u"syncEligible"_s] = false;
            row[u"sendingProvider"_s] = QString{};
            row[u"syncing"_s] = false;
            row[u"unread"_s] = 0;
            entry = row;
        }
    }
    cancelUnavailableDraft();
    if (available)
        refresh();
    else
        emit changed();
}

void EmailClient::invalidate(const QString &message, const bool failedSave)
{
    const bool wasSaving = saving_ || failedSave;
    available_ = false;
    state_.clear();
    // Keep the revision floor until the engine owner actually changes.
    preserveSaveError_ = false;
    preferences_.clear();
    profiles_.clear();
    draftBindings_.clear();
    clearMail();
    notice_.clear();
    saving_ = false;
    error_ = message;
    if (wasSaving)
        emit saveFailed();
}

void EmailClient::clearPaging()
{
    pageHistory_.clear();
    hasOlder_ = false;
    canFetchOlder_ = false;
    olderProfiles_.clear();
    awaitingOlder_.reset();
}

void EmailClient::loadSearchFolders(const QString &profileId)
{
    const auto serial = ++searchFolderSerial_;
    searchFolders_.clear();
    searchFoldersError_.clear();
    const auto scope = mailboxScopes_.value(profileId);
    loadingSearchFolders_ = available() && !scope.isEmpty() && verifyOwner();
    if (!loadingSearchFolders_) {
        if (!profileId.isEmpty())
            searchFoldersError_ = tr("Check your access to this account.");
        emit searchFoldersChanged();
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"ListSearchFolders"_s);
    call.setArguments(draftBindings_.value(scope));
    call.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, serial, scope, profileId] {
        watcher->deleteLater();
        if (serial != searchFolderSerial_ || mailboxScopes_.value(profileId) != scope || !available())
            return;
        loadingSearchFolders_ = false;
        const auto reply = watcher->reply();
        const auto result = normalizedMap(variantMap(reply.arguments().value(0)));
        const auto rows = variantList(result.value(u"folders"_s));
        bool valid = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            && result.size() == 3 && result.value(u"version"_s).metaType().id() == QMetaType::UInt
            && result.value(u"version"_s).toUInt() == 1 && result.value(u"profileId"_s) == profileId
            && rows && rows->size() <= 512;
        if (valid) {
            QSet<QString> ids;
            for (const auto &row : *rows) {
                auto folder = normalizedMap(variantMap(row));
                const auto id = folder.value(u"folderId"_s);
                if (folder.size() != 2 || !validUuid(id) || ids.contains(id.toString())
                    || !boundedText(folder.value(u"name"_s), 1024, false)) {
                    valid = false;
                    break;
                }
                ids.insert(id.toString());
                folder.insert(u"profileId"_s, profileId);
                searchFolders_.append(folder);
            }
        }
        if (!valid) {
            searchFolders_.clear();
            searchFoldersError_ = tr("Could not load folders for this account.");
        }
        emit searchFoldersChanged();
    });
    emit searchFoldersChanged();
}

void EmailClient::resetSmartMailboxes()
{
    smartMailboxCall_ = nullptr;
    smartMailboxes_.clear();
    smartMailboxError_.clear();
    activeSmartMailbox_.clear();
}

void EmailClient::reloadSmartMailboxes()
{
    requestSmartMailboxes(u"ListSmartMailboxes"_s);
}

void EmailClient::saveSmartMailbox(const QString &id, qulonglong revision,
                                   const QString &name, const QVariantMap &query)
{
    const auto parsed = MailSearch::parse(query);
    const auto profile = query.value(u"profileId"_s).toString();
    const auto title = name.trimmed();
    if (!MailSearch::validName(title) || !parsed || (!profile.isEmpty() && !mailboxScopes_.contains(profile))
        || (id.isEmpty() != (revision == 0)) || revision >= std::numeric_limits<qint64>::max()) {
        smartMailboxError_ = tr("Check the name, account and filters before saving.");
        emit changed();
        return;
    }
    requestSmartMailboxes(u"SaveSmartMailbox"_s, {id, revision, title, parsed->fields});
}

void EmailClient::deleteSmartMailbox(const QString &id, qulonglong revision)
{
    if (!id.isEmpty() && revision)
        requestSmartMailboxes(u"DeleteSmartMailbox"_s, {id, revision});
}

void EmailClient::requestSmartMailboxes(const QString &method, const QVariantList &arguments)
{
    if (smartMailboxBusy())
        return;
    const auto id = arguments.value(0).toString();
    if (!available() || mailboxScopes_.isEmpty() || !verifyOwner()) {
        smartMailboxError_ = tr("Smart Mailboxes are unavailable. Check account access.");
        emit changed();
        return;
    }
    if (!id.isEmpty() && smartMailbox(smartMailboxes_, id).value(u"revision"_s) != arguments.value(1)) {
        smartMailboxError_ = tr("This mailbox changed. Reload Smart Mailboxes and try again.");
        emit changed();
        return;
    }

    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), method);
    call.setArguments(arguments);
    call.setAutoStartService(false);
    smartMailboxError_.clear();
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    smartMailboxCall_ = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, arguments, id] {
        watcher->deleteLater();
        if (watcher != smartMailboxCall_)
            return;
        smartMailboxCall_ = nullptr;
        const auto reply = watcher->reply();
        const auto error = reply.errorName();
        const auto page = normalizedMap(variantMap(reply.arguments().value(0)));
        const auto rows = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            ? smartMailboxPage(page, mailboxScopes_, arguments) : std::nullopt;
        if (rows) {
            smartMailboxes_ = *rows;
            const auto savedId = page.value(u"savedId"_s).toString();
            if (!activeSmartMailbox_.isEmpty()
                && smartMailbox(smartMailboxes_, activeSmartMailbox_).value(u"query"_s) != searchQuery_) {
                if (activeSmartMailbox_ == savedId || batch_)
                    activeSmartMailbox_.clear();
                else
                    clearSearch();
            }
            emit changed();
            if (!savedId.isEmpty())
                emit smartMailboxSaved(savedId);
            else if (!id.isEmpty())
                emit smartMailboxDeleted(id);
            return;
        }
        if (error == u"org.hyprshelld.Email1.Error.DuplicateMailboxName")
            smartMailboxError_ = tr("A Smart Mailbox already has this name. Choose another.");
        else if (error == u"org.hyprshelld.Email1.Error.MailboxLimit")
            smartMailboxError_ = tr("You have %1 Smart Mailboxes. Delete one before adding another.")
                .arg(MailSearch::maximumMailboxes);
        else if (error == u"org.hyprshelld.Email1.Error.Conflict")
            smartMailboxError_ = tr("This mailbox changed. Reload Smart Mailboxes and try again.");
        else
            smartMailboxError_ = arguments.isEmpty() ? tr("Could not load Smart Mailboxes. Try again.")
                : tr("Could not confirm the change. Reload Smart Mailboxes before trying again.");
        emit changed();
    });
    emit changed();
}

bool EmailClient::openSmartMailbox(const QString &id)
{
    const auto row = smartMailbox(smartMailboxes_, id);
    if (!available() || batch_ || changingSnooze() || row.isEmpty() || !verifyOwner())
        return false;

    // Saved searches are sidebar destinations, independent of the previously
    // selected account, local folder or search history setting.
    clearSelection();
    selectedProfileId_ = u"unified-inbox"_s;
    activeSmartMailbox_ = id;
    searchQuery_ = row.value(u"query"_s).toMap();
    loadMailbox({});
    emit changed();
    return true;
}

void EmailClient::setRememberSearches(bool enabled)
{
    if (rememberSearches_ == enabled)
        return;
    rememberSearches_ = enabled;
    if (!enabled)
        searchHistory_.clear();
    emit changed();
}

void EmailClient::removeSearch(int index)
{
    if (index >= 0 && index < searchHistory_.size()) {
        searchHistory_.removeAt(index);
        emit changed();
    }
}

void EmailClient::clearSearchHistory()
{
    searchHistory_.clear();
    emit changed();
}

void EmailClient::searchMessages(const QVariantMap &query)
{
    if (!available() || batch_ || changingSnooze() || selectedProfileId_.isEmpty() || selectedProfileId_ == snoozedMailbox)
        return;
    const auto parsed = MailSearch::parse(query);
    const auto profile = query.value(u"profileId"_s).toString();
    if (!parsed || mailboxScopes_.isEmpty() || (!profile.isEmpty() && !mailboxScopes_.contains(profile))) {
        searchError_ = tr("Check the account, search terms and date range.");
        emit changed();
        return;
    }
    if (!searchActive())
        folderHistory_ = std::move(pageHistory_);
    activeSmartMailbox_.clear();
    searchQuery_ = parsed->fields;
    if (rememberSearches_) {
        searchHistory_.removeAll(searchQuery_);
        searchHistory_.prepend(searchQuery_);
        if (searchHistory_.size() > 10)
            searchHistory_.removeLast();
    }
    clearReading();
    clearPaging();
    messages_.clear();
    messageSources_.clear();
    filingFolders_.clear();
    loadMailbox(selectedFolderId_);
    emit changed();
}

void EmailClient::leaveSearch()
{
    activeSmartMailbox_.clear();
    searchError_.clear();
    if (!searchActive())
        return;
    if (searching() && !verifiedOwner_.isEmpty()) {
        auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
            QString::fromLatin1(interface), u"CancelSearch"_s);
        call.setAutoStartService(false);
        connection_.asyncCall(call, timeout);
    }
    ++mailboxSerial_;
    mailboxLoading_ = false;
    searchQuery_.clear();
    clearPaging();
    pageHistory_ = std::move(folderHistory_);
}

void EmailClient::clearSearch()
{
    if (batch_)
        return;
    const bool active = searchActive();
    leaveSearch();
    if (active) {
        clearReading();
        messages_.clear();
        messageSources_.clear();
        filingFolders_.clear();
        if (available())
            loadMailbox(selectedFolderId_);
    }
    emit changed();
}

void EmailClient::clearSelection()
{
    if (snoozeCall_) {
        snoozeCall_->deleteLater();
        snoozeCall_ = nullptr;
        emit snoozeFinished(std::exchange(snoozeMessageId_, {}), tr("Account access changed. Check Snoozed."));
    }
    finishChange(true);
    leaveSearch();
    filingFolders_.clear();
    clearReading();
    messageSources_.clear();
    clearPaging();
    ++mailboxSerial_;
    mailboxLoading_ = false;
    mailboxError_.clear();
    mailboxNotice_.clear();
    selectedFolderId_.clear();
    folders_.clear();
    messages_.clear();
}

void EmailClient::clearMail()
{
    resetMailboxOptions();
    syncStatus_.clear();
    syncStatusCall_ = nullptr;
    if (syncSave_) {
        syncSave_ = nullptr;
        failSyncSettings();
    }
    resetSmartMailboxes();
    loadSearchFolders({});
    searchHistory_.clear();
    undoGroups_.clear();
    clearSelection();
    selectedProfileId_.clear();
    identityCalls_.clear();
    directories_.clear();
    mailboxScopes_.clear();
    releaseRecipientHistory(recipientHistory_.value(u"scope"_s).toString());
    lastFolders_.clear();
    syncStates_.clear();
    syncRequests_.clear();
    syncQueue_.clear();
}

void EmailClient::selectProfile(const QString &profileId)
{
    if (!available() || batch_ || changingSnooze() || !std::ranges::any_of(profiles_, [&](const QVariant &value) {
            return value.toMap().value(u"profileId"_s) == profileId;
        }))
        return;
    const auto remembered = selectedProfileId_ == profileId ? QString{} : lastFolders_.value(profileId);
    clearSelection();
    selectedProfileId_ = profileId;
    if (mailboxScopes_.contains(profileId) || isUnified(profileId))
        loadMailbox(remembered);
    emit changed();
}

void EmailClient::selectFolder(const QString &profileId, const QString &folderId)
{
    if (!available() || batch_ || changingSnooze() || profileId != selectedProfileId_)
        return;
    for (const auto &entry : std::as_const(folders_)) {
        const auto folder = entry.toMap();
        if (folder.value(u"folderId"_s).toString() == folderId && folder.value(u"selectable"_s).toBool()) {
            if (searchActive() || folderId != selectedFolderId_) {
                leaveSearch();
                clearReading();
                messageSources_.clear();
                clearPaging();
                messages_.clear();
            }
            selectedFolderId_ = folderId;
            loadMailbox(folderId);
            emit changed();
            return;
        }
    }
}

void EmailClient::clearReading()
{
    setVisibleMessage({});
    replySource_.reset();
    ++calendarGeneration_;
    calendarDraft_.clear();
    cancelAttachment();
    if (draftCall_ && isResponse(draftOperation_))
        finishDraft({}, tr("The message changed. Check Local drafts before trying again."));
    if (!transfer_.isEmpty()) {
        transfer_.clear();
        emit transferChanged();
    }
    received_.clear();
    if (readCall_) {
        readCall_->deleteLater();
        readCall_ = nullptr;
    }
    if (!reading_.isEmpty()) {
        reading_.clear();
        emit readingChanged();
    }
}

bool EmailClient::canUndoOrganization() const
{
    return available() && selectedProfileId_ != snoozedMailbox && !undoGroups_.isEmpty();
}

QVariantList EmailClient::moveDestinations(const QStringList &ids) const
{
    if (!available() || selectedProfileId_ == snoozedMailbox || ids.isEmpty()
        || ids.size() > mailboxPageSize || !boundedOpaqueIdList(ids))
        return {};
    const auto account = messageSources_.value(ids.first()).profile;
    const auto folders = filingFolders_.value(account);
    QSet<QString> origins;
    for (const auto &id : ids) {
        const auto source = messageSources_.value(id);
        if (source.profile != account)
            return {};
        origins.insert(source.folder);
    }
    QVariantList choices;
    for (const auto &entry : folders) {
        const auto box = entry.toMap();
        if (origins.contains(box.value(u"folderId"_s).toString()))
            continue;
        const auto role = box.value(u"role"_s).toString();
        if (role == u"folder" || role == u"label" || role == u"inbox")
            choices.append(entry);
    }
    return choices;
}

QStringList EmailClient::junkMethods(const QStringList &ids) const
{
    if (selectedProfileId_ == snoozedMailbox || ids.isEmpty()
        || ids.size() > mailboxPageSize || !boundedOpaqueIdList(ids))
        return {};
    QSet<QString> accounts;
    for (const auto &id : ids) {
        const auto profile = messageSources_.value(id).profile;
        if (!mailboxScopes_.contains(profile))
            return {};
        accounts.insert(profile);
    }
    QStringList methods;
    for (const auto &entry : profiles_) {
        const auto row = entry.toMap();
        if (accounts.remove(row.value(u"profileId"_s).toString())) {
            const auto method = row.value(u"junkMethod"_s).toString();
            if (!methods.contains(method))
                methods.append(method);
        }
    }
    return accounts.isEmpty() ? methods : QStringList{};
}

QStringList EmailClient::organizationActions(const QStringList &ids) const
{
    if (!available() || selectedProfileId_ == snoozedMailbox || ids.isEmpty()
        || ids.size() > mailboxPageSize || !boundedOpaqueIdList(ids))
        return {};
    QStringList actions{u"archive"_s, u"trash"_s, u"restore"_s, u"junk"_s, u"not-junk"_s};
    if (!moveDestinations(ids).isEmpty())
        actions.append(u"move"_s);
    QSet<QString> visited;
    for (const auto &id : ids) {
        const auto source = messageSources_.value(id);
        if (source.profile.isEmpty())
            return {};
        const auto key = source.profile + source.folder;
        if (visited.contains(key))
            continue;
        visited.insert(key);
        const auto folders = filingFolders_.value(source.profile);
        const auto from = std::ranges::find_if(folders, [&](const auto &entry) {
            return entry.toMap().value(u"folderId"_s) == source.folder;
        });
        if (from == folders.end())
            return {};
        const auto role = from->toMap().value(u"role"_s).toString();
        actions.removeIf([&](const auto &action) {
            const auto count = std::ranges::count_if(folders, [&](const auto &entry) {
                const auto box = entry.toMap();
                return box.value(u"folderId"_s) != source.folder
                    && Organization::allows(action, role, box.value(u"role"_s).toString());
            });
            return action == u"move" ? !count : count != 1;
        });
    }
    return actions;
}

void EmailClient::organizeMessages(const QStringList &ids, const QString &action, const QString &destinationId)
{
    if (batch_)
        return;
    if (!organizationActions(ids).contains(action)
        || (action == u"move" ? !std::ranges::any_of(moveDestinations(ids), [&](const auto &box) {
                return box.toMap().value(u"folderId"_s) == destinationId;
            }) : !destinationId.isEmpty())) {
        emit organizationFinished(action, ids, tr("Check the selection and destination folder."), false, 0);
        return;
    }
    startChange(ids, action, destinationId, true);
}

void EmailClient::undoOrganization()
{
    if (batch_)
        return;
    if (std::ranges::any_of(undoGroups_, [&](const auto &group) { return sendingOn(group.source.profile); })) {
        emit organizationFinished(u"undo"_s, {}, tr("This account is busy sending or checking mail."), false, 0);
        return;
    }
    if (!canUndoOrganization() || busy() || (readCall_ && !readingWaitsForSend()) || transferCall_ || !verifyOwner()) {
        emit organizationFinished(u"undo"_s, {}, tr("Undo is unavailable. Check the mailbox."), false, 0);
        return;
    }
    ChangeBatch batch;
    batch.organization = true;
    batch.action = u"undo"_s;
    batch.groups = std::exchange(undoGroups_, {});
    for (const auto &group : std::as_const(batch.groups))
        batch.remaining.append(group.ids);
    batch_ = std::move(batch);
    emit changed();
    dispatchChange();
}

void EmailClient::setMessageFlag(const QStringList &messageIds, const QString &action)
{
    startChange(messageIds, action, {}, false);
}

void EmailClient::startChange(const QStringList &messageIds, const QString &action,
                              const QString &destination, bool organization)
{
    if (batch_)
        return;
    if (std::ranges::any_of(messageIds, [&](const auto &id) { return sendingOn(messageSources_.value(id).profile); })) {
        const auto error = tr("This account is busy sending or checking mail.");
        if (organization)
            emit organizationFinished(action, messageIds, error, false, 0);
        else
            emit messageFlagsFinished(action, messageIds, error);
        return;
    }
    const auto reject = [&] {
        const auto error = tr("Check the selection and sync the folder again.");
        if (organization)
            emit organizationFinished(action, messageIds, error, false, 0);
        else
            emit messageFlagsFinished(action, messageIds, error);
    };
    if (!available() || selectedProfileId_ == snoozedMailbox || busy()
        || (readCall_ && !readingWaitsForSend()) || transferCall_
        || (!organization && !MessageFlagChange::parse(action)) || messageIds.isEmpty()
        || messageIds.size() > mailboxPageSize || !boundedOpaqueIdList(messageIds) || !verifyOwner()) {
        reject();
        return;
    }

    // Resolve the entire selection against the verified page. A unified
    // mailbox can reference many different account credentials and folders.
    ChangeBatch batch{action, messageIds};
    batch.organization = organization;
    batch.destination = destination;
    const auto limit = organization ? Organization::groupLimit : maximumFlagTargets;
    for (const auto &id : messageIds) {
        const auto source = messageSources_.value(id);
        const auto scope = mailboxScopes_.value(source.profile);
        if (scope.isEmpty() || !draftBindings_.contains(scope) || syncRequests_.contains(source.profile)
            || syncStates_.value(source.profile) == u"synchronizing") {
            reject();
            return;
        }
        auto group = std::ranges::find_if(batch.groups, [&](const auto &entry) {
            return entry.source == source && entry.ids.size() < limit;
        });
        if (group == batch.groups.end())
            batch.groups.append(ChangeGroup{source, scope, {id}});
        else
            group->ids.append(id);
    }
    batch_ = std::move(batch);
    emit changed();
    dispatchChange();
}

void EmailClient::dispatchChange()
{
    if (!batch_)
        return;
    auto &batch = *batch_;
    if (batch.groups.isEmpty() || batch.deadline.hasExpired()) {
        if (batch.action == u"undo")
            undoGroups_.append(batch.groups);
        if (batch.organization && batch.completed) {
            batch.reloading = true;
            loadMailbox(selectedFolderId_);
            if (mailboxLoading_)
                return;
        }
        finishChange(false);
        return;
    }
    const auto group = batch.groups.takeFirst();
    if (!available() || !authorityAvailable_ || !verifyOwner()
        || mailboxScopes_.value(group.source.profile) != group.scope
        || (group.undoToken.isEmpty() && !std::ranges::all_of(group.ids, [&](const auto &id) {
            return messageSources_.value(id) == group.source;
        }))) {
        finishChange(true);
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), batch.organization ? u"OrganizeMessages"_s : u"SetMessageFlags"_s);
    call.setAutoStartService(false);
    auto arguments = draftBindings_.value(group.scope)
        + QVariantList{group.source.folder, group.ids, batch.action};
    if (batch.organization)
        arguments << batch.destination << group.undoToken;
    call.setArguments(arguments);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call,
        static_cast<int>(std::max<qint64>(1, batch.deadline.remainingTime()))), this);
    batch.watcher = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, group] {
        watcher->deleteLater();
        if (!batch_ || batch_->watcher != watcher)
            return;
        auto &batch = *batch_;
        batch.watcher = nullptr;
        const auto reply = watcher->reply();
        const auto result = normalizedMap(variantMap(reply.arguments().value(0)));
        const auto ids = result.value(u"confirmed"_s);
        const auto confirmed = ids.toStringList();
        const auto state = result.value(u"state"_s);
        const auto token = result.value(u"undoToken"_s);
        const bool undo = batch.action == u"undo";
        const bool canRepeatUndo = undo && confirmed.size() < group.ids.size()
            && (state == u"permission"_s || state == u"access"_s || state == u"unconfirmed"_s);
        const bool classification = Organization::classification(batch.action);
        const bool needsToken = canRepeatUndo || (!undo && !classification && !confirmed.isEmpty());
        const bool valid = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
            && result.size() == (batch.organization ? 3 : 2)
            && (!batch.organization || (needsToken ? validUuid(token)
                : token.metaType().id() == QMetaType::QString && token.toString().isEmpty()))
            && boundedOpaqueIdList(ids) && confirmed.size() <= group.ids.size()
            && boundedText(state, 16, false)
            && QStringList{u"complete"_s, u"permission"_s, u"access"_s, u"needs-sync"_s,
                           u"unconfirmed"_s, u"uncertain"_s, u"unsupported"_s, u"cancelled"_s}.contains(state.toString())
            && (state == u"complete"_s) == (confirmed.size() == group.ids.size())
            && std::ranges::all_of(confirmed, [&](const auto &id) { return group.ids.contains(id); });
        if (!valid) {
            batch.issues.insert(batch.organization ? u"uncertain"_s : u"unconfirmed"_s);
        } else {
            if (state != u"complete"_s)
                batch.issues.insert(state.toString());
            if (classification && !confirmed.isEmpty())
                undoGroups_.clear();
            if (batch.organization && needsToken) {
                if (!undo && !batch.completed)
                    undoGroups_.clear();
                auto reversible = undo ? group.ids : confirmed;
                if (undo)
                    reversible.removeIf([&](const auto &id) { return confirmed.contains(id); });
                undoGroups_.append(ChangeGroup{group.source, group.scope, reversible, token.toString()});
            }
            for (const auto &id : confirmed)
                batch.remaining.removeOne(id);
            batch.completed += static_cast<int>(confirmed.size());
        }
        dispatchChange();
    });
}

void EmailClient::finishChange(bool interrupted)
{
    if (!batch_)
        return;
    const auto batch = std::move(*batch_);
    batch_.reset();
    if (batch.watcher)
        batch.watcher->deleteLater();
    QString error;
    bool retryable = false;
    if (interrupted)
        error = tr("The mailbox changed. Sync it to check the result.");
    else if (!batch.remaining.isEmpty()) {
        if (batch.issues.contains(u"uncertain"_s) || batch.issues.contains(u"cancelled"_s))
            error = tr("The result is uncertain. Sync the source and destination folders before trying again.");
        else if (batch.issues.contains(u"unsupported"_s))
            error = Organization::classification(batch.action)
                ? tr("The provider or folder does not support this junk action.")
                : tr("The server or folder does not support this move.");
        else if (batch.issues.contains(u"needs-sync"_s))
            error = tr("Some messages changed. Sync the folder before retrying.");
        else if (batch.issues.contains(u"permission"_s))
            error = tr("Write access denied. Check folder permissions or reconnect Email in Online Accounts.");
        else if (batch.issues.contains(u"access"_s))
            error = tr("Cannot access this account. Unlock your keyring or check Email in Online Accounts.");
        else {
            error = tr("Some changes are unconfirmed. Check your connection and retry.");
            retryable = true;
        }
    }
    if (batch.organization) {
        if (!batch.completed && batch.action != u"undo" && canUndoOrganization() && !error.isEmpty())
            error += tr(" Undo applies to your previous move.");
        emit organizationFinished(batch.action, batch.remaining, error,
                                  retryable && (batch.action != u"undo" || canUndoOrganization()), batch.completed);
    } else {
        if (!interrupted && batch.completed)
            loadMailbox(selectedFolderId_);
        emit messageFlagsFinished(batch.action, batch.remaining, error);
    }
    if (!interrupted)
        emit changed();
}

void EmailClient::selectMessage(const QString &messageId)
{
    requestMessage(messageId, false);
}

void EmailClient::setVisibleMessage(const QString &messageId)
{
    if (visibleMessageId_ == messageId)
        return;
    if (verifiedOwner_.isEmpty()) {
        visibleMessageId_.clear();
        return;
    }

    // Unified and search rows use presentation IDs. Only a completed read
    // of the current page can identify a message for notification suppression.
    QVariantList arguments{QString{}, QString{}, 0ULL, QString{}, QString{}};
    if (!messageId.isEmpty()) {
        const auto source = messageSources_.value(messageId);
        const auto binding = draftBindings_.value(mailboxScopes_.value(source.profile));
        const auto state = reading_.value(u"state"_s).toString();
        if (!available() || binding.size() != 3 || reading_.value(u"messageId"_s) != messageId
            || (state != u"loaded" && state != u"cached"))
            return;
        arguments = binding + QVariantList{source.folder, messageId};
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"SetVisibleMessage"_s);
    call.setAutoStartService(false);
    call.setArguments(arguments);
    visibleMessageId_ = messageId;
    connection_.asyncCall(call, timeout);
}

bool EmailClient::openMessageLink(const QString &messageId, int index, const QString &expectedUrl)
{
    const auto scope = mailboxScopes_.value(messageSources_.value(messageId).profile);
    if (!available() || scope.isEmpty() || !draftBindings_.contains(scope)
        || reading_.value(u"messageId"_s) != messageId || !verifyOwner())
        return false;
    return openReviewedLink(reading_.value(u"links"_s).toList(), index, expectedUrl);
}

QVariantMap EmailClient::bindCalendarProposal(const QVariantMap &proposal, const QString &id, bool external) const
{
    const auto source = messageSources_.value(id);
    const auto scope = mailboxScopes_.value(source.profile);
    if (!available() || id != reading_.value(u"messageId"_s) || !calendarEligible(source)
        || !draftBindings_.contains(scope) || !validMailEvent(proposal)
        || (proposal.contains(u"action"_s) && (!calendarPreferences_.value(u"detect"_s).toBool()
            || !calendarPreferences_.value(u"changes"_s).toBool())))
        return {};
    if (external)
        return proposal.contains(u"action"_s) ? QVariantMap{} : proposal;
    for (const auto &entry : messages_) {
        const auto item = entry.toMap();
        if (item.value(u"messageId"_s) != id)
            continue;
        const auto date = item.value(u"receivedAtUtcMs"_s).toLongLong();
        auto draft = proposal;
        draft[u"mailRevision"_s] = QString::number(date);
        if (!draft.contains(u"action"_s))
            rememberMailSource(draft.value(u"mailKey"_s).toString(), scope, source.folder, id, date);
        return draft;
    }
    return {};
}

bool EmailClient::openCalendarMail(const QString &key)
{
    if (!available() || busy() || !verifyOwner())
        return false;
    const auto item = originalMailSource(key);
    const auto scope = item.value(u"scope"_s).toString();
    const auto profile = mailboxScopes_.key(scope);
    if (profile.isEmpty() || !draftBindings_.contains(scope))
        return false;
    const auto folder = item.value(u"folder"_s).toString();
    const auto id = item.value(u"message"_s).toString();
    // Pages sort newest first, with a UUID tie-break. Seek immediately
    // before this exact message, even when it has left the first page.
    auto before = QUuid(id).toRfc4122();
    for (auto i = before.size(); i > 0; --i) {
        const auto old = static_cast<unsigned char>(before[i - 1]);
        before[i - 1] = static_cast<char>(old - 1);
        if (old)
            break;
    }
    clearSelection();
    selectedProfileId_ = profile;
    pageHistory_.append({item.value(u"date"_s).toLongLong(),
                         QUuid::fromRfc4122(before).toString(QUuid::WithoutBraces)});
    loadMailbox(folder, id);
    emit changed();
    return true;
}

void EmailClient::detectCalendarSuggestion(bool allowAutomatic)
{
    const auto id = reading_.value(u"messageId"_s).toString();
    const auto source = messageSources_.value(id);
    const bool automatic = allowAutomatic && calendarPreferences_.value(u"automatic"_s).toBool();
    const bool changes = calendarPreferences_.value(u"changes"_s).toBool();
    const bool suggest = calendarPreferences_.value(u"suggest"_s).toBool();
    if (!calendarPreferences_.value(u"detect"_s).toBool() || (!suggest && !automatic)
        || !replySource_ || replySource_->sent || replySource_->plainBody.isEmpty()
        || !calendarEligible(source) || dismissedSuggestions_.contains(id)
        || reading_.value(u"moreAttachments"_s).toBool())
        return;
    // Prefer the actual invitation to a second guess from the mail text.
    for (const auto &part : reading_.value(u"attachments"_s).toList()) {
        const auto item = part.toMap();
        if (item.value(u"mimeType"_s).toString().startsWith(u"text/calendar", Qt::CaseInsensitive)
            || item.value(u"name"_s).toString().endsWith(u".ics", Qt::CaseInsensitive))
            return;
    }
    const auto sender = EmailRecipients::mailbox(replySource_->sender).address;
    if (sender.isEmpty())
        return;
    auto *job = new QFutureWatcher<QVariantMap>(this);
    connect(job, &QFutureWatcher<QVariantMap>::finished, this,
        [this, job, id, generation = calendarGeneration_] {
            job->deleteLater();
            if (calendarGeneration_ != generation || reading_.value(u"messageId"_s) != id
                || !available() || !calendarEligible(messageSources_.value(id)))
                return;
            auto draft = job->result();
            if (draft.isEmpty())
                return;
            const bool external = draft.take(u"external"_s).toBool();
            const bool automatic = draft.take(u"automatic"_s).toBool() && visibleMessageId_ == id
                && !automaticInFlight_ && !knownMailEvent(draft.value(u"mailKey"_s).toString());
            if (!calendarPreferences_.value(u"suggest"_s).toBool()) {
                if (automatic) {
                    calendarDraft_ = std::move(draft);
                    addConfirmedEvent(id);
                }
                return;
            }
            const auto day = [](const QVariant &value) {
                return QLocale().toString(QDate::fromString(value.toString(), Qt::ISODate), QLocale::LongFormat);
            };
            const auto time = [](const QVariant &value) {
                return QLocale().toString(QTime::fromString(value.toString(), u"HH:mm"_s), QLocale::ShortFormat);
            };
            const bool allDay = draft.value(u"allDay"_s).toBool();
            auto when = day(draft.value(u"startDate"_s));
            if (!allDay)
                when += u" · "_s + time(draft.value(u"startTime"_s));
            if (draft.value(u"startDate"_s) != draft.value(u"endDate"_s))
                when += u" – "_s + day(draft.value(u"endDate"_s)) + (allDay ? QString{} : u" · "_s);
            else if (!allDay)
                when += u" – "_s;
            when += allDay ? tr(" · All day")
                : time(draft.value(u"endTime"_s)) + u" · "_s + draft.value(u"timeZone"_s).toString();
            const auto action = draft.value(u"action"_s).toString();
            const auto title = action == u"cancel" ? tr("Cancellation notice") : draft.value(u"title"_s).toString();
            if (action == u"cancel")
                when = tr("Check the saved event before removing it.");
            reading_[u"calendarSuggestion"_s] = QVariantMap{
                {u"action"_s, action}, {u"title"_s, title}, {u"location"_s, draft.value(u"location"_s).toString()},
                {u"when"_s, when}, {u"estimatedEnd"_s, draft.value(u"estimatedEnd"_s)}, {u"external"_s, external}};
            calendarDraft_ = std::move(draft);
            if (automatic)
                addConfirmedEvent(id);
            emit readingChanged();
        });
    job->setFuture(QtConcurrent::run([sender, subject = replySource_->subject, text = replySource_->plainBody,
                                     automatic, changes, suggest] {
        bool eligible = false;
        auto draft = confirmationEvent(sender, subject, text, automatic ? &eligible : nullptr);
        if (draft.isEmpty() && changes && suggest)
            draft = confirmationChange(sender, subject, text);
        if (!validMailEvent(draft))
            return QVariantMap{};
        const bool external = !calendardIsDefault();
        if (external && draft.contains(u"action"_s))
            return QVariantMap{};
        draft.insert(u"automatic"_s, automatic && eligible && !external && !draft.contains(u"action"_s));
        draft.insert(u"external"_s, external);
        return draft;
    }));
}

void EmailClient::addConfirmedEvent(const QString &id)
{
    if (!currentSuggestion(id) || !verifyOwner() || !automaticMailCalendarAllowed())
        return;
    const auto event = bindCalendarProposal(calendarDraft_, id, false);
    if (event.isEmpty() || event.contains(u"action"_s) || event.value(u"estimatedEnd"_s).toBool()
        || !event.value(u"invitationUid"_s).toString().isEmpty())
        return;
    automaticInFlight_ = true;
    reading_[u"calendarBusy"_s] = true;
    reading_[u"calendarStatus"_s] = tr("Checking the local calendar…");
    auto *job = new QFutureWatcher<QString>(this);
    connect(job, &QFutureWatcher<QString>::finished, this, [this, job, generation = calendarGeneration_] {
        job->deleteLater();
        automaticInFlight_ = false;
        if (generation != calendarGeneration_)
            return;
        reading_.remove(u"calendarBusy"_s);
        reading_.remove(u"calendarStatus"_s);
        if (!reading_.contains(u"calendarSuggestion"_s)) {
            reading_[u"calendarStatus"_s] = job->result().isEmpty() ? tr("Added to the local calendar.") : job->result();
            calendarDraft_.clear();
        } else {
            reading_[u"calendarError"_s] = job->result();
        }
        emit readingChanged();
    });
    job->setFuture(QtConcurrent::run(calendarWriter_, event));
    emit readingChanged();
}

bool EmailClient::currentSuggestion(const QString &id) const
{
    return available() && !calendarDraft_.isEmpty() && !reading_.value(u"calendarBusy"_s).toBool()
        && reading_.value(u"messageId"_s) == id && calendarEligible(messageSources_.value(id))
        && draftBindings_.contains(mailboxScopes_.value(messageSources_.value(id).profile));
}

void EmailClient::dismissCalendarSuggestion(const QString &id)
{
    if (!currentSuggestion(id))
        return;
    if (dismissedSuggestions_.size() == 256)
        dismissedSuggestions_.removeFirst();
    dismissedSuggestions_.append(id);
    calendarDraft_.clear();
    reading_.remove(u"calendarError"_s);
    reading_.remove(u"calendarSuggestion"_s);
    emit readingChanged();
}

void EmailClient::reviewCalendarSuggestion(const QString &id)
{
    if (!currentSuggestion(id))
        return;
    const bool external = reading_.value(u"calendarSuggestion"_s).toMap().value(u"external"_s).toBool();
    const auto proposal = bindCalendarProposal(calendarDraft_, id, external);
    if (proposal.isEmpty())
        return;
    reading_[u"calendarBusy"_s] = true;
    reading_.remove(u"calendarError"_s);
    auto *job = new QFutureWatcher<QString>(this);
    connect(job, &QFutureWatcher<QString>::finished, this, [this, job, generation = calendarGeneration_] {
        job->deleteLater();
        if (calendarGeneration_ != generation)
            return;
        reading_.remove(u"calendarBusy"_s);
        reading_[u"calendarError"_s] = job->result();
        emit readingChanged();
    });
    job->setFuture(QtConcurrent::run([draft = proposal, external, bus = connection_] {
        return reviewMailEvent(bus, draft, external);
    }));
    emit readingChanged();
}

void EmailClient::checkAttachments()
{
    if (reading_.value(u"checkAttachments"_s).toBool())
        requestMessage(reading_.value(u"messageId"_s).toString(), true);
}

void EmailClient::requestMessage(const QString &messageId, bool check)
{
    if (messageId.isEmpty()) {
        clearReading();
        return;
    }
    // A combined mailbox projects synthetic IDs. Only the verified header
    // page knows the source account and folder that may supply this body.
    const auto source = messageSources_.value(messageId);
    const auto scope = mailboxScopes_.value(source.profile);
    if (!available() || scope.isEmpty() || !draftBindings_.contains(scope))
        return;
    if (readCall_ && reading_.value(u"messageId"_s) == messageId)
        return;
    const auto previous = check ? reading_ : QVariantMap{};
    const auto priorSource = check ? replySource_ : std::nullopt;
    clearReading();
    reading_ = {{u"messageId"_s, messageId}, {u"state"_s, u"loading"_s}};
    if (!verifyOwner()) {
        reading_[u"state"_s] = u"unavailable"_s;
        emit readingChanged();
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), check ? u"CheckAttachments"_s : u"ReadMessage"_s);
    call.setAutoStartService(false);
    call.setArguments(draftBindings_.value(scope) + QVariantList{source.folder, messageId});
    // Cached bodies still return immediately. The engine queues a remote
    // read behind the same account's send, which can exceed the read limit.
    const auto deadline = readTimeout + (sendingOn(source.profile) ? submissionTimeout : 0);
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, deadline), this);
    readCall_ = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, source, messageId, scope, previous, priorSource, generation = ownerGeneration_] {
            watcher->deleteLater();
            if (readCall_ != watcher)
                return;
            readCall_ = nullptr;
            if (!available() || generation != ownerGeneration_ || mailboxScopes_.value(source.profile) != scope
                || messageSources_.value(messageId) != source) {
                clearReading();
                return;
            }
            reading_ = readResult(watcher->reply(), source.profile, source.folder, messageId, replySource_);
            if (replySource_ || reading_.contains(u"attachments"_s))
                reading_.insert(u"sourceScope"_s, scope);
            if (replySource_) {
                reading_.insert(u"replyReady"_s, true);
                reading_.insert(u"contactMailboxes"_s, ReplyMessage::contactMailboxes(*replySource_));
            }
            if (!previous.isEmpty() && reading_.value(u"state"_s) != u"loaded"_s
                && reading_.value(u"state"_s) != u"cached"_s && !reading_.contains(u"attachments"_s)) {
                reading_ = previous;
                reading_.remove(u"calendarSuggestion"_s);
                reading_.remove(u"calendarError"_s);
                reading_.remove(u"calendarBusy"_s);
                reading_.remove(u"calendarStatus"_s);
                replySource_ = priorSource;
                reading_.insert(u"checkFailed"_s, true);
            } else if (reading_.isEmpty()) {
                reading_ = {{u"messageId"_s, messageId}, {u"state"_s, u"unavailable"_s}};
            }
            detectCalendarSuggestion(previous.isEmpty());
            emit readingChanged();
        });
    emit readingChanged();
}

void EmailClient::downloadAttachment(const QString &id)
{
    if (!id.isEmpty())
        startTransfer({id}, false);
}

void EmailClient::downloadAllAttachments()
{
    startTransfer({}, true);
}

void EmailClient::startTransfer(const QStringList &ids, bool all)
{
    if (!available() || readCall_ || !pendingFiles_.isEmpty() || received_.exporting()
        || (all && reading_.value(u"moreAttachments"_s).toBool()))
        return;
    const auto parts = Emaild::parseParts(reading_.value(u"attachments"_s).toList());
    if (!parts || parts->isEmpty())
        return;
    QSet<QString> downloaded;
    for (const auto &item : received_.items())
        downloaded.insert(item.toMap().value(u"id"_s).toString());
    QList<Emaild::ReceivedPart> missing;
    qint64 minimum = received_.totalBytes();
    for (const auto &part : *parts) {
        if ((!all && !ids.contains(part.id)) || downloaded.contains(part.id))
            continue;
        if (!part.downloadable)
            return;
        if (!part.encodedSize)
            minimum += part.size;
        missing.append(part);
    }
    if (missing.isEmpty()) {
        if (pendingResponse_)
            finishTransfer(u"failed"_s);
        return;
    }
    pendingFiles_ = std::move(missing);
    transfer_ = {{u"all"_s, all}, {u"total"_s, int(pendingFiles_.size())}, {u"index"_s, 1},
                 {u"id"_s, pendingFiles_.first().id}, {u"progress"_s, -1}};
    if (minimum > EmailAttachment::maxTotalBytes)
        finishTransfer(u"limit"_s);
    else
        downloadNext();
}

void EmailClient::downloadNext()
{
    const auto part = pendingFiles_.first();
    const auto messageId = reading_.value(u"messageId"_s).toString();
    const auto source = messageSources_.value(messageId);
    const auto scope = mailboxScopes_.value(source.profile);
    if (!available() || scope.isEmpty() || !draftBindings_.contains(scope) || !verifyOwner()) {
        finishTransfer(u"failed"_s);
        return;
    }
    const auto requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"DownloadAttachment"_s);
    call.setAutoStartService(false);
    call.setArguments(QVariantList{requestId} + draftBindings_.value(scope)
        + QVariantList{source.folder, messageId, part.id});
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, readTimeout), this);
    transferCall_ = watcher;
    transferId_ = requestId;
    transfer_[u"id"_s] = part.id;
    transfer_[u"state"_s] = u"downloading"_s;
    transfer_[u"index"_s] = transfer_.value(u"total"_s).toInt() - int(pendingFiles_.size()) + 1;
    transfer_[u"progress"_s] = -1;
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, requestId, source, scope, messageId, part, generation = ownerGeneration_] {
            watcher->deleteLater();
            if (watcher != transferCall_ || transferId_ != requestId)
                return;
            transferCall_ = nullptr;
            if (!available() || generation != ownerGeneration_ || mailboxScopes_.value(source.profile) != scope
                || messageSources_.value(messageId) != source || reading_.value(u"messageId"_s) != messageId) {
                clearReading();
                return;
            }
            const auto reply = watcher->reply();
            const auto result = reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
                ? normalizedMap(variantMap(reply.arguments().first())) : QVariantMap{};
            const auto version = result.value(u"version"_s);
            const auto state = result.value(u"state"_s);
            const auto data = result.value(u"data"_s);
            const auto matches = [&](const QString &key, const QString &expected) {
                const auto value = result.value(key);
                return value.typeId() == QMetaType::QString && value.toString() == expected;
            };
            if (version.typeId() != QMetaType::UInt || version.toUInt() != 1
                || !matches(u"requestId"_s, requestId) || !matches(u"attachmentId"_s, part.id)
                || !matches(u"profileId"_s, source.profile) || !matches(u"folderId"_s, source.folder)
                || !matches(u"messageId"_s, messageId) || state.typeId() != QMetaType::QString) {
                finishTransfer(u"failed"_s);
                return;
            }
            if (state != u"ready"_s || result.size() != 8 || data.typeId() != QMetaType::QByteArray) {
                finishTransfer(state == u"limit"_s ? u"limit"_s : u"failed"_s);
                return;
            }
            const auto size = data.toByteArray().size();
            if (size > EmailAttachment::maxFileBytes || received_.totalBytes() + size > EmailAttachment::maxTotalBytes) {
                finishTransfer(u"limit"_s);
                return;
            }
            if ((!part.encodedSize && size != part.size)
                || !received_.appendReceived(scope, messageId,
                    {{u"id"_s, part.id}, {u"name"_s, part.name}, {u"data"_s, data}})) {
                finishTransfer(u"failed"_s);
                return;
            }
            if (transferId_ != requestId)
                return;
            pendingFiles_.removeFirst();
            if (pendingFiles_.isEmpty())
                finishTransfer(u"ready"_s);
            else
                downloadNext();
        });
    emit transferChanged();
}

void EmailClient::attachmentProgress(const QString &requestId, int progress)
{
    if (!transferCall_ || requestId != transferId_ || progress < 0 || progress > 100
        || progress <= transfer_.value(u"progress"_s).toInt())
        return;
    transfer_[u"progress"_s] = progress;
    emit transferChanged();
}

void EmailClient::finishTransfer(const QString &state)
{
    pendingFiles_.clear();
    transferId_.clear();
    transfer_[u"state"_s] = state;
    if (state == u"ready")
        transfer_[u"progress"_s] = 100;
    const auto pending = std::exchange(pendingResponse_, std::nullopt);
    emit transferChanged();
    if (!pending)
        return;
    if (state == u"ready") {
        requestDraft(pending->operation, pending->scope, pending->values);
        return;
    }
    const auto error = state == u"cancelled" ? tr("Download canceled. No draft was created.")
        : state == u"limit" ? tr("The attachments exceed the download limit. Select fewer files or release downloaded copies.")
        : tr("An attachment could not be downloaded. Retry or deselect it.");
    emit draftFinished(pending->operation, pending->scope, {}, error);
}

void EmailClient::cancelAttachment()
{
    if (transferId_.isEmpty())
        return;
    if (transferCall_) {
        transferCall_->deleteLater();
        transferCall_ = nullptr;
        if (!verifiedOwner_.isEmpty()) {
            auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
                QString::fromLatin1(interface), u"CancelAttachment"_s);
            call.setAutoStartService(false);
            call << transferId_;
            connection_.asyncCall(call, timeout);
        }
    }
    finishTransfer(u"cancelled"_s);
}

EmailClient::PageKey EmailClient::pageKey(const QVariantList &rows, uint limit)
{
    PageKey key;
    for (const auto &entry : rows) {
        const auto row = entry.toMap();
        if (row.value(u"conversationContext"_s).toBool())
            continue;
        key.id = row.value(u"messageId"_s).toString();
        key.date = row.value(u"receivedAtUtcMs"_s).toLongLong();
        if (!key.length) {
            key.firstDate = key.date;
            key.firstId = key.id;
        }
        key.ids.append(QUuid(key.id));
        if (++key.length == limit)
            break;
    }
    return key;
}

EmailClient::PageKey EmailClient::mailboxCursor() const
{
    if (awaitingOlder_ && !awaitingOlder_->checked.isEmpty())
        return awaitingOlder_->checked.last();
    const auto page = awaitingOlder_ && awaitingOlder_->checking >= 0
        ? awaitingOlder_->checking : pageHistory_.size();
    return page ? pageHistory_.at(page - 1) : PageKey{};
}

bool EmailClient::checkOlderPage(const QString &folder, const QVariantList &headers, qsizetype count, bool more)
{
    // An arrival or removal can shift every subsequent page boundary.
    // Recognize a new row across the entire visited interval, and rebuild
    // the Newer cursors from the current visible order as we go.
    auto &load = *awaitingOlder_;
    if (load.checked.isEmpty()) {
        if (load.checking)
            load.checked.append(pageHistory_.first()); // Calendar seek cursor.
        for (const auto &page : std::as_const(pageHistory_))
            for (const auto &id : page.ids)
                load.seen.insert(id);
        for (const auto &id : std::as_const(load.last.ids))
            load.seen.insert(id);
    }
    const auto &first = load.checking < pageHistory_.size() ? pageHistory_.at(load.checking) : load.last;
    qsizetype prefix = 0;
    bool inserted = false;
    for (const auto &entry : headers) {
        const auto row = entry.toMap();
        if (row.value(u"conversationContext"_s).toBool())
            continue;
        const auto date = row.value(u"receivedAtUtcMs"_s).toLongLong();
        const auto id = row.value(u"messageId"_s).toString();
        if (date < load.last.date || (date == load.last.date && id > load.last.id))
            break;
        if ((date < first.firstDate || (date == first.firstDate && id >= first.firstId))
            && !load.seen.contains(QUuid(id))) {
            inserted = true;
            break;
        }
        ++prefix;
    }
    if (!inserted && prefix && (prefix < count || more)) {
        auto page = pageKey(headers, prefix);
        // Rebuilding cursors does not mean the user has seen arrivals
        // above the top of the original walk. Keep that bound until Newer.
        if (load.checked.size() == load.checking) {
            page.firstDate = first.firstDate;
            page.firstId = first.firstId;
        }
        load.checked.append(std::move(page));
        if (prefix < count) {
            // Seek past only the visited part of this page, even if the
            // last visited message itself has since disappeared.
            pageHistory_ = std::move(load.checked);
            awaitingOlder_.reset();
        }
        loadMailbox(folder);
        return true;
    }
    pageHistory_ = std::move(load.checked);
    awaitingOlder_.reset();
    return false;
}

void EmailClient::newerMessages()
{
    if (!available() || busy() || !hasNewer() || awaitingOlder_)
        return;
    // A previous page can be shorter than 100 if a provider supplied
    // only part of a page before the next Load older.
    const auto previous = pageHistory_.takeLast();
    loadMailbox(selectedFolderId_, {}, previous.length);
    emit changed();
}

void EmailClient::olderMessages()
{
    if (!available() || busy() || awaitingOlder_ || (!searchActive() && selectedFolderId_.isEmpty()))
        return;
    if (!hasOlder_) {
        if (canFetchOlder_)
            queueSync(selectedProfileId_, true);
        return;
    }
    pageHistory_.append(pageKey(messages_, mailboxPageSize));
    loadMailbox(selectedFolderId_);
    emit changed();
}

void EmailClient::setSnooze(const QString &messageId, qint64 untilUtcMs)
{
    if (changingSnooze())
        return;
    const auto source = messageSources_.value(messageId);
    const auto scope = mailboxScopes_.value(source.profile);
    const auto header = std::ranges::find_if(messages_, [&](const auto &entry) {
        const auto row = entry.toMap();
        return row.value(u"messageId"_s) == messageId && row.value(u"canSnooze"_s).toBool();
    });
    if (!available() || busy() || transferCall_ || searchActive() || awaitingOlder_
        || header == messages_.end() || scope.isEmpty() || !draftBindings_.contains(scope) || !verifyOwner()) {
        emit snoozeFinished(messageId, tr("Check the selected message and account, then try again."));
        return;
    }
    // The window only chooses the new time. Resolve the real account, folder
    // and previous deadline from the verified page, including in Snoozed.
    const auto expected = header->toMap().value(u"snoozedUntilUtcMs"_s).toLongLong();
    if (untilUtcMs == expected || (untilUtcMs && (untilUtcMs <= QDateTime::currentMSecsSinceEpoch()
            || untilUtcMs > lastScheduleMs || untilUtcMs % minuteMs))) {
        emit snoozeFinished(messageId, tr("Choose a different time in the future."));
        return;
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"SetSnooze"_s);
    call.setAutoStartService(false);
    call.setArguments(draftBindings_.value(scope) + QVariantList{source.folder, messageId, expected, untilUtcMs});
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    snoozeCall_ = watcher;
    snoozeMessageId_ = messageId;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, scope, source, messageId] {
        watcher->deleteLater();
        if (snoozeCall_ != watcher)
            return;
        snoozeCall_ = nullptr;
        snoozeMessageId_.clear();
        const auto reply = watcher->reply();
        QString error;
        if (!available() || mailboxScopes_.value(source.profile) != scope) {
            error = tr("Account access changed. Check Snoozed.");
        } else {
            if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
                || !boolean(reply.arguments().first()) || !reply.arguments().first().toBool())
                error = tr("Couldn’t confirm the change. Check Snoozed before trying again.");
            loadMailbox(selectedFolderId_);
        }
        emit snoozeFinished(messageId, error);
        emit changed();
    });
    emit changed();
}

void EmailClient::setInboxFolder(const QString &profileId, const QString &folderId, bool included)
{
    if (!available() || busy() || profileId != selectedProfileId_ || folderId != selectedFolderId_
        || !mailboxScopes_.contains(profileId) || !verifyOwner()
        || !std::ranges::any_of(folders_, [&](const QVariant &entry) {
            const auto folder = entry.toMap();
            return folder.value(u"folderId"_s) == folderId
                && folder.value(u"canIncludeInInbox"_s).toBool()
                && folder.value(u"includedInInbox"_s).toBool() != included;
        }))
        return;
    const auto scope = mailboxScopes_.value(profileId);
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), u"SetInboxFolder"_s);
    call.setAutoStartService(false);
    call.setArguments(draftBindings_.value(scope) + QVariantList{folderId, included});
    settingInbox_ = true;
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, profileId, folderId, scope, generation = ownerGeneration_] {
        const auto reply = watcher->reply();
        watcher->deleteLater();
        settingInbox_ = false;
        if (generation == ownerGeneration_ && available() && mailboxScopes_.value(profileId) == scope
            && (selectedProfileId_ == profileId || isUnified(selectedProfileId_))) {
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1
                && boolean(reply.arguments().first()) && reply.arguments().first().toBool()) {
                loadMailbox(selectedFolderId_);
            } else if (selectedProfileId_ == profileId && selectedFolderId_ == folderId) {
                mailboxError_ = tr("Could not update All Inboxes. Check the folder and try again.");
            }
        }
        emit changed();
    });
    emit changed();
}

void EmailClient::loadMailbox(QString folderId, const QString &originalMessage, uint pageLength)
{
    if (!verifyOwner()) {
        mailboxError_ = tr("Could not verify the local Emaild service.");
        return;
    }
    const bool unified = isUnified(selectedProfileId_);
    const bool search = searchActive();
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), search ? u"SearchMessages"_s
            : unified ? u"GetUnifiedPage"_s : u"GetMailboxPage"_s);
    searchError_.clear();
    if (search)
        call << searchQuery_;
    else if (unified)
        call << unifiedRole(selectedProfileId_);
    else
        call << selectedProfileId_ << folderId;
    const auto cursor = mailboxCursor();
    const auto limit = pageLength ? pageLength : mailboxPageSize;
    call << cursor.date << cursor.id << limit;
    call.setAutoStartService(false);
    mailboxLoading_ = true;
    const auto serial = ++mailboxSerial_;
    auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, search ? 60000 : timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, serial, folderId, unified, search, originalMessage, limit] {
            const auto reply = watcher->reply();
            watcher->deleteLater();
            if (serial != mailboxSerial_ || !available())
                return;
            mailboxLoading_ = false;
            if (reply.type() == QDBusMessage::ErrorMessage && !search && !unified && !folderId.isEmpty()
                && reply.errorName() == u"org.hyprshelld.Email1.Error.NotFound") {
                // A folder can disappear during a refresh. Ask once for the new default.
                clearSelection();
                lastFolders_.remove(selectedProfileId_);
                loadMailbox({});
            } else if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 1
                       || !applyMailbox(normalizedMap(variantMap(reply.arguments().first())), folderId, limit)) {
                if (search) {
                    clearReading();
                    clearPaging();
                    messages_.clear();
                    messageSources_.clear();
                    filingFolders_.clear();
                    searchError_ = tr("Could not search saved mail. Check account access and try again.");
                } else {
                    clearSelection();
                    mailboxError_ = tr("Could not load the local mailbox. Select the account again to retry.");
                }
            }
            if (!originalMessage.isEmpty()) {
                const auto source = messageSources_.value(originalMessage);
                if (source.profile == selectedProfileId_ && source.folder == folderId && calendarEligible(source)
                    && !mailboxLoading_ && serial == mailboxSerial_) {
                    emit changed();
                    if (serial == mailboxSerial_)
                        emit calendarMailReady(source.profile, source.folder, originalMessage);
                    return;
                }
                mailboxError_ = tr("The original email is unavailable. It may have moved or been deleted.");
            }
            emit changed();
            if (batch_ && batch_->reloading && !mailboxLoading_)
                finishChange(false);
        });
}

bool EmailClient::appendConversations(const QVariant &groups, const QString &selected,
                                      const QHash<QString, QVariantList> &filing, QVariantList &headers,
                                      QHash<QString, MessageSource> &sources) const
{
    const auto rows = variantList(groups);
    if (!rows || rows->size() > headers.size())
        return false;
    if (rows->isEmpty())
        return true;

    QHash<QString, qsizetype> anchors;
    for (qsizetype i = 0; i < headers.size(); ++i)
        anchors.insert(headers.at(i).toMap().value(u"messageId"_s).toString(), i);

    // Related messages can appear in the current view only. Reads, replies
    // and writes always resolve against their own account and real folder.
    const auto pageSize = headers.size();
    for (const auto &entry : *rows) {
        const auto group = normalizedMap(variantMap(entry));
        const auto members = group.value(u"anchors"_s);
        const auto history = variantList(group.value(u"history"_s));
        const auto partial = group.value(u"truncated"_s);
        const auto preview = group.value(u"preview"_s);
        if (group.size() != 4 || !draftText(preview, 240) || !boundedOpaqueIdList(members)
            || !history || !boolean(partial)
            || history->size() + headers.size() - pageSize > mailboxPageSize)
            return false;
        const auto ids = members.toStringList();
        if (ids.isEmpty() || ids.size() + history->size() < 2 ||
            (ids.size() + history->size() > mailboxPageSize && !partial.toBool()))
            return false;
        const auto profile = sources.value(ids.first()).profile;
        const auto account = std::ranges::find_if(profiles_, [&](const auto &item) {
            return item.toMap().value(u"profileId"_s) == profile;
        });
        if (account == profiles_.end() || !account->toMap().value(u"conversationView"_s).toBool())
            return false;
        const auto folders = filing.value(profile);
        const auto annotate = [&](QVariantMap &row, const QString &folder, bool context) {
            const auto match = std::ranges::find_if(folders, [&](const auto &box) {
                return box.toMap().value(u"folderId"_s) == folder;
            });
            if (match == folders.end())
                return false;
            const auto box = match->toMap();
            const auto role = box.value(u"role"_s).toString();
            static const QSet<QString> eligible{u"inbox"_s, u"sent"_s, u"archive"_s, u"folder"_s,
                                               u"label"_s, u"gmailSent"_s, u"gmailArchive"_s};
            if (!eligible.contains(role))
                return false;
            row.insert(u"conversationId"_s, ids.first());
            if (row.value(u"messageId"_s) == ids.first())
                row.insert(u"conversationPreview"_s, preview);
            row.insert(u"conversationContext"_s, context);
            row.insert(u"conversationTruncated"_s, partial);
            row.insert(u"conversationSent"_s, role == u"sent" || role == u"gmailSent");
            row.insert(u"folderName"_s, box.value(u"name"_s));
            row.insert(u"accountName"_s, account->toMap().value(u"accountName"_s));
            row.insert(u"accountColorSlot"_s, account->toMap().value(u"colorSlot"_s));
            return true;
        };
        for (const auto &id : ids) {
            const auto source = sources.value(id);
            if (source.profile != profile || !anchors.contains(id))
                return false;
            const auto index = anchors.take(id);
            auto row = headers.at(index).toMap();
            if (!annotate(row, source.folder, false))
                return false;
            headers[index] = std::move(row);
        }
        for (const auto &extra : *history) {
            auto message = normalizedMap(variantMap(extra));
            const auto id = message.value(u"messageId"_s).toString();
            const auto folder = message.value(u"folderId"_s).toString();
            if (!validMessage(message, false, profile, {}) || sources.contains(id))
                return false;
            auto row = projectMessage(std::move(message), selectedProfileId_);
            if (!annotate(row, folder, true))
                return false;
            row.insert(u"folderId"_s, selected);
            headers.append(std::move(row));
            sources.insert(id, {profile, folder});
        }
    }
    return true;
}

bool EmailClient::applyMailbox(const QVariantMap &mailbox, const QString &requestedFolder, uint limit)
{
    const bool search = searchActive();
    const bool unified = isUnified(selectedProfileId_);
    const bool snoozed = selectedProfileId_ == snoozedMailbox;
    bool canSnooze = !search && (snoozed || selectedProfileId_ == u"unified-inbox");
    static const QSet<QString> common{u"version"_s, u"state"_s, u"errorCode"_s, u"messages"_s, u"hasMore"_s, u"canFetchOlder"_s};
    static const QSet<QString> specific = common | QSet<QString>{u"profileId"_s, u"selectedFolderId"_s, u"folders"_s};
    static const QSet<QString> combined = common | QSet<QString>{u"olderProfiles"_s};
    static const QSet<QString> withCounts = combined | QSet<QString>{u"inboxUnread"_s};
    const auto version = mailbox.value(u"version"_s);
    const auto state = mailbox.value(u"state"_s).toString();
    const auto error = mailbox.value(u"errorCode"_s).toString();
    const auto messages = variantList(mailbox.value(u"messages"_s));
    const bool more = mailbox.value(u"hasMore"_s).toBool();
    const bool hasCounts = !search && unified && mailbox.contains(u"inboxUnread"_s);
    static const QSet<QString> results{u"version"_s, u"state"_s, u"errorCode"_s,
        u"messages"_s, u"hasMore"_s, u"filingFolders"_s};
    auto expected = search ? results : hasCounts ? withCounts : unified ? combined : specific;
    if (!search && mailbox.contains(u"conversations"_s))
        expected.insert(u"conversations"_s);
    QHash<QString, QVariantList> filing;
    if (mailbox.contains(u"filingFolders"_s)) {
        expected.insert(u"filingFolders"_s);
        const auto accounts = normalizedMap(variantMap(mailbox.value(u"filingFolders"_s)));
        for (auto it = accounts.cbegin(); it != accounts.cend(); ++it) {
            const auto boxes = variantList(it.value());
            if (!mailboxScopes_.contains(it.key()) || (!search && !unified && it.key() != selectedProfileId_)
                || !boxes || boxes->size() > 512)
                return false;
            QSet<QString> known;
            for (const auto &item : *boxes) {
                const auto box = normalizedMap(variantMap(item));
                const auto id = box.value(u"folderId"_s);
                const auto name = box.value(u"name"_s);
                if (box.size() != 3 || !validUuid(id) || known.contains(id.toString())
                    || !draftText(name, 1024) || name.toString().isEmpty()
                    || !boundedText(box.value(u"role"_s), 16, false))
                    return false;
                known.insert(id.toString());
                filing[it.key()].append(box);
            }
        }
    }
    if (!hasExactKeys(mailbox, expected)
        || version.metaType().id() != QMetaType::UInt || version.toUInt() != 1
        || !boundedText(mailbox.value(u"state"_s), 24, false)
        || !validErrorCode(mailbox.value(u"errorCode"_s))
        || (state == u"degraded") != !error.isEmpty()
        || !messages || messages->size() > limit || (more && messages->size() != limit)
        || (!search && !boolean(mailbox.value(u"canFetchOlder"_s))) || !boolean(mailbox.value(u"hasMore"_s)))
        return false;

    QVariantList folders;
    QVariantMap olderProfiles;
    QVariantMap inboxUnread;
    QString selected;
    qulonglong unread = 0;
    if ((search || unified) && state != u"ready" && !(state == u"degraded" && error == u"local-mailbox-unavailable"))
        return false;
    if (search) {
        selected = selectedFolderId_;
    } else if (unified) {
        olderProfiles = normalizedMap(variantMap(mailbox.value(u"olderProfiles"_s)));
        if (mailbox.value(u"canFetchOlder"_s).toBool() != !olderProfiles.isEmpty()
            || (snoozed && !olderProfiles.isEmpty()))
            return false;
        for (auto it = olderProfiles.cbegin(); it != olderProfiles.cend(); ++it) {
            if (!mailboxScopes_.contains(it.key()) || it.value().metaType().id() != QMetaType::LongLong
                || it.value().toLongLong() < 0)
                return false;
        }
        inboxUnread = normalizedMap(variantMap(mailbox.value(u"inboxUnread"_s)));
        for (auto it = inboxUnread.cbegin(); it != inboxUnread.cend(); ++it) {
            if (!mailboxScopes_.contains(it.key()) || !unsignedInteger(it.value())
                || it.value().toULongLong() > static_cast<qulonglong>(std::numeric_limits<qlonglong>::max()))
                return false;
        }
        selected = selectedProfileId_;
        const auto role = unifiedRole(selected);
        const auto row = std::ranges::find_if(profiles_, [&](const auto &entry) {
            return entry.toMap().value(u"profileId"_s) == selected;
        });
        if (row == profiles_.end())
            return false;
        folders.append(QVariantMap{{u"profileId"_s, selected}, {u"folderId"_s, selected},
            {u"name"_s, row->toMap().value(u"accountName"_s)}, {u"role"_s, role}, {u"selectable"_s, true},
            {u"subscribed"_s, true}, {u"totalKnown"_s, false}, {u"total"_s, 0},
            {u"unreadKnown"_s, false}, {u"unread"_s, 0}});
    } else {
        const auto values = variantList(mailbox.value(u"folders"_s));
        if (!validUuid(mailbox.value(u"profileId"_s)) || mailbox.value(u"profileId"_s) != selectedProfileId_
            || !boundedText(mailbox.value(u"selectedFolderId"_s), 36)
            || !QStringList{u"metadata-ready"_s, u"not-synchronized"_s, u"synchronizing"_s, u"degraded"_s}.contains(state)
            || !values || values->size() > 512
            || (state == u"not-synchronized" && !values->isEmpty()))
            return false;
        selected = mailbox.value(u"selectedFolderId"_s).toString();
        if (!requestedFolder.isEmpty() && selected != requestedFolder)
            return false;
        QSet<QString> ids;
        bool found = false;
        for (const auto &value : *values) {
            const auto folder = normalizedMap(variantMap(value));
            const auto id = folder.value(u"folderId"_s).toString();
            if (!validFolder(folder, selectedProfileId_) || ids.contains(id))
                return false;
            ids.insert(id);
            if (id == selected) {
                found = folder.value(u"selectable"_s).toBool();
                canSnooze = folder.value(u"role"_s) == u"inbox"_s
                    || (folder.value(u"canIncludeInInbox"_s).toBool() && folder.value(u"includedInInbox"_s).toBool());
            }
            if (folder.value(u"role"_s) == u"inbox"_s && folder.value(u"unreadKnown"_s).toBool())
                unread = folder.value(u"unread"_s).toULongLong();
            folders.append(folder);
        }
        if (!found && (!selected.isEmpty() || !messages->isEmpty()))
            return false;
    }
    QHash<QString, QString> colors;
    for (const auto &value : std::as_const(profiles_)) {
        const auto account = value.toMap();
        colors.insert(account.value(u"profileId"_s).toString(), account.value(u"colorSlot"_s).toString());
    }
    QVariantList headers;
    auto previous = mailboxCursor();
    QHash<QString, MessageSource> sources;
    for (const auto &value : *messages) {
        auto message = normalizedMap(variantMap(value));
        const auto source = message.value(u"profileId"_s).toString();
        const auto id = message.value(u"messageId"_s).toString();
        QVariant snippet, attachments, until;
        if (snoozed) {
            until = message.take(u"snoozedUntilUtcMs"_s);
            if (!validDraftTime(until) || until.toLongLong() > lastScheduleMs || until.toLongLong() % minuteMs)
                return false;
        }
        if (search) {
            snippet = message.take(u"searchSnippet"_s);
            attachments = message.take(u"hasAttachments"_s);
            if (!boundedText(snippet, 320) || !boolean(attachments)
                || (!snippet.toString().isEmpty() && (!searchQuery_.value(u"includeBody"_s).toBool()
                    || searchQuery_.value(u"text"_s).toString().isEmpty()))
                || (searchQuery_.value(u"attachments"_s).toBool() && !attachments.toBool()))
                return false;
        }
        const auto requiredProfile = search ? searchQuery_.value(u"profileId"_s).toString()
                                            : unified ? QString{} : selectedProfileId_;
        const auto requiredFolder = search ? searchQuery_.value(u"folderId"_s).toString()
                                           : unified ? QString{} : selected;
        if (!validMessage(message, search || unified, requiredProfile, requiredFolder)
            || !mailboxScopes_.contains(source) || sources.contains(id))
            return false;
        sources.insert(id, {source, message.value(u"folderId"_s).toString()});
        const auto date = message.value(u"receivedAtUtcMs"_s).toLongLong();
        if (!previous.id.isEmpty() && (date > previous.date || (date == previous.date && id <= previous.id)))
            return false;
        previous = {date, id};
        auto header = projectMessage(std::move(message), selectedProfileId_);
        header.insert(u"accountColorSlot"_s, colors.value(source));
        header.insert(u"canSnooze"_s, canSnooze);
        if (snoozed)
            header.insert(u"snoozedUntilUtcMs"_s, until);
        if (search) {
            // Display across accounts while keeping the real action target private.
            header.insert(u"profileId"_s, selectedProfileId_);
            header.insert(u"folderId"_s, selected);
            header.insert(u"searchSnippet"_s, snippet);
            header.insert(u"hasAttachments"_s, attachments);
        }
        headers.append(std::move(header));
    }

    if (!search && mailbox.contains(u"conversations"_s)) {
        const auto groups = mailbox.value(u"conversations"_s);
        if (snoozed) {
            const auto rows = variantList(groups);
            if (!rows || !rows->isEmpty())
                return false;
        } else if (!appendConversations(groups, selected, filing, headers, sources)) {
            return false;
        }
    }

    if (awaitingOlder_ && awaitingOlder_->checking >= 0
        && checkOlderPage(selected, headers, messages->size(), more))
        return true;

    const auto openId = reading_.value(u"messageId"_s).toString();
    if (!openId.isEmpty() && sources.value(openId) != messageSources_.value(openId))
        clearReading();
    messageSources_ = std::move(sources);
    filingFolders_ = std::move(filing);

    // A folder may shrink while reading an older page. Reopen its first
    // page rather than leaving a blank reader or requesting the same cursor.
    if (headers.isEmpty() && hasNewer()) {
        clearPaging();
        loadMailbox(selected);
        return true;
    }
    hasOlder_ = more;
    messages_ = std::move(headers);
    mailboxError_.clear();
    if (search) {
        searchError_ = state == u"degraded" ? tr("Some accounts could not be searched.") : QString{};
        return true;
    }
    if (!unified)
        lastFolders_.insert(selectedProfileId_, selected);
    canFetchOlder_ = mailbox.value(u"canFetchOlder"_s).toBool();
    olderProfiles_ = std::move(olderProfiles);
    selectedFolderId_ = selected;
    folders_ = std::move(folders);
    mailboxNotice_ = state == u"degraded" ? tr("Some mail is unavailable. Previously synced headers are kept.")
        : QString{};
    // A cache reply can race the page-completion signal. Its ordinary
    // metadata-ready state does not mean a multi-page check has finished.
    const auto progress = syncStates_.value(selectedProfileId_);
    if (!unified && progress != u"more-mail" && progress != u"catching-up")
        syncStates_.insert(selectedProfileId_, state);
    for (auto &entry : profiles_) {
        auto row = entry.toMap();
        const auto profile = row.value(u"profileId"_s).toString();
        if (hasCounts && mailboxScopes_.contains(profile)) {
            row.insert(u"unread"_s, inboxUnread.value(profile, 0));
            entry = row;
        } else if (profile == selectedProfileId_) {
            row.insert(u"unread"_s, QVariant::fromValue(unread));
            entry = row;
        }
    }
    updateSyncStatus();
    return true;
}

void EmailClient::updateSyncStatus()
{
    const bool pending = !syncQueue_.isEmpty() || !syncRequests_.isEmpty()
        || syncStates_.values().contains(u"synchronizing"_s);
    for (auto &entry : profiles_) {
        auto row = entry.toMap();
        if (!row.value(u"syncEligible"_s).toBool())
            continue;
        const auto id = row.value(u"profileId"_s).toString();
        const auto state = syncStates_.value(id);
        const bool syncing = isUnified(id) ? pending
            : syncRequests_.contains(id) || state == u"synchronizing"
                || std::ranges::any_of(syncQueue_, [&](const auto &job) { return job.profile == id; });
        row[u"syncing"_s] = syncing;
        row[u"statusText"_s] = sendingOn(id) ? tr("Busy sending or checking mail…")
            : syncing ? tr("Syncing headers…")
            : isUnified(id) ? QString{}
            : state == u"more-mail" ? tr("More mail to fetch")
            : state == u"catching-up" ? tr("Checking more mail…")
            : state == u"metadata-ready" ? tr("Headers available")
            : state == u"degraded" ? tr("Sync needs attention")
            : state == u"cancelled" ? tr("Sync stopped") : tr("Ready to sync");
        entry = row;
    }
}

void EmailClient::synchronize(const QString &profileId)
{
    queueSync(profileId, false);
}

void EmailClient::queueSync(const QString &profileId, bool older)
{
    if (!available() || profileId != selectedProfileId_ || awaitingOlder_
        || (!isUnified(profileId) && !mailboxScopes_.contains(profileId)))
        return;
    if (profileId == snoozedMailbox) {
        if (!older && !busy()) {
            loadMailbox(selectedFolderId_);
            emit changed();
        }
        return;
    }
    if (!verifyOwner()) {
        mailboxError_ = tr("Could not verify the local Emaild service.");
        emit changed();
        return;
    }
    const auto role = unifiedRole(profileId);
    const auto target = !role.isEmpty() ? role
        : selectedFolderId_.isEmpty() ? u"inbox"_s : selectedFolderId_;
    // Bind queued work to the clicked mailbox, even if the reader moves
    // to another folder before a worker is available.
    bool added = false;
    for (const auto &value : std::as_const(profiles_)) {
        const auto row = value.toMap();
        const auto id = row.value(u"profileId"_s).toString();
        if (!sendingOn(id) && mailboxScopes_.contains(id) && (!role.isEmpty() || profileId == id)
            && (!older || role.isEmpty() || olderProfiles_.contains(id))
            && !row.value(u"syncing"_s).toBool()) {
            syncQueue_.append({id, target, older});
            added = true;
        }
    }
    if (!added) {
        if (sendingOn(profileId)) {
            mailboxError_ = tr("This account is busy sending or checking mail.");
            emit changed();
        }
        return;
    }
    mailboxError_.clear();
    // Hold the current page until all participating accounts finish.
    if (older)
        awaitingOlder_ = OlderLoad{pageKey(messages_, mailboxPageSize)};
    dispatchSync();
    emit changed();
}

void EmailClient::dispatchSync()
{
    // Keep combined mailbox requests within the engine’s four-profile limit.
    while (available() && syncRequests_.size() < 4 && !syncQueue_.isEmpty()) {
        const auto job = syncQueue_.takeFirst();
        const auto &id = job.profile;
        const auto binding = draftBindings_.value(mailboxScopes_.value(id));
        if (binding.isEmpty())
            continue;
        const auto request = QUuid::createUuid().toString(QUuid::WithoutBraces);
        syncRequests_.insert(id, request);
        auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
            QString::fromLatin1(interface), u"RequestFolderSync"_s);
        call.setAutoStartService(false);
        call.setArguments(QVariantList{request} + binding + QVariantList{job.target, job.older});
        auto *watcher = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, request, id] {
            const auto reply = watcher->reply();
            watcher->deleteLater();
            if (syncRequests_.value(id) != request)
                return;
            if (!validSyncAcknowledgement(reply, request, id)) {
                mailboxChanged(id, u"degraded"_s, u"sync-request-failed"_s);
                return;
            }
        });
    }
    updateSyncStatus();
}

void EmailClient::mailboxChanged(const QString &profileId, const QString &state, const QString &errorCode)
{
    if (!available() || !mailboxScopes_.contains(profileId) || verifiedOwner_.isEmpty())
        return;
    const bool valid = validErrorCode(errorCode)
        && ((state == u"synchronizing" || state == u"metadata-ready") ? errorCode.isEmpty()
            : state == u"cancelled" || (state == u"degraded" && !errorCode.isEmpty()));
    // Older clients already accept cancellation with a reason and never
    // mistake an interrupted catch-up for a failed connection.
    const bool progress = valid && state == u"cancelled"
        && (errorCode == u"more-mail" || errorCode == u"catching-up");
    const auto next = progress ? errorCode : valid ? state : u"degraded"_s;
    syncStates_.insert(profileId, next);
    if (next == u"metadata-ready" || next == u"degraded")
        loadIdentities(mailboxScopes_.value(profileId));
    if (next != u"synchronizing") {
        syncRequests_.remove(profileId);
        dispatchSync();
    } else {
        updateSyncStatus();
    }
    if (searchActive() || selectedProfileId_ == profileId || isUnified(selectedProfileId_)) {
        const bool finished = next != u"synchronizing" && (!isUnified(selectedProfileId_)
            || (syncRequests_.isEmpty() && syncQueue_.isEmpty()));
        if (finished && awaitingOlder_ && awaitingOlder_->checking < 0) {
            // Calendar deep links start with a synthetic seek cursor, not a visited page.
            awaitingOlder_->checking = !pageHistory_.isEmpty() && !pageHistory_.first().length ? 1 : 0;
            loadMailbox(selectedFolderId_);
        } else if ((next == u"metadata-ready" || progress) && !awaitingOlder_) {
            // New headers can push the open conversation off this page.
            // Leave the reader alone until the participating checks finish.
            const bool checking = isUnified(selectedProfileId_) ? syncStates_.values().contains(u"catching-up"_s)
                                                               : next == u"catching-up";
            if (!checking || reading_.isEmpty())
                loadMailbox(selectedFolderId_);
        }
        if (next == u"degraded" && selectedProfileId_ != snoozedMailbox)
            mailboxError_ = tr("Could not sync message headers. Check the connection in Online Accounts.");
    }
    emit changed();
}

void EmailClient::openOnlineAccounts()
{
    if (!QProcess::startDetached(QStringLiteral(HYPRSHELLD_SETTINGS_EXECUTABLE_PATH),
            {QStringLiteral("--route"), QStringLiteral("settings.online-accounts")})) {
        error_ = tr("Could not open Online Accounts settings.");
        emit changed();
    }
}

} // namespace HyprShelld
