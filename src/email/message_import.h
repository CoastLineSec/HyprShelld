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

// Only plain text, visible envelope fields and inert file copies leave the decoder.
// A failed decode never returns a partial message.
[[nodiscard]] Result decode(const QByteArray &message);

} // namespace HyprShelld::MessageImport
