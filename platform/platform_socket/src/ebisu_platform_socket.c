#include "ebisu_platform_socket.h"

#include <stddef.h>

#if defined(EBISU_PLATFORM_TLS_OPENSSL)
#include <openssl/crypto.h>
#include <openssl/opensslv.h>
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
#include <mbedtls/version.h>
#elif defined(EBISU_PLATFORM_TLS_POLARSSL)
#include <polarssl/version.h>
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR) && defined(CONFIG_MBEDTLS)
#include <mbedtls/version.h>
#endif

ebisu_socket_t* ebisu_platform_tcp_socket_init(ebisu_platform_tcp_socket_t* sock,
        const ebisu_socket_options_t* options)
{
#if defined(EBISU_PLATFORM_TCP_POSIX)
    bool taken = ebisu_posix_tcp_socket_init_options(sock, options);
#elif defined(EBISU_PLATFORM_TCP_WIN32)
    bool taken = ebisu_win32_tcp_socket_init_options(sock, options);
#elif defined(EBISU_PLATFORM_TCP_LWIP)
    bool taken = ebisu_lwip_tcp_socket_init_options(sock, options);
#elif defined(EBISU_PLATFORM_TCP_ZEPHYR)
    bool taken = ebisu_zephyr_tcp_socket_init_options(sock, options);
#else
    bool taken = ebisu_freertos_tcp_socket_init_options(sock, options);
#endif
    return taken ? &sock->base : NULL;
}

#if !defined(EBISU_PLATFORM_TLS_NONE)

bool ebisu_platform_tls_init(ebisu_platform_tls_t* tls, const ebisu_tls_options_t* options,
        long* out_error)
{
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    unsigned long error = 0;
    bool done = ebisu_openssl_tls_init_options(tls, options, &error);
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    long error = 0;
    bool done = ebisu_schannel_tls_init_options(tls, options);
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
    int error = 0;
    bool done = ebisu_mbedtls_tls_init_options(tls, options, &error);
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
    int error = 0;
    bool done = ebisu_zephyr_tls_init_options(tls, options, &error);
#else
    int error = 0;
    bool done = ebisu_polarssl_tls_init_options(tls, options, &error);
#endif
    if (out_error != NULL) {
        *out_error = (long)error;
    }
    return done;
}

void ebisu_platform_tls_free(ebisu_platform_tls_t* tls)
{
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    ebisu_openssl_tls_free(tls);
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    /* It holds nothing. */
    (void)tls;
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
    ebisu_mbedtls_tls_free(tls);
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
    ebisu_zephyr_tls_free(tls);
#else
    ebisu_polarssl_tls_free(tls);
#endif
}

ebisu_socket_t* ebisu_platform_tls_socket_init(ebisu_platform_tls_socket_t* sock,
        ebisu_platform_tls_t* tls, const ebisu_socket_options_t* options)
{
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    bool taken = ebisu_openssl_socket_init_options(&sock->tls, tls, options);
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    bool taken = ebisu_schannel_socket_init_options(&sock->tls, tls, options);
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
    bool taken = ebisu_zephyr_tls_socket_init_options(&sock->tls, tls, options);
#else
    /* The socket under it takes the timeouts, the TCP options and the TCP
       stage of the setup; the TLS socket, the logger and the TLS stage. */
    ebisu_socket_t* transport = ebisu_platform_tcp_socket_init(&sock->tcp, options);
#if defined(EBISU_PLATFORM_TLS_MBEDTLS)
    bool taken = transport != NULL &&
        ebisu_mbedtls_socket_init_options(&sock->tls, &sock->tcp.base, tls, options);
#else
    bool taken = transport != NULL &&
        ebisu_polarssl_socket_init_options(&sock->tls, &sock->tcp.base, tls, options);
#endif
#endif
    return taken ? &sock->tls.base : NULL;
}

const char* ebisu_platform_tls_socket_get_protocol(const ebisu_platform_tls_socket_t* sock)
{
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    return ebisu_openssl_socket_get_protocol(&sock->tls);
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    return ebisu_schannel_socket_get_protocol(&sock->tls);
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
    return ebisu_mbedtls_socket_get_protocol(&sock->tls);
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
    return ebisu_zephyr_tls_socket_get_protocol(&sock->tls);
#else
    return ebisu_polarssl_socket_get_protocol(&sock->tls);
#endif
}

const char* ebisu_platform_tls_socket_get_cipher(const ebisu_platform_tls_socket_t* sock)
{
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    return ebisu_openssl_socket_get_cipher(&sock->tls);
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    return ebisu_schannel_socket_get_cipher(&sock->tls);
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
    return ebisu_mbedtls_socket_get_cipher(&sock->tls);
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
    return ebisu_zephyr_tls_socket_get_cipher(&sock->tls);
#else
    return ebisu_polarssl_socket_get_cipher(&sock->tls);
#endif
}

const char* ebisu_platform_tls_library_compiled(void)
{
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    return OPENSSL_VERSION_TEXT;
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    return "Schannel";
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
    return MBEDTLS_VERSION_STRING_FULL;
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
#if defined(CONFIG_MBEDTLS)
    return "Zephyr TLS sockets, " MBEDTLS_VERSION_STRING_FULL;
#else
    return "Zephyr TLS sockets";
#endif
#else
    return POLARSSL_VERSION_STRING_FULL;
#endif
}

const char* ebisu_platform_tls_library_running(void)
{
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
#if OPENSSL_VERSION_NUMBER >= 0x10100000L
    return OpenSSL_version(OPENSSL_VERSION);
#else
    return SSLeay_version(SSLEAY_VERSION);
#endif
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    return "Schannel";
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
    /* Built with Zephyr: the one compiled against. */
    return ebisu_platform_tls_library_compiled();
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
#if !defined(MBEDTLS_VERSION_C)
    return MBEDTLS_VERSION_STRING_FULL;
#elif MBEDTLS_VERSION_MAJOR >= 4
    return mbedtls_version_get_string_full();
#else
    /* The 18 bytes the library takes. */
    static char running[18];
    if (mbedtls_version_get_number() == MBEDTLS_VERSION_NUMBER) {
        return MBEDTLS_VERSION_STRING_FULL;
    }
    mbedtls_version_get_string_full(running);
    return running;
#endif
#else
#if !defined(POLARSSL_VERSION_C)
    return POLARSSL_VERSION_STRING_FULL;
#else
    /* The 18 bytes the library takes. */
    static char running[18];
    if (version_get_number() == POLARSSL_VERSION_NUMBER) {
        return POLARSSL_VERSION_STRING_FULL;
    }
    version_get_string_full(running);
    return running;
#endif
#endif
}

#endif /* !EBISU_PLATFORM_TLS_NONE */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
