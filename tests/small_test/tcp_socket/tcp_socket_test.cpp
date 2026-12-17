// platform's sockets of plain TCP, against servers of the test's own on
// 127.0.0.1: the POSIX port's, and on Windows the Win32 port's. The two take
// the same tests, and differ in their error codes and in how they wait.
//
// Their lookups are the TLS ports' code, which the OpenSSL port's suite and the
// Schannel port's test hold back and let through: these only look up a name
// that doesn't resolve.

#include "catch_amalgamated.hpp"
#include "test_callbacks.h"
#include "test_sockets.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <ebisu_win32.h>
#else
#include <ebisu_posix.h>
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <signal.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace test_sockets;
using test_tasks::elapsed_ms;

#ifdef _WIN32
typedef ebisu_win32_tcp_socket_t tcp_socket_t;
const long REFUSED = WSAECONNREFUSED;

void tcp_socket_init(tcp_socket_t* sock, unsigned int to_recv, unsigned int to_send)
{
    ebisu_win32_tcp_socket_init(sock, to_recv, to_send);
}

void set_connect_timeout(tcp_socket_t* sock, unsigned int seconds)
{
    ebisu_win32_tcp_socket_set_connect_timeout(sock, seconds);
}

void set_logger(tcp_socket_t* sock, ebisu_logger_t* logger)
{
    ebisu_win32_tcp_socket_set_logger(sock, logger);
}

void set_keepalive(tcp_socket_t* sock, unsigned int idle_s, unsigned int interval_s,
        unsigned int count)
{
    ebisu_win32_tcp_socket_set_keepalive(sock, idle_s, interval_s, count);
}

void set_nodelay(tcp_socket_t* sock, bool nodelay)
{
    ebisu_win32_tcp_socket_set_nodelay(sock, nodelay);
}

void set_setup(tcp_socket_t* sock, ebisu_socket_setup_t setup, void* userdata)
{
    ebisu_win32_tcp_socket_set_setup(sock, setup, userdata);
}

bool tcp_socket_init_options(tcp_socket_t* sock, const ebisu_socket_options_t* options)
{
    return ebisu_win32_tcp_socket_init_options(sock, options);
}

// Sets an option of the socket's, which a setup callback is given.
bool set_option(socket_t fd, int level, int name, int value)
{
    DWORD v = (DWORD)value;
    return setsockopt(fd, level, name, (const char*)&v, sizeof(v)) == 0;
}

socket_t fd_of(const tcp_socket_t* sock)
{
    return (SOCKET)sock->socket;
}

// An option's value, as getsockopt() gives it, or -1 if it gives none.
long option_of(socket_t fd, int level, int name)
{
    DWORD value = 0;
    int len = sizeof(value);
    if (getsockopt(fd, level, name, (char*)&value, &len) != 0) {
        return -1;
    }
    return (long)value;
}

// How a peer that has gone makes a send or a receive fail.
bool is_gone(long detail)
{
    return detail == WSAECONNRESET || detail == WSAECONNABORTED;
}
#else
typedef ebisu_posix_tcp_socket_t tcp_socket_t;
const long REFUSED = ECONNREFUSED;

void tcp_socket_init(tcp_socket_t* sock, unsigned int to_recv, unsigned int to_send)
{
    ebisu_posix_tcp_socket_init(sock, to_recv, to_send);
}

void set_connect_timeout(tcp_socket_t* sock, unsigned int seconds)
{
    ebisu_posix_tcp_socket_set_connect_timeout(sock, seconds);
}

void set_logger(tcp_socket_t* sock, ebisu_logger_t* logger)
{
    ebisu_posix_tcp_socket_set_logger(sock, logger);
}

void set_keepalive(tcp_socket_t* sock, unsigned int idle_s, unsigned int interval_s,
        unsigned int count)
{
    ebisu_posix_tcp_socket_set_keepalive(sock, idle_s, interval_s, count);
}

void set_nodelay(tcp_socket_t* sock, bool nodelay)
{
    ebisu_posix_tcp_socket_set_nodelay(sock, nodelay);
}

void set_setup(tcp_socket_t* sock, ebisu_socket_setup_t setup, void* userdata)
{
    ebisu_posix_tcp_socket_set_setup(sock, setup, userdata);
}

