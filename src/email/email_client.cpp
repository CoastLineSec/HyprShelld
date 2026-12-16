#include "email_client.h"

#include "application/session_bus_peer.h"
#include "email_attachment.h"

#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QProcess>
#include <QSet>
#include <QUuid>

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

bool validPreferences(const QVariantMap &preferences)
{
    static const QSet<QString> keys{
        QStringLiteral("backgroundEnabled"), QStringLiteral("remoteImagesDefault"),
        QStringLiteral("notificationPreview"), QStringLiteral("messageListDensity"),
        QStringLiteral("readingPane"), QStringLiteral("conversationView")};
    if (!hasExactKeys(preferences, keys)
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
    if (!hasExactKeys(profile, keys)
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

bool draftFields(const QVariantMap &values, bool full)
{
    return draftText(values.value(u"to"_s), 4096)
        && draftText(values.value(u"subject"_s), 998)
        && values.value(u"interrupted"_s).metaType().id() == QMetaType::Bool
        && (!full || (draftText(values.value(u"cc"_s), 4096)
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
    int fields = full ? 9 : 6;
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

std::optional<QVariantMap> draftPage(const QVariantMap &page, bool queried)
{
    const auto items = variantList(page.value(u"items"_s));
    const auto more = page.value(u"hasMore"_s);
    if (page.size() != 2 || !items || items->size() > 50 || !boolean(more)
        || (more.toBool() && items->size() != 50))
        return std::nullopt;
    QVariantList drafts;
    QSet<QString> ids;
    for (const auto &item : *items) {
        auto summary = normalizedMap(variantMap(item));
        const auto id = summary.value(u"draftId"_s).toString();
        const auto created = queried ? summary.take(u"createdUtcMs"_s) : QVariant{};
        if (queried && (!validDraftTime(created) || !summary.contains(u"attachmentCount"_s)))
            return std::nullopt;
        if (!validDraft(summary, false) || ids.contains(id))
            return std::nullopt;
        ids.insert(id);
        const auto revision = summary.take(u"revision"_s);
        if (queried) {
            summary.insert(u"createdUtcMs"_s, created);
            summary.insert(u"revision"_s, revision.toString());
        }
        drafts.append(summary);
    }
    return QVariantMap{{u"drafts"_s, drafts}, {u"hasMore"_s, more}};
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

std::optional<QVariantMap> openDraft(EmailAttachments &attachments, const QString &scope,
                                     const QString &draftId, const QVariant &reply)
{
    auto draft = normalizedMap(variantMap(reply));
    // Older engines omit both fields. A partial response must never turn
    // into a successful edit of a draft with its attachments stripped.
    if (draft.contains(u"attachments"_s) != draft.contains(u"attachmentCount"_s))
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
    if (!attachments.restore(scope, draftId, files))
        return std::nullopt;
    draft.remove(u"updatedUtcMs"_s);
    draft[u"revision"_s] = QString::number(draft.value(u"revision"_s).toULongLong());
    return draft;
}

} // namespace

EmailClient::EmailClient(QObject *parent)
    : EmailClient(QDBusConnection::sessionBus(), parent)
{
}

EmailClient::EmailClient(QDBusConnection connection, QObject *parent, EngineVerifier verifyEngine)
    : QObject(parent), connection_(std::move(connection)), verifyEngine_(std::move(verifyEngine))
{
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
        QString::fromLatin1(interface), QStringLiteral("SnapshotChanged"),
        this, SLOT(snapshotChanged(qulonglong)));
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), QStringLiteral("AuthorityChanged"),
        this, SLOT(authorityChanged(bool)));
    refresh();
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

QString EmailClient::notice() const
{
    if (ready() && !authorityAvailable_)
        return tr("Emaild is read-only until the configuration service reconnects.");
    return notice_;
}

void EmailClient::refresh()
{
    if (!started_)
        return;
    if (refreshing_ || saving_) {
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
        || mailState.toString() != QStringLiteral("not-synchronized")
        || !validPreferences(preferences) || !profileValues || profileValues->size() > 64)
        return false;

    QVariantList projectedProfiles;
    QHash<QString, QVariantList> draftBindings;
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
            : tr("Access enabled · no mail downloaded");
        QString scope;
        if (state.toString() == u"ready" && activation == u"active" && health == u"ready") {
            const auto receipt = profile.value(u"bindingReceipt"_s).toString();
            const auto generation = profile.value(u"generation"_s);
            scope = draftScope(profileId, receipt, generation.toULongLong());
            draftBindings.insert(scope, {profileId, receipt, generation});
        }
        projectedProfiles.push_back(QVariantMap{
            {QStringLiteral("profileId"), profileId},
            {QStringLiteral("draftScope"), scope},
            {QStringLiteral("accountName"), profile.value(QStringLiteral("displayName"))},
            {QStringLiteral("statusText"), status},
            {QStringLiteral("unread"), 0}});
    }
    available_ = true;
    state_ = state.toString();
    revision_ = revision.toULongLong();
    preferences_ = preferences;
    profiles_ = std::move(projectedProfiles);
    draftBindings_ = std::move(draftBindings);
    if (!preserveSaveError_)
        error_.clear();
    if (!ready())
        notice_ = tr("Emaild is preparing to turn off. Local mail is unchanged.");
    else if (needsAttention)
        notice_ = tr("One or more accounts need attention. Check each account’s status.");
    else if (profiles_.isEmpty())
        notice_.clear();
    else if (hasActiveProfile)
        notice_ = tr("Drafts stay on this device. Emaild can’t download or send mail yet.");
    else
        notice_ = tr("Email access is paused in Online Accounts. No mailbox data has been requested.");
    return true;
}

QString EmailClient::newDraftId() const
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void EmailClient::requestDraft(const QString &operation, const QString &scope,
                               const QVariantMap &values)
{
    if (draftCall_) {
        emit draftFinished(operation, scope, {}, tr("Wait for the current draft operation to finish."));
        return;
    }
    auto arguments = draftBindings_.value(scope);
    if (!available() || arguments.isEmpty()) {
        emit draftFinished(operation, scope, {}, tr("Local drafts are unavailable. Check account access and reload status."));
        return;
    }

    const auto draftId = values.value(u"draftId"_s);
    const auto revision = values.value(u"revision"_s);
    const auto expected = revision.toULongLong();
    const bool duplicating = operation == u"duplicate";
    const bool importing = operation == u"import" && values.isEmpty();
    const auto copyId = importing ? preview_.draftId() : duplicating ? newDraftId() : QString{};
    QVariantMap imported;
    const auto include = values.value(u"includeAttachments"_s);
    const bool withFiles = include.metaType().id() == QMetaType::Bool && include.toBool();
    std::optional<QVariantList> submittedFiles;
    QString method;
    if (operation == u"list") {
        const auto offset = values.value(u"offset"_s);
        const auto type = offset.metaType().id();
        if ((type == QMetaType::Int || type == QMetaType::UInt || type == QMetaType::Double)
            && offset.toDouble() >= 0 && offset.toDouble() <= std::numeric_limits<uint>::max()
            && offset.toDouble() == offset.toUInt()) {
            arguments.append(offset.toUInt());
            if (values.size() == 1) {
                method = u"ListDrafts"_s;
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
    } else if (importing) {
        // Bind the reviewed snapshot to this exact account generation. The
        // original file may have changed or disappeared since it was opened.
        const auto draft = preview_.draft();
        if (draft && draftFields(*draft, true)) {
            method = u"SaveDraft"_s;
            arguments << copyId << QVariant::fromValue(0ULL) << *draft;
            imported = *draft;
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
            if (operation == u"discard" && values.size() == 2 && expected > 0) {
                method = u"DiscardDraft"_s;
            } else if (values.size() == (withFiles ? 9 : 8) && draftFields(values, true)
                       && ((operation == u"save" && expected < std::numeric_limits<qint64>::max())
                           || (duplicating && expected && withFiles && !values.value(u"interrupted"_s).toBool()))) {
                method = u"SaveDraft"_s;
                auto fields = values;
                fields.remove(u"draftId"_s);
                fields.remove(u"revision"_s);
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
    if (verifiedOwner_.isEmpty()) {
        auto lookup = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s,
            u"/org/freedesktop/DBus"_s, u"org.freedesktop.DBus"_s, u"GetNameOwner"_s);
        lookup << QString::fromLatin1(service);
        const QDBusReply<QString> owner = connection_.call(lookup, QDBus::Block, 1000);
        if (!owner.isValid() || !owner.value().startsWith(u':') || !verifyEngine_(connection_, owner.value())) {
            emit draftFinished(operation, scope, {}, tr("Could not verify the local Emaild service."));
            return;
        }
        verifiedOwner_ = owner.value();
    }
    auto call = QDBusMessage::createMethodCall(verifiedOwner_, QString::fromLatin1(path),
        QString::fromLatin1(interface), method);
    call.setAutoStartService(false);
    call.setArguments(arguments);
    draftOperation_ = operation;
    draftScope_ = scope;
    draftCall_ = new QDBusPendingCallWatcher(connection_.asyncCall(call, timeout), this);
    connect(draftCall_, &QDBusPendingCallWatcher::finished, this,
        [this, draftId, expected, copyId, submittedFiles, imported, queried = method == u"QueryDrafts"](QDBusPendingCallWatcher *watcher) {
            if (watcher != draftCall_)
                return;
            const auto reply = watcher->reply();
            const auto name = reply.errorName();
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
            if (name == u"org.hyprshelld.Email1.Error.ProfileUnavailable") {
                finishDraft({}, tr("Draft access changed. Reload the account status and try again."));
                return;
            }
            if (reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() == 1) {
                const auto value = reply.arguments().first();
                std::optional<QVariantMap> result;
                if (draftOperation_ == u"list") {
                    result = draftPage(normalizedMap(variantMap(value)), queried);
                } else if (draftOperation_ == u"get") {
                    result = openDraft(attachments_, draftScope_, draftId.toString(), value);
                } else if ((draftOperation_ == u"duplicate" || draftOperation_ == u"import")
                           && value.metaType().id() == QMetaType::ULongLong
                           && value.toULongLong() == 1 && submittedFiles) {
                    // Switch the editor only after the independent copy is committed.
                    if (attachments_.restore(draftScope_, copyId, *submittedFiles)) {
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
            finishDraft({}, draftOperation_ == u"import"
                ? tr("Emaild couldn’t confirm the import. Check Local drafts before trying again.")
                : tr("Emaild couldn’t confirm the draft operation. Check local storage and try again."));
        });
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
    if (draftCall_ && (!available() || !draftBindings_.contains(draftScope_)))
        finishDraft({}, tr("Emaild or account access changed. Check your local drafts before retrying."));
}

void EmailClient::save(const QString &nextDensity, const QString &nextReadingPane)
{
    if (!available() || busy()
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
    saving_ = true;
    preserveSaveError_ = false;
    error_.clear();
    emit changed();
    const auto ownerGeneration = ownerGeneration_;
    auto call = QDBusMessage::createMethodCall(QString::fromLatin1(service),
        QString::fromLatin1(path), QString::fromLatin1(interface),
        QStringLiteral("SetPreferences"));
    call.setArguments({QUuid::createUuid().toString(QUuid::WithoutBraces),
        QVariant::fromValue<qulonglong>(revision_), requested});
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

void EmailClient::authorityChanged(bool available)
{
    if (authorityAvailable_ == available)
        return;
    authorityAvailable_ = available;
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
    notice_.clear();
    saving_ = false;
    error_ = message;
    if (wasSaving)
        emit saveFailed();
}

void EmailClient::selectProfile(const QString &profileId)
{
    Q_UNUSED(profileId)
}

void EmailClient::selectFolder(const QString &profileId, const QString &folderId)
{
    Q_UNUSED(profileId)
    Q_UNUSED(folderId)
}

void EmailClient::selectMessage(const QString &messageId)
{
    Q_UNUSED(messageId)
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
