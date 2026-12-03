// What the lwIP port's tests share: lwIP's headers, and servers of the
// test's own on lwIP's loopback interface, over test_sockets.h's sockets. See
// README.md.
#ifndef EBISU_LWIP_TEST_H
#define EBISU_LWIP_TEST_H

#include "catch_amalgamated.hpp"
#include "test_callbacks.h"
#include "test_sockets.h"

#include <ebisu_lwip.h>

#include "lwip/opt.h"
/* Before lwip/dns.h, which lwIP 2.0 has use err_t without it, and lwIP 1.4
   ip_addr_t too. */
#include "lwip/err.h"
#include "lwip/ip_addr.h"
#include "lwip/dns.h"
#include "lwip/inet.h"
#include "lwip/init.h"
#include "lwip/netdb.h"
#include "lwip/netif.h"
#include "lwip/sockets.h"
#include "lwip/tcpip.h"
#if LWIP_VERSION_MAJOR < 2
/* For TCP_KEEPINTVL_DEFAULT and TCP_KEEPCNT_DEFAULT, and the connections'
   pcbs. lwIP 1.4 has errno's names in lwip/arch.h, which lwip/sockets.h
   includes. */
#include "lwip/tcp_impl.h"
#else
#include "lwip/errno.h"
/* For TCP_KEEPINTVL_DEFAULT and TCP_KEEPCNT_DEFAULT. */
#include "lwip/priv/tcp_priv.h"
#endif

#if LWIP_VERSION_MAJOR < 2
/* lwIP 1.4 has IPv4 alone, whose addresses are ip_addr_t: by 2.0's names. */
typedef ip_addr_t ip4_addr_t;
inline int ip4addr_aton(const char* text, ip4_addr_t* addr)
{
    return ipaddr_aton(text, addr);
}
#endif

/* Whether SO_RCVTIMEO and SO_SNDTIMEO take an int of milliseconds, as lwIP
   1.4's always do, rather than a struct timeval. */
#if LWIP_VERSION_MAJOR < 2 || LWIP_SO_SNDRCVTIMEO_NONSTANDARD
#define TEST_TIMEOUT_MS 1
#else
#define TEST_TIMEOUT_MS 0
#endif

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <utility>
#include <vector>


// The address on the interface that drops all it is given, 10.255.0.1/24, and
// another: nothing there ever answers.
const char* const SILENT = "10.255.0.2";
const char* const SILENT_TOO = "10.255.0.3";

namespace {

// An option's value, as lwip_getsockopt() gives it, or -1 if it gives none.
inline long option_of(int fd, int level, int name)
{
    int value = 0;
    socklen_t len = sizeof(value);
    if (lwip_getsockopt(fd, level, name, &value, &len) != 0) {
        return -1;
    }
    return value;
}

using test_tasks::elapsed_ms;

// A server on the loopback interface, at a port of its own, for one
// connection, on test_sockets.h's sockets: 127.0.0.1, or ::1 with LWIP_IPV6.
struct Server {
    uint16_t port = 0;
    test_sockets::socket_t listener;
    test_sockets::socket_t peer = test_sockets::no_socket;

    explicit Server(bool ipv6 = false) : listener(test_sockets::bound_socket(&port, ipv6)) {
        REQUIRE( listener != test_sockets::no_socket );
    }

    ~Server() {
        if (peer != test_sockets::no_socket) {
            test_sockets::close_socket(peer);
        }
        test_sockets::close_socket(listener);
    }

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Takes the connection the socket made, which the backlog kept, within 5
    // seconds: lwIP's accept waits for the listener's receive timeout.
    void accept_one() {
        test_sockets::set_receive_timeout(listener, 5);
        peer = test_sockets::accept_socket(listener);
        REQUIRE( peer != test_sockets::no_socket );
    }

    void send_text(const std::string& text) {
        REQUIRE( test_sockets::send_all(peer, text.data(), text.size()) );
    }

    // As much as length, or less if the connection ends first.
    std::string receive(size_t length) {
        std::string got;
        while (got.size() < length) {
            char buffer[256];
            int received = test_sockets::recv_some(peer, buffer, sizeof(buffer));
            if (received <= 0) {
                break;
            }
            got.append(buffer, (size_t)received);
        }
        return got;
    }

    // The end of the stream.
    void close_peer() {
        test_sockets::close_socket(peer);
        peer = test_sockets::no_socket;
    }

    // Waits for the connection to have something to read.
    void wait_readable() {
        REQUIRE( test_sockets::wait_readable(peer, 5000) == 1 );
    }

    // A reset, of a connection the socket has sent something on, as
    // test_sockets.h makes one: its pcb aborted in lwIP's core, which sends
    // the RST. A close with SO_LINGER's timeout at 0 won't do: lwIP 1.4 has
    // no SO_LINGER, and lwIP 2.0 aborts only a connection with data left to
    // send, and closes one without as a close does, with FIN.
    void reset_peer() {
        wait_readable();
        test_sockets::reset_socket(peer);
        peer = test_sockets::no_socket;
    }
};

// lwIP's DNS client's servers, set for a test, and none again after it, as the
// other tests have them: a name not in the local host list then fails at
// once, but in lwIP 1.4, whose client asserts that it has one.
struct Servers {
    explicit Servers(const char* first, const char* second = nullptr) {
        set(0, first);
        set(1, second);
    }
    ~Servers() {
        set(0, nullptr);
        set(1, nullptr);
    }
    static void set(u8_t index, const char* address) {
        ip_addr_t addr;
        if (address != nullptr) {
            REQUIRE( ipaddr_aton(address, &addr) == 1 );
        }
        LOCK_TCPIP_CORE();
        dns_setserver(index, address != nullptr ? &addr : nullptr);
        UNLOCK_TCPIP_CORE();
    }
};

}

// Adds the interface that drops all it is given, on 10.255.0.1/24, and
// server.test, the loopback's, to lwIP's local host list: see
// lwip_test_net.cpp. lwIP has to be running.
void lwip_test_add_interfaces();

#endif // EBISU_LWIP_TEST_H
