#include "vcard.h"

#include <QBuffer>
#include <QDate>
#include <QImageReader>
#include <QPainter>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cctype>

namespace HyprShelld::Contacts::VCard {
namespace {
constexpr int maxCardSize = 64 * 1024;
const QMap<QString, QString> detailNames{
    {"nickname", "NICKNAME"},
    {"pronouns", "PRONOUNS"},
    {"birthday", "BDAY"},
    {"anniversary", "ANNIVERSARY"},
    {"otherDate", "X-ABDATE"},
    {"relationship", "RELATED"},
    {"website", "URL"},
    {"messaging", "IMPP"},
    {"social", "X-SOCIALPROFILE"},
    {"role", "ROLE"},
    {"previousFamilyName", "X-MAIDENNAME"},
    {"phoneticFirstName", "X-PHONETIC-FIRST-NAME"},
    {"phoneticMiddleName", "X-PHONETIC-MIDDLE-NAME"},
    {"phoneticLastName", "X-PHONETIC-LAST-NAME"},
    {"phoneticOrganization", "X-PHONETIC-ORG"},
    {"pronunciation", "X-PRONUNCIATION"},
    {"custom", "X-HYPRSHELLD-CUSTOM"},
    {"prefix", "X-NAME-PREFIX"},
    {"middleName", "X-MIDDLE-NAME"},
    {"suffix", "X-NAME-SUFFIX"},
    {"department", "X-DEPARTMENT"}};

QString escape(QString text) {
  return text.replace("\\", "\\\\")
      .replace("\r\n", "\n")
      .replace('\r', '\n')
      .replace("\n", "\\n")
      .replace(",", "\\,")
      .replace(";", "\\;");
}

QStringList splitText(const QString &raw, QChar separator = QChar::Null) {
  QStringList result{QString{}};
  bool escaped = false;
  for (const auto c : raw) {
    if (escaped) {
      result.last() += c.toLower() == u'n' ? u'\n' : c;
      escaped = false;
    } else if (c == u'\\')
      escaped = true;
    else if (c == separator)
      result.append(QString{});
    else
      result.last() += c;
  }
  if (escaped)
    result.last() += u'\\';
  return result;
}

QString detail(const QVariantMap &card, const QString &type) {
  for (const auto &row : card.value("details").toList())
    if (row.toMap().value("type") == type)
      return row.toMap().value("value").toString();
  return {};
}

QString display(const QVariantMap &card) {
  const auto org = card.value("organization").toString().trimmed();
  const auto name =
      QStringList{detail(card, "prefix"), card.value("firstName").toString(),
                  detail(card, "middleName"), card.value("lastName").toString(),
                  detail(card, "suffix")}
          .join(' ')
          .simplified();
  if (card.value("company").toBool() && !org.isEmpty())
    return org;
  if (!name.isEmpty())
    return name;
  if (!org.isEmpty())
    return org;
  const auto nickname = detail(card, "nickname").trimmed();
  if (!nickname.isEmpty())
    return nickname;
  for (const auto *key : {"emails", "phones"}) {
    const auto value = card.value(key)
                           .toList()
                           .value(0)
                           .toMap()
                           .value("value")
                           .toString()
                           .trimmed();
    if (!value.isEmpty())
      return value;
  }
  return {};
}

// Only inline JPEG and PNG data ever reach a decoder. Strip metadata even when
// exporting a photo from an imported or restored card.
QString photoData(const QString &value, bool base64, qint64 &pixelsLeft) {
  QString payload = value;
  if (value.startsWith("data:", Qt::CaseInsensitive)) {
    const auto prefix = value.section(',', 0, 0).toLower();
    if (prefix != "data:image/jpeg;base64" && prefix != "data:image/png;base64")
      return {};
    payload.remove(0, prefix.size() + 1);
  } else if (!base64)
    return {};
  auto bytes = QByteArray::fromBase64(payload.toLatin1(),
                                      QByteArray::AbortOnBase64DecodingErrors);
  QByteArray format;
  if (bytes.startsWith("\xff\xd8\xff"))
    format = "jpeg";
  else if (bytes.startsWith("\x89PNG\r\n\x1a\n"))
    format = "png";
  else
    return {};
  QBuffer buffer(&bytes);
  buffer.open(QIODevice::ReadOnly);
  QImageReader reader(&buffer, format);
  reader.setAutoDetectImageFormat(false);
  reader.setAutoTransform(true);
  const auto size = reader.size();
  const qint64 pixels = qint64(size.width()) * size.height();
  if (size.isEmpty() || size.width() > 2048 || size.height() > 2048 ||
      pixels > pixelsLeft)
    return {};
  pixelsLeft -= pixels;
  const auto image = reader.read();
  if (image.isNull())
    return {};
  const int side = qMin(image.width(), image.height());
  QImage square(192, 192, QImage::Format_RGB32);
  square.fill(Qt::white);
  QPainter painter(&square);
  painter.setRenderHint(QPainter::SmoothPixmapTransform);
  painter.drawImage(square.rect(), image,
                    QRect((image.width() - side) / 2,
                          (image.height() - side) / 2, side, side));
  painter.end();
  for (int quality : {90, 70, 50, 30, 15, 8}) {
    QBuffer result;
    result.open(QIODevice::WriteOnly);
    if (!square.save(&result, "JPEG", quality))
      return {};
    const auto encoded = QStringLiteral("data:image/jpeg;base64,") +
                         QString::fromLatin1(result.data().toBase64());
    if (encoded.size() <= 16384)
      return encoded;
  }
  return {};
}

struct Field {
  QString group, key, label, raw;
  bool base64 = false;
  int preference = 101;
};

bool readField(const QByteArray &line, Field &field) {
  bool quoted = false;
  int separator = 0;
  for (; separator < line.size(); ++separator) {
    if (line[separator] == '"')
      quoted = !quoted;
    if (line[separator] == ':' && !quoted)
      break;
  }
  if (!separator || separator == line.size())
    return false;
  const auto header = line.left(separator);
  if (!header.isValidUtf8())
    return false;
  auto parameters = QString::fromUtf8(header).toUpper().split(';');
  auto name = parameters.takeFirst();
  field.group = name.contains('.') ? name.section('.', 0, 0) : QString{};
  field.key = name.section('.', -1);
  auto bytes = line.mid(separator + 1);
  bool hasEncoding = false;
  for (auto parameter : parameters) {
    parameter.remove('"');
    if (parameter.startsWith("ENCODING=")) {
      if (hasEncoding)
        return false;
      hasEncoding = true;
    }
    if (parameter == "ENCODING=QUOTED-PRINTABLE") {
      for (int i = 0; i < bytes.size(); ++i) {
        if (bytes[i] != '=')
          continue;
        if (i + 2 >= bytes.size() ||
            !isxdigit(static_cast<unsigned char>(bytes[i + 1])) ||
            !isxdigit(static_cast<unsigned char>(bytes[i + 2])))
          return false;
        i += 2;
      }
      bytes = QByteArray::fromPercentEncoding(bytes, '=');
    } else if (parameter == "ENCODING=B" || parameter == "ENCODING=BASE64")
      field.base64 = true;
    else if (parameter.startsWith("ENCODING=") ||
             (parameter.startsWith("CHARSET=") &&
              parameter != "CHARSET=UTF-8" && parameter != "CHARSET=UTF8"))
      return false;
    else if (parameter.startsWith("PREF=")) {
      const auto value = parameter.mid(5).toInt();
      if (value >= 1 && value <= 100)
        field.preference = value;
    } else if (parameter.startsWith("TYPE=") || !parameter.contains('=')) {
      for (const auto &type : parameter.section('=', -1).split(',')) {
        if (type == "PREF")
          field.preference = 1;
        else if (type == "CELL")
          field.label = "Mobile";
        else if (field.label.isEmpty() && type != "INTERNET" &&
                 type != "VOICE" && type != "JPEG" && type != "PNG")
          field.label = type.left(1) + type.mid(1).toLower();
      }
    }
  }
  if (field.base64 && field.key != "PHOTO" && !bytes.isEmpty()) {
    bytes =
        QByteArray::fromBase64(bytes, QByteArray::AbortOnBase64DecodingErrors);
    if (bytes.isEmpty())
      return false;
  }
  if (bytes.contains('\0') || !bytes.isValidUtf8())
    return false;
  field.raw =
      QString::fromUtf8(bytes).replace("\r\n", "\n").replace('\r', '\n');
  return true;
}

QString dateValue(QString value) {
  if (value.size() == 8 && !value.contains('-'))
    value = QDate::fromString(value, "yyyyMMdd").toString(Qt::ISODate);
  if (value.size() == 6 && value.startsWith("--"))
    value.insert(4, '-');
  const auto full = value.startsWith("--") ? "2000" + value.mid(1) : value;
  const auto date = QDate::fromString(full, Qt::ISODate);
  return date.isValid() && date.toString(Qt::ISODate) == full ? value
                                                              : QString{};
}

QVariantMap readCard(const QList<Field> &fields, bool &loss, qint64 &pixelsLeft,
                     bool *partial, int *shownPhoto) {
  int photoIndex = 0;
  QString fn, version;
  QVariantMap card;
  QVariantList details;
  QMap<QString, QString> labels;
  for (const auto &field : fields) {
    if (field.key != "X-ABLABEL" || field.group.isEmpty())
      continue;
    auto label = splitText(field.raw).first();
    if (label.startsWith("_$!<") && label.endsWith(">!$_"))
      label = label.mid(4, label.size() - 8);
    labels.insert(field.group, label);
  }
  const auto add = [&](const QString &type, const QString &value,
                       const QString &label = {}) {
    if (!value.trimmed().isEmpty())
      details.append(
          QVariantMap{{"type", type}, {"value", value}, {"label", label}});
  };
  QMap<QString, QList<QPair<int, QVariantMap>>> channels;
  for (const auto &field : fields) {
    const auto key = field.key;
    const auto label = labels.value(field.group, field.label);
    auto value = splitText(field.raw).first().trimmed();
    if (key == "VERSION") {
      if (!version.isEmpty() || (value != "3.0" && value != "4.0"))
        return {};
      version = value;
    } else if (key == "FN")
      fn = value;
    else if (key == "N") {
      const auto n = splitText(field.raw, ';');
      card["lastName"] = n.value(0);
      card["firstName"] = n.value(1);
      add("middleName", n.value(2));
      add("prefix", n.value(3));
      add("suffix", n.value(4));
    } else if (key == "ORG") {
      auto parts = splitText(field.raw, ';');
      card["organization"] = parts.takeFirst();
      for (const auto &part : parts)
        add("department", part);
    } else if (key == "TITLE")
      card["jobTitle"] = value;
    else if (key == "NOTE")
      card["notes"] = splitText(field.raw).first();
    else if (key == "KIND" || key == "X-ABSHOWAS")
      card["company"] =
          value.toLower() == "org" || value.toLower() == "company";
    else if (key == "PHOTO") {
      const int index = photoIndex++;
      if (!card.contains("photo")) {
        const auto photo = photoData(value, field.base64, pixelsLeft);
        if (!photo.isEmpty()) {
          card["photo"] = photo;
          if (shownPhoto)
            *shownPhoto = index;
          continue;
        }
      }
      // Imports omit unsupported photos, but provider edits can carry
      // their complete original lines without decoding them.
      loss = true;
    } else if (key == "EMAIL" || key == "TEL" || key == "ADR") {
      const QString target = key == "EMAIL" ? "emails"
                             : key == "TEL" ? "phones"
                                            : "addresses";
      if (key == "ADR") {
        auto parts = splitText(field.raw, ';');
        parts.removeAll(QString{});
        value = parts.join('\n').trimmed();
      } else if (key == "TEL" && value.startsWith("tel:", Qt::CaseInsensitive))
        value.remove(0, 4);
      else if (key == "EMAIL" &&
               value.startsWith("mailto:", Qt::CaseInsensitive))
        value.remove(0, 7);
      if (!value.isEmpty())
        channels[target].append(
            {field.preference,
             QVariantMap{{"label", label}, {"value", value}}});
    } else if (key != "X-ABLABEL") {
      auto type = detailNames.key(key);
      if (key == "X-ABRELATEDNAMES")
        type = "relationship";
      if (key == "X-ANNIVERSARY")
        type = "anniversary";
      if (key == "X-PRONOUNS")
        type = "pronouns";
      if (type == "birthday" || type == "anniversary")
        value = dateValue(value);
      if (type.isEmpty() || value.isEmpty())
        loss = true;
      else
        add(type, value, label);
    }
  }
  if (version.isEmpty() || (!partial && details.size() > 64))
    return {};
  if (details.size() > 64) {
    *partial = true;
    details.resize(64);
  }
  card["details"] = details;
  for (auto it = channels.begin(); it != channels.end(); ++it) {
    auto &rows = it.value();
    if (!partial && rows.size() > 32)
      return {};
    std::stable_sort(
        rows.begin(), rows.end(),
        [](const auto &a, const auto &b) { return a.first < b.first; });
    if (rows.size() > 32) {
      *partial = true;
      rows.resize(32);
    }
    QVariantList values;
    for (const auto &row : rows)
      values.append(row.second);
    card[it.key()] = values;
  }
  if (card.value("firstName").toString().isEmpty() &&
      card.value("lastName").toString().isEmpty() && !fn.isEmpty() &&
      fn != display(card))
    card["firstName"] = fn;
  card["displayName"] = display(card);
  if (card.value("displayName").toString().isEmpty())
    return {};
  return card;
}

void fold(QByteArray &output, const QString &line) {
  const auto bytes = line.toUtf8();
  int width = 75;
  for (qsizetype start = 0; start < bytes.size();) {
    auto end = qMin(bytes.size(), start + width);
    while (end < bytes.size() && (bytes.at(end) & 0xc0) == 0x80)
      --end;
    if (start)
      output += ' ';
    output.append(bytes.constData() + start, end - start);
    output += "\r\n";
    start = end;
    width = 74;
  }
}
} // namespace

static QVariantMap parseCards(const QByteArray &data, bool *partial,
                              int *shownPhoto = nullptr) {
  auto fail = [](const QString &message) -> QVariantMap {
    return {{"ok", false},
            {"error", message},
            {"cards", QVariantList{}},
            {"warning", QString{}}};
  };
  if (data.size() > 8 * 1024 * 1024)
    return fail("Choose a vCard file up to 8 MiB.");
  QVariantList cards;
  QList<Field> fields;
  bool active = false, loss = false;
  qint64 pixelsLeft = 32'000'000;
  QByteArray line;
  qsizetype size = 0;
  const auto consume = [&]() -> bool {
    if (line.isEmpty())
      return true;
    if (line.compare("BEGIN:VCARD", Qt::CaseInsensitive) == 0) {
      if (active || cards.size() >= 500)
        return false;
      active = true;
      return true;
    }
    if (!active)
      return false;
    if (line.compare("END:VCARD", Qt::CaseInsensitive) == 0) {
      const auto card = readCard(fields, loss, pixelsLeft, partial, shownPhoto);
      if (card.isEmpty())
        return false;
      cards.append(card);
      fields.clear();
      size = 0;
      active = false;
      return true;
    }
    Field field;
    if (fields.size() >= 512 || !readField(line, field) ||
        field.key == "BEGIN" || field.key == "END")
      return false;
    fields.append(field);
    return true;
  };
  bool quotedPrintable = false;
  for (qsizetype start = data.startsWith("\xef\xbb\xbf") ? 3 : 0;
       start < data.size();) {
    auto end = data.indexOf('\n', start);
    if (end < 0)
      end = data.size();
    auto part = QByteArrayView(data).sliced(start, end - start);
    if (part.endsWith('\r'))
      part.chop(1);
    if (part.contains('\r') || part.contains('\0'))
      return fail("Invalid control character in vCard.");
    const bool folded = part.startsWith(' ') || part.startsWith('\t');
    if (quotedPrintable && line.endsWith('=')) {
      line.chop(1);
      if (folded)
        part.slice(1);
    } else if (folded) {
      if (line.isEmpty())
        return fail("Unexpected vCard continuation.");
      part.slice(1);
    } else {
      if (!consume())
        return fail("Check the vCard format, names and limits. Use up to 500 "
                    "UTF-8 vCards in version 3.0 or 4.0.");
      line.clear();
      quotedPrintable = part.first(qMax<qsizetype>(0, part.indexOf(':')))
                            .toByteArray()
                            .toUpper()
                            .contains("ENCODING=QUOTED-PRINTABLE");
    }
    if (active || !part.isEmpty())
      size += end - start + (end < data.size());
    if (size > maxCardSize)
      return fail("Each vCard must fit in 64 KiB.");
    line.append(part);
    start = end + 1;
  }
  if (!consume() || active || cards.isEmpty())
    return fail("No complete, readable contacts found.");
  return {
      {"ok", true},
      {"cards", cards},
      {"error", QString{}},
      {"warning", loss ? QStringLiteral("Unsupported fields, invalid dates or "
                                        "unavailable photos were skipped.")
                       : QString{}}};
}

QVariantMap parse(const QByteArray &data) { return parseCards(data, nullptr); }

QByteArray write(const QVariantMap &card, int version) {
  const auto fn = display(card);
  if ((version != 3 && version != 4) || fn.isEmpty())
    return {};
  QByteArray output;
  auto line = [&](const QString &key, const QString &value) {
    fold(output, key + ":" + value);
  };
  line("BEGIN", "VCARD");
  line("VERSION", version == 3 ? "3.0" : "4.0");
  line("FN", escape(fn));
  line("N", QStringList{escape(card.value("lastName").toString()),
                        escape(card.value("firstName").toString()),
                        escape(detail(card, "middleName")),
                        escape(detail(card, "prefix")),
                        escape(detail(card, "suffix"))}
                .join(';'));
  if (card.value("company").toBool())
    line(version == 3 ? "X-ABShowAs" : "KIND",
         version == 3 ? "COMPANY" : "org");
  const auto org = card.value("organization").toString();
  const auto department = detail(card, "department");
  if (!org.isEmpty() || !department.isEmpty())
    line("ORG",
         escape(org) +
             (department.isEmpty() ? QString{} : ";" + escape(department)));
  for (const auto *key : {"jobTitle", "notes"}) {
    const auto value = card.value(key).toString();
    if (!value.isEmpty())
      line(QLatin1String(key) == "notes" ? "NOTE" : "TITLE", escape(value));
  }
  const auto photo = card.value("photo").toString();
  if (!photo.isEmpty()) {
    qint64 budget = 2048 * 2048;
    const auto data = photoData(photo, false, budget);
    if (data.isEmpty())
      return {};
    if (version == 3)
      line("PHOTO;ENCODING=b;TYPE=JPEG", data.section(',', 1));
    else
      line("PHOTO", data);
  }
  int index = 0;
  QSet<QString> structured{"middleName", "prefix", "suffix", "department"};
  for (const auto &field :
       QStringList{"emails", "phones", "addresses", "details"}) {
    const bool rich = field == "details";
    bool first = true;
    for (const auto &item : card.value(field).toList()) {
      const auto row = item.toMap();
      const auto type = row.value("type").toString();
      if (rich && structured.remove(type))
        continue;
      QString key = rich                ? detailNames.value(type)
                    : field == "emails" ? "EMAIL"
                    : field == "phones" ? "TEL"
                                        : "ADR";
      auto value = row.value("value").toString();
      if (key.isEmpty() || value.isEmpty())
        continue;
      const auto label = row.value("label").toString();
      const QString group =
          label.isEmpty() ? QString{} : QStringLiteral("item%1.").arg(++index);
      if (key == "BDAY" || key == "ANNIVERSARY") {
        value = dateValue(value);
        if (value.isEmpty())
          return {};
        if (version == 4) {
          if (value.startsWith("--"))
            value.remove(4, 1);
          else
            value.remove('-');
        } else if (key == "ANNIVERSARY")
          key = "X-ANNIVERSARY";
      } else if (key == "URL" || key == "IMPP") {
        value.replace("\r", "%0D").replace("\n", "%0A");
      } else
        value = escape(value);
      if (key == "RELATED")
        key = version == 3 ? "X-ABRELATEDNAMES" : "RELATED;VALUE=text";
      if (key == "PRONOUNS" && version == 3)
        key = "X-PRONOUNS";
      if (key == "TEL" && version == 4)
        key += ";VALUE=text";
      if (key == "ADR")
        value = ";;" + value + ";;;;";
      if (!rich) {
        QStringList types;
        const auto lower = label.toLower();
        if (lower == "home" || lower == "work")
          types.append(lower);
        if (field == "phones" && (lower == "mobile" || lower == "cell"))
          types.append("cell");
        if (first && version == 3)
          types.append("pref");
        if (!types.isEmpty())
          key += ";TYPE=" + types.join(',');
        if (first && version == 4)
          key += ";PREF=1";
        first = false;
      }
      line(group + key, value);
      if (!group.isEmpty())
        line(group + "X-ABLabel", escape(label));
    }
  }
  line("END", "VCARD");
  if (output.size() > maxCardSize || output.contains('\0'))
    return {};
  return output;
}

namespace {
struct Property {
  QByteArray line;
  QString name;
  QString group;
  QString category;
};

QString category(const QString &name) {
  // The first department is exported in ORG and the rest separately.
  if (name == "X-DEPARTMENT")
    return "ORG";
  if (name == "X-ABSHOWAS")
    return "KIND";
  if (name == "X-ANNIVERSARY")
    return "ANNIVERSARY";
  if (name == "X-PRONOUNS")
    return "PRONOUNS";
  if (name == "X-ABRELATEDNAMES")
    return "RELATED";
  return name;
}

// Preserve complete property lines, including unrecognized TYPE parameters,
// extensions, provider labels and the original photo when it was not edited.
QList<Property> properties(const QByteArray &data) {
  if (data.isEmpty() || data.size() > maxCardSize || data.contains('\0') ||
      !data.isValidUtf8())
    return {};
  QByteArray unfolded = data;
  unfolded.replace("\r\n", "\n").replace("\n ", "").replace("\n\t", "");
  if (unfolded.contains('\r'))
    return {};
  QList<Property> rows;
  QMap<QString, QString> groups;
  for (const auto &line : unfolded.split('\n')) {
    if (line.isEmpty())
      continue;
    const auto field =
        line.left(line.indexOf(':')).split(';').first().toUpper();
    const auto index = field.indexOf('.');
    const auto name = QString::fromLatin1(field.mid(index + 1));
    const auto group =
        index < 0 ? QString{} : QString::fromLatin1(field.left(index));
    if (name.isEmpty() || !line.contains(':') || rows.size() >= 514)
      return {};
    if (name == "BEGIN" && !rows.isEmpty())
      return {};
    if (!rows.isEmpty() && rows.last().name == "END")
      return {};
    rows.append({line, name, group, category(name)});
    if (!group.isEmpty() && name != "X-ABLABEL" && !groups.contains(group))
      groups.insert(group, category(name));
  }
  if (rows.isEmpty() || rows.first().line.toUpper() != "BEGIN:VCARD" ||
      rows.last().line.toUpper() != "END:VCARD")
    return {};
  for (auto &row : rows)
    if (row.name == "X-ABLABEL")
      row.category = groups.value(row.group, "X-ABLABEL");
  return rows;
}

// The editor shows the last note, title and organization name, but
// departments from every ORG line. Preserve the other scalar values
// before appending the replacement, without reintroducing departments.
void retainEarlierValues(QList<Property> &source, const QSet<QString> &changed) {
  QSet<QString> shown;
  for (auto it = source.rbegin(); it != source.rend(); ++it) {
    auto &row = *it;
    if (!changed.contains(row.name) ||
        (row.name != "NOTE" && row.name != "TITLE" && row.name != "ORG"))
      continue;
    if (!shown.contains(row.name)) {
      shown.insert(row.name);
      continue;
    }
    if (row.name == "ORG") {
      Field field;
      if (readField(row.line, field)) {
        const auto parts = splitText(field.raw, ';');
        if (parts.size() > 1) {
          const auto key = row.line.first(row.line.indexOf(':')).split(';').first();
          row.line = key + ':' + escape(parts.first()).toUtf8();
        }
      }
    }
    row.category.clear();
  }
}

QMap<QString, QList<QByteArray>> comparable(const QList<Property> &rows) {
  QMap<QString, QList<QByteArray>> values;
  for (const auto &row : rows)
    values[row.category].append(row.group.isEmpty()
                                    ? row.line
                                    : row.line.mid(row.line.indexOf('.') + 1));
  return values;
}
} // namespace

QVariantMap providerIdentity(const QByteArray &original) {
  QString uid;
  bool group = false;
  int version = 0;
  for (const auto &row : properties(original)) {
    if (row.name == "VERSION") {
      const auto line = row.line.toUpper();
      if (version || (line != "VERSION:3.0" && line != "VERSION:4.0"))
        return {};
      version = line.endsWith("4.0") ? 4 : 3;
    } else if (row.name == "UID") {
      Field field;
      if (!readField(row.line, field) || !uid.isEmpty())
        return {};
      uid = field.raw.trimmed();
      if (uid.isEmpty() || uid.size() > 1024 || uid.contains('\n'))
        return {};
    } else if (row.name == "KIND" || row.name == "X-ADDRESSBOOKSERVER-KIND") {
      Field field;
      if (!readField(row.line, field))
        return {};
      group |= field.raw.trimmed().compare("group", Qt::CaseInsensitive) == 0;
    } else if (row.name == "MEMBER" ||
               row.name == "X-ADDRESSBOOKSERVER-MEMBER") {
      group = true;
    }
  }
  if (!version || uid.isEmpty())
    return {};
  return {{"uid", uid}, {"version", version}, {"group", group}};
}

QVariantMap readProvider(const QByteArray &original) {
  auto identity = providerIdentity(original);
  auto data = original;
  const bool reduced = identity.isEmpty();
  QString name;
  if (reduced) {
    // The DAV response already has an aggregate byte limit. Scan even a
    // large group for its identity without retaining a list of members.
    // Reserve space for structural fields regardless of their position.
    auto unfolded = original;
    unfolded.replace("\r\n", "\n").replace("\n ", "").replace("\n\t", "");
    data.clear();
    int kept = 0;
    bool member = false;
    for (qsizetype i = 0; i < unfolded.size();) {
      auto end = unfolded.indexOf('\n', i);
      if (end < 0)
        end = unfolded.size();
      const auto line = QByteArrayView(unfolded).sliced(i, end - i);
      i = end + 1;
      if (line.isEmpty())
        continue;
      const auto separator = line.indexOf(':');
      if (separator <= 0)
        return {{"skipped", true}, {"name", name}};
      const auto key = line.first(separator)
                           .toByteArray()
                           .split(';')
                           .first()
                           .split('.')
                           .last()
                           .toUpper();
      if (key == "MEMBER" || key == "X-ADDRESSBOOKSERVER-MEMBER") {
        member = true;
        continue;
      }
      if (key == "FN" && line.size() <= 1024) {
        Field field;
        if (readField(line.toByteArray(), field))
          name = splitText(field.raw).first();
      }
      const bool essential = key == "VERSION" || key == "BEGIN" ||
                             key == "END" || key == "UID" || key == "FN" ||
                             key == "N" || key == "KIND" ||
                             key == "X-ADDRESSBOOKSERVER-KIND";
      if (!essential && (key == "PHOTO" || kept >= 496 ||
                         data.size() + line.size() > maxCardSize - 8192))
        continue;
      if (data.size() + line.size() + 2 > maxCardSize)
        return {{"skipped", true}, {"name", name}};
      data.append(line).append("\r\n");
      ++kept;
    }
    identity = providerIdentity(data);
    if (member && !identity.isEmpty())
      identity["group"] = true;
  }
  if (identity.value("group").toBool())
    return identity;
  bool partial = reduced;
  const auto parsed = parseCards(data, &partial);
  const auto cards = parsed.value("cards").toList();
  const auto card = cards.value(0).toMap();
  if (name.isEmpty())
    name = card.value("displayName").toString();
  QVariantMap result;
  if (!identity.isEmpty())
    result["uid"] = identity.value("uid");
  // readCard already requires a display label. Contactsd validates its
  // fields with the same rules as the local editor before storing it.
  if (identity.isEmpty() || cards.size() != 1) {
    result["skipped"] = true;
    result["name"] = name.left(256);
  } else {
    result["card"] = card;
    if (partial)
      result["incomplete"] = true;
  }
  return result;
}

QByteArray writeProvider(const QVariantMap &card, int version,
                         const QByteArray &original, const QString &newUid) {
  if (original.isEmpty()) {
    const auto uuid = QUuid::fromString(newUid.mid(9));
    if (uuid.isNull() ||
        "urn:uuid:" + uuid.toString(QUuid::WithoutBraces) != newUid)
      return {};
    auto data = write(card, version);
    if (data.isEmpty())
      return {};
    data.insert(data.indexOf("\r\nFN:") + 2, "UID:" + newUid.toUtf8() + "\r\n");
    return data.size() <= maxCardSize ? data : QByteArray{};
  }
  const auto identity = providerIdentity(original);
  if (identity.isEmpty() || identity.value("group").toBool())
    return {};
  version = identity.value("version").toInt();
  int shownPhoto = -1;
  const auto previous =
      parseCards(original, nullptr, &shownPhoto).value("cards").toList();
  if (previous.size() != 1)
    return {};
  const auto canonical = properties(write(previous.first().toMap(), version));
  const auto desired = properties(write(card, version));
  if (canonical.isEmpty() || desired.isEmpty())
    return {};
  const auto before = comparable(canonical);
  const auto after = comparable(desired);
  QSet<QString> changed;
  for (const auto &name : before.keys() + after.keys())
    if (before.value(name) != after.value(name))
      changed.insert(name);

  auto source = properties(original);
  retainEarlierValues(source, changed);
  QSet<QString> groups;
  int photoIndex = 0;
  for (auto &row : source) {
    if (row.name == "PHOTO" && photoIndex++ != shownPhoto)
      row.category.clear(); // This photo was never part of the editor's value.
    if (row.name != "X-ABLABEL" && !changed.contains(row.category))
      groups.insert(row.group);
  }
  QByteArray output;
  QByteArray hiddenPhotos;
  for (const auto &row : source) {
    if (row.name == "END" ||
        (changed.contains(row.category) &&
         !(row.name == "X-ABLABEL" && groups.contains(row.group))))
      continue;
    const bool defer = changed.contains("PHOTO") &&
                       (row.name == "PHOTO" || row.category == "PHOTO");
    fold(defer ? hiddenPhotos : output, QString::fromUtf8(row.line));
  }
  QMap<QString, QString> replacements;
  int counter = 0;
  for (const auto &row : desired) {
    if (!changed.contains(row.category))
      continue;
    auto line = row.line;
    if (!row.group.isEmpty()) {
      if (!replacements.contains(row.group)) {
        QString name;
        do {
          name = "ITEM" + QString::number(++counter);
        } while (groups.contains(name));
        groups.insert(name);
        replacements.insert(row.group, name);
      }
      line = replacements.value(row.group).toLatin1() +
             line.mid(line.indexOf('.'));
    }
    fold(output, QString::fromUtf8(line));
  }
  // The reader shows the first decodable picture. Keep the replacement
  // ahead of any additional pictures, including other readable ones.
  output += hiddenPhotos;
  output += "END:VCARD\r\n";
  if (output.size() > maxCardSize || providerIdentity(output) != identity ||
      parse(output).value("cards").toList().size() != 1)
    return {};
  return output;
}
} // namespace HyprShelld::Contacts::VCard
