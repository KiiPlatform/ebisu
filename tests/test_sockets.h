// The tests' own sockets, for the servers and peers they run on the loopback,
// as Winsock or POSIX has them: the suites of what every HTTP client and every
// socket does share them.
#ifndef EBISU_TEST_SOCKETS_H
#define EBISU_TEST_SOCKETS_H

#if defined(EBISU_TEST_SOCKET_FREERTOS_TCP)
// FreeRTOS-Plus-TCP's sockets, on the network of
// tests/freertos_socket_contract/test_network.h: the peers are on its
// loopback, 127.0.0.1, and its other interface, 10.255.0.1/24, drops all it
// is given.
#include <FreeRTOS.h>
#include <task.h>
#include <FreeRTOS_IP.h>
#include <FreeRTOS_Sockets.h>

#include <stdint.h>
#include <string.h>

#include <atomic>
#include <map>

#include "test_network.h"
#include "test_tasks.h"

namespace test_sockets {

typedef Socket_t socket_t;
const socket_t no_socket = FREERTOS_INVALID_SOCKET;
typedef socklen_t address_size_t;
const int send_flags = 0;
// The address the code below over either kind of socket takes.
typedef struct freertos_sockaddr sockaddr_in;

inline uint32_t loopback_address()
{
    return FreeRTOS_inet_addr_quick(127, 0, 0, 1);
}

// What each socket the tests made is, as FreeRTOS-Plus-TCP's waits differ, and
// the connection a wait for a listener took, for accept_socket() to give.
enum socket_kind_t { CONNECTION, LISTENER, DATAGRAM };

struct socket_registry {
    test_tasks::mutex lock;
    std::map<socket_t, socket_kind_t> kinds;
    std::map<socket_t, socket_t> accepted;
};

inline socket_registry& registry()
{
    static socket_registry r;
    return r;
}

inline void set_kind(socket_t s, socket_kind_t kind)
{
    test_tasks::lock_guard<test_tasks::mutex> guard(registry().lock);
    registry().kinds[s] = kind;
}

inline socket_kind_t kind_of(socket_t s)
{
    test_tasks::lock_guard<test_tasks::mutex> guard(registry().lock);
    auto at = registry().kinds.find(s);
    return at == registry().kinds.end() ? CONNECTION : at->second;
}

// Whether s has something to read within ms: more than 0 if it has, as the
// end of the stream counts. With a receive that peeks, as the ebisu socket
// waits, rather than FreeRTOS-Plus-TCP's select(), whose socket sets, made and
// deleted for each wait, raced the IP task's events. The wait's time is the
// socket's receive timeout from then on.
inline int wait_readable(socket_t s, int ms)
{
    TickType_t timeout = pdMS_TO_TICKS((uint32_t)ms) > 0 ? pdMS_TO_TICKS((uint32_t)ms) : 1;
    FreeRTOS_setsockopt(s, 0, FREERTOS_SO_RCVTIMEO, &timeout, sizeof(timeout));
    switch (kind_of(s)) {
        case LISTENER: {
            {
                test_tasks::lock_guard<test_tasks::mutex> guard(registry().lock);
                if (registry().accepted.count(s) != 0) {
                    return 1;
                }
            }
            struct freertos_sockaddr addr;
            socklen_t length = sizeof(addr);
            socket_t c = FreeRTOS_accept(s, &addr, &length);
            if (c == nullptr || c == no_socket) {
                return 0;
            }
            test_tasks::lock_guard<test_tasks::mutex> guard(registry().lock);
            registry().accepted[s] = c;
            return 1;
        }
        case DATAGRAM: {
            char byte;
            struct freertos_sockaddr from;
            socklen_t length = sizeof(from);
            return FreeRTOS_recvfrom(s, &byte, 1, FREERTOS_MSG_PEEK, &from, &length) > 0 ? 1 : 0;
        }
        case CONNECTION:
        default: {
            char byte;
            return FreeRTOS_recv(s, &byte, 1, FREERTOS_MSG_PEEK) != 0 ? 1 : 0;
        }
    }
}

// The end of a connection, as TCP has it: a FIN, then the socket closed once
// the peer has closed its side, 2 seconds at the most, as FreeRTOS-Plus-TCP
// resets one closed before. Of another socket, closed.
inline void close_socket(socket_t s)
{
    socket_t taken = no_socket;
    {
        test_tasks::lock_guard<test_tasks::mutex> guard(registry().lock);
        auto at = registry().accepted.find(s);
        if (at != registry().accepted.end()) {
            taken = at->second;
            registry().accepted.erase(at);
        }
        registry().kinds.erase(s);
    }
    if (taken != no_socket) {
        FreeRTOS_closesocket(taken);
    }
    if (FreeRTOS_shutdown(s, FREERTOS_SHUT_RDWR) == 0) {
        const TickType_t until = xTaskGetTickCount() + pdMS_TO_TICKS(2000);
        char buffer[64];
        while (xTaskGetTickCount() < until) {
            TickType_t short_wait = pdMS_TO_TICKS(50);
            FreeRTOS_setsockopt(s, 0, FREERTOS_SO_RCVTIMEO, &short_wait, sizeof(short_wait));
            if (FreeRTOS_recv(s, buffer, sizeof(buffer), 0) < 0) {
                break;
            }
        }
    }
    FreeRTOS_closesocket(s);
}

inline void start_sockets()
{
}

inline socket_t bound_socket(uint16_t* out_port, bool ipv6 = false, bool listening = true)
{
    if (ipv6) {
        return no_socket;
    }
    socket_t s = FreeRTOS_socket(FREERTOS_AF_INET, FREERTOS_SOCK_STREAM, FREERTOS_IPPROTO_TCP);
    if (s == no_socket) {
        return no_socket;
    }
    struct freertos_sockaddr addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_len = sizeof(addr);
    addr.sin_family = FREERTOS_AF_INET;
    addr.sin_address.ulIP_IPv4 = loopback_address();
    if (FreeRTOS_bind(s, &addr, sizeof(addr)) != 0 ||
            (listening && FreeRTOS_listen(s, 16) != 0)) {
        FreeRTOS_closesocket(s);
        return no_socket;
    }
    FreeRTOS_GetLocalAddress(s, &addr);
    *out_port = FreeRTOS_ntohs(addr.sin_port);
    if (listening) {
        set_kind(s, LISTENER);
    }
    return s;
}

inline bool send_all(socket_t s, const char* data, size_t length)
{
    while (length > 0) {
        BaseType_t n = FreeRTOS_send(s, data, length, 0);
        if (n <= 0) {
            return false;
        }
        data += n;
        length -= (size_t)n;
    }
    return true;
}

inline socket_t accept_socket(socket_t listener)
{
    {
        test_tasks::lock_guard<test_tasks::mutex> guard(registry().lock);
        auto at = registry().accepted.find(listener);
        if (at != registry().accepted.end()) {
            socket_t taken = at->second;
            registry().accepted.erase(at);
            return taken;
        }
    }
    struct freertos_sockaddr addr;
    socklen_t length = sizeof(addr);
    socket_t s = FreeRTOS_accept(listener, &addr, &length);
    return s == nullptr ? no_socket : s;
}

// What recv() would: data, 0 at the end of the stream, which FreeRTOS-Plus-TCP
// says as -pdFREERTOS_ERRNO_ENOTCONN, or -1, for its 0 of a timeout too.
inline int recv_some(socket_t s, char* buffer, size_t length)
{
    BaseType_t n = FreeRTOS_recv(s, buffer, length, 0);
    if (n > 0) {
        return (int)n;
    }
    return n == -pdFREERTOS_ERRNO_ENOTCONN ? 0 : -1;
}

inline void set_receive_timeout(socket_t s, int seconds)
{
    TickType_t timeout = pdMS_TO_TICKS((uint32_t)seconds * 1000u);
    FreeRTOS_setsockopt(s, 0, FREERTOS_SO_RCVTIMEO, &timeout, sizeof(timeout));
}

// Closes s with a reset, which FreeRTOS-Plus-TCP's close doesn't send: see
// tests/freertos_socket_contract/test_network.h.
inline void reset_socket(socket_t s)
{
    {
        test_tasks::lock_guard<test_tasks::mutex> guard(registry().lock);
        registry().kinds.erase(s);
    }
    test_reset_connection(s);
}

// What doesn't answer: a host on the interface that drops all it is given.
struct unanswered_port {
    const char* host = "10.255.0.2";
    uint16_t port = 80;
    bool ready() const { return true; }
    void end() {}
};

inline socket_t bound_datagram_socket(uint16_t port, uint16_t* out_port)
{
    socket_t s = FreeRTOS_socket(FREERTOS_AF_INET, FREERTOS_SOCK_DGRAM, FREERTOS_IPPROTO_UDP);
    if (s == no_socket) {
        return no_socket;
    }
    struct freertos_sockaddr addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_len = sizeof(addr);
    addr.sin_family = FREERTOS_AF_INET;
    addr.sin_port = FreeRTOS_htons(port);
    addr.sin_address.ulIP_IPv4 = loopback_address();
    if (FreeRTOS_bind(s, &addr, sizeof(addr)) != 0) {
        FreeRTOS_closesocket(s);
        return no_socket;
    }
    FreeRTOS_GetLocalAddress(s, &addr);
    *out_port = FreeRTOS_ntohs(addr.sin_port);
    set_kind(s, DATAGRAM);
    return s;
}

inline int receive_datagram(socket_t s, char* buffer, size_t length, sockaddr_in* from)
{
    socklen_t from_length = sizeof(*from);
    int32_t n = FreeRTOS_recvfrom(s, buffer, length, 0, from, &from_length);
    return n > 0 ? (int)n : -1;
}

inline void send_datagram(socket_t s, const char* data, size_t length, const sockaddr_in& to)
{
    FreeRTOS_sendto(s, data, length, 0, &to, sizeof(to));
}

// FreeRTOS-Plus-TCP answers no datagram to a port nothing listens on.
inline bool refusal_is_told()
{
    return false;
}

// The loopback's end-point asks 127.0.0.1, as the suite's runner sets it, and
// a name server of the tests' is there while it lives, which says each name it
// is asked doesn't exist.
struct unknown_names {
    socket_t sock = no_socket;
    std::atomic<bool> stop{false};
    test_tasks::thread thread;

