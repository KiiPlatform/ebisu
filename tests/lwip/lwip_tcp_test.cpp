// platform's socket of plain TCP over lwIP's sockets, against servers of the
// test's own, on lwIP's sockets too, on its loopback interface: lwIP runs in
// this process, on a port to POSIX threads, and reaches no other host. An
// interface that drops what it is given stands for an address that doesn't
// answer. See README.md.

#include "lwip_test.h"

namespace {

// The socket, connected to a server that took the connection.
struct Connected {
    Server server;
    ebisu_lwip_tcp_socket_t sock;
    const ebisu_socket_ops_t* ops;

    explicit Connected(unsigned int to_recv = 1, unsigned int to_send = 5) {
        ebisu_lwip_tcp_socket_init(&sock, to_recv, to_send);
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

bool is_gone(long detail)
{
    return detail == ECONNRESET || detail == ENOTCONN || detail == ECONNABORTED ||
        detail == EPIPE;
}

}

TEST_CASE( "The lwIP socket sends and receives over the connection it makes" ) {
    Connected c;
    size_t sent = 0;
    REQUIRE( c.ops->send(&c.sock.base, "hello", 5, &sent) == EBISU_SOCK_OK );
    CHECK( sent == 5 );
    CHECK( c.server.receive(5) == "hello" );
    c.server.send_text("world");
    ebisu_sock_code_t code = EBISU_SOCK_FAIL;
    CHECK( c.receive(16, &code) == "world" );
    CHECK( code == EBISU_SOCK_OK );
    CHECK_FALSE( c.ops->recv_timed_out(&c.sock.base) );

    SECTION("and connects again once closed") {
        REQUIRE( c.ops->close(&c.sock.base) == EBISU_SOCK_OK );
        CHECK( c.sock._socket == -1 );
        Server again;
        REQUIRE( c.ops->connect(&c.sock.base, "127.0.0.1", again.port) == EBISU_SOCK_OK );
        again.accept_one();
        REQUIRE( c.ops->send(&c.sock.base, "again", 5, &sent) == EBISU_SOCK_OK );
        CHECK( again.receive(5) == "again" );
    }
}

TEST_CASE( "The lwIP socket looks a name up, and takes an address as written" ) {
    Server server;
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 5, 5);
    const ebisu_socket_ops_t* ops = sock.base.ops;

    SECTION("a name, which lwIP's DNS client resolves") {
        REQUIRE( ops->connect(&sock.base, "server.test", server.port) == EBISU_SOCK_OK );
    }
    SECTION("an address, without asking") {
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
    }
    server.accept_one();
    size_t sent = 0;
    REQUIRE( ops->send(&sock.base, "named", 5, &sent) == EBISU_SOCK_OK );
    CHECK( server.receive(5) == "named" );
    ops->close(&sock.base);
}

// The tests' lwipopts.h leaves MEMP_NUM_NETDB at lwIP's default: one lookup's
// result at a time, which lwip_getaddrinfo() takes and lwip_freeaddrinfo()
// gives back. With MEMP_MEM_MALLOC, as ESP-IDF builds lwIP, for
// tests/esp32/lwip, the pools are the heap's, whatever their sizes, and
// lookups don't wait for one another's results: the sections that hold one
// for the socket to wait for are left out there.
#if MEMP_NUM_NETDB != 1 && !MEMP_MEM_MALLOC
#error "lwipopts.h has room for more than one lookup's result"
#endif

TEST_CASE( "The lwIP socket's lookup leaves lwIP's one result to other tasks" ) {
    Server server;
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 5, 5);
    const ebisu_socket_ops_t* ops = sock.base.ops;

