#pragma once

#include "message_preview.h"
#include "reply_message.h"
#include "../received_part.h"

#include <QDeadlineTimer>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QHash>
#include <QSet>
#include <QObject>
#include <QTimer>
#include <QUuid>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <optional>

class QDBusPendingCallWatcher;

namespace HyprShelld {

class EmailClient final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantMap mailboxOptions READ mailboxOptions NOTIFY mailboxOptionsChanged)
    Q_PROPERTY(bool mailboxOptionsBusy READ mailboxOptionsBusy NOTIFY mailboxOptionsChanged)
    Q_PROPERTY(QString mailboxOptionsError READ mailboxOptionsError NOTIFY mailboxOptionsChanged)
    Q_PROPERTY(bool syncSettingsBusy READ syncSettingsBusy NOTIFY changed)
    Q_PROPERTY(QString syncSettingsError READ syncSettingsError NOTIFY changed)
    Q_PROPERTY(bool changingFlags READ changingFlags NOTIFY changed)
    Q_PROPERTY(bool changingSnooze READ changingSnooze NOTIFY changed)
    Q_PROPERTY(bool organizing READ organizing NOTIFY changed)
    Q_PROPERTY(bool canUndoOrganization READ canUndoOrganization NOTIFY changed)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY changed)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY changed)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY changed)
    Q_PROPERTY(QVariantList searchFolders READ searchFolders NOTIFY searchFoldersChanged)
    Q_PROPERTY(bool loadingSearchFolders READ loadingSearchFolders NOTIFY searchFoldersChanged)
    Q_PROPERTY(QString searchFoldersError READ searchFoldersError NOTIFY searchFoldersChanged)
    Q_PROPERTY(bool searchActive READ searchActive NOTIFY changed)
    Q_PROPERTY(bool searching READ searching NOTIFY changed)
    Q_PROPERTY(QVariantMap searchQuery READ searchQuery NOTIFY changed)
    Q_PROPERTY(QString searchError READ searchError NOTIFY changed)
    Q_PROPERTY(QVariantList smartMailboxes READ smartMailboxes NOTIFY changed)
    Q_PROPERTY(QString activeSmartMailbox READ activeSmartMailbox NOTIFY changed)
    Q_PROPERTY(QString smartMailboxError READ smartMailboxError NOTIFY changed)
    Q_PROPERTY(bool smartMailboxBusy READ smartMailboxBusy NOTIFY changed)
    Q_PROPERTY(bool rememberSearches READ rememberSearches WRITE setRememberSearches NOTIFY changed)
    Q_PROPERTY(QVariantMap recipientHistory READ recipientHistory NOTIFY recipientHistoryChanged)
    Q_PROPERTY(QVariantList searchHistory READ searchHistory NOTIFY changed)
    Q_PROPERTY(QVariantMap reading READ reading NOTIFY readingChanged)
    Q_PROPERTY(QObject *receivedStore READ receivedStore CONSTANT)
    Q_PROPERTY(QVariantMap transfer READ transfer NOTIFY transferChanged)
    Q_PROPERTY(QString activeFolder READ activeFolder NOTIFY changed)
    Q_PROPERTY(bool hasNewer READ hasNewer NOTIFY changed)
    Q_PROPERTY(bool hasOlder READ hasOlder NOTIFY changed)
    Q_PROPERTY(bool canFetchOlder READ canFetchOlder NOTIFY changed)
    Q_PROPERTY(QObject *messagePreview READ messagePreview CONSTANT)
    Q_PROPERTY(QObject *attachmentStore READ attachmentStore CONSTANT)
    Q_PROPERTY(QObject *spelling READ spelling CONSTANT)
    Q_PROPERTY(QString density READ density NOTIFY changed)
    Q_PROPERTY(QString readingPane READ readingPane NOTIFY changed)
    Q_PROPERTY(int undoSendSeconds READ undoSendSeconds NOTIFY changed)
    Q_PROPERTY(QVariantMap calendarPreferences READ calendarPreferences NOTIFY calendarPreferencesChanged)
    Q_PROPERTY(QVariantList calendarDestinations READ calendarDestinations NOTIFY calendarDestinationsChanged)
    Q_PROPERTY(bool attachmentReminders READ attachmentReminders NOTIFY changed)
    Q_PROPERTY(int sendCountdown READ sendCountdown NOTIFY sendCountdownChanged)
    Q_PROPERTY(QStringList sendTimeZones READ sendTimeZones CONSTANT)