    unknown_names() {
        uint16_t port = 0;
        sock = bound_datagram_socket(53, &port);
        if (sock != no_socket) {
            thread = test_tasks::thread([this] { serve(); });
        }
    }
    ~unknown_names() {
        if (thread.joinable()) {
            stop = true;
            thread.join();
        }
        if (sock != no_socket) {
            close_socket(sock);
        }
    }
    unknown_names(const unknown_names&) = delete;
    unknown_names& operator=(const unknown_names&) = delete;

    void serve() {
        while (!stop) {
            if (wait_readable(sock, 100) <= 0) {
                continue;
            }
            char buffer[512];
            sockaddr_in from;
            int got = receive_datagram(sock, buffer, sizeof(buffer), &from);
            if (got < 4) {
                continue;
            }
            buffer[2] = (char)(buffer[2] | 0x80);
            buffer[3] = (char)((buffer[3] & 0xf0) | 3);
            send_datagram(sock, buffer, (size_t)got, from);
        }
    }
};

} // namespace test_sockets

#elif defined(EBISU_TEST_SOCKET_LWIP)
// lwIP's sockets, as the lwIP port's tests have them, tests/lwip: lwIP runs in
// the program, started by the tests' main(), and the peers are on its loopback
// interface, which reaches nothing else. Its other interface, 10.255.0.1/24,
// drops all it is given.
#include "lwip/opt.h"
#include "lwip/err.h"
#include "lwip/init.h"
#include "lwip/ip_addr.h"
#include "lwip/dns.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "lwip/tcpip.h"
#if LWIP_VERSION_MAJOR < 2
#include "lwip/tcp_impl.h"
#else
#include "lwip/priv/tcp_priv.h"
#endif

