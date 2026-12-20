#pragma once

#include "notepadd/scratch_pad.h"

#include <QProcess>
#include <QtQml/qqmlregistration.h>

namespace HyprShelld {

struct ScratchPadModel {
    Q_GADGET
    QML_FOREIGN(ScratchPad)
    QML_ANONYMOUS
};

class ScratchPadClient : public ScratchPad {
    Q_OBJECT
    QML_NAMED_ELEMENT(ScratchPad)
    QML_SINGLETON

public:
    explicit ScratchPadClient(QObject *parent = nullptr);
    Q_INVOKABLE void editDocument(QObject *source);
    Q_INVOKABLE bool openEditor(bool saveAs);

signals:
    void launchFinished(bool ok);

private:
    void finish(bool ok);
    QProcess launcher_;
};

} // namespace HyprShelld
