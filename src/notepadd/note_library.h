#pragma once

#include <QAbstractListModel>

#include <optional>

struct sqlite3;

namespace HyprShelld {

class NoteLibrary final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged)

public:
    struct Note {
        QString id, title, text, revision;
        bool pinned = false;
    };

    explicit NoteLibrary(QObject *parent = nullptr);
    ~NoteLibrary() override;

    static QString directoryPath();
    int count() const { return rows_.size(); }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString query() const { return query_; }
    void setQuery(const QString &query);
    QString error() const { return error_; }
    bool available() const { return db_ != nullptr; }
    Q_INVOKABLE bool open();
    Q_INVOKABLE void clearError();

    std::optional<Note> read(const QString &id);
    std::optional<Note> create(const QString &title, const QString &text);
    std::optional<Note> update(const Note &note);
    bool remove(const QString &id, const QString &revision);

signals:
    void countChanged();
    void queryChanged();
    void errorChanged();
    void availableChanged();

private:
    struct Row {
        QString id, title, preview, revision;
        bool pinned;
        qint64 updated;
    };

    bool fail(const QString &message);
    bool refresh();
    std::optional<Note> write(Note note, bool creating);
    void replaceRow(const QString &id, const Row *replacement, const QString &text = {});

    sqlite3 *db_ = nullptr;
    QList<Row> rows_;
    QString query_, error_;
};

} // namespace HyprShelld