#include <stdint.h>
#include <string.h>

#include <atomic>
#include <map>
#include <string>
#include <utility>

#include "test_tasks.h"

namespace test_sockets {

typedef int socket_t;
const socket_t no_socket = -1;
typedef socklen_t address_size_t;
const int send_flags = 0;

// Each connection accepted, by its socket: its ports, the local and the
// remote, as reset_socket() looks the connection up by them.
inline std::map<socket_t, std::pair<u16_t, u16_t>>& accepted_ports(test_tasks::mutex** out_lock)
{
    static test_tasks::mutex lock;
    static std::map<socket_t, std::pair<u16_t, u16_t>> ports;
    *out_lock = &lock;
    return ports;
}

inline void forget_ports(socket_t s)
{
    test_tasks::mutex* lock;
    std::map<socket_t, std::pair<u16_t, u16_t>>& ports = accepted_ports(&lock);
    test_tasks::lock_guard<test_tasks::mutex> guard(*lock);
    ports.erase(s);
}

inline void close_socket(socket_t s)
{
    forget_ports(s);
    lwip_close(s);
}

// With select, which lwIP 1.4 and 2.0 alone have, or poll where 2.1 on is
// built without select, as the port chooses.
inline int wait_readable(socket_t s, int ms)
{
#if LWIP_VERSION_MAJOR < 2 || (LWIP_VERSION_MAJOR == 2 && LWIP_VERSION_MINOR == 0) || \
    LWIP_SOCKET_SELECT
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(s, &readable);
    timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    return lwip_select(s + 1, &readable, nullptr, nullptr, &tv);
#else
    pollfd p;
    p.fd = s;
    p.events = POLLIN;
    p.revents = 0;
    return lwip_poll(&p, 1, ms);
#endif
}

inline void start_sockets()
{
}

// Of IPv6 too where lwIP is built with LWIP_IPV6: ::1.
inline socket_t bound_socket(uint16_t* out_port, bool ipv6 = false, bool listening = true)
{
    if (ipv6) {
#if LWIP_IPV6
        socket_t s = lwip_socket(AF_INET6, SOCK_STREAM, 0);
        if (s == no_socket) {
            return no_socket;
        }
        sockaddr_in6 addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin6_len = sizeof(addr);
        addr.sin6_family = AF_INET6;
        // ip6addr_aton(), as lwIP 2.0 has no lwip_inet_pton().
        ip6_addr_t loopback6;
        socklen_t length = sizeof(addr);
        if (ip6addr_aton("::1", &loopback6) != 1) {
            lwip_close(s);
            return no_socket;
        }
        inet6_addr_from_ip6addr(&addr.sin6_addr, &loopback6);
        if (lwip_bind(s, (sockaddr*)&addr, length) != 0 ||
                (listening && lwip_listen(s, 16) != 0) ||
                lwip_getsockname(s, (sockaddr*)&addr, &length) != 0) {
            lwip_close(s);
            return no_socket;
        }
        *out_port = lwip_ntohs(addr.sin6_port);
        return s;
#else
        return no_socket;
#endif
    }
    socket_t s = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (s == no_socket) {
        return no_socket;
    }
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = lwip_htonl(0x7f000001u);
    socklen_t length = sizeof(addr);
    if (lwip_bind(s, (sockaddr*)&addr, length) != 0 ||
            (listening && lwip_listen(s, 16) != 0) ||
            lwip_getsockname(s, (sockaddr*)&addr, &length) != 0) {
        lwip_close(s);
        return no_socket;
    }
    *out_port = lwip_ntohs(addr.sin_port);
    return s;
}

inline bool send_all(socket_t s, const char* data, size_t length)
{
    while (length > 0) {
        int n = lwip_send(s, data, length, 0);
        if (n <= 0) {
            return false;
        }
        data += n;
        length -= (size_t)n;
    }
    return true;
}

inline socket_t accept_socket(socket_t listener)
{
    socket_t s = lwip_accept(listener, nullptr, nullptr);
    sockaddr_in local;
    sockaddr_in remote;
    socklen_t local_length = sizeof(local);
    socklen_t remote_length = sizeof(remote);
    if (s != no_socket && lwip_getsockname(s, (sockaddr*)&local, &local_length) == 0 &&
            lwip_getpeername(s, (sockaddr*)&remote, &remote_length) == 0) {
        test_tasks::mutex* lock;
        std::map<socket_t, std::pair<u16_t, u16_t>>& ports = accepted_ports(&lock);
        test_tasks::lock_guard<test_tasks::mutex> guard(*lock);
        ports[s] = std::make_pair(lwip_ntohs(local.sin_port), lwip_ntohs(remote.sin_port));
    }
    return s;
}

inline int recv_some(socket_t s, char* buffer, size_t length)
{
    return (int)lwip_recv(s, buffer, length, 0);
}

inline void set_receive_timeout(socket_t s, int seconds)
{
#if LWIP_VERSION_MAJOR < 2 || LWIP_SO_SNDRCVTIMEO_NONSTANDARD
    int ms = seconds * 1000;
    lwip_setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &ms, sizeof(ms));
#else
    timeval tv = { seconds, 0 };
    lwip_setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
}

