/**
 * @file ebisu_platform_socket.h
 * @brief The platform's sockets, plain TCP and TLS, of the ports picked at
 * build time, set up from options.
 *
 * Code that sets its sockets up through this names no port: the TCP port and
 * the TLS port are CMake's choice, EBISU_PLATFORM_TCP and EBISU_PLATFORM_TLS,
 * which ebisu_platform_socket_ports.h, written by the build, says. Each type
 * here is the port's, or holds it, and its storage is the caller's. Macros say
 * what the ports take of the options, for code that asks only that: with
 * lwIP, they read its options, from its headers, which the build gives this
 * header's users as lwIP's own targets take them, and with Zephyr, its
 * Kconfig's.
 */
#ifndef EBISU_PLATFORM_SOCKET_H
#define EBISU_PLATFORM_SOCKET_H

#include "ebisu_platform_socket_ports.h"

#include <ebisu_socket.h>
#include <ebisu_socket_options.h>

#include <stdbool.h>

#if defined(EBISU_PLATFORM_TCP_POSIX)
#include <ebisu_posix.h>
#include <netinet/tcp.h>
#elif defined(EBISU_PLATFORM_TCP_WIN32)
#include <ebisu_win32.h>
#elif defined(EBISU_PLATFORM_TCP_LWIP)
#include <ebisu_lwip.h>
#include <lwip/opt.h>
#elif defined(EBISU_PLATFORM_TCP_FREERTOS_TCP)
#include <ebisu_freertos_tcp.h>
#elif defined(EBISU_PLATFORM_TCP_ZEPHYR)
#include <ebisu_zephyr.h>
#else
#error "ebisu_platform_socket_ports.h names no TCP port."
#endif

#if defined(EBISU_PLATFORM_TLS_OPENSSL)
#include <ebisu_openssl.h>
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
#include <ebisu_schannel.h>
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
#include <ebisu_mbedtls.h>
#elif defined(EBISU_PLATFORM_TLS_POLARSSL)
#include <ebisu_polarssl.h>
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
#include <ebisu_zephyr.h>
#elif !defined(EBISU_PLATFORM_TLS_NONE)
#error "ebisu_platform_socket_ports.h names no TLS port, nor none."
#endif

/* The library is compiled with hidden visibility, so what this header declares
   is exactly what a shared object built with it exports. */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** \brief The platform's socket of plain TCP: the TCP port's. */
#if defined(EBISU_PLATFORM_TCP_POSIX)
typedef ebisu_posix_tcp_socket_t ebisu_platform_tcp_socket_t;
#elif defined(EBISU_PLATFORM_TCP_WIN32)
typedef ebisu_win32_tcp_socket_t ebisu_platform_tcp_socket_t;
#elif defined(EBISU_PLATFORM_TCP_LWIP)
typedef ebisu_lwip_tcp_socket_t ebisu_platform_tcp_socket_t;
#elif defined(EBISU_PLATFORM_TCP_ZEPHYR)
typedef ebisu_zephyr_tcp_socket_t ebisu_platform_tcp_socket_t;
#else
typedef ebisu_freertos_tcp_socket_t ebisu_platform_tcp_socket_t;
#endif

/**
 * \brief Whether the TCP port takes keepalive's options: 1, or 0 where its
 * init call refuses them, as FreeRTOS-Plus-TCP's, whose keepalive is
 * FreeRTOSIPConfig.h's, lwIP's without LWIP_TCP_KEEPALIVE, Zephyr's own stack
 * without CONFIG_NET_TCP_KEEPALIVE, and a system's without TCP_KEEPIDLE.
 */
#if defined(EBISU_PLATFORM_TCP_POSIX)
#if defined(TCP_KEEPIDLE) || defined(TCP_KEEPALIVE)
#define EBISU_PLATFORM_TCP_KEEPALIVE 1
#else
#define EBISU_PLATFORM_TCP_KEEPALIVE 0
#endif
#elif defined(EBISU_PLATFORM_TCP_WIN32)
#define EBISU_PLATFORM_TCP_KEEPALIVE 1
#elif defined(EBISU_PLATFORM_TCP_LWIP)
#define EBISU_PLATFORM_TCP_KEEPALIVE LWIP_TCP_KEEPALIVE
#elif defined(EBISU_PLATFORM_TCP_ZEPHYR)
#if defined(CONFIG_NET_NATIVE_TCP) && !defined(CONFIG_NET_TCP_KEEPALIVE)
#define EBISU_PLATFORM_TCP_KEEPALIVE 0
#else
#define EBISU_PLATFORM_TCP_KEEPALIVE 1
#endif
#else
#define EBISU_PLATFORM_TCP_KEEPALIVE 0
#endif

