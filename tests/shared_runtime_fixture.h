#pragma once

#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>

namespace {
inline void sharedRuntimePrivacyData()
{
    QTest::addColumn<int>("mask");
    QTest::addColumn<int>("mode");
    QTest::newRow("group") << 0002 << 0;
    QTest::newRow("default") << 0022 << 0;
    QTest::newRow("private") << 0077 << 0;
    QTest::newRow("repair-group") << 0002 << 0775;
    QTest::newRow("repair-default") << 0022 << 0755;
}

template<class Run>
void checkSharedRuntimePrivacy(Run run)
{
    QFETCH(int, mask);
    QFETCH(int, mode);
    QTemporaryDir runtime;
    QVERIFY(runtime.isValid());
    const auto previous = qgetenv("XDG_RUNTIME_DIR");
    const auto oldMask = ::umask(mask);
    const auto restore = qScopeGuard([&] {
        ::umask(oldMask);
        if (previous.isNull()) qunsetenv("XDG_RUNTIME_DIR");
        else qputenv("XDG_RUNTIME_DIR", previous);
    });
    qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtime.path()));
    const auto shared = QFile::encodeName(runtime.filePath("hyprshelld"));
    if (mode) {
        QVERIFY(::mkdir(shared, 0700) == 0);
        QVERIFY(::chmod(shared, mode) == 0);
    }
    run(runtime);
    struct stat st {};
    QCOMPARE(::lstat(shared, &st), 0);
    QCOMPARE(st.st_mode & 07777, 0700);
    QCOMPARE(::lstat(QFile::encodeName(runtime.path()), &st), 0);
    QCOMPARE(st.st_mode & 07777, 0700);
}
} // namespace
