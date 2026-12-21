#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QList>
#include <QUrl>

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

public:
    static constexpr int maxImages = 16;
    static constexpr int maxImageBytes = 8 * 1024 * 1024;
    static constexpr int maxTotalImageBytes = 32 * 1024 * 1024;
    static constexpr int maxCaptionLength = 240;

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
    bool select(const QString &collection);
    void setQuery(const QString &query);
    QString error() const { return error_; }
    bool available() const { return db_ != nullptr; }
    Q_INVOKABLE bool open();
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
    void pendingChange();

private:
    friend class NoteSync;
    struct Row {
        QString id, title, preview, revision;
        bool pinned;
        qint64 updated;
        QString state;
        bool readOnly = false;
        bool hasOriginal = false;
        int localImageCount = 0;
    };

    bool fail(const QString &message);
    bool refresh();
    bool beginPublication(Note &draft);
    struct ImageChange;
    std::optional<Note> changeImages(const QString &id, const QString &revision, const ImageChange &change);
    QString writeImages(Note &note, const ImageChange &change, qint64 &updated);
    QString insertImages(Note &note, const QList<Image> &images);
    std::optional<Note> write(Note note, bool creating, bool fromServer = false,
                              const QByteArray &original = {});
    void replaceRow(const QString &id, const Row *replacement, const QString &text = {});

    sqlite3 *db_ = nullptr;
    QList<Row> rows_;
    QString query_, error_, collection_;
};

} // namespace HyprShelld
