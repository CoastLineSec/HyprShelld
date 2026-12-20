#include "scratch_pad_client.h"

#include <QQuickTextDocument>
#include <QTextDocument>

namespace HyprShelld {

ScratchPadClient::ScratchPadClient(QObject *parent) : ScratchPad(parent)
{
    connect(&launcher_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false);
    });
    connect(&launcher_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
}

void ScratchPadClient::editDocument(QObject *source)
{
    auto *quick = qobject_cast<QQuickTextDocument *>(source);
    if (quick && quick->textDocument()) {
        auto value = quick->textDocument()->toRawText();
        edit(value.replace(QChar::ParagraphSeparator, u'\n'));
    }
}

bool ScratchPadClient::openEditor(bool saveAs)
{
    if (launcher_.state() != QProcess::NotRunning || !flush())
        return false;
    // No pad contents or filenames cross the session bus or command line.
    launcher_.start(QStringLiteral(HYPRSHELLD_NOTEPADD_INSTALL_PATH),
        {saveAs ? QStringLiteral("--save-scratch-pad") : QStringLiteral("--scratch-pad")});
    return true;
}

void ScratchPadClient::finish(bool ok)
{
    if (!ok)
        setError(tr("Cannot open Notepadd. Check that it is enabled and close any open dialogs."));
    emit launchFinished(ok);
}

} // namespace HyprShelld
