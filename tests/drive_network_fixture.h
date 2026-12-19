#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQueue>
#include <QTimer>
#include <cstring>

namespace DriveFixture {

struct Packet {
    int status;
    QByteArray body;
    QMap<QByteArray, QByteArray> headers;
};

class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest &request, const Packet &packet, QObject *parent)
        : QNetworkReply(parent), bytes(packet.body)
    {
        setRequest(request);
        setUrl(request.url());
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, packet.status);
        setHeader(QNetworkRequest::ContentLengthHeader, bytes.size());
        for (auto it = packet.headers.cbegin(); it != packet.headers.cend(); ++it)
            setRawHeader(it.key(), it.value());
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
        QTimer::singleShot(0, this, [this] {
            if (!isFinished()) {
                emit readyRead();
                finish();
            }
        });
    }
    void abort() override
    {
        setError(OperationCanceledError, "cancelled");
        finish();
    }
    qint64 bytesAvailable() const override { return bytes.size() - offset + QIODevice::bytesAvailable(); }

protected:
    qint64 readData(char *destination, qint64 limit) override
    {
        const auto count = qMin(limit, bytes.size() - offset);
        if (count <= 0)
            return -1;
        std::memcpy(destination, bytes.constData() + offset, count);
        offset += count;
        return count;
    }

private:
    void finish()
    {
        if (!isFinished()) {
            setFinished(true);
            emit finished();
        }
    }
    QByteArray bytes;
    qint64 offset = 0;
};

struct Request {
    QNetworkRequest headers;
    QByteArray verb;
    QByteArray body;
};

class Network final : public QNetworkAccessManager {
public:
    QList<Request> calls;
    QQueue<Packet> replies;
    std::function<void()> during;

    void queue(int status, const QByteArray &body = {}, const QMap<QByteArray, QByteArray> &headers = {})
    {
        replies.enqueue({status, body, headers});
    }

protected:
    QNetworkReply *createRequest(Operation op, const QNetworkRequest &request, QIODevice *outgoing) override
    {
        const QByteArray verb = op == GetOperation ? "GET" : op == PutOperation ? "PUT" : op == PostOperation
            ? "POST" : request.attribute(QNetworkRequest::CustomVerbAttribute).toByteArray();
        calls.append({request, verb, outgoing ? outgoing->readAll() : QByteArray{}});
        if (during)
            during();
        return new Reply(request, replies.isEmpty() ? Packet{500, {}, {}} : replies.dequeue(), this);
    }
};

} // namespace DriveFixture
