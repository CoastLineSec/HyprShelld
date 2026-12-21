#include "fastmail_note_mime.h"

#include <QDateTime>
#include <QHash>
#include <QUuid>

#ifdef signals
#undef signals
#endif
#include <camel/camel.h>
#include <libxml/HTMLparser.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace HyprShelld::Accounts::FastmailNoteMime {
namespace {

constexpr qsizetype maxMessage = 8 * 1024 * 1024;
constexpr qsizetype maxContent = 2 * 1024 * 1024;
constexpr qsizetype maxHeaders = 64 * 1024;
constexpr qsizetype maxPreviewImages = 16;

using Parser = std::unique_ptr<CamelMimeParser, decltype(&g_object_unref)>;
using String = std::unique_ptr<gchar, decltype(&g_free)>;
using Headers = QHash<QByteArray, QByteArray>;

bool validTitle(const QString &title) {
  if (title.isEmpty() || title.size() > 120 || title.trimmed() != title || !title.isValidUtf16())
    return false;
  for (const auto ch : title)
    if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator ||
        ch == QChar::ParagraphSeparator)
      return false;
  return true;
}

bool validContent(const QString &text) {
  if (text.size() > maxContent || !text.isValidUtf16() || text.toUtf8().size() > maxContent)
    return false;
  for (const auto ch : text)
    if (ch == QChar::ParagraphSeparator ||
        (ch.category() == QChar::Other_Control && ch != u'\n' && ch != u'\t'))
      return false;
  return true;
}

QString canonicalId(const QString &value) {
  const QUuid id(value);
  if (id.isNull() || (value.compare(id.toString(QUuid::WithoutBraces), Qt::CaseInsensitive) &&
                      value.compare(id.toString(), Qt::CaseInsensitive)))
    return {};
  return id.toString(QUuid::WithoutBraces);
}

QString noteId(const Headers &headers) {
  if (headers.value("x-uniform-type-identifier").toLower() != "com.apple.mail-note")
    return {};
  return canonicalId(QString::fromLatin1(headers.value("x-universally-unique-identifier")));
}

Parser parserFor(const QByteArray &raw) {
  Parser parser(camel_mime_parser_new(), g_object_unref);
  GBytes *bytes = g_bytes_new_static(raw.constData(), raw.size());
  camel_mime_parser_init_with_bytes(parser.get(), bytes);
  g_bytes_unref(bytes);
  return parser;
}

bool readHeaders(CamelMimeParser *parser, Headers &result, QByteArrayView source = {}) {
  if (!source.isEmpty()) {
    const auto start = camel_mime_parser_tell_start_headers(parser);
    const auto end = camel_mime_parser_tell(parser);
    if (start < 0 || end <= start || end > source.size() || end - start > maxHeaders)
      return false;
    const auto block = source.sliced(start, end - start);
    if (block.contains('\0') || (!block.endsWith("\r\n\r\n") && !block.endsWith("\n\n")))
      return false;
  }
  std::unique_ptr<CamelNameValueArray, decltype(&camel_name_value_array_free)> fields(
      camel_mime_parser_dup_headers(parser), camel_name_value_array_free);
  if (!fields || camel_name_value_array_get_length(fields.get()) > 256)
    return false;
  for (guint i = 0; i < camel_name_value_array_get_length(fields.get()); ++i) {
    const char *name = nullptr, *raw = nullptr;
    if (!camel_name_value_array_get(fields.get(), i, &name, &raw) || !name || !raw)
      return false;
    const auto key = QByteArray(name).toLower();
    if (key != "x-uniform-type-identifier" && key != "x-universally-unique-identifier" &&
        key != "subject" && key != "content-type" && key != "content-disposition" &&
        key != "content-transfer-encoding" && key != "content-id")
      continue;
    if (result.contains(key))
      return false;
    const String unfolded(camel_header_unfold(raw), g_free);
    result.insert(key, QByteArray(unfolded.get()).trimmed());
  }
  return true;
}

// Walk text nodes only. No rendering, URL handling, stylesheet or image processing.
struct PlainText {
  QString text;
  int remaining = 65536;
  bool lineBreak = false;