public:
    explicit EmailClient(QObject *parent = nullptr);
    QObject *spelling();
    using EngineVerifier = std::function<bool(const QDBusConnection &, const QString &)>;
    using CalendarWriter = std::function<QString(const QVariantMap &)>;
    EmailClient(QDBusConnection connection, QObject *parent, EngineVerifier verifyEngine = {},
                CalendarWriter calendarWriter = {});

    [[nodiscard]] bool ready() const { return available_ && state_ == QStringLiteral("ready"); }
    [[nodiscard]] bool available() const { return ready() && authorityAvailable_; }
    [[nodiscard]] bool changingFlags() const { return batch_ && !batch_->organization; }
    [[nodiscard]] bool organizing() const { return batch_ && batch_->organization; }
    [[nodiscard]] bool canUndoOrganization() const;
    [[nodiscard]] bool changingSnooze() const { return snoozeCall_ != nullptr; }
    [[nodiscard]] bool submitting() const { return submissionCall_ != nullptr; }
    [[nodiscard]] bool busyForLifecycle() const { return busy() || submitting(); }
    [[nodiscard]] bool busy() const { return batch_.has_value() || refreshing_ || saving_ || pendingSend_ || draftCall_ || mailboxLoading_ || settingInbox_ || changingSnooze() || !identityCalls_.isEmpty(); }
    [[nodiscard]] QString errorMessage() const { return error_.isEmpty() ? mailboxError_ : error_; }
    [[nodiscard]] QString notice() const;
    [[nodiscard]] QVariantList profiles() const;
    [[nodiscard]] QVariantList folders() const { return folders_; }
    [[nodiscard]] QVariantList messages() const { return messages_; }
    [[nodiscard]] QVariantList searchFolders() const { return searchFolders_; }
    [[nodiscard]] bool loadingSearchFolders() const { return loadingSearchFolders_; }
    [[nodiscard]] QString searchFoldersError() const { return searchFoldersError_; }
    Q_INVOKABLE void loadSearchFolders(const QString &profileId);
    [[nodiscard]] bool searchActive() const { return !searchQuery_.isEmpty(); }
    [[nodiscard]] bool searching() const { return searchActive() && mailboxLoading_; }
    [[nodiscard]] QVariantMap searchQuery() const { return searchQuery_; }
    [[nodiscard]] QString searchError() const { return searchError_; }
    [[nodiscard]] bool rememberSearches() const { return rememberSearches_; }
    [[nodiscard]] QVariantList searchHistory() const { return searchHistory_; }
    [[nodiscard]] QVariantList smartMailboxes() const { return smartMailboxes_; }
    [[nodiscard]] QString activeSmartMailbox() const { return activeSmartMailbox_; }
    [[nodiscard]] QString smartMailboxError() const { return smartMailboxError_; }
    [[nodiscard]] bool smartMailboxBusy() const { return smartMailboxCall_ != nullptr; }
    Q_INVOKABLE void reloadSmartMailboxes();
    Q_INVOKABLE void saveSmartMailbox(const QString &id, qulonglong revision,
                                      const QString &name, const QVariantMap &query);
    Q_INVOKABLE void deleteSmartMailbox(const QString &id, qulonglong revision);
    Q_INVOKABLE bool openSmartMailbox(const QString &id);
    void setRememberSearches(bool enabled);
    Q_INVOKABLE void searchMessages(const QVariantMap &query);
    Q_INVOKABLE void clearSearch();
    Q_INVOKABLE void removeSearch(int index);
    Q_INVOKABLE void clearSearchHistory();
    [[nodiscard]] QVariantMap recipientHistory() const { return recipientHistory_; }
    Q_INVOKABLE void requestRecipientHistory(const QString &scope, const QString &action, const QString &address);
    Q_INVOKABLE void releaseRecipientHistory(const QString &scope);
    [[nodiscard]] QVariantMap reading() const;
    [[nodiscard]] QObject *receivedStore() { return &received_; }
    [[nodiscard]] QVariantMap transfer() const { return transfer_; }
    [[nodiscard]] QString activeFolder() const { return selectedFolderId_; }
    [[nodiscard]] bool hasNewer() const { return !pageHistory_.isEmpty(); }
    [[nodiscard]] bool hasOlder() const { return hasOlder_; }
    [[nodiscard]] bool canFetchOlder() const { return canFetchOlder_; }
    [[nodiscard]] QObject *messagePreview() { return &preview_; }
    [[nodiscard]] QObject *attachmentStore() { return &attachments_; }
    [[nodiscard]] QString density() const;
    [[nodiscard]] QString readingPane() const;
    [[nodiscard]] int undoSendSeconds() const;
    [[nodiscard]] bool attachmentReminders() const;
    [[nodiscard]] QVariantMap calendarPreferences() const { return calendarPreferences_; }
    [[nodiscard]] QVariantList calendarDestinations() const { return calendarDestinations_; }
    void setCalendarDestinations(const QVariantList &sources);
    Q_INVOKABLE void setCalendarChoicesActive(bool active) { emit calendarChoicesActive(active); }
    Q_INVOKABLE bool saveCalendarPreferences(const QVariantMap &options);
    [[nodiscard]] int sendCountdown() const { return sendCountdown_; }
    Q_INVOKABLE bool stopPendingSend();
    [[nodiscard]] QStringList sendTimeZones() const;
    Q_INVOKABLE QVariantMap scheduleFields(qint64 utcMs, const QString &timeZone) const;
    Q_INVOKABLE QVariantMap scheduleTime(const QString &date, const QString &time, const QString &timeZone) const;

    void start();

    Q_INVOKABLE void refresh();
    Q_INVOKABLE QObject *attachFormatting(QObject *editorDocument, const QString &formatting);
    Q_INVOKABLE QString newDraftId() const;
    Q_INVOKABLE void requestDraft(const QString &operation, const QString &scope,
                                  const QVariantMap &values);
    void save(const QString &density, const QString &readingPane, const QVariantMap &conversationChanges = {})
    {
        save(density, readingPane, conversationChanges, undoSendSeconds(), attachmentReminders());
    }
    Q_INVOKABLE void save(const QString &density, const QString &readingPane,
                          const QVariantMap &conversationChanges, int undoSeconds, bool reminders);
    [[nodiscard]] QVariantMap mailboxOptions() const { return mailboxOptions_; }
    [[nodiscard]] bool mailboxOptionsBusy() const { return mailboxOptionsCall_ != nullptr; }
    [[nodiscard]] QString mailboxOptionsError() const { return mailboxOptionsError_; }
    Q_INVOKABLE void requestMailboxOptions(const QString &scope);
    Q_INVOKABLE void saveMailboxOptions(const QString &scope, qulonglong revision, const QVariantMap &options);
    [[nodiscard]] bool syncSettingsBusy() const { return syncSave_ != nullptr; }
    [[nodiscard]] QString syncSettingsError() const { return syncSettingsError_; }
    Q_INVOKABLE void saveSyncSettings(const QString &profileId, int interval,
                                      bool allowMetered, bool pauseOnBattery,
                                      bool notificationsEnabled = false,
                                      const QString &notificationPreview = QStringLiteral("count"));
    Q_INVOKABLE void selectProfile(const QString &profileId);
    Q_INVOKABLE void selectFolder(const QString &profileId, const QString &folderId);
    Q_INVOKABLE QVariantList moveDestinations(const QStringList &ids) const;
    Q_INVOKABLE QStringList junkMethods(const QStringList &ids) const;
    Q_INVOKABLE QStringList organizationActions(const QStringList &ids) const;
    Q_INVOKABLE void organizeMessages(const QStringList &ids, const QString &action, const QString &destinationId);
    Q_INVOKABLE void undoOrganization();
    Q_INVOKABLE void setMessageFlag(const QStringList &messageIds, const QString &action);
    Q_INVOKABLE void setSnooze(const QString &messageId, qint64 untilUtcMs);
    Q_INVOKABLE void selectMessage(const QString &messageId);
    Q_INVOKABLE void setVisibleMessage(const QString &messageId);
    Q_INVOKABLE bool openMessageLink(const QString &messageId, int index, const QString &expectedUrl);
    Q_INVOKABLE void checkAttachments();
    Q_INVOKABLE void prepareCalendarReply(const QString &fileId, const QString &identityId, const QString &decision);
    Q_INVOKABLE bool openCalendarMail(const QString &key);
    Q_INVOKABLE void reviewCalendarSuggestion(const QString &messageId);
    Q_INVOKABLE void dismissCalendarSuggestion(const QString &messageId);
    Q_INVOKABLE void downloadAttachment(const QString &id);
    Q_INVOKABLE void downloadAllAttachments();
    Q_INVOKABLE void cancelAttachment();
    Q_INVOKABLE void synchronize(const QString &profileId);
    Q_INVOKABLE void newerMessages();
    Q_INVOKABLE void olderMessages();
    Q_INVOKABLE void setInboxFolder(const QString &profileId, const QString &folderId, bool included);
    Q_INVOKABLE void openOnlineAccounts();

