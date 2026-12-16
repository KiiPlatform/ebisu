/* The name servers on Zephyr: those of its DNS resolver's default context,
   asked over a UDP socket of Zephyr's. */

#include "ebisu_zephyr.h"
#include "ebisu_zephyr_impl.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/net/dns_resolve.h>
#include <zephyr/net/socket.h>

/* One of the context's servers as an ebisu_dns_addr_t. Whether it is one: of
   IPv4 or IPv6, and neither mDNS's nor LLMNR's. */
#if defined(CONFIG_DNS_RESOLVER)
static bool to_addr(const ebisu_z_addr_t* server, ebisu_dns_addr_t* out)
{
    memset(out, 0, sizeof(*out));
    if (server->sa.sa_family == EBISU_Z_AF_INET) {
        out->family = EBISU_DNS_IPV4;
        memcpy(out->bytes, &server->in.sin_addr, 4);
        out->port = sys_be16_to_cpu(server->in.sin_port);
    } else if (server->sa.sa_family == EBISU_Z_AF_INET6) {
        out->family = EBISU_DNS_IPV6;
        memcpy(out->bytes, &server->in6.sin6_addr, 16);
        out->port = sys_be16_to_cpu(server->in6.sin6_port);
        out->scope_id = server->in6.sin6_scope_id;
    } else {
        return false;
    }
    if (out->port == 0) {
        out->port = 53;
    }
    return true;
}
#endif

static size_t zephyr_dns_servers(ebisu_dns_t* self, ebisu_dns_addr_t* out, size_t max)
{
    size_t count = 0;
    (void)self;
#if defined(CONFIG_DNS_RESOLVER)
    struct dns_resolve_context* ctx = dns_resolve_get_default();
    if (ctx == NULL) {
        return 0;
    }
    /* DHCP and the application set them in other threads: not in the middle
       of this. */
    (void)k_mutex_lock(&ctx->lock, K_FOREVER);
    for (size_t i = 0; i < ARRAY_SIZE(ctx->servers) && count < max; ++i) {
        ebisu_z_addr_t server;
        if (ctx->servers[i].is_mdns || ctx->servers[i].is_llmnr) {
            continue;
        }
        memset(&server, 0, sizeof(server));
        memcpy(&server, &ctx->servers[i].dns_server,
                sizeof(ctx->servers[i].dns_server) < sizeof(server) ?
                sizeof(ctx->servers[i].dns_server) : sizeof(server));
        if (to_addr(&server, &out[count])) {
            ++count;
        }
    }
    (void)k_mutex_unlock(&ctx->lock);
#else
    (void)out;
    (void)max;
#endif
    return count;
}

/* The server as a socket's address, with its port. Its length. */
static size_t to_sockaddr(const ebisu_dns_addr_t* server, ebisu_z_addr_t* out)
{
    memset(out, 0, sizeof(*out));
    if (server->family == EBISU_DNS_IPV6) {
        out->in6.sin6_family = EBISU_Z_AF_INET6;
        out->in6.sin6_port = sys_cpu_to_be16(server->port);
        memcpy(&out->in6.sin6_addr, server->bytes, 16);
        out->in6.sin6_scope_id = (uint8_t)server->scope_id;
        return sizeof(out->in6);
    }
    out->in.sin_family = EBISU_Z_AF_INET;
    out->in.sin_port = sys_cpu_to_be16(server->port);
    memcpy(&out->in.sin_addr, server->bytes, 4);
    return sizeof(out->in);
}

/* Whether a datagram came from the server: its family, address and port. */
static bool from_server(const ebisu_z_addr_t* from, const ebisu_z_addr_t* to)
{
    if (to->sa.sa_family == EBISU_Z_AF_INET6) {
        return from->sa.sa_family == EBISU_Z_AF_INET6 &&
            from->in6.sin6_port == to->in6.sin6_port &&
            memcmp(&from->in6.sin6_addr, &to->in6.sin6_addr, 16) == 0;
    }
    return from->sa.sa_family == EBISU_Z_AF_INET && from->in.sin_port == to->in.sin_port &&
        memcmp(&from->in.sin_addr, &to->in.sin_addr, 4) == 0;
}

static ebisu_dns_asked_t fail(const char* what, int err, char* why, size_t why_size)
{
    snprintf(why, why_size, "%s: errno=%d", what, err);
    return EBISU_DNS_ASKED_FAILED;
}

static ebisu_dns_asked_t zephyr_dns_ask(ebisu_dns_t* self, const ebisu_dns_addr_t* server,
        const unsigned char* query, size_t length, uint32_t timeout_ms,
        ebisu_dns_is_answer_t is_answer, void* userdata, char* why, size_t why_size)
{
    ebisu_z_addr_t to;
    ebisu_dns_asked_t asked = EBISU_DNS_ASKED_TIMEOUT;
    size_t to_length = to_sockaddr(server, &to);
    int64_t start;
    int s;
    (void)self;

    s = zsock_socket(to.sa.sa_family, EBISU_Z_SOCK_DGRAM, EBISU_Z_IPPROTO_UDP);
    if (s < 0) {
        return fail("Zephyr gave no socket", errno, why, why_size);
    }
    if (zsock_sendto(s, query, length, 0, &to.sa, (ebisu_z_socklen_t)to_length) < 0) {
        int err = errno;
        (void)zsock_close(s);
        return fail("failed to send", err, why, why_size);
    }
    /* Zephyr tells a UDP socket nothing of ICMP's port unreachable: a server
       nothing listens on doesn't answer. */
    start = k_uptime_get();
    for (;;) {
        unsigned char datagram[512];
        ebisu_z_addr_t from;
        ebisu_z_socklen_t from_length = sizeof(from);
        int64_t passed = k_uptime_get() - start;
        ssize_t received;
        int ready;
        if (passed >= (int64_t)timeout_ms) {
            break;
        }
        ready = ebisu_z_wait(s, false, (int64_t)timeout_ms - passed);
        if (ready == 0) {
            break;
        }
        if (ready < 0) {
            asked = fail("failed to wait for the answer", errno, why, why_size);
            break;
        }
        memset(&from, 0, sizeof(from));
        received = zsock_recvfrom(s, datagram, sizeof(datagram), 0, &from.sa, &from_length);
        if (received < 0) {
            asked = fail("failed to receive", errno, why, why_size);
            break;
        }
        if (from_server(&from, &to) && is_answer(datagram, (size_t)received, userdata)) {
            asked = EBISU_DNS_ASKED_ANSWERED;
            break;
        }
    }
    (void)zsock_close(s);
    return asked;
}

/* As zsock_getaddrinfo() fails a lookup no server answered, which the
   sockets' last_error gives. */
static long zephyr_dns_no_answer_error(ebisu_dns_t* self)
{
    (void)self;
    return DNS_EAI_AGAIN;
}

static const ebisu_dns_ops_t zephyr_dns_ops = {
    zephyr_dns_servers,
    zephyr_dns_ask,
    NULL,
    NULL,
    zephyr_dns_no_answer_error
};

static ebisu_dns_t zephyr_dns = { &zephyr_dns_ops };

ebisu_dns_t* ebisu_zephyr_dns(void)
{
    return &zephyr_dns;
}

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
