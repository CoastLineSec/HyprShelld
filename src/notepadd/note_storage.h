#pragma once

#include "note_library.h"

#include <QStringDecoder>
#include <QUuid>

#include <sqlite3.h>

namespace HyprShelld::NoteStorage {
constexpr int maxBytes = 2 * 1024 * 1024;
constexpr int maxOriginalBytes = 8 * 1024 * 1024;

inline QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

inline QString unavailable()
{
    return NoteLibrary::tr("Cannot access local notes. Check storage permissions and free space, then try again.");
}

inline QString conflict()
{
    return NoteLibrary::tr("This note changed or was deleted elsewhere. Save your changes as a new note.");
}

inline bool validTitle(const QString &title)
{
    if (title.isEmpty() || title.size() > 120 || title.trimmed() != title || !title.isValidUtf16())
        return false;
    for (const auto ch : title) {
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    }
    return true;
}

inline bool validText(const QString &text)
{
    if (text.size() > maxBytes || !text.isValidUtf16())
        return false;
    for (const auto ch : text) {
        if (ch == QChar::ParagraphSeparator || (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t'))
            return false;
    }
    return true;
}

inline QString previewOf(const QString &text)
{
    auto preview = text.left(160);
    if (!preview.isEmpty() && preview.back().isHighSurrogate())
        preview.chop(1);
    return preview.simplified();
}

struct Statement {
    sqlite3_stmt *sql = nullptr;
    Statement(sqlite3 *db, const char *query)
    {
        if (db)
            sqlite3_prepare_v2(db, query, -1, &sql, nullptr);
    }
    Q_DISABLE_COPY_MOVE(Statement)
    ~Statement() { sqlite3_finalize(sql); }

    bool bind(int index, const QByteArray &value)
    {
        return sql && sqlite3_bind_text(sql, index, value.constData(), value.size(), SQLITE_TRANSIENT) == SQLITE_OK;
    }

    bool bind(int index, const QString &value) { return bind(index, value.toUtf8()); }

    bool run(const QStringList &args = {})
    {
        int position = 1;
        for (const auto &value : args)
            if (!bind(position++, value))
                return false;
        return sql && sqlite3_step(sql) == SQLITE_DONE;
    }

    QString text(int column) const
    {
        const auto *data = reinterpret_cast<const char *>(sqlite3_column_text(sql, column));
        if (!data)
            return {};
        // Preserve an initial U+FEFF typed into the editor as part of the note.
        QStringDecoder decoder(QStringDecoder::Utf8,
            QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
        const QString value = decoder.decode(QByteArrayView(data, sqlite3_column_bytes(sql, column)));
        return decoder.hasError() ? QString{} : value;
    }
};

class Transaction {
public:
    explicit Transaction(sqlite3 *db) : db_(db && !sqlite3_exec(db, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) ? db : nullptr) {}
    ~Transaction() { if (db_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr); }
    Q_DISABLE_COPY_MOVE(Transaction)
    explicit operator bool() const { return db_; }
    bool commit()
    {
        if (!db_ || sqlite3_exec(db_, "COMMIT", nullptr, nullptr, nullptr) != SQLITE_OK)
            return false;
        db_ = nullptr;
        return true;
    }
private:
    sqlite3 *db_;
};
} // namespace HyprShelld::NoteStorage
