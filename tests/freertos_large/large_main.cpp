/* Sets a suite of tests/large_test up, as firmware.h has it, for
   freertos_common/suite_main.cpp to run it once the network is up, with what
   the platform's socket, of ebisu_platform_socket.h, takes of the board's. The
   network and TLS are the FreeRTOS sample's: FreeRTOS-Plus-TCP on the
   board's Ethernet controller, with DHCP, and mbedTLS with the CA certificates
   of its ca.pem. Or, with EBISU_LTEST_LWIP, lwIP on the same controller, and
   mbedTLS 2.4.0, as Realtek's SDKs for AmebaZ and AmebaZ2 configure them, or,
   with EBISU_LTEST_POLARSSL too, PolarSSL 1.3.8, as the SDK for AmebaZ does,
   with the CA certificates of the AmebaZ samples' ca.pem: see lwip/. */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <FreeRTOS.h>
#include <task.h>

#include "ltest_platform.h"

extern "C" {
#include "board.h"
#include "firmware.h"
#include "log.h"
#ifndef EBISU_LTEST_LWIP
#include "mbedtls_threading.h"
#endif
#include "net.h"
#include "random.h"
/* From the sample's ca.pem, in ca_pem.c, which CMake generates. */
extern const char ca_pem[];
extern const size_t ca_pem_size;
}

#ifdef EBISU_LTEST_POLARSSL
/* Each connection's settings, as the AmebaZ sample's: random_polarssl.c's
   generator, as PolarSSL is built without one, and records no larger than
   the 4096 bytes of those it takes, SSL_MAX_CONTENT_LEN 5120, which the
   server may not honor. */
static void setup_connection(ssl_context* ssl, void* userdata)
{
    (void)userdata;
    ssl_set_rng(ssl, random_tls, NULL);
    (void)ssl_set_max_frag_len(ssl, SSL_MAX_FRAG_LEN_4096);
}
#endif

/* What the tests take from the environment, CLIENT_ID, CLIENT_SECRET and CI,
   from the lines, NAME=value, of the file EBISU_LTEST_ENV_FILE names on the
   host, through semihosting. They hold secrets: never written anywhere. */
static void read_environment(void)
{
#ifdef EBISU_LTEST_ENV_FILE
    FILE* file = std::fopen(EBISU_LTEST_ENV_FILE, "r");
    if (file == NULL) {
        board_fatal("failed to open EBISU_LTEST_ENV_FILE");
    }
    char line[512];
    while (std::fgets(line, sizeof(line), file) != NULL) {
        line[std::strcspn(line, "\r\n")] = '\0';
        char* equals = std::strchr(line, '=');
        if (equals == NULL) {
            continue;
        }
        *equals = '\0';
        if (setenv(line, equals + 1, 1) != 0) {
            board_fatal("failed to set the environment");
        }
    }
    std::fclose(file);
    std::memset(line, 0, sizeof(line));
    /* Without them, the tests that need them would skip, and pass. */
    if (getenv("CLIENT_ID") == NULL || getenv("CLIENT_SECRET") == NULL) {
        board_fatal("EBISU_LTEST_ENV_FILE has no CLIENT_ID or CLIENT_SECRET");
    }
#endif
}

/* Before the scheduler starts: the log, the random generator, and the
   network. */
extern "C" void suite_start(void)
{
    log_init();
#ifdef EBISU_LTEST_LWIP
    int ret = random_init();
    if (ret != 0) {
        board_fatal("failed to seed the random generator: -0x%04x", (unsigned int)-ret);
    }
#else
    /* mbedTLS's mutexes, before PSA's random generator, which TLS and
       FreeRTOS-Plus-TCP take random numbers from, is started. */
    mbedtls_threading_init_freertos();
    int ret = random_init();
    if (ret != 0) {
        board_fatal("failed to start PSA's random generator: %d", ret);
    }
#endif
    if (net_init() != pdPASS) {
        board_fatal("failed to start the network");
    }
}

/* The configuration every socket shares, set up from its options when the
   first socket is, with what it takes of the board's. */
bool ebisu::ltest::board_tls_init(ebisu_platform_tls_t* tls, ebisu_tls_options_t* options)
{
    options->ca = (const unsigned char*)ca_pem;
    options->ca_size = ca_pem_size;
    options->logger = sample_logger();
    long error = 0;
    if (!ebisu_platform_tls_init(tls, options, &error)) {
        board_fatal("failed to set up TLS: -0x%04lx", (unsigned long)-error);
    }
#ifdef EBISU_LTEST_POLARSSL
    ebisu_polarssl_tls_set_setup(tls, setup_connection, NULL);
#elif defined(EBISU_LTEST_LWIP)
    /* As the AmebaZ and AmebaZ2 samples set them up: random.c's generator,
       as mbedTLS is built without one, and records no larger than mbedTLS
       takes, which the server may not honor. */
    mbedtls_ssl_conf_rng(ebisu_mbedtls_tls_config(tls), random_tls, NULL);
    int ret = mbedtls_ssl_conf_max_frag_len(ebisu_mbedtls_tls_config(tls),
            MBEDTLS_SSL_MAX_FRAG_LEN_4096);
    if (ret != 0) {
        board_fatal("failed to ask for records of 4096 bytes: -0x%04x", (unsigned int)-ret);
    }
#else
    (void)tls;
#endif
    return true;
}

/* In the suite's task: the environment, and the network up. TLS is set up
   with the first socket. */
extern "C" void suite_ready(void)
{
    read_environment();
    /* Its start, before the tests' tasks ask for it at once. */
    (void)ebisu::ltest::wall_us();

    net_wait_until_up();
}
