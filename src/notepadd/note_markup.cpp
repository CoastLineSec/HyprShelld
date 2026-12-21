#include "note_markup.h"

#include <QRegularExpression>
#include <libxml/HTMLparser.h>

#include <memory>

namespace HyprShelld::NoteMarkup {
namespace {
using namespace Qt::StringLiterals;

constexpr int maxInput = 2 * 1024 * 1024;
constexpr int maxOutput = 4 * 1024 * 1024;
constexpr int maxBlocks = 64;
constexpr int maxDepth = 64;
constexpr int maxNodes = 32768;

QString attribute(xmlNode *node, const char *name)
{
    auto *raw = xmlGetProp(node, BAD_CAST name);
    if (!raw)
        return {};
    const auto value = QString::fromUtf8(raw);
    xmlFree(raw);
    return value;
}

QString contentId(const QString &url)
{
    const auto ref = QStringView(url).trimmed();
    if (ref.size() > 4 + 3 * 257 || !ref.startsWith(u"cid:", Qt::CaseInsensitive))
        return {};
    static const QRegularExpression malformed("%(?![0-9a-fA-F]{2})");
    const auto encoded = ref.sliced(4);
    if (malformed.matchView(encoded).hasMatch())
        return {};
    auto id = QByteArray::fromPercentEncoding(encoded.toUtf8());
    if (id.startsWith('<') && id.endsWith('>'))
        id = id.sliced(1, id.size() - 2);
    if (id.isEmpty() || id.size() > 255)
        return {};
    for (char c : id)
        if (c < '!' || c > '~' || c == '<' || c == '>' || c == ':' || c == '/' || c == '\\')
            return {};
    return QString::fromLatin1(id);
}

// Only fixed tags and escaped text enter Qt's rich text parser. Never serialize
// a source element, attribute, link target or style declaration.
QLatin1StringView element(QLatin1StringView name)
{
    static constexpr QLatin1StringView allowed[] = {
        "p"_L1, "div"_L1, "h1"_L1, "h2"_L1, "h3"_L1, "h4"_L1, "h5"_L1, "h6"_L1, "blockquote"_L1, "pre"_L1,
        "ol"_L1, "ul"_L1, "li"_L1, "b"_L1, "i"_L1, "u"_L1, "s"_L1, "sub"_L1, "sup"_L1, "code"_L1
    };
    for (auto tag : allowed)
        if (name == tag)
            return tag;
    if (name == "strong"_L1) return "b"_L1;
    if (name == "em"_L1) return "i"_L1;
    if (name == "strike"_L1 || name == "del"_L1) return "s"_L1;
    if (name == "section"_L1 || name == "article"_L1 || name == "tr"_L1) return "div"_L1;
    return {};
}

struct Style {
    bool hidden = false;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool preserve = false;

    void read(QStringView css)
    {
        for (auto entry : css.tokenize(u';')) {
            const auto colon = entry.indexOf(u':');
            if (colon < 1)
                continue;
            const auto key = entry.left(colon).trimmed();
            auto value = entry.sliced(colon + 1).trimmed();
            if (value.endsWith(u"!important"))
                value = value.chopped(10).trimmed();
            if ((key == u"display" && value == u"none") || (key == u"visibility" && value == u"hidden"))
                hidden = true;
            if (key == u"font-weight")
                bold = value == u"bold" || value == u"bolder" || value == u"600" || value == u"700"
                    || value == u"800" || value == u"900";
            if (key == u"font-style")
                italic = value == u"italic" || value == u"oblique";
            if (key == u"text-decoration" || key == u"text-decoration-line") {
                for (auto word : value.tokenize(u' ')) {
                    underline |= word == u"underline";
                    strike |= word == u"line-through";
                }
            }
            if (key == u"white-space")
                preserve = value == u"pre-wrap" || value == u"pre" || value == u"break-spaces";
        }
    }
};

struct Reader {
    QList<Block> blocks;
    QList<QLatin1StringView> tags;
    QString html;
    qsizetype opened = 0;
    qsizetype bytesLeft = maxOutput;
    int remaining = maxNodes;

    // An image breaks a run of rich text. Reopen its enclosing formatting
    // only when there is more text, avoiding empty runs between images.
    void openTags()
    {
        while (opened < tags.size())
            html.append(u'<').append(tags[opened++]).append(u'>');
    }

    void closeTo(qsizetype depth)
    {
        while (opened > depth)
            html.append("</").append(tags[--opened]).append(u'>');
    }

