#include "mail_profile.h"

#include <QCoreApplication>
#include <QQmlContext>
#include <QQmlEngine>
#include <QTcpServer>
#include <QtQuickTest/quicktest.h>

class RendererTest final : public QObject {
    Q_OBJECT
public slots:
    void qmlEngineAvailable(QQmlEngine *engine)
    {
        auto *listener = new QTcpServer(engine);
        if (!listener->listen(QHostAddress::LocalHost))
            qFatal("Unable to open the local test listener");
        engine->rootContext()->setContextProperty(QStringLiteral("testListener"), this);
        url_ = QStringLiteral("http://127.0.0.1:%1/image").arg(listener->serverPort());
        connect(listener, &QTcpServer::newConnection, this, [this] { ++connections_; });
    }

    QString target() const { return url_; }
    int connections() const { return connections_; }
    QString output() const { return qEnvironmentVariable("HYPRSHELLD_MAIL_CAPTURES"); }
    qint64 processId() const { return QCoreApplication::applicationPid(); }

private:
    QString url_;
    int connections_ = 0;
};

int main(int argc, char **argv)
{
    if (!HyprShelld::MailProfile::initialize())
        return 77;
    RendererTest setup;
    return quick_test_main_with_setup(argc, argv, "email-renderer", nullptr, &setup);
}

#include "email_renderer_test.moc"