bool tcp_socket_init_options(tcp_socket_t* sock, const ebisu_socket_options_t* options)
{
    return ebisu_posix_tcp_socket_init_options(sock, options);
}

bool set_option(socket_t fd, int level, int name, int value)
{
    return setsockopt(fd, level, name, &value, sizeof(value)) == 0;
}

socket_t fd_of(const tcp_socket_t* sock)
{
    return sock->socket;
}

// An option's value, as getsockopt() gives it, or -1 if it gives none.
long option_of(socket_t fd, int level, int name)
{
    int value = 0;
    socklen_t len = sizeof(value);
    if (getsockopt(fd, level, name, &value, &len) != 0) {
        return -1;
    }
    return value;
}

bool is_gone(long detail)
{
    return detail == ECONNRESET || detail == EPIPE;
}
#endif

sockaddr_in loopback(uint16_t port)
{
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    return addr;
}

// A server on 127.0.0.1, at a port of its own, for one connection, on
// test_sockets.h's sockets.
struct Server {
    uint16_t port = 0;
    socket_t listener;
    socket_t peer = no_socket;

    Server() : listener(bound_socket(&port)) {
        REQUIRE( listener != no_socket );
    }

    ~Server() {
        if (peer != no_socket) {
            close_socket(peer);
        }
        close_socket(listener);
    }

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Takes the connection the socket made, which the backlog kept.
    void accept_one() {
        peer = accept_socket(listener);
        REQUIRE( peer != no_socket );
    }

    void send_text(const std::string& text) {
        REQUIRE( send_all(peer, text.data(), text.size()) );
    }

    // As much as length, or less if the connection ends first.
    std::string receive(size_t length) {
        std::string got;
        while (got.size() < length) {
            char buffer[256];
            int received = recv_some(peer, buffer, sizeof(buffer));
            if (received <= 0) {
                break;
            }
            got.append(buffer, (size_t)received);
        }
        return got;
    }

    // The end of the stream.
    void close_peer() {
        close_socket(peer);
        peer = no_socket;
    }

    // Waits for the connection to have something to read.
    void wait_readable() {
        REQUIRE( test_sockets::wait_readable(peer, 5000) == 1 );
    }

    // A reset, of a connection the socket has sent something on: closed with
    // SO_LINGER's timeout at 0, which sends RST, or where that can't be set,
    // as under qemu-arm, closed with what was sent unread, which sends RST
    // too.
    void reset_peer() {
        wait_readable();
        reset_socket(peer);
        peer = no_socket;
    }
};

// The socket, connected to a server that took the connection.
struct Connected {
    Server server;
    tcp_socket_t sock;
    const ebisu_socket_ops_t* ops;

    explicit Connected(unsigned int to_recv = 1, unsigned int to_send = 5) {
        tcp_socket_init(&sock, to_recv, to_send);
        ops = sock.base.ops;
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
        server.accept_one();
    }

    ~Connected() {
        ops->close(&sock.base);
    }

    std::string receive(size_t length, ebisu_sock_code_t* out_code = nullptr) {
        std::vector<char> buffer(length);
        size_t received = 0;
        ebisu_sock_code_t code = ops->recv(&sock.base, buffer.data(), length, &received);
        if (out_code != nullptr) {
            *out_code = code;
        }
        return std::string(buffer.data(), received);
    }

    ebisu_sock_error_t last_error(long* detail) {
        return ops->last_error(&sock.base, detail);
    }
};

}

// A socket a program the application ran had inherited stayed open in it
// after the socket was closed, and the peer saw no close until the program
// ended.
TEST_CASE( "The plain TCP socket's connection isn't inherited by a program run meanwhile" ) {
    Connected c;
#ifdef _WIN32
    DWORD flags = 0;
    REQUIRE( GetHandleInformation((HANDLE)fd_of(&c.sock), &flags) );
    CHECK( (flags & HANDLE_FLAG_INHERIT) == 0 );
#else
    const int flags = fcntl(fd_of(&c.sock), F_GETFD);
    REQUIRE( flags != -1 );
    CHECK( (flags & FD_CLOEXEC) != 0 );
#endif
}