    bool flush()
    {
        closeTo(0);
        if (!html.isEmpty()) {
            bytesLeft -= html.toUtf8().size();
            if (bytesLeft < 0 || blocks.size() >= maxBlocks)
                return false;
            blocks.append({std::move(html), {}, false});
            html.clear();
        }
        return true;
    }

    bool visit(xmlNode *node, int depth)
    {
        if (depth > maxDepth)
            return false;
        for (; node; node = node->next) {
            if (--remaining < 0 || html.size() > bytesLeft)
                return false;
            if (node->type == XML_TEXT_NODE) {
                const auto text = QString::fromUtf8(node->content);
                if (html.isEmpty() && text.trimmed().isEmpty() && !tags.contains("pre"_L1))
                    continue;
                openTags();
                html += text.toHtmlEscaped();
                continue;
            }
            if (node->type != XML_ELEMENT_NODE)
                continue;
            const QLatin1StringView tag(reinterpret_cast<const char *>(node->name));
            if (tag == "head" || tag == "script" || tag == "style" || tag == "template"
                || tag == "iframe" || tag == "svg" || tag == "math" || tag == "embed"
                || tag == "noscript" || xmlHasProp(node, BAD_CAST "hidden"))
                continue;
            const auto css = attribute(node, "style");
            if (css.size() > 4096)
                return false;
            Style style;
            style.read(css.simplified().toLower());
            if (style.hidden)
                continue;
            if (tag == "img" || tag == "object") {
                if (!flush() || blocks.size() >= maxBlocks)
                    return false;
                QString cid;
                if (tag == "img") {
                    cid = contentId(attribute(node, "src"));
                } else {
                    // This is a reference only. The corresponding MIME part
                    // still has to pass the image decoder's separate checks.
                    const auto type = attribute(node, "type").section(u';', 0, 0).trimmed().toLower();
                    if (type.isEmpty() || type == "application/x-apple-msg-attachment" || type.startsWith("image/"))
                        cid = contentId(attribute(node, "data"));
                }
                blocks.append({{}, cid, true});
                continue;
            }
            if (tag == "br" || tag == "hr") {
                openTags();
                html += tag == "br" ? "<br>" : "<hr>";
                continue;
            }
            const auto before = tags.size();
            const auto safe = element(tag);
            if (!safe.isEmpty()) tags.append(safe);
            if (style.preserve && safe != "pre") tags.append("pre"_L1);
            if (style.bold && safe != "b") tags.append("b"_L1);
            if (style.italic && safe != "i") tags.append("i"_L1);
            if (style.underline && safe != "u") tags.append("u"_L1);
            if (style.strike && safe != "s") tags.append("s"_L1);
            if (tags.size() > maxDepth || !visit(node->children, depth + 1))
                return false;
            closeTo(before);
            tags.resize(before);
        }
        return true;
    }
};
}

QList<Block> parse(const QString &body, bool html)
{
    if (body.size() > maxInput || !body.isValidUtf16() || body.contains(QChar::Null))
        return {};
    if (body.isEmpty())
        return {Block{}};
    const auto bytes = body.toUtf8();
    if (bytes.size() > maxInput)
        return {};
    if (!html) {
        const auto text = "<pre>" + body.toHtmlEscaped() + "</pre>";
        if (text.toUtf8().size() > maxOutput)
            return {};
        return {{text, {}, false}};
    }
    if (bytes.count('<') > 2 * maxNodes)
        return {};
    const std::unique_ptr<htmlParserCtxt, decltype(&htmlFreeParserCtxt)> context(
        htmlNewParserCtxt(), htmlFreeParserCtxt);
    if (!context)
        return {};
    xmlCtxtSetResourceLoader(context.get(),
        [](void *, const char *, const char *, xmlResourceType, xmlParserInputFlags, xmlParserInput **out) {
            *out = nullptr;
            return XML_IO_LOAD_ERROR;
        }, nullptr);
    constexpr int options = HTML_PARSE_NODEFDTD | HTML_PARSE_NONET | HTML_PARSE_IGNORE_ENC
        | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING;
    const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
        htmlCtxtReadMemory(context.get(), bytes.constData(), int(bytes.size()), nullptr, "UTF-8", options),
        xmlFreeDoc);
    Reader reader;
    if (!doc || (xmlCtxtGetStatus(context.get()) & XML_STATUS_CATASTROPHIC_ERROR)
        || !reader.visit(xmlDocGetRootElement(doc.get()), 0) || !reader.flush())
        return {};
    if (reader.blocks.isEmpty())
        reader.blocks.append(Block{});
    return reader.blocks;
}

} // namespace HyprShelld::NoteMarkup
