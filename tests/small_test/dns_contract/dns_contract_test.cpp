// What every system's name servers do, as core's ebisu_dns.h has it, whichever
// they are: the POSIX port's, ebisu_posix_dns(), on Windows the Win32 port's,
// ebisu_win32_dns(), or the lwIP port's, ebisu_lwip_dns(), on lwIP run in the
// program, as tests/lwip builds it. The suite is built once for each, as an
// executable of its own, and asks a name server of the test's own on the
// loopback's 127.0.0.1, the system's or lwIP's.
//
// Which servers a system has, and what a port does of its own, such as how it
// reads them, are in its own suite.

#include "catch_amalgamated.hpp"
#include "test_sockets.h"
#include "test_tasks.h"

#include <ebisu_dns.h>
#if defined(EBISU_TEST_SOCKET_FREERTOS_TCP)
#include <ebisu_freertos_tcp.h>
#elif defined(EBISU_TEST_SOCKET_LWIP)
#include <ebisu_lwip.h>
#elif defined(_WIN32)
#include <ebisu_win32.h>
#else
#include <ebisu_posix.h>
#endif

#include <chrono>
#include <string>
#include <vector>

using namespace test_sockets;

namespace {

#if defined(EBISU_TEST_SOCKET_FREERTOS_TCP)
const char* const KIND = "FreeRTOS-Plus-TCP's name servers";
ebisu_dns_t* system_dns() { return ebisu_freertos_tcp_dns(); }
#elif defined(EBISU_TEST_SOCKET_LWIP)
const char* const KIND = "lwIP's name servers";
ebisu_dns_t* system_dns() { return ebisu_lwip_dns(); }
#elif defined(_WIN32)
const char* const KIND = "Windows' name servers";
ebisu_dns_t* system_dns() { return ebisu_win32_dns(); }
#else
const char* const KIND = "the POSIX system's name servers";
ebisu_dns_t* system_dns() { return ebisu_posix_dns(); }
#endif

// 127.0.0.1, at port.
ebisu_dns_addr_t loopback(uint16_t port)
{
    ebisu_dns_addr_t addr;
    memset(&addr, 0, sizeof(addr));
    addr.family = EBISU_DNS_IPV4;
    addr.bytes[0] = 127;
    addr.bytes[3] = 1;
    addr.port = port;
    return addr;
}

// What an ask's is_answer was given: each datagram, and whether it took it.
struct Seen {
    std::vector<std::string> datagrams;
    static bool take_responses(const unsigned char* datagram, size_t length, void* userdata) {
        Seen* seen = static_cast<Seen*>(userdata);
        seen->datagrams.emplace_back((const char*)datagram, length);
        return length >= 4 && (datagram[2] & 0x80) != 0;
    }
};

const std::string QUERY("\x12\x34\x01\x00\x00\x01\x00\x00\x00\x00\x00\x00", 12);

ebisu_dns_asked_t ask(const ebisu_dns_addr_t& server, uint32_t timeout_ms, Seen* seen)
{
    ebisu_dns_t* dns = system_dns();
    char why[128] = "";
    return dns->ops->ask(dns, &server, (const unsigned char*)QUERY.data(), QUERY.size(),
            timeout_ms, Seen::take_responses, seen, why, sizeof(why));
}

long ms_since(test_tasks::steady_clock::time_point start)
{
    return (long)std::chrono::duration_cast<std::chrono::milliseconds>(
            test_tasks::steady_clock::now() - start).count();
}

}

TEST_CASE( "A system's name servers give no more of them than there is room for" ) {
    INFO( KIND );
    ebisu_dns_t* dns = system_dns();
    ebisu_dns_addr_t out[4];
    CHECK( dns->ops->servers(dns, out, 0) == 0 );
    CHECK( dns->ops->servers(dns, out, 1) <= 1 );
    CHECK( dns->ops->servers(dns, out, 4) <= 4 );
}

TEST_CASE( "A system's name server is asked over UDP, and its answer taken" ) {
    INFO( KIND );
    name_server server(name_server::ANSWER);
    REQUIRE( server.ready() );
    Seen seen;
    auto start = test_tasks::steady_clock::now();
    CHECK( ask(loopback(server.port), 5000, &seen) == EBISU_DNS_ASKED_ANSWERED );
    CHECK( ms_since(start) < 4000 );
    REQUIRE( seen.datagrams.size() == 1 );
    CHECK( seen.datagrams[0] == response_to(QUERY) );
    // The query as given.
    CHECK( server.queries.load() == 1 );
    CHECK( server.last_query == QUERY );
}

TEST_CASE( "A system's name server's datagrams that aren't the answer are skipped" ) {
    INFO( KIND );
    name_server server(name_server::NOISE_FIRST);
    REQUIRE( server.ready() );
    Seen seen;
    CHECK( ask(loopback(server.port), 5000, &seen) == EBISU_DNS_ASKED_ANSWERED );
    REQUIRE( seen.datagrams.size() == 2 );
    CHECK( seen.datagrams[0] == "noise" );
}

// The time given is for them all: one that isn't the answer, just before it
// runs out, leaves only what is left of it.
TEST_CASE( "A system's name server has the time given and no more, past a datagram that isn't the answer" ) {
    INFO( KIND );
    name_server server(name_server::LATE_NOISE);
    REQUIRE( server.ready() );
    Seen seen;
    auto start = test_tasks::steady_clock::now();
    CHECK( ask(loopback(server.port), 1000, &seen) == EBISU_DNS_ASKED_TIMEOUT );
    const long ms = ms_since(start);
    CHECK( ms >= 950 );
    CHECK( ms < 1600 );
    REQUIRE( seen.datagrams.size() == 1 );
    CHECK( seen.datagrams[0] == "noise" );
}

TEST_CASE( "A system's name server's answer from another port isn't taken" ) {
    INFO( KIND );
    name_server server(name_server::FROM_ELSEWHERE);
    REQUIRE( server.ready() );
    Seen seen;
    auto start = test_tasks::steady_clock::now();
    CHECK( ask(loopback(server.port), 500, &seen) == EBISU_DNS_ASKED_TIMEOUT );
    CHECK( ms_since(start) >= 450 );
    CHECK( seen.datagrams.empty() );
    CHECK( server.queries.load() == 1 );
}

TEST_CASE( "A system's name server that never answers has the time given and no more" ) {
    INFO( KIND );
    name_server server(name_server::SILENT);
    REQUIRE( server.ready() );
    Seen seen;
    auto start = test_tasks::steady_clock::now();
    CHECK( ask(loopback(server.port), 300, &seen) == EBISU_DNS_ASKED_TIMEOUT );
    const long ms = ms_since(start);
    CHECK( ms >= 250 );
    CHECK( ms < 3000 );
    CHECK( seen.datagrams.empty() );
}

// ICMP's port unreachable, which lwIP's sockets and wine aren't told of: the
// time given, then.
TEST_CASE( "A system's name server where nothing listens refused, where the system is told" ) {
    INFO( KIND );
    const uint16_t port = unused_datagram_port();
    REQUIRE( port != 0 );
    Seen seen;
    auto start = test_tasks::steady_clock::now();
    const ebisu_dns_asked_t asked = ask(loopback(port), 2000, &seen);
    if (refusal_is_told()) {
        CHECK( asked == EBISU_DNS_ASKED_REFUSED );
        CHECK( ms_since(start) < 1500 );
    } else {
        CHECK( asked == EBISU_DNS_ASKED_TIMEOUT );
        CHECK( ms_since(start) >= 1950 );
    }
    CHECK( seen.datagrams.empty() );
}