// The MQTT task's socket times out on every idle stretch, and goes on with the
// connection: the timeout says so, and loses nothing.
TEST_CASE( "The plain TCP socket's receive times out, says so, and leaves the connection as it was" ) {
    Connected c(1);
    auto start = std::chrono::steady_clock::now();
    ebisu_sock_code_t code = EBISU_SOCK_OK;
    CHECK( c.receive(16, &code).empty() );
    CHECK( code == EBISU_SOCK_FAIL );
    long ms = elapsed_ms(start);
    CHECK( ms >= 900 );
    CHECK( ms < 5000 );
    CHECK( c.ops->recv_timed_out(&c.sock.base) );
    long detail = -1;
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_TIMEOUT );
    CHECK( detail == 0 );

    c.server.send_text("after");
    CHECK( c.receive(16, &code) == "after" );
    CHECK( code == EBISU_SOCK_OK );
}

TEST_CASE( "The plain TCP socket says a peer reset the connection" ) {
    Connected c;
    size_t sent = 0;
    REQUIRE( c.ops->send(&c.sock.base, "x", 1, &sent) == EBISU_SOCK_OK );
    c.server.reset_peer();
    ebisu_sock_code_t code = EBISU_SOCK_OK;
    CHECK( c.receive(16, &code).empty() );
    REQUIRE( code == EBISU_SOCK_FAIL );
    CHECK_FALSE( c.ops->recv_timed_out(&c.sock.base) );
    long detail = 0;
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_CLOSED );
    CHECK( is_gone(detail) );
}

// Without MSG_NOSIGNAL or SO_NOSIGPIPE, a send to a peer that has gone raises
// SIGPIPE, which ends the program: this one doesn't ignore it. On Linux the
// send that finds the reset fails with ECONNRESET, and the next with EPIPE,
// which is the one that raises it.
TEST_CASE( "The plain TCP socket's send to a peer that has gone fails" ) {
    Connected c;
    size_t sent = 0;
    REQUIRE( c.ops->send(&c.sock.base, "x", 1, &sent) == EBISU_SOCK_OK );
    c.server.reset_peer();
    const std::string data(1024, 'x');
    ebisu_sock_code_t code = EBISU_SOCK_OK;
    // The first send may go before the reset has arrived.
    for (int i = 0; i < 100 && code == EBISU_SOCK_OK; ++i) {
        code = c.ops->send(&c.sock.base, data.data(), data.size(), &sent);
    }
    REQUIRE( code == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_CLOSED );
    CHECK( is_gone(detail) );

    CHECK( c.ops->send(&c.sock.base, data.data(), data.size(), &sent) == EBISU_SOCK_FAIL );
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_CLOSED );
}

TEST_CASE( "The plain TCP socket says why it failed to connect" ) {
    start_sockets();
    tcp_socket_t sock;
    tcp_socket_init(&sock, 5, 5);
    const ebisu_socket_ops_t* ops = sock.base.ops;
    long detail = -1;

    SECTION("a host that doesn't resolve, with the resolver's error") {
        for (unsigned int timeout : { test_sockets::lookup_timeout, 0u }) {
            INFO( "connect timeout " << timeout );
            set_connect_timeout(&sock, timeout);
            REQUIRE( ops->connect(&sock.base, "ebisu-test.invalid", 1883) == EBISU_SOCK_FAIL );
            CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_DNS );
            CHECK( detail != 0 );
        }
    }

}