// Closes s, accepted by accept_socket(), with a reset. lwIP's SO_LINGER at 0
// resets only a connection with data left to send, and lwIP 1.4 has none: the
// connection's pcb is aborted in lwIP's core instead, which sends the RST. It
// is found by the ports it was accepted with: the client may have reset the
// connection first, which then has neither, nor a pcb to abort.
inline void reset_socket(socket_t s)
{
    std::pair<u16_t, u16_t> found(0, 0);
    {
        test_tasks::mutex* lock;
        std::map<socket_t, std::pair<u16_t, u16_t>>& ports = accepted_ports(&lock);
        test_tasks::lock_guard<test_tasks::mutex> guard(*lock);
        auto at = ports.find(s);
        if (at != ports.end()) {
            found = at->second;
            ports.erase(at);
        }
    }
    if (found.first != 0) {
        LOCK_TCPIP_CORE();
        for (tcp_pcb* pcb = tcp_active_pcbs; pcb != nullptr; pcb = pcb->next) {
            if (pcb->local_port == found.first && pcb->remote_port == found.second) {
                tcp_abort(pcb);
                break;
            }
        }
        UNLOCK_TCPIP_CORE();
    }
    lwip_close(s);
}

// A socket of UDP bound to lwIP's 127.0.0.1, at port or one of lwIP's, and
// its port in out_port; no_socket if it couldn't be.
inline socket_t bound_datagram_socket(uint16_t port, uint16_t* out_port)
{
    socket_t s = lwip_socket(AF_INET, SOCK_DGRAM, 0);
    if (s == no_socket) {
        return no_socket;
    }
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = lwip_htons(port);
    addr.sin_addr.s_addr = lwip_htonl(0x7f000001u);
    socklen_t length = sizeof(addr);
    if (lwip_bind(s, (sockaddr*)&addr, length) != 0 ||
            lwip_getsockname(s, (sockaddr*)&addr, &length) != 0) {
        lwip_close(s);
        return no_socket;
    }
    *out_port = lwip_ntohs(addr.sin_port);
    return s;
}

