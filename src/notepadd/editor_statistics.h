#pragma once

#include "text_statistics.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

namespace HyprShelld {
class TextDocument;

class EditorStatistics final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap document READ document NOTIFY changed)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY changed)
    Q_PROPERTY(bool selected READ selected NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    EditorStatistics();
    void setDocument(TextDocument *note);
    Q_INVOKABLE void select(int start, int end);
    QVariantMap document() const;
    QVariantMap selection() const;
    bool selected() const { return start_ < end_; }
    bool busy() const { return !current_ || (selected() && !selectionCurrent_); }

signals:
    void changed();

private:
    void invalidate();
    void schedule();
    void refresh();

    QPointer<TextDocument> note_;
    QMetaObject::Connection edited_;
    QTimer timer_;
    TextStatistics total_, selection_;
    quint64 revision_ = 0;
    int start_ = 0, end_ = 0;
    bool current_ = false, selectionCurrent_ = false, running_ = false;
};
} // namespace HyprShelld
