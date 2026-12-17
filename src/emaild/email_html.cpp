#include "email_html.h"

#include <libxml/HTMLparser.h>

#include <QSet>

#include <memory>
#include <utility>

namespace HyprShelld::Emaild {
namespace {

using namespace Qt::StringLiterals;

constexpr int maximumDepth = 64;
constexpr int maximumNodes = 32768;

// Copy only a literal attribute, never a DTD default or expanded entity.
QString attribute(const xmlNode &node, const char *name) {
  for (const auto *attr = node.properties; attr; attr = attr->next) {
    if (!attr->ns &&
        xmlStrEqual(attr->name, reinterpret_cast<const xmlChar *>(name)) &&
        attr->children && !attr->children->next &&
        attr->children->type == XML_TEXT_NODE)
      return QString::fromUtf8(attr->children->content);
  }
  return {};
}

// Reconstruct individual declarations from fixed keywords. No sender CSS,
// identifiers or arbitrary attribute values pass through to the document.
QString formatting(const xmlNode &node) {
  if (!node.properties)
    return {};
  const auto style = attribute(node, "style");
  QString alignment = attribute(node, "align").trimmed().toLower();
  QString result;
  const auto dir = attribute(node, "dir").trimmed().toLower();
  if (dir == u"rtl" || dir == u"ltr" || dir == u"auto")
    result = u" dir=\""_s + dir + u'"';

  QString rules;
  if (style.size() <= 2048) {
    for (const auto &rule :
         QStringView(style).split(u';', Qt::SkipEmptyParts)) {
      const auto colon = rule.indexOf(u':');
      if (colon < 1)
        continue;
      const auto key = rule.first(colon).trimmed().toString().toLower();
      const auto value = rule.sliced(colon + 1).trimmed().toString().toLower();
      if (key == u"text-align")
        alignment = value;
      else if (key == u"font-weight" &&
               (value == u"bold" || value == u"600" || value == u"700"))
        rules += u"font-weight:bold;";
      else if (key == u"font-style" && value == u"italic")
        rules += u"font-style:italic;";
      else if (key == u"text-decoration" &&
               (value == u"underline" || value == u"line-through"))
        rules += u"text-decoration:"_s + value + u';';
    }
  }
  if (alignment == u"left" || alignment == u"right" || alignment == u"center" ||
      alignment == u"start" || alignment == u"end")
    rules += u"text-align:"_s + alignment + u';';
  if (!rules.isEmpty())
    result += u" style=\""_s + rules + u'"';
  return result;
}

class Reader {
public:
  CleanEmailHtml read(const xmlNode *root) {
    if (!visit(root, 0, false))
      return {};
    auto plain = plain_.trimmed();
    if (plain.isEmpty() || plain.toUtf8().size() > maximumPlainBodyBytes)
      return {};
    if (fragment_.toUtf8().size() > maximumHtmlBodyBytes)
      fragment_.clear();
    return {std::move(fragment_), std::move(plain)};
  }

private:
  void text(QString value, bool preformatted) {
    for (auto &ch : value) {
      if (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t')
        ch = u' ';
    }
    fragment_ += value.toHtmlEscaped();
    for (const auto ch : value) {
      if (!preformatted && ch.isSpace()) {
        if (separator_.isNull())
          separator_ = u' ';
        continue;
      }
      if (!separator_.isNull() && !plain_.isEmpty() && !plain_.endsWith(u'\n'))
        plain_ += separator_;
      separator_ = {};
      plain_ += ch;
    }
  }

  bool visit(const xmlNode *node, int depth, bool preformatted) {
    static const QSet<QLatin1StringView> omit{
        "head"_L1,   "title"_L1,  "script"_L1,   "style"_L1,    "noscript"_L1,
        "iframe"_L1, "object"_L1, "template"_L1, "svg"_L1,      "math"_L1,
        "audio"_L1,  "video"_L1,  "canvas"_L1,   "textarea"_L1, "select"_L1};
    static const QSet<QLatin1StringView> blocks{
        "p"_L1,     "div"_L1,   "h1"_L1,      "h2"_L1,         "h3"_L1,
        "h4"_L1,    "h5"_L1,    "h6"_L1,      "blockquote"_L1, "pre"_L1,
        "ol"_L1,    "ul"_L1,    "li"_L1,      "dl"_L1,         "dt"_L1,
        "dd"_L1,    "table"_L1, "caption"_L1, "thead"_L1,      "tbody"_L1,
        "tfoot"_L1, "tr"_L1,    "section"_L1, "article"_L1};
    static const QSet<QLatin1StringView> inlines{
        "td"_L1,  "th"_L1,   "b"_L1,   "strong"_L1, "i"_L1,    "em"_L1,
        "u"_L1,   "s"_L1,    "del"_L1, "small"_L1,  "span"_L1, "sup"_L1,
        "sub"_L1, "code"_L1, "kbd"_L1, "abbr"_L1};

    for (; node; node = node->next) {
      if (depth > maximumDepth || ++nodes_ > maximumNodes)
        return false;
      if (node->type == XML_TEXT_NODE) {
        text(QString::fromUtf8(node->content), preformatted);
        continue;
      }
      if (node->type != XML_ELEMENT_NODE)
        continue;
      const QLatin1StringView tag(reinterpret_cast<const char *>(node->name));
      if (omit.contains(tag))
        continue;
      if (tag == "img"_L1) {
        text(attribute(*node, "alt"), preformatted);
        continue;
      }
      if (tag == "br"_L1 || tag == "hr"_L1) {
        fragment_ += tag == "br"_L1 ? u"<br>" : u"<hr>";
        separator_ = u'\n';
        continue;
      }

      const bool block = blocks.contains(tag);
      const bool keep = block || inlines.contains(tag);
      if (block)
        separator_ = u'\n';
      if (keep)
        fragment_ += u'<' + tag + formatting(*node) + u'>';
      if (!visit(node->children, depth + 1, preformatted || tag == "pre"_L1))
        return false;
      if (keep)
        fragment_ += u"</"_s + tag + u'>';
      if (block)
        separator_ = u'\n';
      else if (tag == "td"_L1 || tag == "th"_L1)
        separator_ = u'\t';
    }
    return true;
  }

  int nodes_ = 0;
  QString fragment_;
  QString plain_;
  QChar separator_;
};

} // namespace

CleanEmailHtml cleanEmailHtml(QStringView html) {
  if (html.isEmpty() || html.size() > maximumHtmlBodyBytes ||
      !html.isValidUtf16() || html.contains(QChar::Null))
    return {};
  const auto bytes = html.toUtf8();
  if (bytes.size() > maximumHtmlBodyBytes)
    return {};

  const std::unique_ptr<htmlParserCtxt, decltype(&htmlFreeParserCtxt)> context(
      htmlNewParserCtxt(), htmlFreeParserCtxt);
  if (!context)
    return {};
  xmlCtxtSetResourceLoader(
      context.get(),
      [](void *, const char *, const char *, xmlResourceType,
         xmlParserInputFlags, xmlParserInput **out) {
        *out = nullptr;
        return XML_IO_LOAD_ERROR;
      },
      nullptr);
  constexpr int options = HTML_PARSE_NODEFDTD | HTML_PARSE_NONET |
                          HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING;
  const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
      htmlCtxtReadMemory(context.get(), bytes.constData(),
                         static_cast<int>(bytes.size()), nullptr, "UTF-8",
                         options),
      xmlFreeDoc);
  if (!doc || (xmlCtxtGetStatus(context.get()) & XML_STATUS_CATASTROPHIC_ERROR))
    return {};
  return Reader{}.read(xmlDocGetRootElement(doc.get()));
}

} // namespace HyprShelld::Emaild