  bool visit(xmlNode *node, int depth) {
    if (depth > 64)
      return false;
    for (; node; node = node->next) {
      if (--remaining < 0 || text.size() > maxContent)
        return false;
      if (node->type == XML_TEXT_NODE) {
        const QString value = QString::fromUtf8(node->content);
        if (lineBreak && value.trimmed().isEmpty())
          continue;
        if (lineBreak)
          text += u'\n';
        lineBreak = false;
        text += value;
        continue;
      }
      if (node->type != XML_ELEMENT_NODE)
        continue;
      const QLatin1StringView tag(reinterpret_cast<const char *>(node->name));
      if (tag == "head" || tag == "script" || tag == "style" || tag == "template" ||
          tag == "iframe" || tag == "object" || tag == "svg" || tag == "embed" ||
          tag == "noscript" || xmlHasProp(node, BAD_CAST "hidden"))
        continue;
      if (tag == "br" || tag == "hr") {
        text += u'\n';
        lineBreak = false;
        continue;
      }
      const bool block =
          tag == "div" || tag == "p" || tag == "pre" || tag == "li" || tag == "blockquote" ||
          tag == "tr" || tag == "section" ||
          (tag.size() == 2 && tag.front() == 'h' && tag.back() >= '1' && tag.back() <= '6');
      if (block && !text.isEmpty() && !text.endsWith(u'\n'))
        lineBreak = true;
      if (!visit(node->children, depth + 1))
        return false;
      if (block && !text.isEmpty() && !text.endsWith(u'\n'))
        lineBreak = true;
    }
    return true;
  }
};

bool readHtml(const QByteArray &bytes, QString &text) {
  const std::unique_ptr<htmlParserCtxt, decltype(&htmlFreeParserCtxt)> context(htmlNewParserCtxt(),
                                                                               htmlFreeParserCtxt);
  if (!context)
    return false;
  xmlCtxtSetResourceLoader(
      context.get(),
      [](void *, const char *, const char *, xmlResourceType, xmlParserInputFlags,
         xmlParserInput **out) {
        *out = nullptr;
        return XML_IO_LOAD_ERROR;
      },
      nullptr);
  constexpr int options =
      HTML_PARSE_NODEFDTD | HTML_PARSE_NONET | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING;
  const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
      htmlCtxtReadMemory(context.get(), bytes.constData(), int(bytes.size()), nullptr, "UTF-8",
                         options),
      xmlFreeDoc);
  PlainText reader;
  if (!doc || (xmlCtxtGetStatus(context.get()) & XML_STATUS_CATASTROPHIC_ERROR) ||
      !reader.visit(xmlDocGetRootElement(doc.get()), 0))
    return false;
  text = std::move(reader.text);
  return true;
}

bool decodeTransfer(QByteArray &bytes, const QByteArray &encoding) {
  if (encoding == "base64") {
    bytes.replace("\r", "").replace("\n", "").replace(" ", "").replace("\t", "");
    auto result =
        QByteArray::fromBase64Encoding(std::move(bytes), QByteArray::AbortOnBase64DecodingErrors);
    if (!result)
      return false;
    bytes = std::move(result.decoded);
    return true;
  }
  if (encoding != "quoted-printable")
    return encoding.isEmpty() || encoding == "7bit" || encoding == "8bit" || encoding == "binary";
  for (auto i = bytes.indexOf('='); i >= 0; i = bytes.indexOf('=', i + 1)) {
    if (i + 1 < bytes.size() && bytes[i + 1] == '\n')
      continue;
    if (i + 2 >= bytes.size() ||
        (!(bytes[i + 1] == '\r' && bytes[i + 2] == '\n') &&
         !(g_ascii_isxdigit(bytes[i + 1]) && g_ascii_isxdigit(bytes[i + 2]))))
      return false;
  }
  int state = 0, saved = 0;
  auto *data = reinterpret_cast<guchar *>(bytes.data());
  bytes.resize(camel_quoted_decode_step(data, bytes.size(), data, &state, &saved));
  return !state;
}

QString contentId(QByteArrayView value) {
  if (value.startsWith('<') && value.endsWith('>'))
    value = value.sliced(1, value.size() - 2);
  if (value.isEmpty() || value.size() > 255 || !std::ranges::all_of(value, [](char c) {
        return c >= '!' && c <= '~' && c != '<' && c != '>' && c != ':' && c != '/' && c != '\\';
      }))
    return {};
  return QString::fromLatin1(value);
}

struct ImagePart {
  PreviewImage image;
  QByteArray encoding;
};

struct Body {
  QByteArray bytes, charset, encoding;
  bool html = false;
  bool present = false;
  QList<ImagePart> images;

  QList<PreviewImage> extractImages() {
    // Count before applying the limit. An ambiguous reference must never
    // resolve just because its other candidate was beyond the preview limit.
    QHash<QString, int> counts;
    for (const auto &part : std::as_const(images))
      if (!part.image.cid.isEmpty())
        ++counts[part.image.cid];
    QList<PreviewImage> result;
    for (auto &part : images) {
      auto &image = part.image;
      if (counts.value(image.cid) > 1 || !decodeTransfer(image.bytes, part.encoding) ||
          image.bytes.isEmpty())
        continue;
      result.append(std::move(image));
      if (result.size() == maxPreviewImages)
        break;
    }
    return result;
  }