inline int receive_datagram(socket_t s, char* buffer, size_t length, sockaddr_in* from)
{
    socklen_t from_length = sizeof(*from);
    return (int)lwip_recvfrom(s, buffer, length, 0, (sockaddr*)from, &from_length);
}

inline void send_datagram(socket_t s, const char* data, size_t length, const sockaddr_in& to)
{
    lwip_sendto(s, data, length, 0, (const sockaddr*)&to, sizeof(to));
}

// Whether a port nothing listens on is said to refuse: lwIP isn't told.
inline bool refusal_is_told()
{
    return false;
}

// While it lives, a name server of the tests' that says each name it is asked
// doesn't exist, on lwIP's 127.0.0.1:53, set as lwIP's: lwIP 1.4's DNS client
// asks none without one, and fails LWIP_ASSERT("dns server has no IP address
// set").
struct unknown_names {
    socket_t sock = no_socket;
    std::atomic<bool> stop{false};
    test_tasks::thread thread;

    unknown_names() {
        sock = lwip_socket(AF_INET, SOCK_DGRAM, 0);
        sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port = lwip_htons(53);
        addr.sin_addr.s_addr = lwip_htonl(0x7f000001u);
        if (sock == no_socket || lwip_bind(sock, (sockaddr*)&addr, sizeof(addr)) != 0) {
            return;
        }
        set_server("127.0.0.1");
        thread = test_tasks::thread([this] { serve(); });
    }
    ~unknown_names() {
        if (thread.joinable()) {
            stop = true;
            thread.join();
            set_server(nullptr);
        }
        if (sock != no_socket) {
            lwip_close(sock);
        }
    }
    unknown_names(const unknown_names&) = delete;
    unknown_names& operator=(const unknown_names&) = delete;

    static void set_server(const char* address) {
        ip_addr_t addr;
        if (address != nullptr) {
            ipaddr_aton(address, &addr);
        }
        LOCK_TCPIP_CORE();
        dns_setserver(0, address != nullptr ? &addr : nullptr);
        UNLOCK_TCPIP_CORE();
    }

