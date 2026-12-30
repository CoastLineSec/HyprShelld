#pragma once

#include <QRegularExpression>
#include <QSet>
#include <QStringView>
#include <QVariantMap>

namespace HyprShelld::EmailThread {

// An impossible mailbox in the existing reply lists marks an omitted field.
// Unlike "<>" (an individual malformed mailbox), this rules out Reply All.
inline const QString omittedRecipients = QStringLiteral("<incomplete>");

// Accept the modern dot-atom form and bracketed domain literals. Keep only
// canonical IDs, never comments, obsolete address syntax or folded headers.
[[nodiscard]] inline bool validId(QStringView id)
{
    static const QRegularExpression pattern(QStringLiteral(
        R"(\A<[a-zA-Z0-9!#$%&'*+/=?^_`{|}~-]+(?:\.[a-zA-Z0-9!#$%&'*+/=?^_`{|}~-]+)*)"
        R"(@(?:[a-zA-Z0-9!#$%&'*+/=?^_`{|}~-]+(?:\.[a-zA-Z0-9!#$%&'*+/=?^_`{|}~-]+)*|\[[a-zA-Z0-9.:_-]+\])>\z)"));
    // Reserve the leading space on a folded header line.
    return id.size() <= 997 && pattern.matchView(id).hasMatch();
}

[[nodiscard]] inline bool valid(QStringView inReplyTo, QStringView references)
{
    if (inReplyTo.isEmpty() || references.isEmpty())
        return inReplyTo.isEmpty() && references.isEmpty();
    if (references.size() > 4096 || !validId(inReplyTo))
        return false;
    QSet<QStringView> seen;
    const auto ids = references.split(u' ');
    for (const auto id : ids) {
        if (!validId(id) || seen.contains(id))
            return false;
        seen.insert(id);
    }
    return ids.last() == inReplyTo;
}

[[nodiscard]] inline bool validFields(const QVariantMap &fields)
{
    const auto parent = fields.value(QStringLiteral("inReplyTo"));
    const auto ids = fields.value(QStringLiteral("references"));
    return fields.size() == 2 && parent.typeId() == QMetaType::QString
        && ids.typeId() == QMetaType::QString && !parent.toString().isEmpty()
        && valid(parent.toString(), ids.toString());
}

} // namespace HyprShelld::EmailThread
