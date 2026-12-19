#pragma once

#include <QByteArray>
#include <sqlite3.h>

namespace HyprShelld::Contacts {
class Statement final {
public:
  Statement(sqlite3 *db, const char *sql) {
    sqlite3_prepare_v2(db, sql, -1, &s_, nullptr);
  }
  ~Statement() { sqlite3_finalize(s_); }
  Statement(const Statement &) = delete;
  Statement &operator=(const Statement &) = delete;
  bool bind(int i, const QByteArray &value) {
    return s_ && sqlite3_bind_text(s_, i, value.constData(), value.size(),
                                   SQLITE_TRANSIENT) == SQLITE_OK;
  }
  bool bind(int i, int value) {
    return s_ && sqlite3_bind_int(s_, i, value) == SQLITE_OK;
  }
  int step() { return s_ ? sqlite3_step(s_) : SQLITE_ERROR; }
  int number(int column = 0) { return sqlite3_column_int(s_, column); }
  QByteArray text(int column = 0) {
    const auto *data = sqlite3_column_text(s_, column);
    return data ? QByteArray(reinterpret_cast<const char *>(data),
                             sqlite3_column_bytes(s_, column))
                : QByteArray{};
  }

private:
  sqlite3_stmt *s_ = nullptr;
};

inline bool execute(sqlite3 *db, const char *sql) {
  return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

} // namespace HyprShelld::Contacts
