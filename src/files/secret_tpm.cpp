#include "secret_tpm.h"

#ifdef HYPRSHELLD_HAVE_TPM2
#include <QDeadlineTimer>
#include <QScopeGuard>

#include <tss2/tss2_esys.h>
#include <tss2/tss2_mu.h>
#ifdef HYPRSHELLD_TEST_SWTPM
#include <tss2/tss2_tcti_swtpm.h>
#else
#include <tss2/tss2_tcti_device.h>
#endif

#include <cstdlib>
#include <cstring>
#include <unistd.h>
#endif

namespace HyprShelld::SecretTpm {
#ifdef HYPRSHELLD_HAVE_TPM2
namespace {
constexpr int factorSize = 32;
constexpr int blobLimit = 2048;
constexpr auto none = ESYS_TR_NONE;
constexpr auto password = ESYS_TR_PASSWORD;
constexpr TPMA_OBJECT sealedAttributes = TPMA_OBJECT_FIXEDTPM | TPMA_OBJECT_FIXEDPARENT
    | TPMA_OBJECT_USERWITHAUTH | TPMA_OBJECT_NODA;

struct Connection {
    Connection() = default;
    Q_DISABLE_COPY_MOVE(Connection)

    ESYS_CONTEXT *context = nullptr;
    TSS2_TCTI_CONTEXT *transport = nullptr;
    ESYS_TR primary = none;
    ESYS_TR session = none;
    ESYS_TR child = none;
    QDeadlineTimer deadline{8000};

    ~Connection()
    {
        if (context) {
            for (const auto handle : {child, session, primary}) {
                if (handle != none)
                    finish(Esys_FlushContext_Async(context, handle), [&] { return Esys_FlushContext_Finish(context); });
            }
            Esys_Finalize(&context);
        }
        if (transport) {
            Tss2_Tcti_Finalize(transport);
            std::free(transport);
        }
    }

    // The ESAPI one-call variants wait indefinitely. Bound retries across
    // the entire operation, including any TPM-requested resubmissions.
    bool finish(TSS2_RC started, auto receive)
    {
        if (started != TSS2_RC_SUCCESS)
            return false;
        do {
            const auto result = receive();
            if ((result & ~TSS2_RC_LAYER_MASK) != TSS2_BASE_RC_TRY_AGAIN)
                return result == TSS2_RC_SUCCESS;
        } while (!deadline.hasExpired());
        return false;
    }

    bool open()
    {
#ifdef HYPRSHELLD_TEST_SWTPM
        constexpr auto init = Tss2_Tcti_Swtpm_Init;
        constexpr auto device = "path=tpm.sock";
#else
        // Never select a transport from user configuration or the environment.
        constexpr auto init = Tss2_Tcti_Device_Init;
        constexpr auto device = "/dev/tpmrm0";
        if (::access(device, R_OK | W_OK) != 0)
            return false;
#endif
        size_t size = 0;
        if (init(nullptr, &size, device) != TSS2_RC_SUCCESS || !size)
            return false;
        auto *allocated = static_cast<TSS2_TCTI_CONTEXT *>(std::calloc(1, size));
        if (!allocated || init(allocated, &size, device) != TSS2_RC_SUCCESS) {
            std::free(allocated);
            return false;
        }
        transport = allocated;
        if (Esys_Initialize(&context, transport, nullptr) != TSS2_RC_SUCCESS
            || Esys_SetTimeout(context, 400) != TSS2_RC_SUCCESS)
            return false;

        // Avoid even attempting an empty password on a protected hierarchy.
        TPMS_CAPABILITY_DATA *properties = nullptr;
        const auto release = qScopeGuard([&] { Esys_Free(properties); });
        if (!finish(Esys_GetCapability_Async(context, none, none, none, TPM2_CAP_TPM_PROPERTIES, TPM2_PT_PERMANENT, 1),
                    [&] { return Esys_GetCapability_Finish(context, nullptr, &properties); })
            || !properties || properties->capability != TPM2_CAP_TPM_PROPERTIES)
            return false;
        const auto &list = properties->data.tpmProperties;
        if (list.count != 1 || list.tpmProperty[0].property != TPM2_PT_PERMANENT
            || (list.tpmProperty[0].value & TPMA_PERMANENT_OWNERAUTHSET))
            return false;

        // Recreate the same transient parent from the TPM owner seed each
        // time. No persistent handles, boot policies or NV slots are changed.
        TPM2B_PUBLIC root{};
        auto &pub = root.publicArea;
        pub.type = TPM2_ALG_ECC;
        pub.nameAlg = TPM2_ALG_SHA256;
        pub.objectAttributes = sealedAttributes | TPMA_OBJECT_SENSITIVEDATAORIGIN
            | TPMA_OBJECT_RESTRICTED | TPMA_OBJECT_DECRYPT;
        auto &ecc = pub.parameters.eccDetail;
        ecc.symmetric.algorithm = TPM2_ALG_AES;
        ecc.symmetric.keyBits.aes = 128;
        ecc.symmetric.mode.aes = TPM2_ALG_CFB;
        ecc.scheme.scheme = TPM2_ALG_NULL;
        ecc.curveID = TPM2_ECC_NIST_P256;
        ecc.kdf.scheme = TPM2_ALG_NULL;
        const TPM2B_SENSITIVE_CREATE sensitive{};
        const TPM2B_DATA outside{};
        const TPML_PCR_SELECTION pcr{};
        if (!finish(Esys_CreatePrimary_Async(context, ESYS_TR_RH_OWNER, password, none, none,
                                             &sensitive, &root, &outside, &pcr),
                    [&] { return Esys_CreatePrimary_Finish(context, &primary, nullptr, nullptr, nullptr, nullptr); }))
            return false;

        // A salted session protects the factor in transit to and from the TPM.
        TPMT_SYM_DEF symmetric{};
        symmetric.algorithm = TPM2_ALG_AES;
        symmetric.keyBits.aes = 128;
        symmetric.mode.aes = TPM2_ALG_CFB;
        return finish(Esys_StartAuthSession_Async(context, primary, none, none, none, none,
                                                   nullptr, TPM2_SE_HMAC, &symmetric, TPM2_ALG_SHA256),
                      [&] { return Esys_StartAuthSession_Finish(context, &session); });
    }