    SECTION("while it connects") {
        // Another task's socket, connecting to an address that doesn't
        // answer, for its connect timeout.
        ebisu_lwip_tcp_socket_t other;
        ebisu_lwip_tcp_socket_init(&other, 5, 5);
        ebisu_lwip_tcp_socket_set_connect_timeout(&other, 2);
        std::atomic<int> other_code(-1);
        std::thread connecting([&] {
            other_code = other.base.ops->connect(&other.base, SILENT, 1883);
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        auto start = std::chrono::steady_clock::now();
        CHECK( ops->connect(&sock.base, "server.test", server.port) == EBISU_SOCK_OK );
        CHECK( elapsed_ms(start) < 1000 );
        connecting.join();
        CHECK( other_code == EBISU_SOCK_FAIL );
        server.accept_one();
    }

#if !MEMP_MEM_MALLOC
    SECTION("and waits for it while another task's lookup holds it") {
        // Catch's assertions from the test's own thread alone.
        std::atomic<bool> held(false);
        std::atomic<int> looked_up(-1);
        std::thread holding([&] {
            struct addrinfo* results = nullptr;
            looked_up = lwip_getaddrinfo("server.test", "80", nullptr, &results);
            held = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            if (results != nullptr) {
                lwip_freeaddrinfo(results);
            }
        });
        while (!held) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        auto start = std::chrono::steady_clock::now();
        CHECK( ops->connect(&sock.base, "server.test", server.port) == EBISU_SOCK_OK );
        CHECK( elapsed_ms(start) >= 100 );
        holding.join();
        CHECK( looked_up == 0 );
        server.accept_one();
    }

    SECTION("for half a second at the most, and then fails with EAI_MEMORY") {
        // Catch's assertions from the test's own thread alone.
        std::atomic<bool> held(false);
        std::atomic<int> looked_up(-1);
        std::thread holding([&] {
            struct addrinfo* results = nullptr;
            looked_up = lwip_getaddrinfo("server.test", "80", nullptr, &results);
            held = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(3000));
            if (results != nullptr) {
                lwip_freeaddrinfo(results);
            }
        });
        while (!held) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        auto start = std::chrono::steady_clock::now();
        CHECK( ops->connect(&sock.base, "server.test", server.port) == EBISU_SOCK_FAIL );
        long ms = elapsed_ms(start);
        long detail = -1;
        CHECK( ms >= 400 );
        CHECK( ms < 2500 );
        CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_DNS );
        CHECK( detail == EAI_MEMORY );
        holding.join();
        CHECK( looked_up == 0 );
    }
#endif
    ops->close(&sock.base);
}

#if LWIP_IPV6
TEST_CASE( "The lwIP socket connects over IPv6" ) {
    Server server(true);
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 5, 5);
    const ebisu_socket_ops_t* ops = sock.base.ops;
    REQUIRE( ops->connect(&sock.base, "::1", server.port) == EBISU_SOCK_OK );
    server.accept_one();
    size_t sent = 0;
    REQUIRE( ops->send(&sock.base, "six", 3, &sent) == EBISU_SOCK_OK );
    CHECK( server.receive(3) == "six" );
    ops->close(&sock.base);
}
#endif

// The MQTT task's socket times out on every idle stretch, and goes on with the
// connection: the timeout says so, and loses nothing.
TEST_CASE( "The lwIP socket's receive times out, says so, and leaves the connection as it was" ) {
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
    CHECK_FALSE( c.ops->recv_timed_out(&c.sock.base) );
}

TEST_CASE( "The lwIP socket takes a peer's close for the end of the stream" ) {
    Connected c;
    c.server.send_text("last");
    c.server.close_peer();
    ebisu_sock_code_t code = EBISU_SOCK_FAIL;
    CHECK( c.receive(16, &code) == "last" );
    CHECK( code == EBISU_SOCK_OK );
    CHECK( c.receive(16, &code).empty() );
    CHECK( code == EBISU_SOCK_OK );
    // And it stays the end, which recv_wait has at once.
    CHECK( c.receive(16, &code).empty() );
    CHECK( code == EBISU_SOCK_OK );
    CHECK( c.ops->recv_wait(&c.sock.base, 0) );
}

// A read of nothing returns nothing, at once, as a POSIX socket's does, and is
// no end of the stream: what comes after it is read as ever. lwIP fails it.
TEST_CASE( "The lwIP socket's recv of no bytes isn't the end of the stream" ) {
    Connected c;
    char buffer[1];
    size_t received = 1;
    auto start = std::chrono::steady_clock::now();
    CHECK( c.ops->recv(&c.sock.base, buffer, 0, &received) == EBISU_SOCK_OK );
    CHECK( received == 0 );
    // At once, rather than wait for data.
    CHECK( elapsed_ms(start) < 500 );
    c.server.send_text("data");
    ebisu_sock_code_t code = EBISU_SOCK_FAIL;
    CHECK( c.receive(16, &code) == "data" );
    CHECK( code == EBISU_SOCK_OK );
}

TEST_CASE( "The lwIP socket says a peer reset the connection" ) {
    Connected c;
    size_t sent = 0;
    REQUIRE( c.ops->send(&c.sock.base, "x", 1, &sent) == EBISU_SOCK_OK );
    c.server.reset_peer();
    ebisu_sock_code_t code = EBISU_SOCK_OK;
    CHECK( c.receive(16, &code).empty() );
    long detail = 0;
    REQUIRE( code == EBISU_SOCK_FAIL );
    CHECK_FALSE( c.ops->recv_timed_out(&c.sock.base) );
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_CLOSED );
    INFO( "errno " << detail );
    CHECK( is_gone(detail) );
}