TEST_CASE( "The plain TCP socket says why it failed to its logger" ) {
    start_sockets();
    test_callbacks::LoggerCtx logs;
    tcp_socket_t sock;
    tcp_socket_init(&sock, 5, 5);
    set_logger(&sock, logs.get());
    const ebisu_socket_ops_t* ops = sock.base.ops;

    SECTION("a host that doesn't resolve") {
        REQUIRE( ops->connect(&sock.base, "ebisu-test.invalid", 1883) == EBISU_SOCK_FAIL );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_ERROR );
        CHECK( logs.mentions("failed to look up ebisu-test.invalid") );
#endif
    }

    SECTION("an address that refuses") {
        refusing_port refusing;
        REQUIRE( refusing.s != no_socket );
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", refusing.port) == EBISU_SOCK_FAIL );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_ERROR );
        CHECK( logs.mentions("failed to connect to 127.0.0.1") );
#endif
    }

    SECTION("but not a receive that times out, which is routine") {
        Server server;
        tcp_socket_init(&sock, 1, 5);
        set_logger(&sock, logs.get());
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
        server.accept_one();
        char buffer[16];
        size_t received = 0;
        REQUIRE( ops->recv(&sock.base, buffer, sizeof(buffer), &received) == EBISU_SOCK_FAIL );
        CHECK( ops->recv_timed_out(&sock.base) );
        CHECK( logs.lines.empty() );
        ops->close(&sock.base);
    }
}

// For a connection held for hours, with a request now and then: keepalive
// notices a peer that has gone while the connection is idle, and TCP_NODELAY
// sends a request in two pieces without waiting for the first's ACK.
TEST_CASE( "The plain TCP socket checks an idle connection, and sends at once, when asked" ) {
    start_sockets();
    test_callbacks::LoggerCtx logs;
    Server server;
    tcp_socket_t sock;
    tcp_socket_init(&sock, 5, 5);
    set_logger(&sock, logs.get());
    const ebisu_socket_ops_t* ops = sock.base.ops;
    auto connect = [&] {
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
        if (server.peer != no_socket) {
            server.close_peer();
        }
        server.accept_one();
        return fd_of(&sock);
    };
#if defined(TCP_KEEPIDLE)
    const int idle_option = TCP_KEEPIDLE;
#elif defined(TCP_KEEPALIVE)
    const int idle_option = TCP_KEEPALIVE;
#endif
    // What a socket has without them.
    socket_t fresh = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE( fresh != no_socket );
    const long system_interval = option_of(fresh, IPPROTO_TCP, TCP_KEEPINTVL);
    const long system_count = option_of(fresh, IPPROTO_TCP, TCP_KEEPCNT);
    close_socket(fresh);

    SECTION("neither, as it starts") {
        socket_t fd = connect();
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) == 0 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) == 0 );
    }
    SECTION("both, from the next connect") {
        socket_t fd = connect();
        set_keepalive(&sock, 30, 5, 4);
        set_nodelay(&sock, true);
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) == 0 );
        REQUIRE( ops->close(&sock.base) == EBISU_SOCK_OK );

        fd = connect();
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) != 0 );
        CHECK( option_of(fd, IPPROTO_TCP, idle_option) == 30 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPINTVL) == 5 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPCNT) == 4 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) != 0 );
        size_t sent = 0;
        REQUIRE( ops->send(&sock.base, "ping", 4, &sent) == EBISU_SOCK_OK );
        CHECK( server.receive(4) == "ping" );
        CHECK( logs.lines.empty() );

        SECTION("and neither again, once off") {
            REQUIRE( ops->close(&sock.base) == EBISU_SOCK_OK );
            set_keepalive(&sock, 0, 5, 4);
            set_nodelay(&sock, false);
            fd = connect();
            CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) == 0 );
            CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) == 0 );
        }
    }
    SECTION("keepalive with the system's interval and count") {
        set_keepalive(&sock, 60, 0, 0);
        socket_t fd = connect();
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) != 0 );
        CHECK( option_of(fd, IPPROTO_TCP, idle_option) == 60 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPINTVL) == system_interval );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPCNT) == system_count );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) == 0 );
    }
#ifdef __linux__
    SECTION("a value the system refuses is said, and the connection made without it") {
        // Linux takes a count of 127 at most.
        set_keepalive(&sock, 30, 5, 200);
        socket_t fd = connect();
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) != 0 );
        CHECK( option_of(fd, IPPROTO_TCP, idle_option) == 30 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPCNT) == system_count );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_WARNING );
        CHECK( logs.mentions("failed to set TCP_KEEPCNT to 200") );
#endif
    }
#endif
}

