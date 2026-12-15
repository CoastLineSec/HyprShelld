#include "hyprhwmon_source.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <utility>

namespace HyprShelld {
namespace {
constexpr int maxFrame = 8 * 1024 * 1024;
}

HyprhwmonSource::HyprhwmonSource(const QStringList &modules, QObject *parent, QString socketName)
    : QObject(parent)
    , modules_(modules)
    , path_(std::move(socketName))
{
    if (path_.isEmpty()) {
        const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (!runtime.isEmpty())
            path_ = QDir(runtime).filePath(QStringLiteral("hyprhwmon.sock"));
    }
    socket_.setReadBufferSize(maxFrame + 2);
    retry_.setSingleShot(true);
    retry_.setInterval(5000);
    watchdog_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &HyprhwmonSource::open);
    connect(
        &watchdog_, &QTimer::timeout, this, [this] { retry(tr("Waiting for fresh hyprhwmon samples.")); });
    connect(&socket_, &QLocalSocket::readyRead, this, &HyprhwmonSource::read);
    connect(
        &socket_, &QLocalSocket::errorOccurred, this, [this] { retry(tr("hyprhwmon is unavailable.")); });
    connect(
        &socket_, &QLocalSocket::disconnected, this, [this] { retry(tr("hyprhwmon is disconnected.")); });
}

HyprhwmonSource::~HyprhwmonSource()
{
    // Closing a live socket emits disconnected. Never retry or notify a
    // consumer while its timers and derived state are being destroyed.
    socket_.disconnect(this);
    socket_.abort();
}

void HyprhwmonSource::setDemand(bool enabled)
{
    if (wanted_ == enabled)
        return;
    wanted_ = enabled;
    if (enabled)
        open();
    else {
        watchdog_.stop();
        retry_.stop();
        socket_.abort(); // Closing the connection releases this consumer's module demand.
        capabilities_ = {};
        greeted_ = false;
        previousSequence_ = -1;
        setStatus(false, { });
        emit interrupted();
    }
}

void HyprhwmonSource::setStatus(bool value, const QString &text)
{
    if (available_ == value && status_ == text)
        return;
    available_ = value;
    status_ = text;
    emit availabilityChanged();
}

void HyprhwmonSource::open()
{
    if (!wanted_ || path_.isEmpty())
        return;
    setStatus(false, tr("Waiting for hyprhwmon."));
    watchdog_.start(10000);
    socket_.connectToServer(path_);
}

void HyprhwmonSource::retry(const QString &reason)
{
    if (!wanted_ || retry_.isActive())
        return;
    retry_.start();
    watchdog_.stop();
    capabilities_ = {};
    greeted_ = false;
    previousSequence_ = -1;
    socket_.abort();
    setStatus(false, reason);
    emit interrupted();
}

void HyprhwmonSource::setOptionalModules(const QStringList &modules)
{
    if (optionalModules_ == modules)
        return;
    optionalModules_ = modules;
    if (greeted_)
        sendModules();
}

void HyprhwmonSource::setGpuIds(const QStringList &ids)
{
    if (!greeted_ || !supports(QStringLiteral("gpu")))
        return;
    const auto devices = QJsonArray::fromStringList(ids);
    const QJsonObject request { { "id", 4 }, { "method", QStringLiteral("setGpuIds") },
        { "params", QJsonObject { { "pciIds", devices } } } };
    socket_.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
}

qint64 HyprhwmonSource::requestReport(Report report, const QJsonObject &params)
{
    QString method;
    switch (report) {
    case Report::BoardSensors: method = QStringLiteral("boardSensors"); break;
    case Report::CachedDriveHealth: method = QStringLiteral("smartCached"); break;
    case Report::ApplicationUsage: method = QStringLiteral("applicationUsage"); break;
    }
    if (!greeted_ || !supports(method))
        return 0;
    const auto id = nextReportId_++;
    const QJsonObject request { { "id", id }, { "method", method }, { "params", params } };
    socket_.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    return id;
}

void HyprhwmonSource::sendModules()
{
    QJsonArray requested = QJsonArray::fromStringList(modules_);
    for (const auto &name : optionalModules_) {
        if (supports(name))
            requested.append(name);
    }
    const auto modules = QJsonDocument(requested).toJson(QJsonDocument::Compact);
    socket_.write("{\"id\":1,\"method\":\"setModules\",\"params\":{\"modules\":" + modules + "}}\n");
}

void HyprhwmonSource::read()
{
    while (wanted_ && socket_.canReadLine()) {
        const QByteArray line = socket_.readLine(maxFrame + 1);
        if (!line.endsWith('\n')) {
            retry(tr("hyprhwmon sent an oversized sample."));
            return;
        }
        const auto doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) {
            retry(tr("Invalid hyprhwmon response."));
            return;
        }
        const auto frame = doc.object();
        if (!greeted_) {
            const auto hello = frame.value("hyprhwmon").toObject();
            const auto caps = hello.value("capabilities").toArray();
            if (hello.value("protocol").toInt() != 2 || !caps.contains("subscribe")) {
                retry(tr("hyprhwmon protocol 2 with subscription support is required."));
                return;
            }
            for (const auto &module : modules_) {
                if (!caps.contains(module)) {
                    retry(tr("hyprhwmon lacks the %1 module.").arg(module));
                    return;
                }
            }
            capabilities_ = caps;
            greeted_ = true;
            sendModules();
            socket_.write("{\"id\":2,\"method\":\"acquire\",\"params\":{}}\n"
                          "{\"id\":3,\"method\":\"subscribe\",\"params\":{}}\n");
            watchdog_.start(125000); // Another application may have selected a 60 s interval.
            continue;
        }
        // IDs 1–4 are reserved for subscription and GPU control. Optional
        // report failures must leave the subscription and its watchdog alone.
        const auto id = frame.value("id").toInteger();
        if (id >= 5) {
            receiveReport(id, frame.contains("error") ? QJsonObject {} : frame.value("result").toObject());
            continue;
        }
        if (frame.contains("error")) {
            retry(tr("hyprhwmon rejected the subscription."));
            return;
        }
        if (id != 3)
            continue;
        const auto state = frame.value("result").toObject();
        const qint64 seq = state.value("seq").toInteger(-1);
        const auto timestamp = state.value("tsMs").toInteger();
        const int interval = qBound(500, state.value("intervalMs").toInt(3000), 60000);
        if (seq < 0 || timestamp <= 0)
            continue;
        // A fresh subscription can initially receive a cached tick from before demand.
        if (qAbs(timestamp - QDateTime::currentMSecsSinceEpoch()) > 2 * interval + 3000)
            continue;
        if (seq == previousSequence_)
            continue;
        if (seq < previousSequence_)
            emit interrupted();
        if (!consume(timestamp, interval, state))
            continue;
        previousSequence_ = seq;
        watchdog_.start(2 * interval + 5000);
        setStatus(true, { });
    }
    if (socket_.bytesAvailable() > maxFrame)
        retry(tr("hyprhwmon sent an oversized sample."));
}
}
