#include "email_client.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QProcess>
#include <QSet>
#include <QUuid>

namespace HyprShelld {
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
    if (unwrapped.metaType().id() == qMetaTypeId<QDBusArgument>())
        return qdbus_cast<QVariantMap>(unwrapped);
    return {};
}

QVariantList variantList(const QVariant &value)
{
    const auto unwrapped = unwrap(value);
    if (unwrapped.metaType().id() == QMetaType::QVariantList)
        return unwrapped.toList();
    if (unwrapped.metaType().id() == qMetaTypeId<QDBusArgument>())
        return qdbus_cast<QVariantList>(unwrapped);
    return {};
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
    return QStringList{QStringLiteral("imap-smtp"), QStringLiteral("proton-mail-bridge"),
               QStringLiteral("gmail-api"), QStringLiteral("microsoft-graph-mail"),
               QStringLiteral("fastmail-jmap-mail")}
            .contains(unwrap(profile.value(QStringLiteral("adapterKind"))).toString())
        && QStringList{QStringLiteral("active"), QStringLiteral("paused"),
               QStringLiteral("pause-unconfirmed")}
               .contains(unwrap(profile.value(QStringLiteral("activationState"))).toString())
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

} // namespace

EmailClient::EmailClient(QObject *parent)
    : EmailClient(QDBusConnection::sessionBus(), parent)
{
}

EmailClient::EmailClient(QDBusConnection connection, QObject *parent)
    : QObject(parent), connection_(std::move(connection))
{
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
            state_.clear();
            revision_ = 0;
            preferences_.clear();
            profiles_.clear();
            notice_.clear();
            error_ = owner.isEmpty()
                ? tr("Emaild is unavailable. No mailbox data was changed.")
                : QString();
            emit changed();
            if (failedSave)
                emit saveFailed();
            if (!owner.isEmpty())
                refresh();
        });
    connection_.connect(QString::fromLatin1(service), QString::fromLatin1(path),
        QString::fromLatin1(interface), QStringLiteral("SnapshotChanged"),
        this, SLOT(snapshotChanged(qulonglong)));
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

void EmailClient::start()
{
    if (started_)
        return;
    started_ = true;
    refresh();
}

void EmailClient::refresh()
{
    if (refreshing_) {
        refreshQueued_ = true;
        return;
    }
    if (saving_) {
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
        invalidate(tr("Emaild is unavailable. Local mail storage and queued work were not changed."));
    } else {
        const auto snapshot = variantMap(reply.arguments().first());
        if (!applySnapshot(snapshot))
            invalidate(tr("Emaild returned incompatible status. Update the application and background service together."));
    }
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
        || quiesceGeneration.metaType().id() != QMetaType::ULongLong
        || state.metaType().id() != QMetaType::QString
        || !QStringList{QStringLiteral("ready"), QStringLiteral("quiesced")}.contains(state.toString())
        || mailState.metaType().id() != QMetaType::QString
        || mailState.toString() != QStringLiteral("not-synchronized")
        || !validPreferences(preferences) || profileValues.size() > 64)
        return false;

    QVariantList projectedProfiles;
    projectedProfiles.reserve(profileValues.size());
    QSet<QString> ids;
    bool hasActiveProfile = false;
    for (const auto &value : profileValues) {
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
        const auto status = health != QStringLiteral("ready")
            ? tr("Local mail storage needs attention")
            : activation == QStringLiteral("paused")
            ? tr("Paused in Online Accounts")
            : activation == QStringLiteral("pause-unconfirmed")
            ? tr("Pause needs attention")
            : tr("Access enabled · no mail downloaded");
        projectedProfiles.push_back(QVariantMap{
            {QStringLiteral("profileId"), profileId},
            {QStringLiteral("accountName"), profile.value(QStringLiteral("displayName"))},
            {QStringLiteral("statusText"), status},
            {QStringLiteral("unread"), 0}});
    }
    available_ = true;
    state_ = state.toString();
    revision_ = revision.toULongLong();
    preferences_ = preferences;
    profiles_ = std::move(projectedProfiles);
    if (!preserveSaveError_)
        error_.clear();
    notice_ = profiles_.isEmpty() ? QString()
        : hasActiveProfile
        ? tr("Email access is ready. Mailbox synchronization has not started, and no mailbox data has been requested.")
        : tr("Email access is paused in Online Accounts. No mailbox data has been requested.");
    return true;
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
    const bool validReply = reply.type() == QDBusMessage::ReplyMessage
        && reply.arguments().size() == 1
        && unwrap(reply.arguments().first()).metaType().id() == QMetaType::ULongLong
        && unwrap(reply.arguments().first()).toULongLong() >= revision_;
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
    revision_ = unwrap(reply.arguments().first()).toULongLong();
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

void EmailClient::invalidate(const QString &message, const bool failedSave)
{
    const bool wasSaving = saving_ || failedSave;
    available_ = false;
    state_.clear();
    revision_ = 0;
    preferences_.clear();
    profiles_.clear();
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
