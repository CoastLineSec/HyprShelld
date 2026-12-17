#pragma once

#include <QStringView>

#include <optional>

namespace HyprShelld {

inline constexpr qsizetype maximumFlagTargets = 50;

// The wire actions are absolute assignments. Repeating a change after a
// lost reply must never toggle the server state back.
struct MessageFlagChange final {
    bool seen;
    bool value;

    static std::optional<MessageFlagChange> parse(QStringView action)
    {
        if (action == u"read" || action == u"unread")
            return MessageFlagChange{true, action == u"read"};
        if (action == u"star" || action == u"unstar")
            return MessageFlagChange{false, action == u"star"};
        return {};
    }

    friend bool operator==(const MessageFlagChange &, const MessageFlagChange &) = default;
};

} // namespace HyprShelld
