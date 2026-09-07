#include "hyprpaper_client.h"

#include <QDir>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQueue>
#include <QTimer>

#include <csignal>
#include <algorithm>
#include <optional>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>

namespace HyprShelld {
namespace {
// Up to 64 outputs with 4096-character paths, including JSON escaping/UTF-8.
constexpr qsizetype maximumResponseBytes = 1024 * 1024;
constexpr qsizetype maximumPendingRequests = 32;

bool validText(const QString &text, qsizetype limit) {
    return text.size() <= limit && !text.contains(QChar::Null)
        && QString::fromUtf8(text.toUtf8()) == text;
}

bool transportFailure(const QString &error) {
    return error != QStringLiteral("invalid-path") && error != QStringLiteral("invalid-monitor")
        && error != QStringLiteral("apply-failed") && error != QStringLiteral("invalid-request");
}

QString workerExecutable() {
    const QString buildWorker = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(
        QStringLiteral("../wallpaper/hyprshelld-wallpaper-ipc-worker"));
    if (QFileInfo(buildWorker).isExecutable())
        return QFileInfo(buildWorker).absoluteFilePath();
    return QStringLiteral(HYPRSHELLD_WALLPAPER_IPC_WORKER);
}
} // namespace

struct HyprpaperClient::Private {
    struct Operation {
        quint64 epoch = 0;
        std::optional<quint64> token;
        QJsonObject request;
    };

    HyprpaperClient *q;
    QProcess process;
    QTimer deadline;
    QQueue<Operation> pending;
    std::optional<Operation> running;
    QByteArray output;
    QString forcedError;
    QString socketPath;
    qint64 expectedPid = 0;
    qint64 observedPid = 0;
    quint64 epoch = 0;
    bool ready = false;

    Private(HyprpaperClient *owner, const QString &helper) : q(owner) {
        process.setProgram(helper.isEmpty() ? workerExecutable() : helper);
        process.setWorkingDirectory(QStringLiteral("/"));
        process.setProcessEnvironment(QProcessEnvironment{});
        process.setStandardErrorFile(QProcess::nullDevice());
        process.setUnixProcessParameters(QProcess::UnixProcessFlag::CloseFileDescriptors);
        const auto parentPid = ::getpid();
        process.setChildProcessModifier([this, parentPid] {
            const rlimit memory{256ULL * 1024 * 1024, 256ULL * 1024 * 1024};
            const rlimit cpu{3, 3};
            const rlimit files{64, 64};
            const rlimit core{0, 0};
            if (::prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || ::getppid() != parentPid
                || ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0
                || ::setrlimit(RLIMIT_AS, &memory) != 0 || ::setrlimit(RLIMIT_CPU, &cpu) != 0
                || ::setrlimit(RLIMIT_NOFILE, &files) != 0 || ::setrlimit(RLIMIT_CORE, &core) != 0)
                process.failChildProcessModifier("wallpaper IPC isolation");
        });
        deadline.setSingleShot(true);
        deadline.setInterval(4000);
        QObject::connect(&deadline, &QTimer::timeout, q, [this] {
            forcedError = QStringLiteral("timed-out");
            process.kill();
        });
        QObject::connect(&process, &QProcess::started, q, [this] {
            if (!running)
                return;
            process.write(QJsonDocument(running->request).toJson(QJsonDocument::Compact));
            process.closeWriteChannel();
        });
        QObject::connect(&process, &QProcess::readyReadStandardOutput, q, [this] { readOutput(); });
        QObject::connect(&process, &QProcess::errorOccurred, q, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
                finish(QStringLiteral("helper-unavailable"));
        });
        QObject::connect(&process, &QProcess::finished, q, [this](int code, QProcess::ExitStatus exit) {
            readOutput();
            const auto error = !forcedError.isEmpty() ? forcedError
                : code == SIGALRM || code == SIGXCPU ? QStringLiteral("timed-out")
                : exit != QProcess::NormalExit || code != 0 ? QStringLiteral("helper-failed") : QString{};
            finish(error);
        });
    }

    void setReady(bool value) {
        if (!value)
            observedPid = 0;
        if (ready == value)
            return;
        ready = value;
        emit q->readyChanged(value);
    }

    void readOutput() {
        if (output.size() > maximumResponseBytes)
            return;
        output += process.read(maximumResponseBytes - output.size() + 1);
        if (output.size() > maximumResponseBytes) {
            forcedError = QStringLiteral("protocol-failed");
            process.kill();
        }
    }

    QJsonObject baseRequest(const QString &kind) const {
        return {{QStringLiteral("kind"), kind}, {QStringLiteral("socket"), socketPath},
                {QStringLiteral("pid"), QString::number(expectedPid)}};
    }

    void schedule() {
        QTimer::singleShot(0, q, [this] { startNext(); });
    }

    void startNext() {
        if (running || process.state() != QProcess::NotRunning || pending.isEmpty())
            return;
        running = pending.dequeue();
        output.clear();
        forcedError.clear();
        deadline.start();
        process.start();
    }

