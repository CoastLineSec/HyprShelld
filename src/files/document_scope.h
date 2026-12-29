#pragma once

#include <QProcess>

namespace HyprShelld {
struct DocumentScope {
    QString runner = QStringLiteral("/usr/bin/systemd-run");

    // Start GIO inside the scope so even a viewer forked by a short-lived
    // launcher inherits the new cgroup. Only wait for the handoff, never for
    // the viewer. Call from a worker and never retry an uncertain launch.
    bool launch(const QString &path, const QString &desktopFile = {}) const
    {
        QStringList arguments{"--user", "--scope", "--quiet", "--collect", "--slice=app.slice",
                              "--description=Open document", "--expand-environment=no", "--", "/usr/bin/gio"};
        if (desktopFile.isEmpty())
            arguments << "open";
        else
            arguments << "launch" << desktopFile;
        arguments << path;
        QProcess process;
        process.setStandardInputFile(QProcess::nullDevice());
        process.setStandardOutputFile(QProcess::nullDevice());
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(runner, arguments);
        if (!process.waitForFinished(5000)) {
            process.kill();
            process.waitForFinished();
            return false;
        }
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    }
};
} // namespace HyprShelld
