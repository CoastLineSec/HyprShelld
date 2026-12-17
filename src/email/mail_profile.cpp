#include "mail_profile.h"
#include "email_html.h"

#include <QBuffer>
#include <QtQml/qqml.h>
#include <QQuickWebEngineDownloadRequest>
#include <QUuid>
#include <QWebEngineCookieStore>
#include <QWebEngineUrlRequestInterceptor>
#include <QWebEngineUrlRequestJob>
#include <QWebEngineUrlScheme>
#include <QWebEngineUrlSchemeHandler>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>
#include <QtWebEngineQuick/QtWebEngineQuickVersion>

#include <unistd.h>

namespace HyprShelld {
namespace {

constexpr auto scheme = "hyprshelld-mail";
constexpr auto policy =
    "default-src 'none'; script-src 'none'; style-src 'unsafe-inline'; "
    "base-uri 'none'; form-action 'none'; frame-src 'none'; object-src 'none'";

class MailRequests final : public QWebEngineUrlRequestInterceptor {
public:
    using QWebEngineUrlRequestInterceptor::QWebEngineUrlRequestInterceptor;

    void interceptRequest(QWebEngineUrlRequestInfo &info) override
    {
        // The scheme handler checks the document token. Deny every subresource,
        // including local files, and every other top-level request.
        info.block(info.resourceType() != QWebEngineUrlRequestInfo::ResourceTypeMainFrame
            || info.requestMethod() != "GET" || info.requestUrl().scheme() != QLatin1String(scheme));
    }
};

} // namespace

class MailDocumentHandler final : public QWebEngineUrlSchemeHandler {
public:
    using QWebEngineUrlSchemeHandler::QWebEngineUrlSchemeHandler;

    void requestStarted(QWebEngineUrlRequestJob *job) override
    {
        if (bytes.isEmpty() || job->requestMethod() != "GET" || job->requestUrl() != url) {
            job->fail(QWebEngineUrlRequestJob::RequestDenied);
            return;
        }
        auto *buffer = new QBuffer(job);
        buffer->setData(bytes);
        buffer->open(QIODevice::ReadOnly);
        job->setAdditionalResponseHeaders({{"Content-Security-Policy", policy},
                                           {"Cache-Control", "no-store"},
                                           {"Referrer-Policy", "no-referrer"}});
        job->reply("text/html", buffer);
    }

    QByteArray bytes;
    QUrl url;
};

bool MailProfile::initialize()
{
    // Never weaken Chromium's renderer sandbox to get formatted mail working.
    if (geteuid() == 0 || qEnvironmentVariableIsSet("QTWEBENGINE_DISABLE_SANDBOX"))
        return false;
    qunsetenv("QTWEBENGINE_REMOTE_DEBUGGING");
    qunsetenv("QTWEBENGINE_CHROMIUM_FLAGS");
    QWebEngineUrlScheme mail(scheme);
    mail.setSyntax(QWebEngineUrlScheme::Syntax::Path);
    mail.setFlags(QWebEngineUrlScheme::NoAccessAllowed);
    QWebEngineUrlScheme::registerScheme(mail);
    QtWebEngineQuick::initialize();
    qmlRegisterType<MailProfile>("HyprShelld.MailRenderer", 1, 0, "MailProfile");
    return true;
}

MailProfile::MailProfile(QObject *parent)
#if QTWEBENGINEQUICK_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    : QQuickWebEngineProfile(QString{}, parent),
#else
    : QQuickWebEngineProfile(parent),
#endif
      handler_(new MailDocumentHandler(this))
{
    if (!isOffTheRecord())
        setOffTheRecord(true);
    setHttpCacheType(NoCache);
    setPersistentCookiesPolicy(NoPersistentCookies);
    setPersistentPermissionsPolicy(PersistentPermissionsPolicy::AskEveryTime);
    setSpellCheckEnabled(false);
    cookieStore()->setCookieFilter([](const auto &) { return false; });
    setUrlRequestInterceptor(new MailRequests(this));
    installUrlSchemeHandler(scheme, handler_);
    connect(this, &QQuickWebEngineProfile::downloadRequested, this,
            [](QQuickWebEngineDownloadRequest *download) { download->cancel(); });
}

QUrl MailProfile::prepare(const QString &fragment, const QString &stylesheet)
{
    // Validate again at the display boundary, including previously cached data.
    handler_->bytes.clear();
    handler_->url.clear();
    const auto content = Emaild::cleanEmailHtml(fragment);
    if (content.fragment.isEmpty() || stylesheet.size() > 8192 || stylesheet.contains(u'<'))
        return {};
    handler_->bytes = QByteArray("<!doctype html><html><head><meta charset=utf-8>"
        "<meta http-equiv=\"Content-Security-Policy\" content=\"") + policy
        + "\"><style>" + stylesheet.toUtf8() + "</style></head><body dir=auto>"
        + content.fragment.toUtf8() + "</body></html>";
    handler_->url = QUrl(QStringLiteral("hyprshelld-mail:/")
        + QUuid::createUuid().toString(QUuid::WithoutBraces));
    return handler_->url;
}

} // namespace HyprShelld
