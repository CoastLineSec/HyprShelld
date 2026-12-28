#include "markdown.h"

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/Theme>
#include <QCoreApplication>
#include <QUrl>
#include <md4c.h>

namespace HyprShelld::Markdown {
namespace {
using namespace KSyntaxHighlighting;
using namespace Qt::StringLiterals;

constexpr int maxBytes = 256 * 1024;
constexpr int maxOutput = 2 * 1024 * 1024;
constexpr int maxDepth = 32;
constexpr int maxBlocks = 8192;
constexpr int maxCells = 2048;
constexpr int maxItems = 1024;
constexpr int maxTextRun = 16384;

QString webAddress(const MD_ATTRIBUTE &href)
{
    if (!href.size || href.size > 4096)
        return {};
    auto bytes = QByteArray::fromRawData(href.text, href.size);
    bytes.replace("&amp;", "&");
    const auto url = QUrl::fromEncoded(bytes, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty()
        || (url.scheme() != u"https" && url.scheme() != u"http"))
        return {};
    return url.toString(QUrl::FullyEncoded).toHtmlEscaped();
}

class Code final : public AbstractHighlighter {
public:
    QString format(const QString &source, const QString &language, bool dark)
    {
        if (language.isEmpty() || language.size() > 40 || source.size() > 65536)
            return source.toHtmlEscaped();
        static Repository repository;
        auto def = repository.definitionForName(language);
        if (!def.isValid())
            def = repository.definitionForFileName("code." + language);
        if (!def.isValid())
            return source.toHtmlEscaped();
        setDefinition(def);
        auto colors = repository.theme(dark ? "GitHub Dark" : "GitHub Light");
        setTheme(colors.isValid() ? colors : repository.defaultTheme(dark ? Repository::DarkTheme : Repository::LightTheme));
        State state;
        for (auto line : QStringView(source).tokenize(u'\n')) {
            if (line.size() > 4096 || tokens_ > 8192)
                return source.toHtmlEscaped();
            line_ = line;
            offset_ = 0;
            state = highlightLine(line, state);
            html_ += line.sliced(offset_).toString().toHtmlEscaped() + u'\n';
        }
        html_.chop(1);
        return html_;
    }

private:
    void applyFormat(int start, int length, const Format &style) override
    {
        if (start < offset_ || length <= 0 || start + length > line_.size())
            return;
        const auto color = style.textColor(theme());
        if (!color.isValid() || !color.alpha())
            return;
        ++tokens_;
        html_ += line_.sliced(offset_, start - offset_).toString().toHtmlEscaped();
        html_ += "<span style=\"color:" + color.name() + "\">";
        html_ += line_.sliced(start, length).toString().toHtmlEscaped();
        html_ += u"</span>";
        offset_ = start + length;
    }

    QStringView line_;
    QString html_;
    int offset_ = 0, tokens_ = 0;
};

// Generate only fixed tags. The source supplies escaped text, never raw HTML,
// styles, image URLs or attributes that could load a resource.
struct Builder {
    QString html, language, code;
    int depth = 0, blocks = 0, cells = 0, imageDepth = 0;
    int textBytes = 0, items = 0, codeLines = 0;
    bool dark = false, inCode = false, linked = false;

    // The full preview remains authoritative for nested lists and complex notes.
    // Only expose simple top-level tasks with an exact source position.
    QVariantList *reading = nullptr;
    QVariantList tasks;
    QByteArrayView source;
    qsizetype start = 0, taskStart = 0, decodedBytes = 0, decodedUnits = 0;
    bool simpleTasks = false;

    void tag(QLatin1StringView name, bool open)
    {
        html += open ? u"<" : u"</";
        html += name;
        html += u'>';
    }

