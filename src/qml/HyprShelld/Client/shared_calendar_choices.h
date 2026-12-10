#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

namespace HyprShelld {

class AccountsClient;

class SharedCalendarChoices : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY changed FINAL)
    Q_PROPERTY(bool available READ available NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList choices READ choices NOTIFY changed FINAL)

public:
    explicit SharedCalendarChoices(QObject *parent = nullptr);
    ~SharedCalendarChoices() override;

    bool active() const { return bool(accounts_); }
    void setActive(bool active);
    bool available() const;
    QVariantList choices() const;

    // Private transport details stay native. QML sees only the picker projection.
    QList<QVariantMap> sources() const;
    bool loading() const { return loading_; }

signals:
    void changed();

private:
    std::unique_ptr<AccountsClient> accounts_;
    bool loading_ = false;
};

} // namespace HyprShelld