/**
 * \brief Sets the socket up from the options, as the TCP port's init_options
 * call does, such as ebisu_posix_tcp_socket_init_options().
 *
 * \param [out] sock The socket.
 * \param [in] options The options, which are copied.
 * \return The socket, for ebisu, or NULL if the port refused an option, which
 * the options' logger names.
 */
ebisu_socket_t* ebisu_platform_tcp_socket_init(ebisu_platform_tcp_socket_t* sock,
        const ebisu_socket_options_t* options);

#if !defined(EBISU_PLATFORM_TLS_NONE)

/** \brief The TLS configuration the platform's TLS sockets share: the TLS
 * port's. */
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
typedef ebisu_openssl_tls_t ebisu_platform_tls_t;
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
typedef ebisu_schannel_tls_t ebisu_platform_tls_t;
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
typedef ebisu_mbedtls_tls_t ebisu_platform_tls_t;
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
typedef ebisu_zephyr_tls_t ebisu_platform_tls_t;
#else
typedef ebisu_polarssl_tls_t ebisu_platform_tls_t;
#endif

/**
 * \brief The platform's socket of TLS.
 *
 * tls is the TLS port's socket, for its calls of its own, such as
 * ebisu_openssl_socket_get_cipher(). Over the mbedTLS and PolarSSL ports,
 * which go over another socket, tcp is that socket, the TCP port's. Zephyr's
 * TLS sockets are TLS and TCP in one.
 */
typedef struct ebisu_platform_tls_socket_t {
#if defined(EBISU_PLATFORM_TLS_OPENSSL)
    ebisu_openssl_socket_t tls; /**< \brief The TLS port's socket. */
#elif defined(EBISU_PLATFORM_TLS_SCHANNEL)
    ebisu_schannel_socket_t tls; /**< \brief The TLS port's socket. */
#elif defined(EBISU_PLATFORM_TLS_MBEDTLS)
    ebisu_mbedtls_socket_t tls; /**< \brief The TLS port's socket. */
    ebisu_platform_tcp_socket_t tcp; /**< \brief The socket under it. */
#elif defined(EBISU_PLATFORM_TLS_ZEPHYR)
    ebisu_zephyr_tls_socket_t tls; /**< \brief The TLS port's socket. */
#else
    ebisu_polarssl_socket_t tls; /**< \brief The TLS port's socket. */
    ebisu_platform_tcp_socket_t tcp; /**< \brief The socket under it. */
#endif
} ebisu_platform_tls_socket_t;

/**
 * \brief Whether the TLS port has the system's CA certificates, which a
 * configuration whose options give none checks against: OpenSSL's and
 * Schannel's, 1; mbedTLS's, PolarSSL's and Zephyr's, 0.
 */
#if defined(EBISU_PLATFORM_TLS_OPENSSL) || defined(EBISU_PLATFORM_TLS_SCHANNEL)
#define EBISU_PLATFORM_TLS_CA_SYSTEM 1
#else
#define EBISU_PLATFORM_TLS_CA_SYSTEM 0
#endif

/** \brief Whether the TLS port takes CA certificates in memory, the options'
 * ca: 1, but Schannel's, 0. */
#if defined(EBISU_PLATFORM_TLS_SCHANNEL)
#define EBISU_PLATFORM_TLS_CA_MEMORY 0
#else
#define EBISU_PLATFORM_TLS_CA_MEMORY 1
#endif

/** \brief Whether the TLS port takes a file of CA certificates, the options'
 * ca_file: OpenSSL's, and mbedTLS's and PolarSSL's built with their FS_IO, 1;
 * Schannel's and Zephyr's, 0. */
#if defined(EBISU_PLATFORM_TLS_OPENSSL) || \
    (defined(EBISU_PLATFORM_TLS_MBEDTLS) && defined(MBEDTLS_FS_IO)) || \
    (defined(EBISU_PLATFORM_TLS_POLARSSL) && defined(POLARSSL_FS_IO))
#define EBISU_PLATFORM_TLS_CA_FILE 1
#else
#define EBISU_PLATFORM_TLS_CA_FILE 0
#endif

/** \brief Whether the TLS port takes the options' resumption other than the
 * default: OpenSSL's, Zephyr's, and mbedTLS's and PolarSSL's built with
 * EBISU_TLS_RESUME, 1; Schannel's, whose session cache is Windows', 0. */