    int block(MD_BLOCKTYPE type, void *details, bool open)
    {
        depth += open ? 1 : -1;
        if (depth > maxDepth || (open && ++blocks > maxBlocks))
            return 1;
        textBytes = 0;
        if (reading && open && depth == 2) {
            start = html.size();
            tasks.clear();
            simpleTasks = type == MD_BLOCK_UL;
        }
        if (depth > 3)
            simpleTasks = false;
        switch (type) {
        case MD_BLOCK_QUOTE: tag("blockquote"_L1, open); break;
        case MD_BLOCK_UL: tag("ul"_L1, open); break;
        case MD_BLOCK_OL:
            if (open)
                html += u"<ol start=\"%1\">"_s.arg(static_cast<MD_BLOCK_OL_DETAIL *>(details)->start);
            else
                html += u"</ol>";
            break;
        case MD_BLOCK_LI: {
            if (open && ++items > maxItems)
                return 1;
            const auto *item = static_cast<MD_BLOCK_LI_DETAIL *>(details);
            if (simpleTasks && !open) {
                const qsizetype offset = item->is_task ? qsizetype(item->task_mark_offset) : -1;
                if (offset < decodedBytes || offset >= source.size() || tasks.size() >= 128) {
                    simpleTasks = false;
                } else {
                    // md4c gives UTF-8 offsets. The editor cursor counts UTF-16 units.
                    decodedUnits += QString::fromUtf8(source.sliced(decodedBytes, offset - decodedBytes)).size();
                    decodedBytes = offset;
                    tasks.append(QVariantMap{{"html", html.mid(taskStart)}, {"task", decodedUnits},
                                             {"checked", item->task_mark != ' '}});
                }
            }
            tag("li"_L1, open);
            if (open && item->is_task) {
                html += item->task_mark == ' ' ? u"☐ " : u"☑ ";
                taskStart = html.size();
            }
            break;
        }
        case MD_BLOCK_HR:
            if (open)
                html += u"<hr>";
            break;
        case MD_BLOCK_H:
            html += (open ? u"<h%1>"_s : u"</h%1>"_s).arg(static_cast<MD_BLOCK_H_DETAIL *>(details)->level);
            break;
        case MD_BLOCK_CODE:
            inCode = open;
            if (open) {
                const auto &lang = static_cast<MD_BLOCK_CODE_DETAIL *>(details)->lang;
                language = QString::fromUtf8(lang.text, lang.size);
                code.clear();
                html += dark ? u"<pre style=\"white-space:pre-wrap;background-color:#20252d\">"
                             : u"<pre style=\"white-space:pre-wrap;background-color:#f0f3f6\">";
            } else {
                if (code.endsWith(u'\n'))
                    code.chop(1);
                html += Code().format(code, language, dark);
                html += u"</pre>";
            }
            break;
        case MD_BLOCK_P: tag("p"_L1, open); break;
        case MD_BLOCK_TABLE:
            if (open) {
                const auto *table = static_cast<MD_BLOCK_TABLE_DETAIL *>(details);
                if (table->col_count > 16)
                    return 1;
                html += u"<table width=\"100%\" border=\"1\" cellspacing=\"0\" cellpadding=\"5\">";
            } else {
                html += u"</table>";
            }
            break;
        case MD_BLOCK_TR: tag("tr"_L1, open); break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            if (open && ++cells > maxCells)
                return 1;
            if (open) {
                html += type == MD_BLOCK_TH ? u"<th" : u"<td";
                switch (static_cast<MD_BLOCK_TD_DETAIL *>(details)->align) {
                case MD_ALIGN_CENTER: html += u" align=\"center\""; break;
                case MD_ALIGN_RIGHT: html += u" align=\"right\""; break;
                case MD_ALIGN_LEFT: html += u" align=\"left\""; break;
                default: break;
                }
                html += u'>';
            } else {
                html += type == MD_BLOCK_TH ? u"</th>" : u"</td>";
            }
            break;
        default: break;
        }
        if (reading && !open && depth == 1) {
            if (simpleTasks)
                reading->append(tasks);
            else
                reading->append(QVariantMap{{"html", html.mid(start)}});
            if (reading->size() > 128) {
                reading->clear();
                reading = nullptr;
            }
        }
        return html.size() > maxOutput;
    }