// A reset that comes while the receive waits: lwIP 1.4 tells the connection of
// it as it tells it of the peer's close, and its receive took it for the end
// of the stream.
TEST_CASE( "The lwIP socket says a peer reset the connection while it received" ) {
    Connected c(5);
    size_t sent = 0;
    REQUIRE( c.ops->send(&c.sock.base, "x", 1, &sent) == EBISU_SOCK_OK );
    std::thread resetter([&c]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        c.server.reset_peer();
    });
    ebisu_sock_code_t code = EBISU_SOCK_OK;
    std::string got = c.receive(16, &code);
    resetter.join();
    CHECK( got.empty() );
    long detail = 0;
    CHECK( code == EBISU_SOCK_FAIL );
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_CLOSED );
    INFO( "errno " << detail );
    CHECK( is_gone(detail) );
}

TEST_CASE( "The lwIP socket's send to a peer that has gone fails" ) {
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
    INFO( "errno " << detail );
    CHECK( is_gone(detail) );

    CHECK( c.ops->send(&c.sock.base, data.data(), data.size(), &sent) == EBISU_SOCK_FAIL );
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_CLOSED );
}

// lwIP 1.4's SO_SNDTIMEO, run out partway through a write, kept where the
// write had come to: the next write on the connection started there, and it
// and the connection's close failed LWIP_ASSERT("already writing or closing").
TEST_CASE( "The lwIP socket's send that times out says so and leaves a connection that closes" ) {
    // A peer that reads nothing, so that what is sent fills lwIP's buffers,
    // and a send waits.
    Connected c(1, 1);
    const std::string chunk(16 * 1024, 'x');
    ebisu_sock_code_t code = EBISU_SOCK_OK;
    long ms = 0;
    for (int i = 0; i < 64 && code == EBISU_SOCK_OK; ++i) {
        size_t sent = 0;
        auto start = std::chrono::steady_clock::now();
        code = c.ops->send(&c.sock.base, chunk.data(), chunk.size(), &sent);
        ms = elapsed_ms(start);
        if (code == EBISU_SOCK_OK) {
            REQUIRE( sent > 0 );
        }
    }
    REQUIRE( code == EBISU_SOCK_FAIL );
    long detail = 0;
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_TIMEOUT );
    CHECK( ms >= 900 );
    CHECK( ms < 3000 );
    // The next times out as the first did, rather than start where it ended.
    size_t sent = 0;
    CHECK( c.ops->send(&c.sock.base, chunk.data(), chunk.size(), &sent) == EBISU_SOCK_FAIL );
    CHECK( c.last_error(&detail) == EBISU_SOCK_ERROR_TIMEOUT );
    CHECK( c.ops->close(&c.sock.base) == EBISU_SOCK_OK );
}

TEST_CASE( "The lwIP socket's recv_wait waits for something for recv to return" ) {
    Connected c(5);
    REQUIRE( c.ops->recv_wait != nullptr );

    SECTION("for its timeout, with nothing arriving") {
        auto start = std::chrono::steady_clock::now();
        CHECK_FALSE( c.ops->recv_wait(&c.sock.base, 200) );
        long ms = elapsed_ms(start);
        CHECK( ms >= 150 );
        CHECK( ms < 3000 );
    }

    SECTION("not at all, for none") {
        CHECK_FALSE( c.ops->recv_wait(&c.sock.base, 0) );
    }

    SECTION("not for data, which recv then returns") {
        c.server.send_text("data");
        CHECK( c.ops->recv_wait(&c.sock.base, 5000) );
        CHECK( c.receive(16) == "data" );
    }

    SECTION("not for the end of the stream") {
        c.server.close_peer();
        CHECK( c.ops->recv_wait(&c.sock.base, 5000) );
        ebisu_sock_code_t code = EBISU_SOCK_FAIL;
        CHECK( c.receive(16, &code).empty() );
        CHECK( code == EBISU_SOCK_OK );
    }
}

