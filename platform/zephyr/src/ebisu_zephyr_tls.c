/* The TLS configuration of Zephyr's TLS sockets, and its verify callback. */

#include "ebisu_zephyr.h"
#include "ebisu_zephyr_impl.h"

#include <ebisu_clock.h>
#include <ebisu_time.h>

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/tls_credentials.h>

#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK
#include <mbedtls/x509.h>
#include <mbedtls/x509_crt.h>
/* A pin's SHA-256: Zephyr 4.2 and 4.3's mbedTLS 3.6 has it without PSA's
   API, which Zephyr turns on only with CONFIG_MBEDTLS_PSA_CRYPTO_C; from 4.4
   on, mbedTLS 4 has only PSA's. */
#if MBEDTLS_VERSION_MAJOR < 4 && defined(MBEDTLS_SHA256_C)
#define HASH_LEGACY 1
#include <mbedtls/sha256.h>
#else
#define HASH_LEGACY 0
#include <psa/crypto.h>
#endif
#endif

bool ebisu_zephyr_tls_init(ebisu_zephyr_tls_t* tls, const sec_tag_t* sec_tags, size_t count)
{
    memset(tls, 0, sizeof(*tls));
    tls->_verify = EBISU_TLS_VERIFY_FULL;
    if (count > EBISU_ZEPHYR_TLS_MAX_SEC_TAGS || (count > 0 && sec_tags == NULL)) {
        return false;
    }
    if (count > 0) {
        memcpy(tls->_sec_tags, sec_tags, count * sizeof(sec_tag_t));
    }
    tls->_sec_tag_count = count;
    return true;
}

bool ebisu_zephyr_tls_set_verify(ebisu_zephyr_tls_t* tls, ebisu_tls_verify_t verify,
        const unsigned char* pin)
{
    switch (verify) {
        case EBISU_TLS_VERIFY_FULL:
        case EBISU_TLS_VERIFY_NONE:
            break;
#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK
        case EBISU_TLS_VERIFY_CHAIN:
            break;
        case EBISU_TLS_VERIFY_PIN:
            if (pin == NULL) {
                return false;
            }
            break;
#endif
        default:
            return false;
    }
    tls->_verify = verify;
    memset(tls->_pin, 0, sizeof(tls->_pin));
    if (verify == EBISU_TLS_VERIFY_PIN) {
        memcpy(tls->_pin, pin, EBISU_TLS_PIN_SIZE);
    }
    return true;
}

bool ebisu_zephyr_tls_set_clock(ebisu_zephyr_tls_t* tls, ebisu_clock_t* clock)
{
#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK
    tls->_clock = clock;
    return true;
#else
    if (clock != NULL) {
        return false;
    }
    tls->_clock = NULL;
    return true;
#endif
}

void ebisu_zephyr_tls_set_session_resume(ebisu_zephyr_tls_t* tls, bool resume)
{
    tls->_session_cache = resume;
}

/* Adds a copy of the CA certificates under the first free security tag from
   CONFIG_EBISU_ZEPHYR_TLS_SEC_TAG on. 0, or tls_credential_add()'s error. */
static int add_ca(ebisu_zephyr_tls_t* tls, const unsigned char* ca, size_t size)
{
    unsigned char* copy = (unsigned char*)k_malloc(size);
    int ret = -ENOMEM;
    if (copy == NULL) {
        return ret;
    }
    memcpy(copy, ca, size);
    for (int i = 0; i < 256; ++i) {
        sec_tag_t tag = (sec_tag_t)(CONFIG_EBISU_ZEPHYR_TLS_SEC_TAG + i);
        ret = tls_credential_add(tag, TLS_CREDENTIAL_CA_CERTIFICATE, copy, size);
        if (ret == 0) {
            tls->_ca = copy;
            tls->_ca_tag = tag;
            tls->_sec_tags[0] = tag;
            tls->_sec_tag_count = 1;
            return 0;
        }
        if (ret != -EEXIST) {
            break;
        }
    }
    k_free(copy);
    return ret;
}

