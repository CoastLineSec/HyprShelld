#pragma once

#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include <optional>

namespace HyprShelld {

struct SendingIdentity {
    QString id;
    QString address;
    QString name;
    bool preferred = false;

    friend bool operator==(const SendingIdentity &, const SendingIdentity &) = default;
};

namespace EmailIdentity {

inline bool usesSmtp(QStringView adapter)
{
    return adapter == u"imap-smtp" || adapter == u"proton-mail-bridge";
}

inline bool supported(QStringView adapter)
{
    return adapter == u"gmail-api" || adapter == u"fastmail-jmap-mail"
        || adapter == u"microsoft-graph-mail" || usesSmtp(adapter);
}

// Only concrete mailboxes supported by the composer can be selected. A
// provider's wildcard domain grants no authority to invent a local part.
inline bool validAddress(QStringView address)
{
    static const QRegularExpression pattern(QStringLiteral(
        R"(\A[A-Za-z0-9!#$%&'+/=?^_`{|}~-]+(?:\.[A-Za-z0-9!#$%&'+/=?^_`{|}~-]+)*@)"
        R"((?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\.)+[A-Za-z](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?\z)"));
    return address.size() <= 254 && address.indexOf(u'@') <= 64 && pattern.matchView(address).hasMatch();
}

inline bool safeText(QStringView value, qsizetype limit)
{
    static const QRegularExpression unsafe(QStringLiteral(R"([\p{C}\p{Zl}\p{Zp}])"));
    return value.size() <= limit && value.isValidUtf16() && !unsafe.matchView(value).hasMatch();
}

inline std::optional<SendingIdentity> make(QStringView providerId, QStringView address,
                                           QStringView name = {}, bool preferred = false)
{
    if (providerId.isEmpty() || !safeText(providerId, 256) || !validAddress(address))
        return {};
    // Bind both the provider ID and the address. Reassignment of a JMAP
    // identity must never silently change an existing draft's sender.
    const auto id = QUuid::createUuidV5(QUuid(u"beb58e51-56ea-4ada-a8e0-901f4bb41f99"),
        providerId.toUtf8() + '\0' + address.toString().toLower().toUtf8());
    return SendingIdentity{id.toString(QUuid::WithoutBraces), address.toString(),
                           safeText(name, 256) ? name.trimmed().toString() : QString{}, preferred};
}

inline bool valid(const QList<SendingIdentity> &entries)
{
    if (entries.size() > 100)
        return false;
    QSet<QString> ids, addresses;
    bool preferred = false;
    for (const auto &entry : entries) {
        const auto id = QUuid::fromString(entry.id);
        const auto key = entry.address.toLower();
        if (id.isNull() || id.toString(QUuid::WithoutBraces) != entry.id || ids.contains(entry.id)
            || !validAddress(entry.address) || addresses.contains(key) || !safeText(entry.name, 256)
            || (entry.preferred && preferred))
            return false;
        ids.insert(entry.id);
        addresses.insert(key);
        preferred |= entry.preferred;
    }
    return true;
}

} // namespace EmailIdentity
} // namespace HyprShelld