  bool read(QString &text, bool forPreview) {
    if (!present || !decodeTransfer(bytes, encoding))
      return false;
    if (charset.isEmpty())
      charset = "UTF-8";
    if (charset.size() > 64 || !std::ranges::all_of(charset, [](char c) {
          return g_ascii_isalnum(c) || c == '-' || c == '_' || c == '.';
        }))
      return false;
    gsize length = 0;
    const String utf8(g_convert(bytes.constData(), bytes.size(), "UTF-8", charset.constData(),
                                nullptr, &length, nullptr),
                      g_free);
    if (!utf8 || length > maxMessage || QByteArrayView(utf8.get(), length).contains('\0'))
      return false;
    QByteArray data = QByteArray::fromRawData(utf8.get(), length);
    data.replace("\r\n", "\n").replace('\r', '\n');
    if (html && !forPreview)
      return readHtml(data, text);
    text = QString::fromUtf8(data);
    return true;
  }
};

struct Message {
  CamelMimeParser *parser;
  QByteArrayView source;
  bool forPreview;
  int images = 0;
  int parts = 0;

  bool read(CamelMimeParserState state, const Headers &headers, Body &body, int depth,
            bool inRelated = false) {
    if (++parts > 128 || depth > 12)
      return false;
    const bool attachment = headers.value("content-disposition").toLower().startsWith("attachment");
    auto *type = camel_mime_parser_content_type(parser);
    if (!type)
      return false;
    if (state == CAMEL_MIME_PARSER_STATE_MULTIPART) {
      const bool alternative = camel_content_type_is(type, "multipart", "alternative");
      const bool related = camel_content_type_is(type, "multipart", "related");
      const QByteArray start(camel_content_type_param(type, "start"));
      const QByteArray boundary(camel_content_type_param(type, "boundary"));
      if (boundary.isEmpty() || boundary.size() > 70 ||
          (!alternative && !related && !camel_content_type_is(type, "multipart", "mixed")))
        return false;
      bool first = true;
      QList<ImagePart> resources;
      for (;;) {
        state = camel_mime_parser_step(parser, nullptr, nullptr);
        if (state == CAMEL_MIME_PARSER_STATE_MULTIPART_END) {
          if (!alternative && body.present)
            body.images = std::move(resources);
          // Camel also emits MULTIPART_END for a truncated message.
          const auto offset = camel_mime_parser_tell_start_boundary(parser);
          return offset >= 0 && offset < source.size() &&
                 source.sliced(offset).startsWith("--" + boundary + "--");
        }
        Headers child;
        Body candidate;
        if ((state != CAMEL_MIME_PARSER_STATE_HEADER &&
             state != CAMEL_MIME_PARSER_STATE_MULTIPART) ||
            !readHeaders(parser, child, source) ||
            !read(state, child, candidate, depth + 1, related))
          return false;
        // Never join alternatives or let a text attachment replace the note.
        const bool root =
            !related || (start.isEmpty() ? first : start == child.value("content-id"));
        const bool selected = !attachment && candidate.present && root &&
                              (!body.present || (alternative && candidate.html));
        // Alternatives carry their own resources. Only the chosen branch
        // can contribute its images, including nested multipart/related.
        if (!alternative && !attachment && (selected || !candidate.present))
          resources.append(std::move(candidate.images));
        if (selected)
          body = std::move(candidate);
        first = false;
      }
    }
    if (state != CAMEL_MIME_PARSER_STATE_HEADER)
      return false;
    const bool image = camel_content_type_is(type, "image", "*");
    body.html = camel_content_type_is(type, "text", "html");
    body.present = !attachment && (body.html || camel_content_type_is(type, "text", "plain"));
    body.encoding = headers.value("content-transfer-encoding").toLower();
    body.charset = camel_content_type_param(type, "charset");
    const auto cid = contentId(headers.value("content-id"));
    // Some Apple Notes resources use attachment disposition inside a
    // related group. A Content-ID distinguishes these from ordinary files.
    const bool capture = forPreview && image && (!attachment || (inRelated && !cid.isEmpty())) &&
                         (!headers.contains("content-id") || !cid.isEmpty());
    const auto mime = capture ? "image/" + QByteArray(type->subtype).toLower() : QByteArray{};
    char *data = nullptr;
    gsize size = 0;
    bool nonempty = false;
    while ((state = camel_mime_parser_step(parser, &data, &size)) == CAMEL_MIME_PARSER_STATE_BODY) {
      nonempty |= size != 0;
      if (body.present || capture)
        body.bytes.append(data, size);
    }
    if (image && nonempty)
      ++images;
    if (capture && nonempty)
      body.images.append(ImagePart{{cid, mime, std::move(body.bytes)}, body.encoding});
    return state == CAMEL_MIME_PARSER_STATE_BODY_END;
  }
};

} // namespace