    // Each query, back as its response, with the name not found.
    void serve() {
        while (!stop) {
            if (wait_readable(sock, 100) <= 0) {
                continue;
            }
            char buffer[512];
            sockaddr_in from;
            socklen_t length = sizeof(from);
            int got = (int)lwip_recvfrom(sock, buffer, sizeof(buffer), 0, (sockaddr*)&from,
                    &length);
            if (got < 4) {
                continue;
            }
            buffer[2] = (char)(buffer[2] | 0x80);
            buffer[3] = (char)((buffer[3] & 0xf0) | 3);
            lwip_sendto(sock, buffer, (size_t)got, 0, (sockaddr*)&from, length);
        }
    }
};

// What doesn't answer: a host on the interface of the tests' that drops all it
// is given, as lwIP's listeners have no queue to fill.
struct unanswered_port {
    const char* host = "10.255.0.2";
    uint16_t port = 80;
    bool ready() const { return true; }
    void end() {}
};

} // namespace test_sockets

#else // the system's sockets

#ifdef _WIN32
// Before windows.h, which the ports' headers include.
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <stdint.h>
#include <string.h>

namespace test_sockets {

#ifdef _WIN32
typedef SOCKET socket_t;
const socket_t no_socket = INVALID_SOCKET;
typedef int address_size_t;
const int send_flags = 0;

inline void close_socket(socket_t s)
{
    closesocket(s);
}

// Whether s is readable within ms: more than 0 if it is.
inline int wait_readable(socket_t s, int ms)
{
    WSAPOLLFD p = { s, POLLRDNORM, 0 };
    return WSAPoll(&p, 1, ms);
}

// Winsock, started once, as an application starts it for the port's socket.
inline void start_sockets()
{
    static struct Winsock {
        Winsock() {
            WSADATA data;
            WSAStartup(MAKEWORD(2, 2), &data);
        }
        ~Winsock() { WSACleanup(); }
    } winsock;
}
#else
typedef int socket_t;
const socket_t no_socket = -1;
typedef socklen_t address_size_t;
const int send_flags = MSG_NOSIGNAL;

inline void close_socket(socket_t s)
{
    close(s);
}

inline int wait_readable(socket_t s, int ms)
{
    pollfd p = { s, POLLIN, 0 };
    return poll(&p, 1, ms);
}

inline void start_sockets()
{
}
#endif

// A socket of TCP bound to the loopback, 127.0.0.1 or ::1, listening unless
// not to, and its port in out_port; no_socket if it couldn't be. One that
// doesn't listen holds a port that refuses connections.
inline socket_t bound_socket(uint16_t* out_port, bool ipv6 = false, bool listening = true)
{
    start_sockets();
    socket_t s = socket(ipv6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
    if (s == no_socket) {
        return no_socket;
    }
    sockaddr_storage addr;
    memset(&addr, 0, sizeof(addr));
    address_size_t length;
    if (ipv6) {
        sockaddr_in6* in6 = (sockaddr_in6*)&addr;
        in6->sin6_family = AF_INET6;
        in6->sin6_addr = in6addr_loopback;
        length = sizeof(*in6);
    } else {
        sockaddr_in* in = (sockaddr_in*)&addr;
        in->sin_family = AF_INET;
        in->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        length = sizeof(*in);
    }
    if (bind(s, (sockaddr*)&addr, length) != 0 || (listening && listen(s, 16) != 0) ||
            getsockname(s, (sockaddr*)&addr, &length) != 0) {
        close_socket(s);
        return no_socket;
    }
    *out_port = ntohs(ipv6 ? ((sockaddr_in6*)&addr)->sin6_port : ((sockaddr_in*)&addr)->sin_port);
    return s;
}

// Writes data whole: false if the connection failed first.
inline bool send_all(socket_t s, const char* data, size_t length)
{
    while (length > 0) {
        auto n = send(s, data, (int)length, send_flags);
        if (n <= 0) {
            return false;
        }
        data += n;
        length -= (size_t)n;
    }
    return true;
}

// A port of the loopback that doesn't answer a connection, as no address
// outside can be relied on not to: a router may answer a SYN, to TEST-NET-1
// for one, with an ICMP unreachable, which fails the connect at once. Its
// listener, of a backlog of 0, accepts nothing, and two connections begun to
// it fill its queue, as some systems take one more than the backlog: the
// system then drops the SYN of the next, as it does for a full queue. end()
// closes the port, which then refuses what comes.
struct unanswered_port {
    socket_t listener = no_socket;
    socket_t fillers[2] = { no_socket, no_socket };
    const char* host = "127.0.0.1";
    uint16_t port = 0;

    unanswered_port() {
        listener = bound_socket(&port, false, false);
        if (listener == no_socket || listen(listener, 0) != 0) {
            end();
            return;
        }
        sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(port);
        for (socket_t& filler : fillers) {
            filler = socket(AF_INET, SOCK_STREAM, 0);
            if (filler == no_socket) {
                end();
                return;
            }
            // Without waiting: the second may never connect.
#ifdef _WIN32
            u_long nonblocking = 1;
            ioctlsocket(filler, FIONBIO, &nonblocking);
#else
            fcntl(filler, F_SETFL, fcntl(filler, F_GETFL, 0) | O_NONBLOCK);
#endif
            connect(filler, (sockaddr*)&addr, sizeof(addr));
        }
    }
    ~unanswered_port() { end(); }
    unanswered_port(const unanswered_port&) = delete;
    unanswered_port& operator=(const unanswered_port&) = delete;

    // Whether it was made: a port that doesn't answer.
    bool ready() const { return listener != no_socket; }

    void end() {
        for (socket_t& filler : fillers) {
            if (filler != no_socket) {
                close_socket(filler);
                filler = no_socket;
            }
        }
        if (listener != no_socket) {
            close_socket(listener);
            listener = no_socket;
        }
    }
};

// A socket of UDP bound to the loopback's 127.0.0.1, at port or one the system
// picks, and its port in out_port; no_socket if it couldn't be.
inline socket_t bound_datagram_socket(uint16_t port, uint16_t* out_port)
{
    start_sockets();
    socket_t s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == no_socket) {
        return no_socket;
    }
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address_size_t length = sizeof(addr);
    if (bind(s, (sockaddr*)&addr, length) != 0 ||
            getsockname(s, (sockaddr*)&addr, &length) != 0) {
        close_socket(s);
        return no_socket;
    }
    *out_port = ntohs(addr.sin_port);
    return s;
}

inline int receive_datagram(socket_t s, char* buffer, size_t length, sockaddr_in* from)
{
    address_size_t from_length = sizeof(*from);
    return (int)recvfrom(s, buffer, (int)length, 0, (sockaddr*)from, &from_length);
}

inline void send_datagram(socket_t s, const char* data, size_t length, const sockaddr_in& to)
{
    sendto(s, data, (int)length, 0, (const sockaddr*)&to, sizeof(to));
}

// Whether a port nothing listens on is said to refuse, as ICMP's port
// unreachable says: wine doesn't tell it.
inline bool refusal_is_told()
{
#ifdef _WIN32
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    return ntdll == nullptr || GetProcAddress(ntdll, "wine_get_version") == nullptr;
#else
    return true;
#endif
}

// The system's own lookups say a name that doesn't exist is so. Of a
// constructor of its own, so that one kept for its lifetime alone isn't taken
// for unused.
struct unknown_names {
    unknown_names() {}
};

// A connection the listener has, or no_socket.
inline socket_t accept_socket(socket_t listener)
{
    return accept(listener, nullptr, nullptr);
}

// One recv(): what it returns.
inline int recv_some(socket_t s, char* buffer, size_t length)
{
    return (int)recv(s, buffer, (int)length, 0);
}

// A receive timeout, so that a read waiting for a client that has gone ends.
inline void set_receive_timeout(socket_t s, int seconds)
{
#ifdef _WIN32
    DWORD ms = (DWORD)seconds * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof(ms));
#else
    timeval tv = { seconds, 0 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif
}

// Closes s with a reset rather than a FIN: a linger of 0.
inline void reset_socket(socket_t s)
{
    linger l;
    l.l_onoff = 1;
    l.l_linger = 0;
    setsockopt(s, SOL_SOCKET, SO_LINGER, (const char*)&l, sizeof(l));
    close_socket(s);
}

} // namespace test_sockets