namespace {

// The families "localhost" is looked up as, in the order the sockets' lookup
// gives them, with the same hints.
std::vector<int> localhost_families()
{
    start_sockets();
    addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* result = nullptr;
    std::vector<int> families;
    if (getaddrinfo("localhost", "80", &hints, &result) != 0) {
        return families;
    }
    for (addrinfo* ai = result; ai != nullptr; ai = ai->ai_next) {
        families.push_back(ai->ai_family);
    }
    freeaddrinfo(result);
    return families;
}

// A server on the loopback address of a family, 127.0.0.1 or ::1, at a port,
// or at one of its own with port 0, which may be taken already.
struct FamilyServer {
    socket_t listener;
    uint16_t port;

    FamilyServer(int family, uint16_t at) : listener(no_socket), port(0) {
        listener = socket(family, SOCK_STREAM, 0);
        if (listener == no_socket) {
            return;
        }
        int on = 1;
        setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, (const char*)&on, sizeof(on));
        sockaddr_storage addr;
        memset(&addr, 0, sizeof(addr));
        socklen_t len;
        if (family == AF_INET6) {
            // Only ::1, and not 127.0.0.1 as well, as a mapped address.
            setsockopt(listener, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&on, sizeof(on));
            sockaddr_in6* in6 = (sockaddr_in6*)&addr;
            in6->sin6_family = AF_INET6;
            in6->sin6_addr = in6addr_loopback;
            in6->sin6_port = htons(at);
            len = sizeof(*in6);
        } else {
            sockaddr_in in4 = loopback(at);
            memcpy(&addr, &in4, sizeof(in4));
            len = sizeof(in4);
        }
        if (bind(listener, (sockaddr*)&addr, len) != 0 || listen(listener, 4) != 0 ||
                getsockname(listener, (sockaddr*)&addr, &len) != 0) {
            close_socket(listener);
            listener = no_socket;
            return;
        }
        port = ntohs(family == AF_INET6 ?
                ((sockaddr_in6*)&addr)->sin6_port : ((sockaddr_in*)&addr)->sin_port);
    }

    ~FamilyServer() {
        if (listener != no_socket) {
            close_socket(listener);
        }
    }

    // Whether a connection is waiting, which it takes and closes.
    bool took_one() {
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(listener, &readable);
        timeval timeout = { 1, 0 };
        if (select((int)listener + 1, &readable, nullptr, nullptr, &timeout) != 1) {
            return false;
        }
        socket_t peer = accept(listener, nullptr, nullptr);
        if (peer == no_socket) {
            return false;
        }
        close_socket(peer);
        return true;
    }
};

}

// A server whose addresses don't share their TLS sessions resumes one only on
// the address that made it, and a lookup can give the addresses in another
// order each time, so that the next connection went where no session could be
// resumed. The socket now tries the address it last connected to first, while
// the host still has it.
TEST_CASE( "The plain TCP socket connects again to the address it last connected to" ) {
    std::vector<int> families = localhost_families();
    if (families.size() != 2 || families[0] == families[1]) {
        SKIP( "localhost isn't 127.0.0.1 and ::1 here, which this needs" );
    }
    // The second address, the only one listening at first, so that the first
    // connection goes there once the first address refuses.
    std::unique_ptr<FamilyServer> second(new FamilyServer(families[1], 0));
    if (second->listener == no_socket) {
        SKIP( "no server could listen on localhost's second address here" );
    }
    const uint16_t port = second->port;
    tcp_socket_t sock;
    tcp_socket_init(&sock, 1, 5);
    const ebisu_socket_ops_t* ops = sock.base.ops;

    REQUIRE( ops->connect(&sock.base, "localhost", port) == EBISU_SOCK_OK );
    CHECK( second->took_one() );
    ops->close(&sock.base);

    std::unique_ptr<FamilyServer> first(new FamilyServer(families[0], port));
    if (first->listener == no_socket) {
        SKIP( "no server could listen on localhost's first address at the same port" );
    }

    SECTION("the same address, though the lookup gives another first") {
        for (int i = 0; i < 3; ++i) {
            INFO( "connection " << i );
            REQUIRE( ops->connect(&sock.base, "localhost", port) == EBISU_SOCK_OK );
            CHECK( second->took_one() );
            CHECK_FALSE( first->took_one() );
            ops->close(&sock.base);
        }
    }

    SECTION("another address once that one refuses, and then that one") {
        second.reset();
        REQUIRE( ops->connect(&sock.base, "localhost", port) == EBISU_SOCK_OK );
        CHECK( first->took_one() );
        ops->close(&sock.base);

        second.reset(new FamilyServer(families[1], port));
        REQUIRE( second->listener != no_socket );
        REQUIRE( ops->connect(&sock.base, "localhost", port) == EBISU_SOCK_OK );
        CHECK( first->took_one() );
        CHECK_FALSE( second->took_one() );
        ops->close(&sock.base);
    }

    SECTION("the lookup's first, for a host without that address") {
        REQUIRE( ops->connect(&sock.base, families[0] == AF_INET6 ? "::1" : "127.0.0.1",
                    port) == EBISU_SOCK_OK );
        CHECK( first->took_one() );
        CHECK_FALSE( second->took_one() );
        ops->close(&sock.base);
    }
}