bool ebisu_zephyr_tls_init_options(ebisu_zephyr_tls_t* tls, const ebisu_tls_options_t* options,
        int* out_error)
{
    const char* refused = NULL;
    int ret = 0;
    (void)ebisu_zephyr_tls_init(tls, NULL, 0);
    if (options->ca_file != NULL) {
        refused = "ca_file";
    } else if (options->verify == EBISU_TLS_VERIFY_PIN && options->pin == NULL) {
        refused = "pin";
    } else if (!ebisu_zephyr_tls_set_verify(tls, options->verify, options->pin)) {
        refused = "verify";
    } else if ((unsigned int)options->resumption > EBISU_TLS_RESUMPTION_ON) {
        refused = "resumption";
    } else if (options->session_lifetime != 0) {
        refused = "session_lifetime";
    } else if (!ebisu_zephyr_tls_set_clock(tls, options->clock)) {
        refused = "clock";
    }
    if (refused != NULL) {
        ebisu_z_log(options->logger, EBISU_LOG_ERROR, "the port can't take the option %s.",
                refused);
        memset(tls, 0, sizeof(*tls));
    } else {
        ebisu_zephyr_tls_set_session_resume(tls,
                options->resumption == EBISU_TLS_RESUMPTION_ON);
        if (options->ca != NULL && options->ca_size > 0) {
            ret = add_ca(tls, options->ca, options->ca_size);
            if (ret != 0) {
                ebisu_z_log(options->logger, EBISU_LOG_ERROR,
                        "failed to add the CA certificates to the credentials: %d", ret);
                memset(tls, 0, sizeof(*tls));
            }
        }
    }
    if (out_error != NULL) {
        *out_error = ret;
    }
    return refused == NULL && ret == 0;
}

void ebisu_zephyr_tls_free(ebisu_zephyr_tls_t* tls)
{
    if (tls->_ca != NULL) {
        (void)tls_credential_delete(tls->_ca_tag, TLS_CREDENTIAL_CA_CERTIFICATE);
        k_free(tls->_ca);
        tls->_ca = NULL;
    }
    tls->_sec_tag_count = 0;
}

void ebisu_z_verify_begin(ebisu_z_verify_t* verified, const ebisu_zephyr_tls_t* tls)
{
    int64_t now = 0;
    verified->tls = tls;
    verified->flags = 0;
    verified->time_exact = tls->_clock != NULL && ebisu_clock_get_time(tls->_clock, &now);
}

#if EBISU_ZEPHYR_TLS_VERIFY_CALLBACK

/* The validity period of a certificate, at the clock's time. */
static ebisu_validity_t check_dates(ebisu_clock_t* clock, const mbedtls_x509_crt* crt)
{
    const mbedtls_x509_time* from = &crt->valid_from;
    const mbedtls_x509_time* to = &crt->valid_to;
    int64_t not_before = 0;
    int64_t not_after = 0;
    if (!ebisu_time_from_civil(from->year, from->mon, from->day, from->hour, from->min,
                from->sec, &not_before) ||
            !ebisu_time_from_civil(to->year, to->mon, to->day, to->hour, to->min, to->sec,
                &not_after)) {
        /* A date that isn't one. */
        return EBISU_VALIDITY_EXPIRED;
    }
    return ebisu_clock_check_validity(clock, not_before, not_after);
}

/* Whether the SHA-256 of length bytes at p is pin. */
static bool hashes_to(const unsigned char* p, size_t length, const unsigned char* pin)
{
    unsigned char hash[32];
    unsigned char differ = 0;
#if HASH_LEGACY
    if (p == NULL || mbedtls_sha256(p, length, hash, 0) != 0) {
        return false;
    }
#else
    size_t hash_length = 0;
    if (p == NULL || psa_hash_compute(PSA_ALG_SHA_256, p, length, hash, sizeof(hash),
                &hash_length) != PSA_SUCCESS || hash_length != EBISU_TLS_PIN_SIZE) {
        return false;
    }
#endif
    for (size_t i = 0; i < EBISU_TLS_PIN_SIZE; ++i) {
        differ |= (unsigned char)(hash[i] ^ pin[i]);
    }
    return differ == 0;
}

