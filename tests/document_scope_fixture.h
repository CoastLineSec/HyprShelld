#pragma once

#include <QFile>

// Stand in for the user manager. Only regular documents reach GIO, which
// sees the opener test's private MIME database. Keep Settings inert.
inline bool writeScopeRunner(const QString &path)
{
    QFile file(path);
    const QByteArray contents = R"(#!/bin/sh
set -eu
test "$1 $2 $3 $4 $5" = '--user --scope --quiet --collect --slice=app.slice'
test "$7" = '--expand-environment=no'
test "$8" = '--'
description=$6
shift 8
test ! -e "$0.deny"
case "$description" in
    '--description=Open document')
        test "$1" = '/usr/bin/gio'
        test "$2" = launch
        test "$#" = 4
        export TEST_DOCUMENT_SCOPE=1
        exec "$@"
        ;;
    '--description=HyprShelld Settings')
        test "${1##*/}" = 'hyprshelld-settings'
        shift
        test "$#" = 4
        printf '%s' "$*" > "$0.settings"
        ;;
    *) exit 1 ;;
esac
)";
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size()
        && file.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
}
