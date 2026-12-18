#pragma once

#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <algorithm>

namespace HyprShelld::EmailRecipients {

inline constexpr qsizetype maximumRecipientHistory = 200;
inline constexpr qsizetype maximumRecipientText = 512;

struct Mailbox {
    QString text;
    QString address;
    QString key;
};

using Mailboxes = QList<Mailbox>;

// Follow the composer's common mailbox forms and duplicate keys. Provider
// headers may contain display names but an account label is never a hint
// to search for an address in arbitrary text.
inline Mailbox mailbox(QStringView text)
{
    using namespace Qt::StringLiterals;
    static const QRegularExpression quoted(u"\\A\"(?:[^\"\\\\]|\\\\.)*\"\\z"_s);
    static const QRegularExpression specialName(u"[\",;<>@:\\\\]"_s);
    static const QRegularExpression specialLocal(u"[\\s()<>,;:\\\\\"@\\[\\]]"_s,
        QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression label(uR"(\A[a-zA-Z0-9\x{00a1}-\x{d7ff}\x{f900}-\x{fffd}-]{1,63}\z)"_s);
    static const QRegularExpression forbidden(uR"([\p{Cc}\x{200b}-\x{200f}\x{2028}-\x{202e}\x{2066}-\x{2069}\x{feff}])"_s);
    if (text.size() > 8192 || !text.isValidUtf16() || forbidden.matchView(text).hasMatch())
        return {};
    text = text.trimmed();
    auto address = text;
    if (text.endsWith(u'>')) {
        const auto bracket = text.lastIndexOf(u'<');
        if (bracket < 0)
            return {};
        const auto name = text.left(bracket).trimmed();
        if (specialName.matchView(name).hasMatch() && !quoted.matchView(name).hasMatch())
            return {};
        address = text.sliced(bracket + 1, text.size() - bracket - 2).trimmed();
    }
    const auto at = address.lastIndexOf(u'@');
    if (at < 1 || at > 64 || address.size() > 254)
        return {};
    const auto local = address.left(at);
    if (!(local.size() > 2 && quoted.matchView(local).hasMatch())
        && (local.startsWith(u'.') || local.endsWith(u'.') || local.contains(u"..")
            || specialLocal.matchView(local).hasMatch()))
        return {};
    const auto domain = address.sliced(at + 1).split(u'.');
    if (domain.size() < 2 || std::ranges::all_of(domain.last(), [](QChar c) { return c.isDigit(); }))
        return {};
    for (const auto part : domain) {
        if (part.startsWith(u'-') || part.endsWith(u'-') || !label.matchView(part).hasMatch()
            || std::ranges::any_of(part, [](QChar c) { return c.isSpace(); }))
            return {};
    }
    return {text.toString(), address.toString(), address.toString().toLower().normalized(QString::NormalizationForm_C)};
}

// A reply can skip malformed header entries. A reviewed envelope must
// account for every entry, including blind copies and unfinished addresses.
template<typename Visit>
inline bool visitMailboxes(QStringView text, Visit visit)
{
    bool quoted = false;
    qsizetype start = 0;
    for (qsizetype i = 0; i <= text.size(); ++i) {
        if (i < text.size()) {
            if (quoted && text[i] == u'\\') {
                if (++i == text.size())
                    return false;
                continue;
            }
            if (text[i] == u'"')
                quoted = !quoted;
            if (quoted || text[i] != u',')
                continue;
        }
        if (quoted || !visit(mailbox(text.sliced(start, i - start))))
            return false;
        start = i + 1;
    }
    return true;
}

inline QString validate(QStringView to, QStringView cc, QStringView bcc)
{
    QSet<QString> recipients;
    for (const auto field : {to, cc, bcc}) {
        if (field.trimmed().isEmpty())
            continue;
        bool duplicate = false;
        if (field.size() > 4096 || !visitMailboxes(field, [&](const Mailbox &item) {
                if (item.key.isEmpty())
                    return false;
                duplicate = recipients.contains(item.key);
                recipients.insert(item.key);
                return !duplicate;
            }))
            return duplicate ? QStringLiteral("duplicate-recipient") : QStringLiteral("invalid-recipient");
    }
    return recipients.isEmpty() ? QStringLiteral("missing-recipients") : QString{};
}

} // namespace HyprShelld::EmailRecipients
