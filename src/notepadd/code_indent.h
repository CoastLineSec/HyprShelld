#pragma once

#include <QTextCursor>

namespace HyprShelld::CodeIndent {

enum class Action { Newline, Indent, Unindent };

QTextCursor apply(QTextCursor cursor, Action action, int width, bool spaces, bool python);

} // namespace HyprShelld::CodeIndent