#endif // the system's sockets

#include <atomic>
#include <string>

#include "test_tasks.h"

namespace test_sockets {

// A query's response, as a name server sends it: the query, with QR set and
// the name not found.
inline std::string response_to(const std::string& query)
{
    std::string response = query;
    if (response.size() >= 4) {
        response[2] = (char)(response[2] | 0x80);
        response[3] = (char)((response[3] & 0xf0) | 3);
    }
    return response;
}

// A name server on the loopback's 127.0.0.1, the system's or lwIP's, on a port
// of its own, or at the one given, as lwIP's DNS client asks port 53, which
// answers each query as its mode says, from a thread of its own.
struct name_server {
    enum mode_t {
        ANSWER,          // the response
        NOISE_FIRST,     // a datagram that isn't it, then the response
        LATE_NOISE,      // a datagram that isn't it, 700 ms after, and nothing else
        FROM_ELSEWHERE,  // the response, from another port
        SILENT           // nothing
    };

    socket_t sock = no_socket;
    socket_t other = no_socket;
    uint16_t port = 0;
    mode_t mode;
    std::atomic<bool> stop{false};
    std::atomic<int> queries{0};
    std::string last_query;
    test_tasks::thread thread;

    explicit name_server(mode_t m, uint16_t at = 0) : mode(m) {
        uint16_t unused = 0;
        sock = bound_datagram_socket(at, &port);
        other = bound_datagram_socket(0, &unused);
        if (sock != no_socket && other != no_socket) {
            thread = test_tasks::thread([this] { serve(); });
        }
    }
    ~name_server() {
        stop = true;
        if (thread.joinable()) {
            thread.join();
        }
        if (other != no_socket) {
            close_socket(other);
        }
        if (sock != no_socket) {
            close_socket(sock);
        }
    }
    name_server(const name_server&) = delete;
    name_server& operator=(const name_server&) = delete;

