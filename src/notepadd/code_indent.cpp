#include "code_indent.h"

#include <QTextBlock>
#include <QTextDocument>

namespace HyprShelld::CodeIndent {
namespace {
int leadingWhitespace(QStringView text)
{
    int count = 0;
    while (count < text.size() && (text[count] == u' ' || text[count] == u'\t'))
        ++count;
    return count;
}

void newline(QTextCursor &cursor, const QString &unit, bool python)
{
    cursor.removeSelectedText();
    const auto line = cursor.block().text();
    const auto before = QStringView(line).left(cursor.positionInBlock());
    const auto indent = line.left(leadingWhitespace(before));
    const auto trimmed = before.trimmed();
    const auto last = trimmed.isEmpty() ? QChar() : trimmed.back();
    const auto bracket = QStringView(u"([{").indexOf(last);
    const bool pair = bracket >= 0 && before.size() < line.size()
        && line[before.size()] == QStringView(u")]}")[bracket];

    cursor.insertText(u'\n' + indent);
    if (bracket >= 0 || (python && last == u':'))
        cursor.insertText(unit);
    if (pair) {
        const int inside = cursor.position();
        cursor.insertText(u'\n' + indent);
        cursor.setPosition(inside);
    }
}

int spacesToStop(const QTextCursor &cursor, int width)
{
    const auto line = cursor.block().text();
    int column = 0;
    for (const auto ch : QStringView(line).left(cursor.positionInBlock())) {
        if (ch == u'\t')
            column = 0;
        else if (!ch.isLowSurrogate())
            ++column;
    }
    return width - column % width;
}

void shiftLines(QTextCursor &cursor, const QString &unit, int width, bool indent)
{
    // An endpoint at the start of the following line excludes that line.
    const auto first = cursor.document()->findBlock(cursor.selectionStart());
    const auto last = cursor.document()->findBlock(cursor.hasSelection()
        ? cursor.selectionEnd() - 1 : cursor.position());
    const bool fromStart = cursor.hasSelection() && cursor.selectionStart() == first.position();
    const bool backwards = cursor.position() < cursor.anchor();
    for (auto line = first; line.isValid(); line = line.next()) {
        QTextCursor edit(line);
        if (indent) {
            edit.insertText(unit);
        } else {
            const auto text = line.text().left(width);
            int n = 0;
            while (n < text.size() && text[n] == u' ')
                ++n;
            if (n < text.size() && text[n] == u'\t')
                ++n;
            if (n > 0) {
                edit.setPosition(line.position() + n, QTextCursor::KeepAnchor);
                edit.removeSelectedText();
            }
        }
        if (line == last)
            break;
    }
    // Qt moves both endpoints past insertions. Keep a whole-line selection
    // anchored at the margin, including its new indentation.
    if (indent && fromStart) {
        const int end = cursor.selectionEnd();
        cursor.setPosition(backwards ? end : first.position());
        cursor.setPosition(backwards ? first.position() : end, QTextCursor::KeepAnchor);
    }
}
} // namespace

QTextCursor apply(QTextCursor cursor, Action action, int width, bool spaces, bool python)
{
    if (cursor.isNull())
        return cursor;
    width = qBound(1, width, 16);
    const auto unit = spaces ? QString(width, u' ') : QStringLiteral("\t");
    cursor.beginEditBlock();
    if (action == Action::Newline)
        newline(cursor, unit, python);
    else if (action == Action::Indent && !cursor.hasSelection())
        cursor.insertText(spaces ? QString(spacesToStop(cursor, width), u' ') : unit);
    else
        shiftLines(cursor, unit, width, action == Action::Indent);
    cursor.endEditBlock();
    return cursor;
}

} // namespace HyprShelld::CodeIndent
