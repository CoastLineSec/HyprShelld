#pragma once

#include <QQuickWebEngineProfile>
#include <QUrl>

namespace HyprShelld {

class MailDocumentHandler;

// One short-lived profile per open formatted message.
class MailProfile : public QQuickWebEngineProfile {
    Q_OBJECT
public:
    explicit MailProfile(QObject *parent = nullptr);
    static bool initialize();
    Q_INVOKABLE QUrl prepare(const QString &fragment, const QString &stylesheet);

private:
    MailDocumentHandler *handler_;
};

} // namespace HyprShelld
