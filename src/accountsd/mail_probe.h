#pragma once

#include "mail_types.h"

#include <QByteArray>
#include <QByteArrayView>

#include <memory>

typedef struct _GCancellable GCancellable;

namespace HyprShelld::Accounts {

// Injectable endpoint seam. Production uses Camel; tests can use a synthetic
// backend without opening sockets. Implementations must honor cancellation and
// must never retain the password view after returning.
class MailProbeBackend {
public:
    virtual ~MailProbeBackend() = default;
    virtual MailProbeResult probe(const MailConnection &connection,
                                  QByteArrayView password,
                                  GCancellable *cancel,
                                  int timeoutMs) = 0;
};

[[nodiscard]] std::shared_ptr<MailProbeBackend> makeCamelMailProbeBackend();

// Blocking worker-only adapter. This is intentionally not a QObject and has
// no thread affinity. The password is taken by value and erased before return;
// callers should move their transient vault buffer when it is no longer needed.
class MailProbe final {
public:
    struct Options final {
        constexpr explicit Options(int timeout = 30000) : timeoutMs(timeout) {}
        int timeoutMs;
    };

    MailProbe();
    explicit MailProbe(Options options);
    MailProbe(std::shared_ptr<MailProbeBackend> backend,
              Options options = Options{});

    [[nodiscard]] MailProbeResult probe(const MailConnection &connection,
                                        QByteArray password,
                                        GCancellable *cancel = nullptr) const;

private:
    std::shared_ptr<MailProbeBackend> backend_;
    Options options_;
};

} // namespace HyprShelld::Accounts
