#pragma once

#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <cstring>

namespace WeatherTest {

class Reply final : public QNetworkReply {
public:
    Reply(const QNetworkRequest &request, QObject *parent) : QNetworkReply(parent)
    {
        setRequest(request);
        setUrl(request.url());
        open(ReadOnly | Unbuffered);
    }

    void complete(const QByteArray &body, int status = 200, QByteArray retry = {})
    {
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        if (!retry.isEmpty()) setRawHeader("Retry-After", retry);
        bytes = body;
        emit readyRead();
        setFinished(true);
        emit finished();
    }
    void abort() override { cancelled = true; }
    bool cancelled = false;
    qint64 bytesAvailable() const override { return bytes.size() + QIODevice::bytesAvailable(); }

private:
    qint64 readData(char *target, qint64 limit) override
    {
        const auto count = qMin(limit, bytes.size());
        if (count <= 0) return -1;
        std::memcpy(target, bytes.constData(), size_t(count));
        bytes.remove(0, count);
        return count;
    }
    QByteArray bytes;
};

class Network final : public QNetworkAccessManager {
public:
    QList<Reply *> requests;
private:
    QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override
    {
        auto *reply = new Reply(request, this);
        requests.append(reply);
        return reply;
    }
};

} // namespace WeatherTest