TEST_CASE( "The lwIP socket says why it failed to connect" ) {
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 5, 5);
    const ebisu_socket_ops_t* ops = sock.base.ops;
    long detail = -1;

    SECTION("a host that doesn't resolve, with lwip_getaddrinfo()'s error") {
        // As a name server says, which lwIP 1.4's DNS client needs.
        test_sockets::name_server responder(test_sockets::name_server::ANSWER, 53);
        REQUIRE( responder.ready() );
        Servers servers("127.0.0.1");
        for (unsigned int timeout : { 5u, 0u }) {
            INFO( "connect timeout " << timeout );
            ebisu_lwip_tcp_socket_set_connect_timeout(&sock, timeout);
            REQUIRE( ops->connect(&sock.base, "missing.test", 1883) == EBISU_SOCK_FAIL );
            CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_DNS );
            CHECK( detail == EAI_FAIL );
        }
    }

    SECTION("an address that refuses, with lwIP's errno") {
        test_sockets::refusing_port refusing;
        REQUIRE( refusing.s != test_sockets::no_socket );
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", refusing.port) == EBISU_SOCK_FAIL );
        CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_CONNECT );
        INFO( "errno " << detail );
        // lwIP says a refusal as the reset it is.
        CHECK( detail == ECONNRESET );
    }

    SECTION("an address that doesn't answer within the connect timeout") {
        ebisu_lwip_tcp_socket_set_connect_timeout(&sock, 1);
        auto start = std::chrono::steady_clock::now();
        REQUIRE( ops->connect(&sock.base, SILENT, 1883) == EBISU_SOCK_FAIL );
        long ms = elapsed_ms(start);
        CHECK( ms >= 900 );
        CHECK( ms < 5000 );
        CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_TIMEOUT );
        CHECK( detail == ETIMEDOUT );
        CHECK( sock._socket == -1 );
    }
}

TEST_CASE( "The lwIP socket says why it failed to its logger" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 5, 5);
    ebisu_lwip_tcp_socket_set_logger(&sock, logs.get());
    const ebisu_socket_ops_t* ops = sock.base.ops;

    SECTION("a host that doesn't resolve") {
        test_sockets::name_server responder(test_sockets::name_server::ANSWER, 53);
        REQUIRE( responder.ready() );
        Servers servers("127.0.0.1");
        REQUIRE( ops->connect(&sock.base, "missing.test", 1883) == EBISU_SOCK_FAIL );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_ERROR );
        CHECK( logs.mentions("failed to look up missing.test") );
#endif
    }

    SECTION("an address that refuses") {
        test_sockets::refusing_port refusing;
        REQUIRE( refusing.s != test_sockets::no_socket );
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
        ebisu_lwip_tcp_socket_init(&sock, 1, 5);
        ebisu_lwip_tcp_socket_set_logger(&sock, logs.get());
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
TEST_CASE( "The lwIP socket checks an idle connection, and sends at once, when asked" ) {
    test_callbacks::LoggerCtx logs;
    Server server;
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 5, 5);
    ebisu_lwip_tcp_socket_set_logger(&sock, logs.get());
    const ebisu_socket_ops_t* ops = sock.base.ops;
    auto connect = [&] {
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
        if (server.peer >= 0) {
            server.close_peer();
        }
        server.accept_one();
        return sock._socket;
    };

    SECTION("neither, as it starts") {
        int fd = connect();
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) == 0 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) == 0 );
        CHECK( logs.lines.empty() );
    }
    SECTION("both, from the next connect") {
        int fd = connect();
        ebisu_lwip_tcp_socket_set_keepalive(&sock, 30, 5, 4);
        ebisu_lwip_tcp_socket_set_nodelay(&sock, true);
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) == 0 );
        REQUIRE( ops->close(&sock.base) == EBISU_SOCK_OK );

        fd = connect();
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) != 0 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) != 0 );
#if LWIP_TCP_KEEPALIVE
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPIDLE) == 30 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPINTVL) == 5 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPCNT) == 4 );
        CHECK( logs.lines.empty() );
#elif defined(EBISU_NO_LOG)
        CHECK( logs.lines.empty() );
#else
        // Without LWIP_TCP_KEEPALIVE, lwIP's own idle time, interval and
        // count, which the socket says.
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_WARNING );
        CHECK( logs.mentions("without LWIP_TCP_KEEPALIVE") );
#endif
        size_t sent = 0;
        REQUIRE( ops->send(&sock.base, "ping", 4, &sent) == EBISU_SOCK_OK );
        CHECK( server.receive(4) == "ping" );

        SECTION("and neither again, once off") {
            REQUIRE( ops->close(&sock.base) == EBISU_SOCK_OK );
            ebisu_lwip_tcp_socket_set_keepalive(&sock, 0, 5, 4);
            ebisu_lwip_tcp_socket_set_nodelay(&sock, false);
            fd = connect();
            CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) == 0 );
            CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) == 0 );
        }
    }