    bool protect(TPMA_SESSION direction)
    {
        return Esys_TRSess_SetAttributes(context, session, direction | TPMA_SESSION_CONTINUESESSION,
                                          TPMA_SESSION_DECRYPT | TPMA_SESSION_ENCRYPT | TPMA_SESSION_CONTINUESESSION)
            == TSS2_RC_SUCCESS;
    }
};
} // namespace

bool available()
{
    Connection tpm;
    return tpm.open();
}

QByteArray seal(const QByteArray &factor)
{
    Connection tpm;
    if (factor.size() != factorSize || !tpm.open() || !tpm.protect(TPMA_SESSION_DECRYPT))
        return {};
    TPM2B_SENSITIVE_CREATE sensitive{};
    TPM2B_PRIVATE *wrapped = nullptr;
    TPM2B_PUBLIC *pub = nullptr;
    const auto cleanup = qScopeGuard([&] {
        ::explicit_bzero(&sensitive, sizeof sensitive);
        Esys_Free(wrapped);
        Esys_Free(pub);
    });
    sensitive.sensitive.data.size = factorSize;
    std::memcpy(sensitive.sensitive.data.buffer, factor.constData(), factorSize);
    TPM2B_PUBLIC object{};
    object.publicArea.type = TPM2_ALG_KEYEDHASH;
    object.publicArea.nameAlg = TPM2_ALG_SHA256;
    object.publicArea.objectAttributes = sealedAttributes;
    object.publicArea.parameters.keyedHashDetail.scheme.scheme = TPM2_ALG_NULL;
    const TPM2B_DATA outside{};
    const TPML_PCR_SELECTION pcr{};
    if (!tpm.finish(Esys_Create_Async(tpm.context, tpm.primary, tpm.session, none, none,
                                      &sensitive, &object, &outside, &pcr),
                    [&] { return Esys_Create_Finish(tpm.context, &wrapped, &pub, nullptr, nullptr, nullptr); })
        || !wrapped || !pub)
        return {};

    QByteArray blob(blobLimit, Qt::Uninitialized);
    auto *buffer = reinterpret_cast<uint8_t *>(blob.data());
    size_t offset = 0;
    if (Tss2_MU_TPM2B_PUBLIC_Marshal(pub, buffer, blobLimit, &offset) != TSS2_RC_SUCCESS
        || Tss2_MU_TPM2B_PRIVATE_Marshal(wrapped, buffer, blobLimit, &offset) != TSS2_RC_SUCCESS)
        return {};
    blob.truncate(offset);
    return blob;
}

QByteArray unseal(const QByteArray &blob)
{
    if (blob.isEmpty() || blob.size() > blobLimit)
        return {};
    const auto *buffer = reinterpret_cast<const uint8_t *>(blob.constData());
    TPM2B_PUBLIC pub{};
    TPM2B_PRIVATE wrapped{};
    size_t offset = 0;
    if (Tss2_MU_TPM2B_PUBLIC_Unmarshal(buffer, blob.size(), &offset, &pub) != TSS2_RC_SUCCESS
        || pub.publicArea.type != TPM2_ALG_KEYEDHASH || pub.publicArea.nameAlg != TPM2_ALG_SHA256
        || pub.publicArea.objectAttributes != sealedAttributes || pub.publicArea.authPolicy.size
        || pub.publicArea.parameters.keyedHashDetail.scheme.scheme != TPM2_ALG_NULL
        || pub.publicArea.unique.keyedHash.size != 32
        || Tss2_MU_TPM2B_PRIVATE_Unmarshal(buffer, blob.size(), &offset, &wrapped) != TSS2_RC_SUCCESS
        || !wrapped.size || offset != size_t(blob.size()))
        return {};

    Connection tpm;
    if (!tpm.open()
        || !tpm.finish(Esys_Load_Async(tpm.context, tpm.primary, password, none, none, &wrapped, &pub),
                       [&] { return Esys_Load_Finish(tpm.context, &tpm.child); })
        || !tpm.protect(TPMA_SESSION_ENCRYPT))
        return {};
    TPM2B_SENSITIVE_DATA *data = nullptr;
    const auto cleanup = qScopeGuard([&] {
        if (data) {
            ::explicit_bzero(data, sizeof *data);
            Esys_Free(data);
        }
    });
    if (!tpm.finish(Esys_Unseal_Async(tpm.context, tpm.child, tpm.session, none, none),
                    [&] { return Esys_Unseal_Finish(tpm.context, &data); })
        || !data || data->size != factorSize)
        return {};
    return QByteArray(reinterpret_cast<const char *>(data->buffer), data->size);
}

#else
bool available() { return false; }
QByteArray seal(const QByteArray &) { return {}; }
QByteArray unseal(const QByteArray &) { return {}; }
#endif
} // namespace HyprShelld::SecretTpm