QString identity(const QByteArray &headers) {
  if (headers.isEmpty() || headers.size() > maxMessage)
    return {};
  auto end = headers.indexOf("\r\n\r\n");
  if (end < 0)
    end = headers.indexOf("\n\n");
  const auto block = end < 0 ? headers : headers.first(end);
  if (block.size() > maxHeaders || block.contains('\0'))
    return {};
  const auto parser = parserFor(block);
  const auto state = camel_mime_parser_step(parser.get(), nullptr, nullptr);
  Headers fields;
  if ((state != CAMEL_MIME_PARSER_STATE_HEADER && state != CAMEL_MIME_PARSER_STATE_MULTIPART) ||
      !readHeaders(parser.get(), fields))
    return {};
  return noteId(fields);
}

namespace {

std::optional<PreviewSource> parse(const QByteArray &raw, bool forPreview) {
  if (raw.isEmpty() || raw.size() > maxMessage)
    return {};
  const auto parser = parserFor(raw);
  const auto state = camel_mime_parser_step(parser.get(), nullptr, nullptr);
  Headers headers;
  if ((state != CAMEL_MIME_PARSER_STATE_HEADER && state != CAMEL_MIME_PARSER_STATE_MULTIPART) ||
      !readHeaders(parser.get(), headers, raw) || noteId(headers).isEmpty())
    return {};
  const String subject(camel_header_decode_string(headers.value("subject").constData(), "UTF-8"),
                       g_free);
  PreviewSource source;
  source.title = QString::fromUtf8(subject.get());
  Message message{parser.get(), raw, forPreview};
  Body body;
  if (!validTitle(source.title) || !message.read(state, headers, body, 0) ||
      camel_mime_parser_step(parser.get(), nullptr, nullptr) != CAMEL_MIME_PARSER_STATE_EOF ||
      !body.read(source.body, forPreview) ||
      ((!forPreview || !body.html) && !validContent(source.body)))
    return {};
  source.html = body.html;
  source.imageParts = message.images;
  if (forPreview)
    source.images = body.extractImages();
  return source;
}

} // namespace

QJsonObject decode(const QByteArray &raw) {
  const auto source = parse(raw, false);
  if (!source)
    return {};
  return {{"title", source->title},
          {"content", source->body},
          {"images", source->imageParts},
          {"html", source->html}};
}

std::optional<PreviewSource> preview(const QByteArray &raw) {
  return parse(raw, true);
}

QByteArray encode(const QString &uuid, const QString &title, const QString &content) {
  const auto id = canonicalId(uuid).toLatin1();
  if (id.isEmpty() || !validTitle(title) || !validContent(content))
    return {};
  const auto date = QDateTime::currentDateTimeUtc().toString(Qt::RFC2822Date).toLatin1();
  QByteArray message =
      "From: HyprShelld <notes@hyprshelld.invalid>\r\nDate: " + date +
      "\r\nX-Mail-Created-Date: " + date +
      "\r\nX-Uniform-Type-Identifier: com.apple.mail-note\r\nX-Universally-Unique-Identifier: " +
      id + "\r\nMessage-ID: <" + id + "@hyprshelld.invalid>\r\nSubject: ";
  const auto utf8 = title.toUtf8();
  QByteArrayView rest(utf8);
  while (!rest.isEmpty()) {
    // Fold only between complete RFC 2047 words, never inside a UTF-8 character.
    qsizetype count = qMin<qsizetype>(42, rest.size());
    while (count < rest.size() && (rest[count] & 0xc0) == 0x80)
      --count;
    message += "=?UTF-8?B?" + rest.first(count).toByteArray().toBase64() + "?=";
    rest = rest.sliced(count);
    if (!rest.isEmpty())
      message += "\r\n ";
  }
  message += "\r\nMIME-Version: 1.0\r\nContent-Type: text/html; charset=UTF-8\r\n"
             "Content-Transfer-Encoding: base64\r\n\r\n";
  const auto html = "<html><body><div style=\"white-space: pre-wrap\">" +
                    content.toHtmlEscaped().toUtf8() + "</div></body></html>";
  const auto encoded = html.toBase64();
  for (qsizetype i = 0; i < encoded.size(); i += 76) {
    message.append(encoded.constData() + i, qMin<qsizetype>(76, encoded.size() - i));
    message += "\r\n";
  }
  return message.size() <= maxMessage ? message : QByteArray{};
}

} // namespace HyprShelld::Accounts::FastmailNoteMime