namespace {

// What a setup callback was given, each time, and what it answers.
struct Setups {
    struct Call {
        ebisu_socket_stage_t stage;
        std::string host;
        uint16_t port;
        socket_t native;
        int family;
        size_t address_size;
    };
    std::vector<Call> calls;
    bool answer = true;

    // Records the call, and turns SO_KEEPALIVE on, which the socket sets only
    // when asked to: so it shows on the connection.
    static bool setup(const ebisu_socket_setup_info_t* info, void* userdata) {
        Setups* setups = static_cast<Setups*>(userdata);
        const socket_t native = *static_cast<const socket_t*>(info->native);
        Call call = {
            info->stage, info->host, info->port, native,
            static_cast<const sockaddr*>(info->address)->sa_family, info->address_size
        };
        setups->calls.push_back(call);
        set_option(native, SOL_SOCKET, SO_KEEPALIVE, 1);
        return setups->answer;
    }
};

bool other_setup(const ebisu_socket_setup_info_t*, void*)
{
    return true;
}

#ifdef __linux__
// How many file descriptors the process has open.
size_t open_fds()
{
    size_t n = 0;
    DIR* dir = opendir("/proc/self/fd");
    if (dir == nullptr) {
        return 0;
    }
    while (readdir(dir) != nullptr) {
        ++n;
    }
    closedir(dir);
    return n;
}
#endif

}

// Code that sets its sockets up from options names none of a port's setters:
// the options make the socket the setters would.
TEST_CASE( "The plain TCP socket takes its options whole" ) {
    start_sockets();
    test_callbacks::LoggerCtx logs;
    ebisu_socket_options_t options;
    memset(&options, 0xa5, sizeof(options));
    ebisu_socket_options_init(&options);
    int userdata = 0;
    tcp_socket_t sock;
    memset(&sock, 0xa5, sizeof(sock));
    tcp_socket_t set;

    SECTION("none, as the port's init call has them") {
        CHECK( options.to_recv == 0 );
        CHECK( options.to_send == 0 );
        CHECK( options.to_connect == 0 );
        CHECK( options.keepalive_idle == 0 );
        CHECK( options.keepalive_interval == 0 );
        CHECK( options.keepalive_count == 0 );
        CHECK_FALSE( options.nodelay );
        CHECK( options.logger == nullptr );
        CHECK( options.setup == nullptr );
        CHECK( options.setup_userdata == nullptr );
        REQUIRE( tcp_socket_init_options(&sock, &options) );
        tcp_socket_init(&set, 0, 0);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
    }
    SECTION("each, as its setter has it") {
        options.to_recv = 3;
        options.to_send = 4;
        options.to_connect = 7;
        options.keepalive_idle = 30;
        options.keepalive_interval = 5;
        options.keepalive_count = 6;
        options.nodelay = true;
        options.logger = logs.get();
        options.setup = other_setup;
        options.setup_userdata = &userdata;
        REQUIRE( tcp_socket_init_options(&sock, &options) );
        tcp_socket_init(&set, 3, 4);
        set_connect_timeout(&set, 7);
        set_keepalive(&set, 30, 5, 6);
        set_nodelay(&set, true);
        set_logger(&set, logs.get());
        set_setup(&set, other_setup, &userdata);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
        CHECK( logs.lines.empty() );
    }
    SECTION("to_connect 0, as to_send's") {
        options.to_send = 4;
        REQUIRE( tcp_socket_init_options(&sock, &options) );
        tcp_socket_init(&set, 0, 4);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
    }
}

