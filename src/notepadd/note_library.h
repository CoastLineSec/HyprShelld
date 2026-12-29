#pragma once

#include "note_organization.h"

#include <QAbstractListModel>
#include <QByteArray>
#include <QList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <optional>

struct sqlite3;

namespace HyprShelld {

class NoteLibrary final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)
    Q_PROPERTY(QString collection READ collection NOTIFY collectionChanged)
    Q_PROPERTY(QStringList folders READ folders NOTIFY labelsChanged)
    Q_PROPERTY(QStringList tags READ tags NOTIFY labelsChanged)
    Q_PROPERTY(QString folderFilter READ folderFilter NOTIFY viewChanged)
    Q_PROPERTY(QString tagFilter READ tagFilter NOTIFY viewChanged)
    Q_PROPERTY(bool picturesOnly READ picturesOnly NOTIFY viewChanged)
    Q_PROPERTY(QString sortOrder READ sortOrder NOTIFY viewChanged)
    Q_PROPERTY(QVariantList recentlyDeleted READ recentlyDeleted NOTIFY recentlyDeletedChanged)

public:
    static constexpr int maxImages = 16;
    static constexpr int maxImageBytes = 8 * 1024 * 1024;
    static constexpr int maxTotalImageBytes = 32 * 1024 * 1024;
    static constexpr int maxCaptionLength = 240;

    static bool validCaption(const QString &caption);

    struct Image {
        QString id;
        QByteArray bytes, mimeType;
        QString caption{};
    };

    struct Note {
        QString id, title, text, revision;
        bool pinned = false;
        QString collection, remote, etag, state;
        bool readOnly = false;
        int imageCount = -1; // A nonnegative count means an original MIME record is available.
        int localImageCount = 0;
    };

    explicit NoteLibrary(QObject *parent = nullptr);
    ~NoteLibrary() override;

    static QString directoryPath();
    int count() const { return rows_.size(); }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString query() const { return query_; }
    QString collection() const { return collection_; }
    QStringList folders() const { return catalog_.folders; }
    QStringList tags() const { return catalog_.tags; }
    QString folderFilter() const { return view_.folder; }
    QString tagFilter() const { return view_.tag; }
    bool picturesOnly() const { return view_.pictures; }
    QString sortOrder() const { return view_.sort; }
    QVariantList recentlyDeleted() const { return deleted_; }
    bool select(const QString &collection);
    void setQuery(const QString &query);
    QString error() const { return error_; }
    bool available() const { return db_ != nullptr; }
    Q_INVOKABLE bool open();
    Q_INVOKABLE QVariantMap metadata(const QString &id, const QString &revision) const;
    Q_INVOKABLE bool refreshDeleted();
    Q_INVOKABLE bool restoreNote(const QString &id, const QString &revision);
    Q_INVOKABLE bool deleteForever(const QString &id, const QString &revision);
    Q_INVOKABLE bool setView(const QString &folder, const QString &tag, bool pictures, const QString &sort);
    Q_INVOKABLE bool organize(const QString &id, const QString &version, const QString &folder, const QStringList &tags);
    Q_INVOKABLE bool changeLabel(bool tag, const QString &oldName, const QString &newName);
    Q_INVOKABLE void clearError();
    Q_INVOKABLE bool exportOriginal(const QString &id, const QString &revision, const QUrl &file);

    QByteArray originalMessage(const QString &id, const QString &revision) const;
    std::optional<QList<Image>> localImages(const QString &id, const QString &revision);
    std::optional<Note> addImages(const QString &id, const QString &revision, const QList<Image> &images);
    std::optional<Note> removeImage(const QString &id, const QString &revision, const QString &imageId);
    std::optional<Note> moveImage(const QString &id, const QString &revision, const QString &imageId, int toIndex);
    std::optional<Note> setImageCaption(const QString &id, const QString &revision, const QString &imageId,
                                        const QString &caption);
    std::optional<Note> read(const QString &id);
    std::optional<Note> create(const QString &title, const QString &text, const QString &collection = {});
    std::optional<Note> update(const Note &note);
    bool remove(const QString &id, const QString &revision);

signals:
    void countChanged();
    void queryChanged();
    void errorChanged();
    void availableChanged();
    void collectionChanged();
    void labelsChanged();
    void viewChanged();
    void recentlyDeletedChanged();
    void pendingChange();

private:
    friend class EditorTabs;
    struct Typing {
        QString revision;
        qsizetype removed = 0;
    };
    friend class NoteSync;
    friend class NoteBackup;
    friend class NoteHistory;
    void pruneHistory();
    bool connectStorage();
    struct View {
        QString folder, tag;
        bool pictures = false;
        QString sort = QStringLiteral("recent");
        bool operator==(const View &) const = default;
    };
    struct Row {
        QString id, title, preview, revision;
        bool pinned;
        qint64 updated;
        QString state;
        bool readOnly = false;
        int originalImages = -1;
        int localImageCount = 0;
        qint64 sequence = 0;
        QString matchedCaption{};
        int pictureCount() const { return localImageCount + qMax(0, originalImages); }
    };

    bool fail(const QString &message);
    bool moveToTrash(const Note &note);
    bool changeDeleted(const QString &id, const QString &revision, bool restore);
    bool refresh();
    bool refresh(View view, const QString &collection, const QString &query);
    std::optional<QList<Row>> listing(const QString &collection, const NoteOrganization::Catalog &catalog,
                                      const View &view, const QString &query, const QString &id = {}) const;
    static bool precedes(const Row &left, const Row &right, const QString &sort);
    void updateRow(const QString &id);
    void removeRowForNote(const QString &id);
    void replaceRow(const QString &id, const Row *replacement);
    bool beginPublication(Note &draft);
    struct ImageChange;
    std::optional<Note> changeImages(const QString &id, const QString &revision, const ImageChange &change);
    QString writeImages(Note &note, const ImageChange &change);
    QString insertImages(Note &note, const QList<Image> &images);
    std::optional<Note> write(Note note, bool creating, bool fromServer = false,
                              const QByteArray &original = {}, Typing *typing = nullptr);

    sqlite3 *db_ = nullptr;
    QTimer expiry_, historyExpiry_;
    QVariantList deleted_;
    QList<Row> rows_;
    NoteOrganization::Catalog catalog_;
    View view_;
    QString query_, error_, collection_;
};

} // namespace HyprShelld