#if LWIP_TCP_KEEPALIVE
    SECTION("keepalive with lwIP's interval and count") {
        ebisu_lwip_tcp_socket_set_keepalive(&sock, 60, 0, 0);
        int fd = connect();
        CHECK( option_of(fd, SOL_SOCKET, SO_KEEPALIVE) != 0 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPIDLE) == 60 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPINTVL) == TCP_KEEPINTVL_DEFAULT / 1000 );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_KEEPCNT) == TCP_KEEPCNT_DEFAULT );
        CHECK( option_of(fd, IPPROTO_TCP, TCP_NODELAY) == 0 );
    }
#endif
    ops->close(&sock.base);
}

// A receive timeout as lwIP is built to take it: an int of milliseconds in
// lwIP 1.4, and with LWIP_SO_SNDRCVTIMEO_NONSTANDARD, a struct timeval
// otherwise.
TEST_CASE( "The lwIP socket sets its timeouts as lwIP takes them" ) {
    Server server;
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 7, 3);
    const ebisu_socket_ops_t* ops = sock.base.ops;
    REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
    server.accept_one();
#if TEST_TIMEOUT_MS
    int recv_ms = 0;
    int send_ms = 0;
    socklen_t len = sizeof(int);
    REQUIRE( lwip_getsockopt(sock._socket, SOL_SOCKET, SO_RCVTIMEO, &recv_ms, &len) == 0 );
    REQUIRE( lwip_getsockopt(sock._socket, SOL_SOCKET, SO_SNDTIMEO, &send_ms, &len) == 0 );
    CHECK( recv_ms == 7000 );
#if LWIP_VERSION_MAJOR < 2
    // lwIP 1.4's breaks the connection it runs out on: the socket keeps it.
    CHECK( send_ms == 0 );
#else
    CHECK( send_ms == 3000 );
#endif
#else
    timeval recv_tv = { 0, 0 };
    timeval send_tv = { 0, 0 };
    socklen_t len = sizeof(timeval);
    REQUIRE( lwip_getsockopt(sock._socket, SOL_SOCKET, SO_RCVTIMEO, &recv_tv, &len) == 0 );
    REQUIRE( lwip_getsockopt(sock._socket, SOL_SOCKET, SO_SNDTIMEO, &send_tv, &len) == 0 );
    CHECK( recv_tv.tv_sec == 7 );
    CHECK( send_tv.tv_sec == 3 );
#endif
    ops->close(&sock.base);
}

namespace {

// What a setup callback was given, each time, and what it answers.
struct Setups {
    struct Call {
        ebisu_socket_stage_t stage;
        std::string host;
        uint16_t port;
        int native;
        int family;
        size_t address_size;
    };
    std::vector<Call> calls;
    bool answer = true;