/* mbedTLS calls this for each certificate of the chain it built, from the
   CA's to the server's, with what it found wrong with it in flags, as the
   mbedTLS port's does: a pin is checked against the server's, the others
   taken; no check takes them all; a chain's takes the server's for any name;
   and with a clock, the validity periods are the clock's to check, in place
   of mbedTLS's check at the system's time, if it made one. What it finds
   wrong is kept for the connection's last_error. */
static int verify(void* arg, mbedtls_x509_crt* crt, int depth, uint32_t* flags)
{
    ebisu_z_verify_t* verified = (ebisu_z_verify_t*)arg;
    const ebisu_zephyr_tls_t* tls = verified->tls;
    switch (tls->_verify) {
        case EBISU_TLS_VERIFY_NONE:
            *flags = 0;
            return 0;
        case EBISU_TLS_VERIFY_PIN:
            *flags = depth != 0 || hashes_to(crt->raw.p, crt->raw.len, tls->_pin) ||
                hashes_to(crt->pk_raw.p, crt->pk_raw.len, tls->_pin) ?
                0 : MBEDTLS_X509_BADCERT_OTHER;
            verified->flags |= *flags;
            return 0;
        case EBISU_TLS_VERIFY_CHAIN:
            if (depth == 0) {
                *flags &= ~(uint32_t)MBEDTLS_X509_BADCERT_CN_MISMATCH;
            }
            break;
        default:
            break;
    }
    if (tls->_clock != NULL) {
        *flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
        switch (check_dates(tls->_clock, crt)) {
            case EBISU_VALIDITY_OK:
                break;
            case EBISU_VALIDITY_NOT_YET_VALID:
                *flags |= MBEDTLS_X509_BADCERT_FUTURE;
                break;
            default:
                *flags |= MBEDTLS_X509_BADCERT_EXPIRED;
                break;
        }
    }
    verified->flags |= *flags;
    return 0;
}

void* ebisu_z_tls_verify_callback(void)
{
    return (void*)verify;
}

bool ebisu_z_verify_refused(const ebisu_z_verify_t* verified, ebisu_logger_t* logger,
        const char* host)
{
    char reason[128];
    if (verified->flags == 0) {
        return false;
    }
    /* Not valid yet at the time the clock had, and nothing else wrong with
       it: more likely than a certificate from the future, the time fell
       behind, as the mbedTLS port takes it. */
    if (verified->flags == MBEDTLS_X509_BADCERT_FUTURE && verified->time_exact) {
        ebisu_clock_forget_time(verified->tls->_clock);
    }
    if (verified->tls->_verify == EBISU_TLS_VERIFY_PIN) {
        ebisu_z_log(logger, EBISU_LOG_ERROR,
                "server certificate for %s refused: neither it nor its public key has the pin",
                host);
        return true;
    }
    if (mbedtls_x509_crt_verify_info(reason, sizeof(reason), "", verified->flags) < 0) {
        reason[0] = '\0';
    }
    reason[strcspn(reason, "\n")] = '\0';
    (void)reason;
    (void)host;
    ebisu_z_log(logger, EBISU_LOG_ERROR, "server certificate for %s refused: %s", host, reason);
    return true;
}

#else

bool ebisu_z_verify_refused(const ebisu_z_verify_t* verified, ebisu_logger_t* logger,
        const char* host)
{
    (void)verified;
    (void)logger;
    (void)host;
    return false;
}

#endif /* EBISU_ZEPHYR_TLS_VERIFY_CALLBACK */

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