signals:
    void calendarChoicesActive(bool active);
    void calendarPreferencesChanged();
    void calendarDestinationsChanged();
    void calendarMailReady(const QString &profile, const QString &folder, const QString &message);
    void changed();
    void notificationRequested(const QString &profileId, const QString &scope,
                               const QString &folderId, const QString &messageId);
    void mailboxOptionsChanged();
    void mailboxOptionsSaved();
    void syncSettingsSaved();
    void syncSettingsSaveFailed();
    void readingChanged();
    void searchFoldersChanged();
    void smartMailboxSaved(const QString &id);
    void smartMailboxDeleted(const QString &id);
    void recipientHistoryChanged();
    void sendCountdownChanged();
    void outboxChanged();
    void organizationFinished(const QString &action, const QStringList &failedIds,
                              const QString &error, bool retryable, int completed);
    void messageFlagsFinished(const QString &action, const QStringList &failedIds, const QString &error);
    void snoozeFinished(const QString &messageId, const QString &error);
    void transferChanged();
    void saved();
    void saveFailed();
    void draftFinished(const QString &operation, const QString &scope,
                       const QVariantMap &result, const QString &error);

private slots:
    void attachmentProgress(const QString &requestId, int progress);
    void loadSyncStatus();
    void snapshotChanged(qulonglong revision);
    void outboxUpdated(const QDBusMessage &message);
    void snoozedUpdated(const QDBusMessage &message);
    void authorityChanged(bool available);
    void mailboxChanged(const QString &profileId, const QString &state, const QString &errorCode);