    // Records the call, and turns SO_KEEPALIVE on, which the socket sets only
    // when asked to: so it shows on the connection.
    static bool setup(const ebisu_socket_setup_info_t* info, void* userdata) {
        Setups* setups = static_cast<Setups*>(userdata);
        const int native = *static_cast<const int*>(info->native);
        Call call = {
            info->stage, info->host, info->port, native,
            static_cast<const struct sockaddr*>(info->address)->sa_family, info->address_size
        };
        setups->calls.push_back(call);
        int on = 1;
        lwip_setsockopt(native, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
        return setups->answer;
    }
};

bool other_setup(const ebisu_socket_setup_info_t*, void*)
{
    return true;
}

}

// Code that sets its sockets up from options names none of a port's setters:
// the options make the socket the setters would.
TEST_CASE( "The lwIP socket takes its options whole" ) {
    test_callbacks::LoggerCtx logs;
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    int userdata = 0;
    ebisu_lwip_tcp_socket_t sock;
    memset(&sock, 0xa5, sizeof(sock));
    ebisu_lwip_tcp_socket_t set;

    SECTION("none, as the port's init call has them") {
        REQUIRE( ebisu_lwip_tcp_socket_init_options(&sock, &options) );
        ebisu_lwip_tcp_socket_init(&set, 0, 0);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
    }
    SECTION("each, as its setter has it") {
        options.to_recv = 3;
        options.to_send = 4;
        options.to_connect = 7;
        options.nodelay = true;
        options.logger = logs.get();
        options.setup = other_setup;
        options.setup_userdata = &userdata;
        ebisu_lwip_tcp_socket_init(&set, 3, 4);
        ebisu_lwip_tcp_socket_set_connect_timeout(&set, 7);
        ebisu_lwip_tcp_socket_set_nodelay(&set, true);
        ebisu_lwip_tcp_socket_set_logger(&set, logs.get());
        ebisu_lwip_tcp_socket_set_setup(&set, other_setup, &userdata);
#if LWIP_TCP_KEEPALIVE
        options.keepalive_idle = 30;
        options.keepalive_interval = 5;
        options.keepalive_count = 6;
        ebisu_lwip_tcp_socket_set_keepalive(&set, 30, 5, 6);
#endif
        REQUIRE( ebisu_lwip_tcp_socket_init_options(&sock, &options) );
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
        CHECK( logs.lines.empty() );
    }
    SECTION("to_connect 0, as to_send's") {
        options.to_send = 4;
        REQUIRE( ebisu_lwip_tcp_socket_init_options(&sock, &options) );
        ebisu_lwip_tcp_socket_init(&set, 0, 4);
        CHECK( memcmp(&sock, &set, sizeof(sock)) == 0 );
    }
#if !LWIP_TCP_KEEPALIVE
    SECTION("but keepalive's times, which lwIP can't set without LWIP_TCP_KEEPALIVE") {
        options.logger = logs.get();
        options.keepalive_idle = 30;
        CHECK_FALSE( ebisu_lwip_tcp_socket_init_options(&sock, &options) );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_ERROR );
        CHECK( logs.mentions("can't take the option keepalive_idle") );
#endif
    }
#endif
}

// For what the options don't have: the callback sets the socket up before
// each connection.
TEST_CASE( "The lwIP socket's setup sets each connection up, or refuses it" ) {
    test_callbacks::LoggerCtx logs;
    Setups setups;
    Server server;
    ebisu_lwip_tcp_socket_t sock;
    ebisu_lwip_tcp_socket_init(&sock, 5, 5);
    ebisu_lwip_tcp_socket_set_logger(&sock, logs.get());
    ebisu_lwip_tcp_socket_set_setup(&sock, Setups::setup, &setups);
    const ebisu_socket_ops_t* ops = sock.base.ops;

    SECTION("before connecting, with the socket then connected") {
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
        server.accept_one();
        REQUIRE( setups.calls.size() == 1 );
        CHECK( setups.calls[0].stage == EBISU_SOCKET_STAGE_TCP );
        CHECK( setups.calls[0].host == "127.0.0.1" );
        CHECK( setups.calls[0].port == server.port );
        CHECK( setups.calls[0].native == sock._socket );
        CHECK( setups.calls[0].family == AF_INET );
        // The size lwIP's lookup gives, which with IPv6 is a struct
        // sockaddr_in6's for an IPv4 address too.
        CHECK( setups.calls[0].address_size >= sizeof(struct sockaddr_in) );
        CHECK( option_of(sock._socket, SOL_SOCKET, SO_KEEPALIVE) != 0 );
        size_t sent = 0;
        REQUIRE( ops->send(&sock.base, "ping", 4, &sent) == EBISU_SOCK_OK );
        CHECK( server.receive(4) == "ping" );
        CHECK( logs.lines.empty() );
        ops->close(&sock.base);
    }
    SECTION("refused, with nothing connected") {
        setups.answer = false;
        long detail = -1;
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_FAIL );
        CHECK( setups.calls.size() == 1 );
        CHECK( ops->last_error(&sock.base, &detail) == EBISU_SOCK_ERROR_SETUP );
        CHECK( detail == 0 );
        CHECK( sock._socket == -1 );
        CHECK( test_sockets::wait_readable(server.listener, 200) == 0 );
#ifdef EBISU_NO_LOG
        CHECK( logs.lines.empty() );
#else
        REQUIRE( logs.lines.size() == 1 );
        CHECK( logs.lines[0].first == EBISU_LOG_ERROR );
        CHECK( logs.mentions("the setup refused the connection to 127.0.0.1") );
#endif

        // Closed: the next connection's socket takes its place, lwIP's
        // lowest free.
        setups.answer = true;
        REQUIRE( ops->connect(&sock.base, "127.0.0.1", server.port) == EBISU_SOCK_OK );
        server.accept_one();
        REQUIRE( setups.calls.size() == 2 );
        CHECK( setups.calls[1].native == setups.calls[0].native );
        ops->close(&sock.base);
    }
}
