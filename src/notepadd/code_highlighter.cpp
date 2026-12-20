#include "code_highlighter.h"

#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/Theme>
#include <QTextDocument>
#include <QTextLayout>
#include <algorithm>

namespace HyprShelld {
namespace {
using namespace KSyntaxHighlighting;

constexpr auto brackets = QStringView(u"()[]{}");
constexpr auto literal = QTextFormat::UserProperty;
constexpr int maxLine = 16384;

Repository &repository()
{
    static Repository repo;
    return repo;
}

// The grammar already identified comments and literals. Mask those runs
// in a temporary line, keeping every UTF-16 offset aligned with the editor.
QString codeLine(const QTextBlock &block)
{
    QString text = block.text();
    const auto ranges = block.layout()->formats();
    for (const auto &range : ranges) {
        if (range.format.hasProperty(literal) && range.start >= 0 && range.start < text.size())
            std::fill_n(text.begin() + range.start, qMin<qsizetype>(range.length, text.size() - range.start), u' ');
    }
    return text;
}

QTextCursor findPair(QTextDocument *document, int position)
{
    if (position < 0 || position >= document->characterCount())
        return {};
    if (!brackets.contains(document->characterAt(position))) {
        if (!position || !brackets.contains(document->characterAt(position - 1)))
            return {};
        --position;
    }
    const bool closing = brackets.indexOf(document->characterAt(position)) % 2;
    const int step = closing ? -1 : 1;
    auto block = document->findBlock(position);
    int column = position - block.position();
    QString expected;
    // Bound work for unmatched brackets and pasted or minified files.
    int remaining = 32768;
    for (int line = 0; block.isValid() && line < 512; ++line) {
        if (block.length() > maxLine + 1)
            return {};
        const auto text = codeLine(block);
        for (; column >= 0 && column < text.size(); column += step) {
            if (--remaining < 0)
                return {};
            const int index = brackets.indexOf(text.at(column));
            if (index < 0) {
                if (expected.isEmpty())
                    return {};
                continue;
            }
            if (index % 2 == closing) {
                expected.append(brackets.at(index + step));
            } else {
                if (expected.isEmpty() || expected.back() != text.at(column))
                    return {};
                expected.chop(1);
                if (expected.isEmpty()) {
                    QTextCursor pair(document);
                    pair.setPosition(position);
                    pair.setPosition(block.position() + column, QTextCursor::KeepAnchor);
                    return pair;
                }
            }
        }
        block = closing ? block.previous() : block.next();
        column = closing && block.isValid() ? block.length() - 2 : 0;
    }
    return {};
}
} // namespace

CodeHighlighter::CodeHighlighter(QTextDocument *document) : SyntaxHighlighter(document)
{
}

QStringList CodeHighlighter::languages()
{
    static const QStringList languages = [] {
        QStringList names;
        for (const auto &def : repository().definitions())
            if (def.isValid() && !def.isHidden())
                names.append(def.name());
        names.sort(Qt::CaseInsensitive);
        return names;
    }();
    return languages;
}

QString CodeHighlighter::configure(const QUrl &file, const QString &choice, bool dark)
{
    Definition def;
    if (choice.isEmpty() && !file.fileName().isEmpty())
        def = repository().definitionForFileName(file.fileName());
    else if (!choice.isEmpty() && choice != "Plain Text")
        def = repository().definitionForName(choice);

    auto colors = repository().theme(dark ? QStringLiteral("GitHub Dark") : QStringLiteral("GitHub Light"));
    if (!colors.isValid())
        colors = repository().defaultTheme(dark ? Repository::DarkTheme : Repository::LightTheme);
    const bool themeChanged = colors.name() != theme().name();
    setTheme(colors);
    if (def != definition()) {
        match_ = {};
        setDefinition(def);
    } else if (themeChanged) {
        rehighlight();
    }
    return def.isValid() ? def.name() : QStringLiteral("Plain Text");
}

void CodeHighlighter::setCursorPosition(int position)
{
    auto pair = findPair(document(), position);
    if (pair.anchor() == match_.anchor() && pair.position() == match_.position())
        return;

    QList<QTextBlock> lines;
    for (const auto &cursor : {match_, pair}) {
        if (cursor.isNull())
            continue;
        for (int index : {cursor.anchor(), cursor.position()}) {
            const auto block = document()->findBlock(index);
            if (!lines.contains(block))
                lines.append(block);
        }
    }
    match_ = pair;
    for (const auto &line : lines)
        rehighlightBlock(line);
}

void CodeHighlighter::highlightBlock(const QString &text)
{
    SyntaxHighlighter::highlightBlock(text.size() > maxLine ? QString{} : text);
    if (!match_.hasSelection())
        return;
    for (int position : {match_.anchor(), match_.position()}) {
        const int column = position - currentBlock().position();
        if (column < 0 || column >= text.size())
            continue;
        auto style = format(column);
        style.setBackground(QColor::fromRgba(theme().editorColor(Theme::BracketMatching)));
        style.setFontUnderline(true);
        setFormat(column, 1, style);
    }
}

void CodeHighlighter::applyFormat(int offset, int length, const Format &style)
{
    if (!length || !style.isValid())
        return;
    SyntaxHighlighter::applyFormat(offset, length, style);
    switch (style.textStyle()) {
    case Theme::Char:
    case Theme::SpecialChar:
    case Theme::String:
    case Theme::VerbatimString:
    case Theme::SpecialString:
    case Theme::Comment:
    case Theme::CommentVar:
    case Theme::Documentation: {
        auto token = format(offset);
        token.setProperty(literal, true);
        setFormat(offset, length, token);
        break;
    }
    default:
        break;
    }
}

} // namespace HyprShelld