// For what the options don't have, such as binding to an interface: the
// callback sets the socket up before each connection.
TEST_CASE( "The plain TCP socket's setup sets each connection up, or refuses it" ) {
    start_sockets();
    test_callbacks::LoggerCtx logs;
    Setups setups;
    tcp_socket_t sock;
    tcp_socket_init(&sock, 5, 5);
    set_logger(&sock, logs.get());
    set_setup(&sock, Setups::setup, &setups);
    const ebisu_socket_ops_t* ops = sock.base.ops;

    SECTION("before connecting, with the socket then connected") {
        Server server;
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
        server.accept_one();
        REQUIRE( setups.calls.size() == 1 );
        CHECK( setups.calls[0].stage == EBISU_SOCKET_STAGE_TCP );
        CHECK( setups.calls[0].host == "127.0.0.1" );
        CHECK( setups.calls[0].port == server.port );
        CHECK( setups.calls[0].native == fd_of(&sock) );
        CHECK( setups.calls[0].family == AF_INET );
        CHECK( setups.calls[0].address_size == sizeof(sockaddr_in) );
        // What it set stays.
        CHECK( option_of(fd_of(&sock), SOL_SOCKET, SO_KEEPALIVE) != 0 );
        size_t sent = 0;
        REQUIRE( ops->send(&sock.base, "ping", 4, &sent) == EBISU_SOCK_OK );
        CHECK( server.receive(4) == "ping" );
        CHECK( logs.lines.empty() );
        ops->close(&sock.base);

        SECTION("and again for the next") {
            server.close_peer();
            REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
            server.accept_one();
            CHECK( setups.calls.size() == 2 );
            ops->close(&sock.base);
        }
        SECTION("and not once taken away") {
            server.close_peer();
            set_setup(&sock, nullptr, nullptr);
            REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
            server.accept_one();
            CHECK( setups.calls.size() == 1 );
            CHECK( option_of(fd_of(&sock), SOL_SOCKET, SO_KEEPALIVE) == 0 );
            ops->close(&sock.base);
        }
    }
    SECTION("refused, with nothing connected") {
        Server server;
        setups.answer = false;
        long detail = -1;
#ifdef __linux__
        const size_t fds = open_fds();
#endif
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_FAIL );
        CHECK( setups.calls.size() == 1 );
#ifdef __linux__
        // The socket it refused is closed.
        CHECK( open_fds() == fds );
#endif
        CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_SETUP );
        CHECK( detail == 0 );
        CHECK( wait_readable(server.listener, 200) == 0 );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_ERROR );
        CHECK( logs.mentions("the setup refused the connection to 127.0.0.1") );
#endif
    }
    SECTION("for each address tried, until one refuses") {
        std::vector<int> families = localhost_families();
        if (families.size() != 2 || families[0] == families[1]) {
            SKIP( "localhost isn't 127.0.0.1 and ::1 here, which this needs" );
        }
        // The second address listening, so the first refuses the connection.
        FamilyServer second(families[1], 0);
        if (second.listener == no_socket) {
            SKIP( "no server could listen on localhost's second address here" );
        }
        REQUIRE( ops->connect(&sock.base, "localhost", second.port) == EBISU_SOCK_OK );
        CHECK( second.took_one() );
        ops->close(&sock.base);
        REQUIRE( setups.calls.size() == 2 );
        CHECK( setups.calls[0].family == families[0] );
        CHECK( setups.calls[1].family == families[1] );

        // The address it connected to goes first, and refused, is the last.
        setups.calls.clear();
        setups.answer = false;
        REQUIRE( ops->connect(&sock.base, "localhost", second.port) == EBISU_SOCK_FAIL );
        REQUIRE( setups.calls.size() == 1 );
        CHECK( setups.calls[0].family == families[1] );
        long detail = -1;
        CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_SETUP );
        CHECK_FALSE( second.took_one() );
    }
}
