#include "network_sample_source.h"

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QStandardPaths>
#include <cmath>

namespace HyprShelld {
namespace {
constexpr int maxFrame = 8 * 1024 * 1024;
}

NetworkSampleSource::NetworkSampleSource(QObject *parent, QString socketName)
    : QObject(parent)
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
    connect(&retry_, &QTimer::timeout, this, &NetworkSampleSource::open);
    connect(
        &watchdog_, &QTimer::timeout, this, [this] { retry(tr("Waiting for fresh hyprhwmon samples.")); });
    connect(&socket_, &QLocalSocket::readyRead, this, &NetworkSampleSource::read);
    connect(
        &socket_, &QLocalSocket::errorOccurred, this, [this] { retry(tr("hyprhwmon is unavailable.")); });
    connect(
        &socket_, &QLocalSocket::disconnected, this, [this] { retry(tr("hyprhwmon is disconnected.")); });
}

void NetworkSampleSource::setDemand(bool enabled)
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
        greeted_ = false;
        previousSequence_ = -1;
        setStatus(false, { });
        emit interrupted();
    }
}

void NetworkSampleSource::setStatus(bool value, const QString &text)
{
    if (available_ == value && status_ == text)
        return;
    available_ = value;
    status_ = text;
    emit availabilityChanged();
}

void NetworkSampleSource::open()
{
    if (!wanted_ || path_.isEmpty())
        return;
    setStatus(false, tr("Waiting for hyprhwmon."));
    watchdog_.start(10000);
    socket_.connectToServer(path_);
}

void NetworkSampleSource::retry(const QString &reason)
{
    if (!wanted_ || retry_.isActive())
        return;
    retry_.start();
    watchdog_.stop();
    greeted_ = false;
    previousSequence_ = -1;
    socket_.abort();
    setStatus(false, reason);
    emit interrupted();
}

void NetworkSampleSource::read()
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
            if (hello.value("protocol").toInt() != 2 || !caps.contains("network")
                || !caps.contains("subscribe")) {
                retry(tr("hyprhwmon protocol 2 with network support is required."));
                return;
            }
            greeted_ = true;
            socket_.write("{\"id\":1,\"method\":\"setModules\",\"params\":{\"modules\":[\"network\"]}}\n"
                          "{\"id\":2,\"method\":\"acquire\",\"params\":{}}\n"
                          "{\"id\":3,\"method\":\"subscribe\",\"params\":{}}\n");
            watchdog_.start(125000); // Another application may have selected a 60 s interval.
            continue;
        }
        if (frame.contains("error")) {
            retry(tr("hyprhwmon rejected the network subscription."));
            return;
        }
        if (frame.value("id").toInt() != 3)
            continue;
        const auto state = frame.value("result").toObject();
        const qint64 seq = state.value("seq").toInteger(-1);
        const auto timestamp = state.value("tsMs").toInteger();
        const int interval = qBound(500, state.value("intervalMs").toInt(3000), 60000);
        const auto interfaces = state.value("network").toObject().value("interfaces");
        if (!interfaces.isArray() || seq < 0 || timestamp <= 0)
            continue;
        // A fresh subscription can initially receive a cached tick from before demand.
        if (qAbs(timestamp - QDateTime::currentMSecsSinceEpoch()) > 2 * interval + 3000)
            continue;
        if (seq == previousSequence_)
            continue;
        if (seq < previousSequence_)
            emit interrupted();
        previousSequence_ = seq;
        NetworkCountersByName rows;
        for (const auto &item : interfaces.toArray()) {
            const auto object = item.toObject();
            const auto name = object.value("name").toString();
            const qint64 rx = object.value("rx").toInteger(-1), tx = object.value("tx").toInteger(-1);
            const auto down = object.value("rxRate").toDouble(-1), up = object.value("txRate").toDouble(-1);
            if (name.isEmpty() || name.size() > 64 || name.contains(u'/') || rx < 0 || tx < 0
                || !std::isfinite(down) || !std::isfinite(up) || down < 0 || up < 0 || rows.size() >= 256)
                continue;
            rows.insert(name, { rx, tx, down, up, QNetworkInterface::interfaceIndexFromName(name) });
        }
        watchdog_.start(2 * interval + 5000);
        setStatus(true, { });
        emit sample(timestamp, interval, rows);
    }
    if (socket_.bytesAvailable() > maxFrame)
        retry(tr("hyprhwmon sent an oversized sample."));
}
}
