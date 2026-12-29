#pragma once

#include <QFile>

// Stand in for the user manager. Only regular documents reach GIO, which
// sees the opener test's private MIME database. Never launch a real viewer
// for the disk controller's synthetic mount.
inline bool writeScopeRunner(const QString &path)
{
    QFile file(path);
    const QByteArray contents = R"(#!/bin/sh
set -eu
test "$1 $2 $3 $4 $5" = '--user --scope --quiet --collect --slice=app.slice'
test "$6" = '--description=Open document'
test "$7" = '--expand-environment=no'
test "$8" = '--'
shift 8
test "$1" = '/usr/bin/gio'
test ! -e "$0.deny"
case "$2" in
    launch)
        test "$#" = 4
        export TEST_DOCUMENT_SCOPE=1
        exec "$@"
        ;;
    open)
        test "$#" = 3
        printf '%s' "$3" > "$0.opened"
        ;;
    *) exit 1 ;;
esac
)";
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size()
        && file.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
}
