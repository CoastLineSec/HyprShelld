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

void CodeHighlighter::showMatches(QTextDocument *document, const QList<QPoint> &matches, const QColor &background)
{
    updateOverlay(document, Layer::Find, matches, background);
}

void CodeHighlighter::showSpelling(QTextDocument *document, const QList<QPoint> &ranges, const QColor &color)
{
    updateOverlay(document, Layer::Spelling, ranges, color);
}

void CodeHighlighter::updateOverlay(QTextDocument *document, Layer layer, const QList<QPoint> &ranges,
                                    const QColor &color)
{
    if (!document)
        return;
    auto *syntax = document->findChild<CodeHighlighter *>(Qt::FindDirectChildrenOnly);
    if (!syntax) {
        if (ranges.isEmpty())
            return;
        syntax = new CodeHighlighter(document);
        syntax->code_ = false;
    }

    // All layers must share one highlighter. A second QSyntaxHighlighter
    // would replace the block formats installed by the first one.
    auto &overlay = layer == Layer::Find ? syntax->find_ : syntax->spelling_;
    if (overlay.ranges.isEmpty() && ranges.isEmpty())
        return;
    const auto next = ranges.mid(0, maxHighlights);
    const bool unchanged = document->revision() == syntax->paintRevision_;
    if (unchanged && overlay.color == color && overlay.ranges == next)
        return;
    const bool first = syntax->find_.ranges.isEmpty() && syntax->spelling_.ranges.isEmpty();
    const auto previous = overlay.ranges;
    overlay = {next, color};
    if (!syntax->code_ && syntax->find_.ranges.isEmpty() && syntax->spelling_.ranges.isEmpty()) {
        delete syntax;
        return;
    }
    if (!unchanged && (!first || !syntax->code_)) {
        // A text edit can shift old highlights away from their saved offsets.
        syntax->rehighlight();
    } else {
        // Only repaint blocks that gained or lost marks. Notify the editor once.
        QTextCursor cursor(document);
        cursor.beginEditBlock();
        for (const auto &hits : {previous, next}) {
            int through = 0;
            for (const auto &hit : hits) {
                if (hit.y() <= through || hit.x() >= hit.y())
                    continue;
                auto block = document->findBlock(qMax(through, hit.x()));
                while (block.isValid() && block.position() < hit.y()) {
                    syntax->rehighlightBlock(block);
                    through = block.position() + block.length();
                    block = block.next();
                }
            }
        }
        cursor.endEditBlock();
    }
    syntax->paintRevision_ = document->revision();
}

void CodeHighlighter::disableSyntax(QTextDocument *document)
{
    auto *syntax = document->findChild<CodeHighlighter *>(Qt::FindDirectChildrenOnly);
    if (!syntax || !syntax->code_)
        return;
    if (syntax->find_.ranges.isEmpty() && syntax->spelling_.ranges.isEmpty()) {
        delete syntax;
        return;
    }
    syntax->code_ = false;
    syntax->match_ = {};
    if (syntax->definition().isValid())
        syntax->setDefinition({});
    else
        syntax->rehighlight();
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
    code_ = true;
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
    if (!code_)
        return;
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

void CodeHighlighter::paintOverlay(Layer layer, int length)
{
    const auto &overlay = layer == Layer::Find ? find_ : spelling_;
    const int base = currentBlock().position();
    const auto first = std::upper_bound(overlay.ranges.cbegin(), overlay.ranges.cend(), base,
        [](int start, const QPoint &range) { return start < range.y(); });
    for (auto hit = first; hit != overlay.ranges.cend() && hit->x() < base + length; ++hit) {
        int start = qMax(0, hit->x() - base);
        const int end = qMin(length, hit->y() - base);
        // Keep earlier layers, including partial matches inside a misspelling.
        while (start < end) {
            auto style = format(start);
            int next = start + 1;
            if (code_ || (layer == Layer::Spelling && !find_.ranges.isEmpty())) {
                while (next < end && format(next) == style)
                    ++next;
            } else {
                next = end;
            }
            if (layer == Layer::Find) {
                style.setBackground(overlay.color);
            } else {
                style.setFontUnderline(true);
                style.setUnderlineColor(overlay.color);
            }
            setFormat(start, next - start, style);
            start = next;
        }
    }
}

void CodeHighlighter::highlightBlock(const QString &text)
{
    if (code_)
        SyntaxHighlighter::highlightBlock(text.size() > maxLine ? QString{} : text);
    paintOverlay(Layer::Find, text.size());
    paintOverlay(Layer::Spelling, text.size());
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