#if defined(EBISU_PLATFORM_TLS_OPENSSL) || defined(EBISU_PLATFORM_TLS_ZEPHYR) || \
    (!defined(EBISU_PLATFORM_TLS_SCHANNEL) && defined(EBISU_TLS_RESUME))
#define EBISU_PLATFORM_TLS_RESUMPTION 1
#else
#define EBISU_PLATFORM_TLS_RESUMPTION 0
#endif

/**
 * \brief The TLS library the TLS port was compiled against, and its version,
 * as the library's headers say it: OPENSSL_VERSION_TEXT, such as
 * "OpenSSL 1.0.2p  14 Aug 2018", MBEDTLS_VERSION_STRING_FULL, such as
 * "Mbed TLS 3.6.7", or POLARSSL_VERSION_STRING_FULL, such as
 * "PolarSSL 1.3.8". Schannel's is "Schannel"; Zephyr's TLS sockets', "Zephyr
 * TLS sockets", and the mbedTLS under them, if any.
 *
 * \return The library, a string that lasts.
 */
const char* ebisu_platform_tls_library_compiled(void);

/**
 * \brief The TLS library the TLS port runs with, and its version, as the
 * library says it at run time.
 *
 * It differs from ebisu_platform_tls_library_compiled() where the library is
 * a shared object of another version than the one compiled against, as where
 * the system updates it. OpenSSL says it with OpenSSL_version(OPENSSL_VERSION),
 * or SSLeay_version(SSLEAY_VERSION) before 1.1.0. mbedTLS built with
 * MBEDTLS_VERSION_C says it with mbedtls_version_get_string_full(), and
 * PolarSSL built with POLARSSL_VERSION_C with version_get_string_full():
 * without them, it is the one compiled against. Schannel's is "Schannel".
 *
 * mbedTLS before 4 and PolarSSL write their version into a buffer. Where it
 * isn't the one compiled against, the call writes it into one of its own, so
 * it isn't then to be made from two tasks at once.
 *
 * \return The library, a string that lasts.
 */
const char* ebisu_platform_tls_library_running(void);

/**
 * \brief Sets a TLS configuration up from the options, as the TLS port's
 * does, such as ebisu_openssl_tls_init_options().
 *
 * \param [out] tls The configuration.
 * \param [in] options The options, which aren't kept.
 * \param [out] out_error The TLS library's error when it failed for the
 * library, as the port's init call gives it, and 0 when it didn't, or refused
 * an option. NULL for none.
 * \return Whether it did: if not, the configuration holds nothing to free, and
 * a refused option is said to the options' logger.
 */
bool ebisu_platform_tls_init(ebisu_platform_tls_t* tls, const ebisu_tls_options_t* options,
        long* out_error);

/**
 * \brief Frees a TLS configuration, which no connection may use any more.
 *
 * \param [in,out] tls The configuration.
 */
void ebisu_platform_tls_free(ebisu_platform_tls_t* tls);

/**
 * \brief Sets the socket up from the options and the configuration, as the
 * TLS port's init_options call does, such as
 * ebisu_openssl_socket_init_options(), over the TCP port's socket set up from
 * the same options where the TLS port goes over one.
 *
 * \param [out] sock The socket.
 * \param [in] tls The configuration, which has to outlive the socket.
 * \param [in] options The options, which are copied.
 * \return The socket, for ebisu, or NULL if a port refused an option, which
 * the options' logger names.
 */
ebisu_socket_t* ebisu_platform_tls_socket_init(ebisu_platform_tls_socket_t* sock,
        ebisu_platform_tls_t* tls, const ebisu_socket_options_t* options);

/**
 * \brief The TLS version the connection open negotiated, as the TLS port's
 * get_protocol call gives it, such as "TLSv1.2".
 *
 * \param [in] sock The socket.
 * \return The version, or NULL while there is no connection.
 */
const char* ebisu_platform_tls_socket_get_protocol(const ebisu_platform_tls_socket_t* sock);

/**
 * \brief The cipher suite the connection open negotiated, as the TLS port's
 * get_cipher call gives it.
 *
 * \param [in] sock The socket.
 * \return The suite, or NULL while there is no connection.
 */
const char* ebisu_platform_tls_socket_get_cipher(const ebisu_platform_tls_socket_t* sock);

#endif /* !EBISU_PLATFORM_TLS_NONE */

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#endif /* EBISU_PLATFORM_SOCKET_H */
/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
