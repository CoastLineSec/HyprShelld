#include "package_inspector.h"
#include "inspection_streams.h"

#include "component/package_inspection_report.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

namespace {

constexpr qsizetype maximumErrorReportBytes = 64 * 1024;

bool writeBytes(const int descriptor, const QByteArrayView bytes)
{
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        const auto count = write(
            descriptor,
            bytes.data() + offset,
            static_cast<size_t>(bytes.size() - offset)
        );
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            return false;
        }
        offset += count;
    }
    return fsync(descriptor) == 0;
}

QByteArray errorReport(
    const HyprShelld::Components::ValidationErrors &errors
)
{
    QJsonArray values;
    for (const auto &error : errors) {
        values.append(QJsonObject{
            {QStringLiteral("path"), error.path.left(512)},
            {QStringLiteral("code"), error.code.left(128)},
            {QStringLiteral("message"), error.message.left(2048)},
        });
    }
    auto bytes = QJsonDocument(QJsonObject{
        {QStringLiteral("errorVersion"), 1},
        {QStringLiteral("errors"), values},
    }).toJson(QJsonDocument::Compact);
    if (bytes.size() > maximumErrorReportBytes) {
        bytes = QByteArrayLiteral(
            "{\"errorVersion\":1,\"errors\":[{\"path\":\"$\",\"code\":\"package.error-report-limit\",\"message\":\"The package produced too many validation errors.\"}]}"
        );
    }
    bytes.append('\n');
    return bytes;
}

} // namespace

int main(int argc, char *argv[])
{
    if (::getpid() != 1
        || !HyprShelld::Components::validInspectionStreams(STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO)) {
        return EXIT_FAILURE;
    }

    const int materializedFd = ::fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
    const int resultFd = ::fcntl(STDERR_FILENO, F_DUPFD_CLOEXEC, 3);
    const int nullFd = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
    if (materializedFd < 0 || resultFd < 0 || nullFd < 0
        || ::dup2(nullFd, STDOUT_FILENO) < 0 || ::dup2(nullFd, STDERR_FILENO) < 0) {
        return EXIT_FAILURE;
    }
    ::close(nullFd);

    QCoreApplication application(argc, argv);
    QCoreApplication::setApplicationName(
        QStringLiteral("hyprshelld-component-inspector")
    );
    QCoreApplication::setOrganizationName(QStringLiteral("CoastLineSec"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Internal HyprShelld component package inspector")
    );
    const QCommandLineOption inspectOption(QStringLiteral("inspect"));
    const QCommandLineOption tokenOption(
        QStringLiteral("expected-token"),
        QStringLiteral("Expected inspection nonce."),
        QStringLiteral("token")
    );
    const QCommandLineOption digestOption(
        QStringLiteral("expected-archive-digest"),
        QStringLiteral("Expected package archive SHA-256."),
        QStringLiteral("digest")
    );
    parser.addOption(inspectOption);
    parser.addOption(tokenOption);
    parser.addOption(digestOption);
    if (!parser.parse(application.arguments())) {
        return EXIT_FAILURE;
    }

    static const QRegularExpression tokenPattern(
        QStringLiteral("^[0-9a-f]{32}$")
    );
    static const QRegularExpression digestPattern(
        QStringLiteral("^[0-9a-f]{64}$")
    );
    const auto token = parser.value(tokenOption);
    const auto digest = parser.value(digestOption);
    if (!parser.isSet(inspectOption) || !parser.positionalArguments().isEmpty()
        || !tokenPattern.match(token).hasMatch()
        || !digestPattern.match(digest).hasMatch()) {
        return EXIT_FAILURE;
    }

    const auto failSetup = [&](const QString &message) {
        const HyprShelld::Components::ValidationErrors errors{{
            .path = QStringLiteral("$"),
            .code = QStringLiteral("package.inspector-setup"),
            .message = message,
        }};
        writeBytes(resultFd, errorReport(errors));
        return EXIT_FAILURE;
    };
    QFile materialized;
    if (!materialized.open(
            materializedFd,
            QIODevice::WriteOnly,
            QFileDevice::AutoCloseHandle
        )) {
        close(materializedFd);
        return failSetup(
            QStringLiteral("The materialized output descriptor cannot be opened.")
        );
    }

    const auto inspected = HyprShelld::Components::inspectComponentPackage(
        STDIN_FILENO,
        token,
        digest,
        &materialized
    );
    if (!materialized.flush()) {
        return failSetup(
            QStringLiteral("The materialized package output cannot be flushed.")
        );
    }
    if (!inspected) {
        writeBytes(resultFd, errorReport(inspected.errors));
        return 2;
    }
    if (fsync(materialized.handle()) != 0) {
        return failSetup(
            QStringLiteral("The materialized package output cannot be synchronized.")
        );
    }

    const auto report = HyprShelld::Components::serializePackageInspectionReport(
        *inspected.report
    );
    if (report.size() > 1024 * 1024
        || !writeBytes(resultFd, report)) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
