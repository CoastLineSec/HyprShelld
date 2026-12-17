#pragma once

#include <QByteArray>
#include <QVariantMap>

namespace HyprShelld::MessageImport {

struct Result {
    QVariantMap fields;
    QVariantList files;
    QString error;
    QString warning;
};

// The optional formatted preview contains only a sanitized fragment.
// A failed decode never returns a partial message.
[[nodiscard]] Result decode(const QByteArray &message);

} // namespace HyprShelld::MessageImport