    void finish(QString error) {
        deadline.stop();
        if (!running)
            return;
        auto operation = std::move(*running);
        running.reset();
        schedule();
        if (operation.epoch != epoch)
            return;

        QJsonArray active;
        qint64 pid = 0;
        bool success = false;
        if (error.isEmpty()) {
            QJsonParseError parse;
            const auto document = QJsonDocument::fromJson(output, &parse);
            const auto response = document.object();
            bool pidOk = false;
            pid = response.value(QStringLiteral("peerPid")).toString().toLongLong(&pidOk);
            success = response.value(QStringLiteral("success")).toBool();
            error = response.value(QStringLiteral("error")).toString();
            active = response.value(QStringLiteral("active")).toArray();
            const QStringList errors{QStringLiteral("invalid-request"), QStringLiteral("connection-failed"),
                QStringLiteral("external-owner"), QStringLiteral("protocol-failed"),
                QStringLiteral("incompatible-protocol"), QStringLiteral("invalid-path"),
                QStringLiteral("invalid-monitor"), QStringLiteral("apply-failed"),
                QStringLiteral("connection-lost")};
            bool valid = parse.error == QJsonParseError::NoError && document.isObject()
                && response.size() == 4 && response.value(QStringLiteral("success")).isBool()
                && response.value(QStringLiteral("error")).isString() && pidOk
                && response.value(QStringLiteral("active")).isArray() && active.size() <= 64
                && (success ? error.isEmpty() && pid == expectedPid : errors.contains(error));
            for (const auto &value : active) {
                const auto record = value.toObject();
                valid = valid && value.isObject() && record.size() == 2
                    && record.value(QStringLiteral("monitor")).isString()
                    && record.value(QStringLiteral("path")).isString()
                    && validText(record.value(QStringLiteral("monitor")).toString(), 128)
                    && validText(record.value(QStringLiteral("path")).toString(), 4096);
            }
            if (!valid) {
                success = false;
                error = QStringLiteral("protocol-failed");
                active = {};
            }
        }

        if (success) {
            observedPid = pid;
            setReady(true);
            if (operation.epoch != epoch)
                return;
            for (const auto &value : active) {
                const auto record = value.toObject();
                emit q->activeWallpaper(record.value(QStringLiteral("monitor")).toString(),
                                        record.value(QStringLiteral("path")).toString());
                if (operation.epoch != epoch)
                    return;
            }
        } else if (transportFailure(error)) {
            setReady(false);
            emit q->connectionFailed(error);
        }
        if (operation.token && operation.epoch == epoch)
            emit q->requestFinished(*operation.token, success, error);
    }

    void reset() {
        ++epoch;
        deadline.stop();
        pending.clear();
        if (process.state() != QProcess::NotRunning)
            process.kill();
        setReady(false);
    }
};

HyprpaperClient::HyprpaperClient(QObject *parent, const QString &helperExecutable)
    : QObject(parent), d(std::make_unique<Private>(this, helperExecutable)) {}

HyprpaperClient::~HyprpaperClient() {
    d->deadline.stop();
    d->process.disconnect(this);
    if (d->process.state() != QProcess::NotRunning) {
        d->process.kill();
        d->process.waitForFinished(1000);
    }
}

void HyprpaperClient::connectToServer(const QString &socketPath, qint64 expectedPid) {
    d->reset();
    d->socketPath = socketPath;
    d->expectedPid = expectedPid;
    refreshStatus();
}

void HyprpaperClient::disconnectFromServer() {
    d->reset();
    d->socketPath.clear();
    d->expectedPid = 0;
}

void HyprpaperClient::refreshStatus() {
    if (d->socketPath.isEmpty() || d->expectedPid <= 0) {
        emit connectionFailed(QStringLiteral("invalid-request"));
        return;
    }
    if ((d->running && !d->running->token && d->running->epoch == d->epoch)
        || std::any_of(d->pending.cbegin(), d->pending.cend(), [](const auto &item) { return !item.token; }))
        return;
    if (d->pending.size() >= maximumPendingRequests)
        return;
    d->pending.enqueue({d->epoch, std::nullopt, d->baseRequest(QStringLiteral("status"))});
    d->schedule();
}

bool HyprpaperClient::isReady() const { return d->ready; }
qint64 HyprpaperClient::peerPid() const { return d->observedPid; }

void HyprpaperClient::apply(quint64 requestToken, const QString &monitor,
                           const QString &absolutePath, FitMode fit) {
    QString error;
    if (!d->ready)
        error = QStringLiteral("not-ready");
    else if (!QDir::isAbsolutePath(absolutePath) || !validText(absolutePath, 4096)
        || !validText(monitor, 128)
        || (fit != FitMode::Cover && fit != FitMode::Contain && fit != FitMode::Tile))
        error = QStringLiteral("invalid-request");
    else if (d->pending.size() >= maximumPendingRequests)
        error = QStringLiteral("busy");
    if (!error.isEmpty()) {
        const auto epoch = d->epoch;
        QTimer::singleShot(0, this, [this, requestToken, error, epoch] {
            if (epoch == d->epoch)
                emit requestFinished(requestToken, false, error);
        });
        return;
    }
    auto request = d->baseRequest(QStringLiteral("apply"));
    request.insert(QStringLiteral("monitor"), monitor);
    request.insert(QStringLiteral("path"), absolutePath);
    request.insert(QStringLiteral("fit"), fit == FitMode::Contain ? QStringLiteral("contain")
        : fit == FitMode::Tile ? QStringLiteral("tile") : QStringLiteral("cover"));
    d->pending.enqueue({d->epoch, requestToken, request});
    d->schedule();
}

} // namespace HyprShelld