    bool ready() const { return thread.joinable(); }

    void serve() {
        while (!stop) {
            if (wait_readable(sock, 50) <= 0) {
                continue;
            }
            char buffer[512];
            sockaddr_in from;
            int got = receive_datagram(sock, buffer, sizeof(buffer), &from);
            if (got <= 0) {
                continue;
            }
            const std::string query(buffer, (size_t)got);
            last_query = query;
            ++queries;
            const std::string response = response_to(query);
            switch (mode) {
                case ANSWER:
                    send_datagram(sock, response.data(), response.size(), from);
                    break;
                case NOISE_FIRST:
                    send_datagram(sock, "noise", 5, from);
                    send_datagram(sock, response.data(), response.size(), from);
                    break;
                case LATE_NOISE: {
                    // By the clock, rather than in so many sleeps, each of
                    // which may take longer than asked: on Windows, 15.6 ms
                    // for 10, which put the noise past a second.
                    const auto when = test_tasks::steady_clock::now() +
                        std::chrono::milliseconds(700);
                    while (!stop && test_tasks::steady_clock::now() < when) {
                        test_tasks::sleep_ms(10);
                    }
                    send_datagram(sock, "noise", 5, from);
                    break;
                }
                case FROM_ELSEWHERE:
                    send_datagram(other, response.data(), response.size(), from);
                    break;
                case SILENT:
                    break;
            }
        }
    }
};

// A port of the loopback's 127.0.0.1 that refuses TCP connections for as long
// as this lives: one bound and not listening, which nothing else can take
// meanwhile. s is no_socket if the port couldn't be had.
struct refusing_port {
    uint16_t port = 0;
    socket_t s;
    refusing_port() : s(bound_socket(&port, false, false)) {}
    ~refusing_port() {
        if (s != no_socket) {
            close_socket(s);
        }
    }
    refusing_port(const refusing_port&) = delete;
    refusing_port& operator=(const refusing_port&) = delete;
};

// A port of the loopback's 127.0.0.1 nothing listens on, for UDP: one just
// bound and let go.
inline uint16_t unused_datagram_port()
{
    uint16_t port = 0;
    socket_t s = bound_datagram_socket(0, &port);
    if (s != no_socket) {
        close_socket(s);
    }
    return port;
}

// The connect timeout, in seconds, of a socket that looks up a name that
// doesn't exist, ebisu-test.invalid, and has to fail for the resolver's
// answer, not for the time. The system's resolver answers within it even
// after it lost a query or two: glibc's asks again 5 seconds after, and gives
// up, with an error of its own, after its second attempt, for each name it
// tries, a runner's search domain too. 5 seconds failed as TIMEOUT on a
// runner whose name server lost one query.
const unsigned int lookup_timeout = 30;

} // namespace test_sockets

#endif // EBISU_TEST_SOCKETS_H