private:
    void invalidate(const QString &message, bool saveFailed = false);
    bool applySnapshot(const QVariantMap &snapshot);
    void refreshFinished(const QDBusMessage &reply, quint64 ownerGeneration,
                         quint64 requestSerial);
    void saveFinished(const QDBusMessage &reply, quint64 ownerGeneration,
                      QVariantMap requestedPreferences);
    bool verifyOwner();
    void loadIdentities(const QString &scope);
    QString replyIdentityId() const;
    void clearMail();
    void resetMailboxOptions();
    void submitMailboxOptions(const QString &scope, qulonglong revision, const QVariantMap &changes);
    void clearSelection();
    void leaveSearch();
    void resetSmartMailboxes();
    void requestSmartMailboxes(const QString &method, const QVariantList &arguments = {});
    void clearReading();
    void startChange(const QStringList &ids, const QString &action, const QString &destination, bool organization);
    void dispatchChange();
    void finishChange(bool interrupted);
    void requestMessage(const QString &messageId, bool check);
    [[nodiscard]] bool readingWaitsForSend() const;
    void startTransfer(const QStringList &ids, bool all);
    QVariantList invitedIdentities(const QString &message, const QVariantMap &options) const;
    ReplyMessage::Result calendarResponse(const QString &scope, const QVariantMap &values) const;
    ReplyMessage::Result responseDraft(const QString &operation, const QString &scope, const QVariantMap &values);
    void downloadNext();
    void finishTransfer(const QString &state);
    void clearPaging();
    void queueSync(const QString &profileId, bool older);
    void loadMailbox(QString folderId, const QString &originalMessage = {}, uint pageLength = 0);
    bool applyMailbox(const QVariantMap &mailbox, const QString &requestedFolder, uint limit);
    void dispatchSync();
    void updateSyncStatus();
    [[nodiscard]] bool sendingOn(const QString &profile) const;
    void finishSubmission(const QVariantMap &result, const QString &error);
    void finishDraft(const QVariantMap &result, const QString &error);
    void finishTemplates(const QDBusMessage &reply, const QVariantMap &change);
    void cancelUnavailableDraft();
    QString sendingProvider(const QString &scope) const;
    void updateSendCountdown();
    void processDraft(const QString &operation, const QString &scope, const QVariantMap &values,
                      bool afterDelay);

    QDBusConnection connection_;
    EngineVerifier verifyEngine_;
    QString verifiedOwner_;
    void failSyncSettings();
    QDBusPendingCallWatcher *syncSave_ = nullptr;
    QDBusPendingCallWatcher *syncStatusCall_ = nullptr;
    QHash<QString, QVariantMap> syncStatus_;
    QString syncSettingsError_;
    QDBusPendingCallWatcher *mailboxOptionsCall_ = nullptr;
    QVariantMap mailboxOptions_;
    QString mailboxOptionsScope_;
    QString mailboxOptionsError_;
    QString handledNotification_;
    QHash<QString, QVariantList> draftBindings_;
    QHash<QString, QVariantMap> directories_;
    QHash<QString, QDBusPendingCallWatcher *> identityCalls_;
    EmailMessagePreview preview_{this};
    EmailAttachments attachments_{this};
    QObject *spelling_ = nullptr;
    struct PendingSend {
        QString scope;
        QString provider;
        QVariantMap request;
        QDeadlineTimer deadline;
    };
    std::optional<PendingSend> pendingSend_;
    QTimer sendTimer_;
    int sendCountdown_ = 0;
    QDBusPendingCallWatcher *submissionCall_ = nullptr;
    QString submissionOperation_;
    QString submissionScope_;
    QString submissionId_;
    QDBusPendingCallWatcher *draftCall_ = nullptr;
    QString draftOperation_;
    QString draftScope_;
    quint64 ownerGeneration_ = 0;
    quint64 refreshSerial_ = 0;
    quint64 revision_ = 0;
    bool started_ = false;
    bool refreshing_ = false;
    bool refreshQueued_ = false;
    bool saving_ = false;
    bool preserveSaveError_ = false;
    bool available_ = false;
    bool authorityAvailable_ = true;
    QString state_;
    QString error_;
    QString notice_;
    QVariantMap preferences_;
    QVariantList profiles_;
    QVariantList folders_;
    QVariantList messages_;
    struct MessageSource {
        QString profile;
        QString folder;
        bool operator==(const MessageSource &) const = default;
    };
    bool calendarEligible(const MessageSource &source) const;
    QVariantMap bindCalendarProposal(const QVariantMap &event, const QString &id, bool external) const;
    void detectCalendarSuggestion(bool allowAutomatic);
    void addConfirmedEvent(const QString &messageId);
    QVariantMap calendarPreferences_;
    QVariantList calendarDestinations_;
    CalendarWriter calendarWriter_;
    bool automaticInFlight_ = false;
    bool currentSuggestion(const QString &messageId) const;
    QVariantMap calendarDraft_;
    QStringList dismissedSuggestions_;
    quint64 calendarGeneration_ = 0;
    QHash<QString, MessageSource> messageSources_;
    bool appendConversations(const QVariant &groups, const QString &selected,
                             const QHash<QString, QVariantList> &filing, QVariantList &headers,
                             QHash<QString, MessageSource> &sources) const;
    QHash<QString, QVariantList> filingFolders_;
    struct ChangeGroup {
        MessageSource source;
        QString scope;
        QStringList ids;
        QString undoToken;
    };
    QList<ChangeGroup> undoGroups_;
    struct ChangeBatch {
        QString action;
        QStringList remaining;
        QList<ChangeGroup> groups;
        bool organization = false;
        QString destination;
        int completed = 0;
        bool reloading = false;
        QSet<QString> issues;
        QDeadlineTimer deadline{120000};
        QDBusPendingCallWatcher *watcher = nullptr;
    };
    std::optional<ChangeBatch> batch_;
    QVariantMap reading_;
    QString visibleMessageId_;
    std::optional<ReplyMessage::Source> replySource_;
    struct PendingResponse {
        QString operation, scope;
        QVariantMap values;
    };
    std::optional<PendingResponse> pendingResponse_;
    QDBusPendingCallWatcher *readCall_ = nullptr;
    EmailAttachments received_{this};
    QVariantMap transfer_;
    QList<Emaild::ReceivedPart> pendingFiles_;
    QString transferId_;
    QDBusPendingCallWatcher *transferCall_ = nullptr;
    QString selectedProfileId_;
    QString selectedFolderId_;
    quint64 mailboxSerial_ = 0;
    bool mailboxLoading_ = false;
    QString mailboxError_;
    QString mailboxNotice_;
    QHash<QString, QString> mailboxScopes_;
    QHash<QString, QString> lastFolders_;
    struct PageKey {
        qlonglong date = 0;
        QString id;
        uint length = 0;
        QList<QUuid> ids{};
        qlonglong firstDate = 0;
        QString firstId{};
    };
    struct OlderLoad {
        PageKey last;
        qsizetype checking = -1; // Wait for every participating account first.
        QSet<QUuid> seen{};
        QList<PageKey> checked{};
    };
    [[nodiscard]] static PageKey pageKey(const QVariantList &rows, uint limit);
    [[nodiscard]] PageKey mailboxCursor() const;
    bool checkOlderPage(const QString &folder, const QVariantList &headers, qsizetype count, bool more);
    QList<PageKey> pageHistory_;
    QList<PageKey> folderHistory_;
    QVariantList searchFolders_;
    bool loadingSearchFolders_ = false;
    QString searchFoldersError_;
    quint64 searchFolderSerial_ = 0;
    QVariantMap searchQuery_;
    QString searchError_;
    QVariantList searchHistory_;
    QVariantList smartMailboxes_;
    QString activeSmartMailbox_;
    QString smartMailboxError_;
    QDBusPendingCallWatcher *smartMailboxCall_ = nullptr;
    QVariantMap recipientHistory_;
    QDBusPendingCallWatcher *recipientCall_ = nullptr;
    bool rememberSearches_ = false;
    bool hasOlder_ = false;
    bool canFetchOlder_ = false;
    QVariantMap olderProfiles_;
    std::optional<OlderLoad> awaitingOlder_;
    bool settingInbox_ = false;
    QDBusPendingCallWatcher *snoozeCall_ = nullptr;
    QString snoozeMessageId_;
    QHash<QString, QString> syncStates_;
    QHash<QString, QString> syncRequests_;
    struct SyncIntent {
        QString profile;
        QString target;
        bool older;
    };
    QList<SyncIntent> syncQueue_;
};

} // namespace HyprShelld
