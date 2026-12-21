#pragma once

#include <QList>
#include <QString>

namespace HyprShelld::NoteMarkup {

struct Block {
    QString html;
    QString cid;
    bool image = false;
};

// Each text block is self-contained. An image without a CID is a placeholder,
// never an instruction to fetch a resource or guess which attachment it meant.
// An empty list signals failure. Valid blank HTML yields one empty text block.
[[nodiscard]] QList<Block> parse(const QString &body, bool html);

} // namespace HyprShelld::NoteMarkup
