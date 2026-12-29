#pragma once

#include <QProcess>

namespace HyprShelld {
struct DocumentScope {
    QString runner = QStringLiteral("/usr/bin/systemd-run");

    static QStringList arguments(const QString &description, const QString &program,
                                 const QStringList &args)
    {
        return QStringList{"--user", "--scope", "--quiet", "--collect", "--slice=app.slice",
                           "--description=" + description, "--expand-environment=no", "--", program}
            + args;
    }

    // Exec viewers inherit the scope of GIO, including through a short-lived
    // launcher. D-Bus activation and private documents have different lifetimes.
    bool launch(const QString &path, const QString &desktopFile) const
    {
        QProcess process;
        process.setStandardInputFile(QProcess::nullDevice());
        process.setStandardOutputFile(QProcess::nullDevice());
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(runner, arguments("Open document", "/usr/bin/gio", {"launch", desktopFile, path}));
        if (!process.waitForFinished(5000)) {
            process.kill();
            process.waitForFinished();
            return false;
        }
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    }
};
} // namespace HyprShelld