    int span(MD_SPANTYPE type, void *details, bool open)
    {
        depth += open ? 1 : -1;
        if (depth > maxDepth)
            return 1;
        if (type == MD_SPAN_IMG) {
            if (open && !imageDepth++)
                html += u"<i>[";
            if (!open && !--imageDepth)
                html += u"]</i>";
        } else if (!imageDepth) {
            switch (type) {
            case MD_SPAN_EM: tag("i"_L1, open); break;
            case MD_SPAN_STRONG: tag("b"_L1, open); break;
            case MD_SPAN_CODE: tag("code"_L1, open); break;
            case MD_SPAN_DEL: tag("s"_L1, open); break;
            case MD_SPAN_A:
                if (open) {
                    const auto href = webAddress(static_cast<MD_SPAN_A_DETAIL *>(details)->href);
                    linked = !href.isEmpty();
                    if (linked)
                        html += u"<a href=\"%1\" style=\"color:%2\">"_s.arg(href, dark ? "#93c5fd" : "#135bb6");
                } else if (linked) {
                    html += u"</a>";
                    linked = false;
                }
                break;
            default: break;
            }
        }
        return html.size() > maxOutput;
    }

    int text(MD_TEXTTYPE type, const char *data, MD_SIZE size)
    {
        // A single unbroken paragraph or table cell can take seconds to
        // shape, even when the file is well below the document size limit.
        textBytes += size;
        if (textBytes > maxTextRun)
            return 1;
        if (inCode) {
            code += QString::fromUtf8(data, size);
            if (size && data[size - 1] == '\n') {
                textBytes = 0;
                if (++codeLines > maxBlocks)
                    return 1;
            }
        } else if (type == MD_TEXT_BR)
            html += u"<br>";
        else if (type == MD_TEXT_SOFTBR)
            html += u' ';
        else if (type == MD_TEXT_ENTITY)
            html += QString::fromUtf8(data, size);
        else
            html += QString::fromUtf8(data, size).toHtmlEscaped();
        return html.size() > maxOutput;
    }
};
} // namespace

QString render(const QString &source, bool dark, QString &error, QVariantList *readingBlocks)
{
    error.clear();
    const auto bytes = source.size() > maxBytes ? QByteArray() : source.toUtf8();
    if (source.size() > maxBytes || bytes.size() > maxBytes) {
        error = QCoreApplication::translate("Markdown", "Markdown preview supports up to 256 KiB of text.");
        return {};
    }
    Builder builder;
    builder.reading = readingBlocks;
    builder.source = bytes;
    builder.dark = dark;
    MD_PARSER parser{};
    parser.flags = MD_FLAG_NOHTML | MD_FLAG_TABLES | MD_FLAG_TASKLISTS | MD_FLAG_STRIKETHROUGH;
    parser.enter_block = [](MD_BLOCKTYPE t, void *d, void *p) { return static_cast<Builder *>(p)->block(t, d, true); };
    parser.leave_block = [](MD_BLOCKTYPE t, void *d, void *p) { return static_cast<Builder *>(p)->block(t, d, false); };
    parser.enter_span = [](MD_SPANTYPE t, void *d, void *p) { return static_cast<Builder *>(p)->span(t, d, true); };
    parser.leave_span = [](MD_SPANTYPE t, void *d, void *p) { return static_cast<Builder *>(p)->span(t, d, false); };
    parser.text = [](MD_TEXTTYPE t, const char *s, MD_SIZE n, void *p) { return static_cast<Builder *>(p)->text(t, s, n); };
    if (md_parse(bytes.constData(), bytes.size(), &parser, &builder)) {
        error = QCoreApplication::translate("Markdown", "This Markdown is too complex to preview. Try a smaller section.");
        return {};
    }
    return builder.html;
}
} // namespace HyprShelld::Markdown
