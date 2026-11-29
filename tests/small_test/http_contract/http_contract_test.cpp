// What every HTTP client does, as core's ebisu_http.h has it, whichever it is:
// khc over the POSIX port's socket, or on Windows the Win32 port's, platform's
// client over libcurl where libcurl is, and on Windows platform's client over
// WinHTTP. Each case runs on each, against an HTTP server of the test's own on
// 127.0.0.1, which reads each request whole and answers as the case says.
//
// What a client does of its own, such as khc's buffers and how it reads a
// response a byte at a time, is in its own suite.

#include "catch_amalgamated.hpp"

#ifdef _WIN32
// Before windows.h, which the ports' headers include.
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include <ebisu_http.h>
#include <khc.h>
#ifdef _WIN32
#include <ebisu_win32.h>
#else
#include <ebisu_posix.h>
#endif
#ifdef EBISU_TEST_CURL
#include <ebisu_curl.h>
#endif
#ifdef EBISU_TEST_WINHTTP
#include <ebisu_winhttp.h>
#endif

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>
#include <ctype.h>
#include <errno.h>
#include <string.h>

namespace {

// The servers' sockets, as Winsock or POSIX has them.
#ifdef _WIN32
using socket_t = SOCKET;
const socket_t no_socket = INVALID_SOCKET;
using address_size_t = int;
const int send_flags = 0;

void close_socket(socket_t s) {
    closesocket(s);
}

// Whether s is readable within ms.
int wait_readable(socket_t s, int ms) {
    WSAPOLLFD p = { s, POLLRDNORM, 0 };
    return WSAPoll(&p, 1, ms);
}

// Winsock, started once, as an application starts it for the port's socket.
void start_sockets() {
    static struct Winsock {
        Winsock() {
            WSADATA data;
            WSAStartup(MAKEWORD(2, 2), &data);
        }
        ~Winsock() { WSACleanup(); }
    } winsock;
}
#else
using socket_t = int;
const socket_t no_socket = -1;
using address_size_t = socklen_t;
const int send_flags = MSG_NOSIGNAL;

void close_socket(socket_t s) {
    close(s);
}

int wait_readable(socket_t s, int ms) {
    pollfd p = { s, POLLIN, 0 };
    return poll(&p, 1, ms);
}

void start_sockets() {
}
#endif

// Whether a and b are the same, their case aside.
bool same_text(const std::string& a, const char* b) {
    if (a.size() != strlen(b)) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

// A request as the server read it.
struct Received {
    std::string method;
    std::string target;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;

    // The value of the header of that name, its case aside, or "" if none.
    std::string header(const char* name) const {
        for (const auto& h : headers) {
            if (same_text(h.first, name)) {
                return h.second;
            }
        }
        return "";
    }
    bool has(const char* name) const {
        for (const auto& h : headers) {
            if (same_text(h.first, name)) {
                return true;
            }
        }
        return false;
    }
};

// What the server answers a request with: bytes, after which it keeps the
// connection for the next request or closes it, or nothing, holding the
// connection until the client closes it or the server stops.
struct Reply {
    std::string bytes;
    bool close = false;
    bool hang = false;
};

Reply reply(const std::string& bytes, bool close = false) {
    Reply r;
    r.bytes = bytes;
    r.close = close;
    return r;
}

class Server {
public:
    // On 127.0.0.1, or on ::1.
    explicit Server(bool ipv6 = false) {
        start_sockets();
        listener_ = socket(ipv6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
        REQUIRE( listener_ != no_socket );
        sockaddr_storage addr;
        memset(&addr, 0, sizeof(addr));
        address_size_t len;
        if (ipv6) {
            sockaddr_in6* in6 = (sockaddr_in6*)&addr;
            in6->sin6_family = AF_INET6;
            in6->sin6_addr = in6addr_loopback;
            len = sizeof(*in6);
        } else {
            sockaddr_in* in = (sockaddr_in*)&addr;
            in->sin_family = AF_INET;
            in->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            len = sizeof(*in);
        }
        REQUIRE( bind(listener_, (sockaddr*)&addr, len) == 0 );
        REQUIRE( listen(listener_, 8) == 0 );
        REQUIRE( getsockname(listener_, (sockaddr*)&addr, &len) == 0 );
        port_ = ntohs(ipv6 ? ((sockaddr_in6*)&addr)->sin6_port : ((sockaddr_in*)&addr)->sin_port);
        thread_ = std::thread([this] { run(); });
    }
    ~Server() {
        stop_ = true;
        thread_.join();
        close_socket(listener_);
    }
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    uint16_t port() const { return port_; }

    void answer(const Reply& r) {
        std::lock_guard<std::mutex> lock(mutex_);
        replies_.push_back(r);
    }
    std::vector<Received> received() {
        std::lock_guard<std::mutex> lock(mutex_);
        return received_;
    }
    int connections() const { return connections_; }

private:
    // Waits for fd to be readable, a turn at a time, until the server stops.
    bool readable(socket_t fd) {
        while (!stop_) {
            int n = wait_readable(fd, 20);
            if (n > 0) {
                return true;
            }
            if (n < 0) {
                return false;
            }
        }
        return false;
    }

    // More of the connection into buf: false at its end, or the server's.
    bool fill(socket_t fd, std::string& buf) {
        if (!readable(fd)) {
            return false;
        }
        char chunk[4096];
        auto n = recv(fd, chunk, (int)sizeof(chunk), 0);
        if (n <= 0) {
            return false;
        }
        buf.append(chunk, (size_t)n);
        return true;
    }

    // A line ending with CRLF, taken from the start of buf.
    bool line(socket_t fd, std::string& buf, std::string* out) {
        size_t end;
        while ((end = buf.find("\r\n")) == std::string::npos) {
            if (!fill(fd, buf)) {
                return false;
            }
        }
        *out = buf.substr(0, end);
        buf.erase(0, end + 2);
        return true;
    }

    bool bytes(socket_t fd, std::string& buf, size_t n, std::string* out) {
        while (buf.size() < n) {
            if (!fill(fd, buf)) {
                return false;
            }
        }
        out->append(buf, 0, n);
        buf.erase(0, n);
        return true;
    }

    bool request(socket_t fd, std::string& buf, Received* r) {
        std::string l;
        if (!line(fd, buf, &l)) {
            return false;
        }
        size_t s1 = l.find(' ');
        size_t s2 = l.find(' ', s1 + 1);
        if (s1 == std::string::npos || s2 == std::string::npos) {
            return false;
        }
        r->method = l.substr(0, s1);
        r->target = l.substr(s1 + 1, s2 - s1 - 1);
        while (true) {
            if (!line(fd, buf, &l)) {
                return false;
            }
            if (l.empty()) {
                break;
            }
            size_t colon = l.find(':');
            std::string value = colon == std::string::npos ? "" : l.substr(colon + 1);
            value.erase(0, value.find_first_not_of(' '));
            r->headers.push_back(std::make_pair(l.substr(0, colon), value));
        }
        if (same_text(r->header("Transfer-Encoding"), "chunked")) {
            while (true) {
                if (!line(fd, buf, &l)) {
                    return false;
                }
                size_t size = std::stoul(l, nullptr, 16);
                if (size == 0) {
                    break;
                }
                if (!bytes(fd, buf, size, &r->body) || !line(fd, buf, &l)) {
                    return false;
                }
            }
            // The trailer, which ends with an empty line.
            do {
                if (!line(fd, buf, &l)) {
                    return false;
                }
            } while (!l.empty());
        } else if (r->has("Content-Length")) {
            return bytes(fd, buf, std::stoul(r->header("Content-Length")), &r->body);
        }
        return true;
    }

    void serve(socket_t fd) {
        std::string buf;
        while (!stop_) {
            Received r;
            if (!request(fd, buf, &r)) {
                return;
            }
            Reply next;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                received_.push_back(r);
                if (replies_.empty()) {
                    next = reply("HTTP/1.1 500 No reply\r\nContent-Length: 0\r\n\r\n", true);
                } else {
                    next = replies_.front();
                    replies_.pop_front();
                }
            }
            if (next.hang) {
                // Until the client gives up and closes, or the server stops.
                char c;
                while (readable(fd) && recv(fd, &c, 1, 0) > 0) {
                }
                return;
            }
            size_t sent = 0;
            while (sent < next.bytes.size()) {
                auto n = send(fd, next.bytes.data() + sent, (int)(next.bytes.size() - sent),
                        send_flags);
                if (n <= 0) {
                    return;
                }
                sent += (size_t)n;
            }
            if (next.close) {
                return;
            }
        }
    }

    void run() {
        while (readable(listener_)) {
            socket_t fd = accept(listener_, nullptr, nullptr);
            if (fd == no_socket) {
                continue;
            }
            ++connections_;
            serve(fd);
            close_socket(fd);
        }
    }

    socket_t listener_ = no_socket;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::atomic<int> connections_{0};
    std::mutex mutex_;
    std::deque<Reply> replies_;
    std::vector<Received> received_;
    std::thread thread_;
};

// A port nobody listens on, as far as anything here knows.
uint16_t closed_port() {
    start_sockets();
    socket_t fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(fd, (sockaddr*)&addr, sizeof(addr));
    address_size_t len = sizeof(addr);
    getsockname(fd, (sockaddr*)&addr, &len);
    close_socket(fd);
    return ntohs(addr.sin_port);
}

// A server that isn't TLS's: it writes text to the first connection as soon
// as it is made, whatever comes, then reads until the client closes it.
class Greeter {
public:
    explicit Greeter(const std::string& text) {
        start_sockets();
        listener_ = socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE( listener_ != no_socket );
        sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE( bind(listener_, (sockaddr*)&addr, sizeof(addr)) == 0 );
        REQUIRE( listen(listener_, 1) == 0 );
        address_size_t len = sizeof(addr);
        REQUIRE( getsockname(listener_, (sockaddr*)&addr, &len) == 0 );
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this, text] {
            if (wait_readable(listener_, 5000) <= 0) {
                return;
            }
            socket_t fd = accept(listener_, nullptr, nullptr);
            if (fd == no_socket) {
                return;
            }
            send(fd, text.data(), (int)text.size(), send_flags);
            char chunk[4096];
            while (wait_readable(fd, 5000) > 0 && recv(fd, chunk, (int)sizeof(chunk), 0) > 0) {
            }
            close_socket(fd);
        });
    }
    ~Greeter() {
        thread_.join();
        close_socket(listener_);
    }
    Greeter(const Greeter&) = delete;
    Greeter& operator=(const Greeter&) = delete;

    uint16_t port() const { return port_; }

private:
    socket_t listener_ = no_socket;
    uint16_t port_ = 0;
    std::thread thread_;
};

// What the handler is given, and what it gives.
struct Taken {
    std::vector<uint16_t> statuses;
    std::vector<std::string> headers;
    std::string body;
    int body_calls = 0;

    bool fail_response = false;
    bool fail_header = false;
    bool fail_body = false;
    // How long on_response takes.
    int response_ms = 0;

    // The request's body, given read_size at most at a time.
    std::string to_send;
    size_t given = 0;
    size_t read_size = 5;
    enum { GIVE, FAIL, MORE_THAN_ASKED, END_EARLY } reading = GIVE;
    int reads = 0;

    static bool read_body(char* buffer, size_t size, size_t* out_length, void* userdata) {
        Taken* t = (Taken*)userdata;
        ++t->reads;
        if (t->reading == FAIL) {
            return false;
        }
        if (t->reading == MORE_THAN_ASKED) {
            *out_length = size + 1;
            return true;
        }
        if (t->reading == END_EARLY && t->given > 0) {
            *out_length = 0;
            return true;
        }
        size_t n = std::min(std::min(size, t->read_size), t->to_send.size() - t->given);
        memcpy(buffer, t->to_send.data() + t->given, n);
        t->given += n;
        *out_length = n;
        return true;
    }
    static bool on_response(uint16_t status, void* userdata) {
        Taken* t = (Taken*)userdata;
        std::this_thread::sleep_for(std::chrono::milliseconds(t->response_ms));
        t->statuses.push_back(status);
        return !t->fail_response;
    }
    static bool on_header(const char* field, size_t length, void* userdata) {
        Taken* t = (Taken*)userdata;
        t->headers.push_back(std::string(field, length));
        return !t->fail_header;
    }
    static bool on_body(const char* data, size_t length, void* userdata) {
        Taken* t = (Taken*)userdata;
        ++t->body_calls;
        t->body.append(data, length);
        return !t->fail_body;
    }

    ebisu_http_handler_t handler(bool with_body = false) {
        ebisu_http_handler_t h;
        h.read_body = with_body ? read_body : nullptr;
        h.on_response = on_response;
        h.on_header = on_header;
        h.on_body = on_body;
        h.userdata = this;
        return h;
    }

    bool has_header(const std::string& field) const {
        return std::find(headers.begin(), headers.end(), field) != headers.end();
    }
};

ebisu_http_request_t request(const char* method, const char* path, uint16_t port,
        const char* headers = "") {
    ebisu_http_request_t r;
    r.method = method;
    r.host = "127.0.0.1";
    r.path = path;
    r.tls = false;
    r.port = port;
    r.headers = headers;
    r.headers_length = strlen(headers);
    r.body_length = 0;
    r.timeout_ms = 10000;
    return r;
}

// The detail of a connection refused, as the system's sockets give it.
#ifdef _WIN32
const long SOCKET_REFUSED = WSAECONNREFUSED;
#else
const long SOCKET_REFUSED = ECONNREFUSED;
#endif

// khc over the port's socket of plain TCP, timing requests by the port's
// system's clock.
struct KhcClient {
#ifdef _WIN32
    ebisu_win32_tcp_socket_t sock;
#else
    ebisu_posix_tcp_socket_t sock;
#endif
    khc_t khc;
    KhcClient() {
        start_sockets();
#ifdef _WIN32
        ebisu_win32_tcp_socket_init(&sock, 1, 1);
        // Windows tries a port of the loopback that refuses connections again
        // for some 2 seconds before it says so.
        ebisu_win32_tcp_socket_set_connect_timeout(&sock, 5);
#else
        ebisu_posix_tcp_socket_init(&sock, 1, 1);
#endif
        khc_init(&khc);
        khc_set_socket(&khc, &sock.base);
#ifdef _WIN32
        khc_set_system(&khc, ebisu_win32_system());
#else
        khc_set_system(&khc, ebisu_posix_system());
#endif
    }
    ebisu_http_t* http() { return &khc.base; }
    // The detail of a connection refused.
    static long refused() { return SOCKET_REFUSED; }
    // Whether the headers reach on_header in the server's order.
    static bool keeps_header_order() { return true; }
    // What a connection closed before the final response fails the request
    // with.
    static ebisu_http_code_t closed_early() { return EBISU_HTTP_ERR_RECV; }
};

#ifdef EBISU_TEST_CURL
struct CurlGlobal {
    CurlGlobal() { curl_global_init(CURL_GLOBAL_DEFAULT); }
    ~CurlGlobal() { curl_global_cleanup(); }
};

// platform's client, on an easy handle as an application sets one up.
struct CurlClient {
    CURL* curl;
    ebisu_curl_http_t client;
    CurlClient() {
        static CurlGlobal global;
        curl = curl_easy_init();
        REQUIRE( curl != nullptr );
        ebisu_curl_http_init(&client, curl);
    }
    ~CurlClient() { curl_easy_cleanup(curl); }
    ebisu_http_t* http() { return &client.base; }
    static long refused() { return SOCKET_REFUSED; }
    static bool keeps_header_order() { return true; }
    static ebisu_http_code_t closed_early() { return EBISU_HTTP_ERR_RECV; }
};
#endif

#ifdef EBISU_TEST_WINHTTP
// Whether this is wine, whose WinHTTP is another than Windows'.
bool under_wine() {
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    return ntdll != nullptr && GetProcAddress(ntdll, "wine_get_version") != nullptr;
}

// platform's client, in a session as an application opens one, here without
// a proxy, whatever the machine's settings say. Its cases are skipped under
// wine, as wine's WinHTTP isn't the one the client is for, unless
// EBISU_TEST_WINHTTP_UNDER_WINE is set.
struct WinHttpClient {
    HINTERNET session;
    ebisu_winhttp_http_t client;
    explicit WinHttpClient(DWORD access = WINHTTP_ACCESS_TYPE_NO_PROXY,
            const wchar_t* proxy = WINHTTP_NO_PROXY_NAME) {
        if (under_wine() &&
                GetEnvironmentVariableA("EBISU_TEST_WINHTTP_UNDER_WINE", nullptr, 0) == 0) {
            SKIP( "wine's WinHTTP is another than Windows'" );
        }
        session = WinHttpOpen(L"ebisu-test", access, proxy, WINHTTP_NO_PROXY_BYPASS, 0);
        REQUIRE( session != nullptr );
        ebisu_winhttp_http_init(&client, session);
    }
    ~WinHttpClient() { WinHttpCloseHandle(session); }
    WinHttpClient(const WinHttpClient&) = delete;
    WinHttpClient& operator=(const WinHttpClient&) = delete;
    ebisu_http_t* http() { return &client.base; }
    // WinHTTP doesn't say the system's error.
    static long refused() { return 0; }
    // WinHTTP keeps headers in an order of its own, and says the same of a
    // connection closed before the final response as of a response that isn't
    // one, as ebisu_winhttp.h has it.
    static bool keeps_header_order() { return false; }
    static ebisu_http_code_t closed_early() { return EBISU_HTTP_ERR_INVALID_RESPONSE; }
};
#endif

using Clients = std::tuple<KhcClient
#ifdef EBISU_TEST_CURL
    , CurlClient
#endif
#ifdef EBISU_TEST_WINHTTP
    , WinHttpClient
#endif
    >;

ebisu_http_code_t perform(ebisu_http_t* http, const ebisu_http_request_t& r, Taken& taken,
        ebisu_http_response_t* out, bool with_body = false) {
    // A client fills it whatever it returns, so nothing of what was there
    // before is to be left.
    memset(out, 0xff, sizeof(*out));
    ebisu_http_handler_t h = taken.handler(with_body);
    return http->ops->perform(http, &r, &h, out);
}

const char OK_HELLO[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/plain\r\n"
    "X-Case: MiXeD\r\n"
    "Content-Length: 5\r\n"
    "\r\n"
    "hello";

}

TEMPLATE_LIST_TEST_CASE( "An HTTP client sends the request as given, and hands over the response",
        "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply(OK_HELLO));
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/a/b?c=1", server.port(),
            "Accept: text/plain\r\nX-Id: 7\r\n");
    REQUIRE( perform(client.http(), r, taken, &out) == EBISU_HTTP_OK );

    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    CHECK( got[0].method == "GET" );
    CHECK( got[0].target == "/a/b?c=1" );
    // The port goes with the host, as it isn't the scheme's own.
    CHECK( got[0].header("Host") == "127.0.0.1:" + std::to_string(server.port()) );
    CHECK( got[0].header("Accept") == "text/plain" );
    CHECK( got[0].header("X-Id") == "7" );
    CHECK( got[0].body.empty() );
    CHECK( !got[0].has("Transfer-Encoding") );

    CHECK( out.status == 200 );
    CHECK( !out.header_skipped );
    CHECK( out.sock_error == EBISU_SOCK_ERROR_NONE );
    CHECK( taken.statuses == std::vector<uint16_t>{ 200 } );
    // Each as the server wrote it, its name's case included, and nothing
    // else: neither the status line nor the empty line that ends them. In the
    // server's order, where the client keeps it.
    std::vector<std::string> expected{
            "Content-Type: text/plain", "X-Case: MiXeD", "Content-Length: 5" };
    std::vector<std::string> headers = taken.headers;
    if (!TestType::keeps_header_order()) {
        std::sort(expected.begin(), expected.end());
        std::sort(headers.begin(), headers.end());
    }
    CHECK( headers == expected );
    CHECK( taken.body == "hello" );
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client sends a body of known length with Content-Length",
        "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply("HTTP/1.1 201 Created\r\nContent-Length: 0\r\n\r\n"));
    Taken taken;
    taken.to_send = "{\"key\":\"some value\"}";
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("POST", "/objects", server.port(),
            "Content-Type: application/json\r\n");
    r.body_length = taken.to_send.size();
    REQUIRE( perform(client.http(), r, taken, &out, true) == EBISU_HTTP_OK );

    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    CHECK( got[0].method == "POST" );
    CHECK( got[0].header("Content-Length") == std::to_string(taken.to_send.size()) );
    CHECK( got[0].header("Content-Type") == "application/json" );
    CHECK( !got[0].has("Transfer-Encoding") );
    CHECK( got[0].body == taken.to_send );
    CHECK( out.status == 201 );
    CHECK( taken.body.empty() );
    CHECK( taken.body_calls == 0 );
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client sends a body of unknown length chunked",
        "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply("HTTP/1.1 204 No Content\r\n\r\n"));
    Taken taken;
    taken.to_send = std::string(1000, 'a') + std::string(1000, 'b');
    taken.read_size = 300;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("PUT", "/state", server.port());
    r.body_length = EBISU_HTTP_BODY_LENGTH_UNKNOWN;
    REQUIRE( perform(client.http(), r, taken, &out, true) == EBISU_HTTP_OK );

    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    CHECK( got[0].method == "PUT" );
    CHECK( same_text(got[0].header("Transfer-Encoding"), "chunked") );
    CHECK( !got[0].has("Content-Length") );
    // Sent at once: a client that asked for 100 Continue first would wait
    // for one this server never sends.
    CHECK( !got[0].has("Expect") );
    CHECK( got[0].body == taken.to_send );
    CHECK( out.status == 204 );
    CHECK( taken.body_calls == 0 );
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client hands over an interim response before the final one",
        "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply(
            "HTTP/1.1 100 Continue\r\n\r\n"
            "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nX-Final: 1\r\n\r\nok"));
    Taken taken;
    ebisu_http_response_t out;
    REQUIRE( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_OK );
    CHECK( taken.statuses == std::vector<uint16_t>{ 100, 200 } );
    CHECK( taken.has_header("X-Final: 1") );
    CHECK( out.status == 200 );
    CHECK( taken.body == "ok" );
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client hands over a chunked body without its framing",
        "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply(
            "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
            "5\r\nhello\r\n1;ext=1\r\n,\r\n6\r\n world\r\n0\r\n\r\n"));
    Taken taken;
    ebisu_http_response_t out;
    REQUIRE( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_OK );
    CHECK( out.status == 200 );
    CHECK( taken.body == "hello, world" );
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client reads no body where a response has none",
        "[http]", Clients ) {
    Server server;
    TestType client;
    Taken taken;
    ebisu_http_response_t out;

    SECTION("of HEAD, whatever its Content-Length") {
        server.answer(reply("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n"));
        REQUIRE( perform(client.http(), request("HEAD", "/", server.port()), taken, &out) ==
                EBISU_HTTP_OK );
        CHECK( server.received()[0].method == "HEAD" );
    }
    SECTION("a 204") {
        server.answer(reply("HTTP/1.1 204 No Content\r\n\r\n"));
        REQUIRE( perform(client.http(), request("DELETE", "/o", server.port()), taken, &out) ==
                EBISU_HTTP_OK );
        CHECK( server.received()[0].method == "DELETE" );
    }
    // A 204 is to give no Content-Length, but one that does still has no body.
    SECTION("a 204, whatever its Content-Length") {
        server.answer(reply("HTTP/1.1 204 No Content\r\nContent-Length: 10\r\n\r\n"));
        REQUIRE( perform(client.http(), request("DELETE", "/o", server.port()), taken, &out) ==
                EBISU_HTTP_OK );
    }
    // A 304's Content-Length is the length the body would have had.
    SECTION("a 304, whatever its Content-Length") {
        server.answer(reply("HTTP/1.1 304 Not Modified\r\nContent-Length: 10\r\n\r\n"));
        REQUIRE( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
                EBISU_HTTP_OK );
        CHECK( out.status == 304 );
    }
    CHECK( taken.body_calls == 0 );
    CHECK( taken.statuses.size() == 1 );
}

// Each call is the request it is given, whatever came before it on the client.
TEMPLATE_LIST_TEST_CASE( "An HTTP client performs one request after another",
        "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply("HTTP/1.1 201 Created\r\nContent-Length: 3\r\n\r\none"));
    server.answer(reply("HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\ntwo"));
    Taken first;
    first.to_send = "body";
    ebisu_http_response_t out;
    ebisu_http_request_t post = request("POST", "/first", server.port(), "X-First: 1\r\n");
    post.body_length = 4;
    REQUIRE( perform(client.http(), post, first, &out, true) == EBISU_HTTP_OK );
    Taken second;
    REQUIRE( perform(client.http(), request("GET", "/second", server.port()), second, &out) ==
            EBISU_HTTP_OK );

    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 2 );
    CHECK( got[1].method == "GET" );
    CHECK( got[1].target == "/second" );
    CHECK( !got[1].has("X-First") );
    CHECK( got[1].body.empty() );
    CHECK( !got[1].has("Content-Length") );
    CHECK( first.body == "one" );
    CHECK( second.body == "two" );
    CHECK( out.status == 200 );
}

// The body is given once, so a client doesn't send the request again where a
// redirect says: the caller has the response, and decides.
TEMPLATE_LIST_TEST_CASE( "An HTTP client hands over a redirect as it came", "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply("HTTP/1.1 302 Found\r\nLocation: /elsewhere\r\nContent-Length: 0\r\n\r\n"));
    server.answer(reply(OK_HELLO));
    Taken taken;
    ebisu_http_response_t out;
    REQUIRE( perform(client.http(), request("GET", "/here", server.port()), taken, &out) ==
            EBISU_HTTP_OK );
    CHECK( out.status == 302 );
    CHECK( taken.statuses == std::vector<uint16_t>{ 302 } );
    CHECK( taken.has_header("Location: /elsewhere") );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( server.received().size() == 1 );
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client takes no status line without a status code",
        "[http]", Clients ) {
    Server server;
    TestType client;
    // Three digits, then a space or the line's end.
    const std::string line = GENERATE(as<std::string>(),
            "HTTP/1.1 20 OK", "HTTP/1.1 2x0 OK", "HTTP/1.1 :00 OK", "HTTP/1.1 2000 OK");
    CAPTURE( line );
    server.answer(reply(line + "\r\nContent-Length: 0\r\n\r\n", true));
    Taken taken;
    ebisu_http_response_t out;
    CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_ERR_INVALID_RESPONSE );
    CHECK( out.status == 0 );
    CHECK( taken.statuses.empty() );
    // Nor its headers, which belong to no response that started.
    CHECK( taken.headers.empty() );
}

// Its body's end is where its Content-Length says, so one that says it in
// a way that can't be read, or twice and otherwise each time, leaves it
// unknown. So does a header that is no header.
TEMPLATE_LIST_TEST_CASE( "An HTTP client takes no response that doesn't say where its body ends",
        "[http]", Clients ) {
    Server server;
    TestType client;
    const std::string head = GENERATE(as<std::string>(),
            "Content-Length: 5\r\nContent-Length: 6", "Content-Length: x",
            "Content-Length: -1", "No colon\r\nContent-Length: 5");
    CAPTURE( head );
    server.answer(reply("HTTP/1.1 200 OK\r\n" + head + "\r\n\r\nhello!", true));
    Taken taken;
    ebisu_http_response_t out;
    CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_ERR_INVALID_RESPONSE );
    CHECK( taken.body.empty() );
}

// A chunk whose size isn't one: the response can't be read, though nothing
// failed of the connection.
TEMPLATE_LIST_TEST_CASE( "An HTTP client takes no chunked body whose chunk size isn't one",
        "[http]", Clients ) {
    Server server;
    TestType client;
    server.answer(reply(
            "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
            "zz\r\nhello\r\n0\r\n\r\n", true));
    Taken taken;
    ebisu_http_response_t out;
    CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_ERR_INVALID_RESPONSE );
    CHECK( taken.body.empty() );
}

TEMPLATE_LIST_TEST_CASE( "A callback of the handler stops the request", "[http]", Clients ) {
    Server server;
    TestType client;
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    ebisu_http_code_t expected = EBISU_HTTP_OK;
    bool with_body = false;
    // Whether the request is cut short: the server is to see none of it
    // whole, as a body ended early would be another than the one meant.
    bool cut_short = false;

    SECTION("on_response") {
        server.answer(reply(OK_HELLO));
        taken.fail_response = true;
        expected = EBISU_HTTP_ERR_HEADER_CALLBACK;
    }
    SECTION("on_header") {
        server.answer(reply(OK_HELLO));
        taken.fail_header = true;
        expected = EBISU_HTTP_ERR_HEADER_CALLBACK;
    }
    SECTION("on_body") {
        server.answer(reply(OK_HELLO));
        taken.fail_body = true;
        expected = EBISU_HTTP_ERR_BODY_CALLBACK;
    }
    SECTION("read_body") {
        server.answer(reply(OK_HELLO));
        r.method = "POST";
        r.body_length = 10;
        taken.to_send = "0123456789";
        taken.reading = Taken::FAIL;
        with_body = true;
        cut_short = true;
        expected = EBISU_HTTP_ERR_READ_CALLBACK;
    }
    // Where a body ended at once would otherwise make a whole request.
    SECTION("read_body, of a body of unknown length") {
        server.answer(reply(OK_HELLO));
        r.method = "POST";
        r.body_length = EBISU_HTTP_BODY_LENGTH_UNKNOWN;
        taken.to_send = "0123456789";
        taken.reading = Taken::FAIL;
        with_body = true;
        cut_short = true;
        expected = EBISU_HTTP_ERR_READ_CALLBACK;
    }
    SECTION("read_body giving more than asked") {
        server.answer(reply(OK_HELLO));
        r.method = "POST";
        r.body_length = EBISU_HTTP_BODY_LENGTH_UNKNOWN;
        taken.reading = Taken::MORE_THAN_ASKED;
        with_body = true;
        cut_short = true;
        expected = EBISU_HTTP_ERR_READ_CALLBACK;
    }
    SECTION("read_body ending a body of known length early") {
        server.answer(reply(OK_HELLO));
        r.method = "POST";
        r.body_length = 10;
        taken.to_send = "0123456789";
        taken.reading = Taken::END_EARLY;
        with_body = true;
        cut_short = true;
        expected = EBISU_HTTP_ERR_READ_CALLBACK;
    }
    CHECK( perform(client.http(), r, taken, &out, with_body) == expected );
    // No more of the body once on_body has said no.
    CHECK( taken.body_calls <= 1 );
    if (cut_short) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK( server.received().empty() );
    }
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client sends nothing of a request HTTP can't carry",
        "[http]", Clients ) {
    Server server;
    TestType client;
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/a b", server.port());
    // The headers' length is given, so that a NUL in them counts.
    std::string headers;
    SECTION("a path with a space") {
    }
    SECTION("a path with a line break") {
        r.path = "/a\r\nX-Injected: 1";
    }
    SECTION("a path with DEL") {
        r.path = "/a\x7f";
    }
    // With a path that is one, so that the method is what isn't.
    SECTION("a method with a space") {
        r.method = "GET /x";
        r.path = "/";
    }
    SECTION("a method with DEL") {
        r.method = "GE\x7fT";
        r.path = "/";
    }
    SECTION("a host with a space") {
        r.host = "127.0.0.1 x";
        r.path = "/";
    }
    // Each would end the headers early, or make a line of them two.
    SECTION("headers with an empty line") {
        r.path = "/";
        headers = std::string("X-A: 1\r\n\r\nX-B: 2\r\n");
    }
    SECTION("headers whose lines end in LF alone") {
        r.path = "/";
        headers = std::string("X-A: 1\n\nX-B: 2\n\n");
    }
    SECTION("a header with CR alone in it") {
        r.path = "/";
        headers = std::string("X-A: 1\rX-B: 2\r\n");
    }
    SECTION("a header with LF alone in it") {
        r.path = "/";
        headers = std::string("X-A: 1\nX-B: 2\r\n");
    }
    SECTION("a header with a NUL in it") {
        r.path = "/";
        headers = std::string("X-A: 1\0\r\n", 9);
    }
    if (!headers.empty()) {
        r.headers = headers.data();
        r.headers_length = headers.size();
    }
    CHECK( perform(client.http(), r, taken, &out) == EBISU_HTTP_ERR_FAIL );
    CHECK( out.status == 0 );
    CHECK( taken.statuses.empty() );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( server.received().empty() );
}

TEMPLATE_LIST_TEST_CASE( "An HTTP client says why a request failed", "[http]", Clients ) {
    TestType client;
    Taken taken;
    ebisu_http_response_t out;

    SECTION("no connection") {
        CHECK( perform(client.http(), request("GET", "/", closed_port()), taken, &out) ==
                EBISU_HTTP_ERR_CONNECT );
        CHECK( out.sock_error == EBISU_SOCK_ERROR_CONNECT );
        // As the system's sockets give it, where the client can tell.
        CHECK( out.sock_error_detail == TestType::refused() );
        CHECK( out.status == 0 );
    }
    SECTION("the connection closed partway through the body") {
        Server server;
        server.answer(reply("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc", true));
        CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
                EBISU_HTTP_ERR_RECV );
        CHECK( out.sock_error == EBISU_SOCK_ERROR_CLOSED );
        CHECK( taken.body == "abc" );
    }
    SECTION("the connection closed before a response") {
        Server server;
        server.answer(reply("", true));
        CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
                TestType::closed_early() );
        if (TestType::closed_early() == EBISU_HTTP_ERR_RECV) {
            CHECK( out.sock_error == EBISU_SOCK_ERROR_CLOSED );
        }
        CHECK( out.status == 0 );
        CHECK( taken.statuses.empty() );
    }
    SECTION("what came isn't an HTTP response") {
        Server server;
        server.answer(reply("SSH-2.0-OpenSSH_9.9\r\n\r\n", true));
        CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
                EBISU_HTTP_ERR_INVALID_RESPONSE );
        CHECK( out.status == 0 );
        CHECK( taken.statuses.empty() );
    }
    SECTION("no response within the request's timeout") {
        Server server;
        Reply hang;
        hang.hang = true;
        server.answer(hang);
        ebisu_http_request_t r = request("GET", "/", server.port());
        r.timeout_ms = 300;
        auto start = std::chrono::steady_clock::now();
        const ebisu_http_code_t timed_out = perform(client.http(), r, taken, &out);
        INFO( "sock_error " << out.sock_error << ", detail " << out.sock_error_detail );
        CHECK( timed_out == EBISU_HTTP_ERR_TIMEOUT );
        auto took = std::chrono::steady_clock::now() - start;
        CHECK( took >= std::chrono::milliseconds(250) );
        CHECK( took < std::chrono::seconds(5) );
        CHECK( out.status == 0 );
    }
}

// ebisu_http.h has a status from 100 to 999, and the final response's as the
// request's, or 0 where none came.
TEMPLATE_LIST_TEST_CASE( "An HTTP client takes a status from 100 to 999, and a final one alone",
        "[http]", Clients ) {
    Server server;
    TestType client;
    Taken taken;
    ebisu_http_response_t out;
    SECTION("a status below 100") {
        server.answer(reply("HTTP/1.1 099 OK\r\nContent-Length: 0\r\n\r\n", true));
        CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
                EBISU_HTTP_ERR_INVALID_RESPONSE );
        CHECK( taken.statuses.empty() );
        // Nor its headers, which belong to no response that started.
        CHECK( taken.headers.empty() );
    }
    SECTION("the connection closed after an interim response") {
        server.answer(reply("HTTP/1.1 100 Continue\r\n\r\n", true));
        CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
                TestType::closed_early() );
        CHECK( taken.statuses == std::vector<uint16_t>{ 100 } );
    }
    CHECK( out.status == 0 );
}

#ifdef EBISU_TEST_CURL
// What platform's client over libcurl does of its own: how it builds the URL
// libcurl takes, what it checks that libcurl doesn't, and what it makes of
// what the application set on the handle.

namespace {

// Has the handle take each connection to the server, whatever the request's
// host and port, so that the URL the client builds for a host or port the
// server isn't on can be seen in the request the server gets.
struct ConnectTo {
    CURL* curl;
    curl_slist* list;
    ConnectTo(CURL* c, uint16_t port) : curl(c) {
        list = curl_slist_append(nullptr, ("::127.0.0.1:" + std::to_string(port)).c_str());
        curl_easy_setopt(curl, CURLOPT_CONNECT_TO, list);
    }
    ~ConnectTo() {
        curl_easy_setopt(curl, CURLOPT_CONNECT_TO, nullptr);
        curl_slist_free_all(list);
    }
};

}

TEST_CASE( "platform's curl client puts no port in the URL for the scheme's own",
        "[curl]" ) {
    Server server;
    CurlClient client;
    ConnectTo to(client.curl, server.port());
    server.answer(reply(OK_HELLO));
    Taken taken;
    ebisu_http_response_t out;
    REQUIRE( perform(client.http(), request("GET", "/", 0), taken, &out) == EBISU_HTTP_OK );
    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    // Plain HTTP's own port, 80, which libcurl leaves out of Host.
    CHECK( got[0].header("Host") == "127.0.0.1" );
}

TEST_CASE( "platform's curl client puts an IPv6 address in brackets in the URL",
        "[curl]" ) {
    Server server;
    CurlClient client;
    ConnectTo to(client.curl, server.port());
    server.answer(reply(OK_HELLO));
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    r.host = "::1";
    std::string expected = "[::1]:" + std::to_string(server.port());
    SECTION("with a port") {
    }
    SECTION("with the scheme's own") {
        r.port = 0;
        expected = "[::1]";
    }
    REQUIRE( perform(client.http(), r, taken, &out) == EBISU_HTTP_OK );
    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    CHECK( got[0].header("Host") == expected );
}

// A URL has no room for them: libcurl would take an empty host for none, and
// a path that doesn't start with "/" for part of the authority. khc, which
// writes the request line itself, fills in an empty method, host or path, and
// sends any other path as it is, and takes NULL headers for none.
TEST_CASE( "platform's curl client sends nothing of a request a URL can't carry",
        "[curl]" ) {
    Server server;
    CurlClient client;
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    SECTION("an empty method") {
        r.method = "";
    }
    SECTION("an empty host") {
        r.host = "";
    }
    SECTION("a path that doesn't start with /") {
        r.path = "?q=1";
    }
    SECTION("headers of a length, but NULL") {
        r.headers = nullptr;
        r.headers_length = 5;
    }
    CHECK( perform(client.http(), r, taken, &out) == EBISU_HTTP_ERR_FAIL );
    CHECK( taken.statuses.empty() );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( server.received().empty() );
}

// libcurl says CURLE_UNSUPPORTED_PROTOCOL of a scheme the handle doesn't take,
// before anything is sent, as it does of a response that isn't HTTP's once
// the request has gone: the first is the request that can't be sent.
TEST_CASE( "platform's curl client fails a request on a scheme the handle doesn't take",
        "[curl]" ) {
    Server server;
    CurlClient client;
    server.answer(reply(OK_HELLO));
    Taken first;
    ebisu_http_response_t out;
    // One request sent first, which a size libcurl kept of it mustn't count
    // for the next.
    REQUIRE( perform(client.http(), request("GET", "/", server.port()), first, &out) ==
            EBISU_HTTP_OK );
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(client.curl, CURLOPT_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(client.curl, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS);
#endif
    Taken taken;
    CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_ERR_FAIL );
    CHECK( taken.statuses.empty() );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( server.received().size() == 1 );
}

// libcurl's way of cancelling a request is the application's progress
// callback, set on the handle, returning other than 0.
TEST_CASE( "platform's curl client says a request the progress callback stopped was cancelled",
        "[curl]" ) {
    Server server;
    CurlClient client;
    server.answer(reply(OK_HELLO));
    curl_easy_setopt(client.curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(client.curl, CURLOPT_XFERINFOFUNCTION,
            +[](void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int { return 1; });
    Taken taken;
    ebisu_http_response_t out;
    CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_ERR_CANCELLED );
    CHECK( out.status == 0 );
}

// The proxy's response to CONNECT isn't the server's, so the handler has the
// server's alone.
TEST_CASE( "platform's curl client hands over no response of a proxy's tunnel", "[curl]" ) {
    // The server is the proxy too: it answers CONNECT, then the request that
    // comes through the tunnel on the same connection.
    Server server;
    CurlClient client;
    server.answer(reply("HTTP/1.1 200 Connection established\r\nX-Proxy: 1\r\n\r\n"));
    server.answer(reply(OK_HELLO));
    std::string proxy = "http://127.0.0.1:" + std::to_string(server.port());
    curl_easy_setopt(client.curl, CURLOPT_PROXY, proxy.c_str());
    curl_easy_setopt(client.curl, CURLOPT_HTTPPROXYTUNNEL, 1L);
    Taken taken;
    ebisu_http_response_t out;
    REQUIRE( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_OK );
    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 2 );
    CHECK( got[0].method == "CONNECT" );
    CHECK( got[1].method == "GET" );
    CHECK( taken.statuses == std::vector<uint16_t>{ 200 } );
    CHECK( !taken.has_header("X-Proxy: 1") );
    CHECK( taken.body == "hello" );
}

// Over TLS the request goes to an https URL, and a server that answers in
// plain text fails the handshake.
TEST_CASE( "platform's curl client says TLS failed where the server isn't TLS's", "[curl]" ) {
    Greeter greeter("HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n");
    CurlClient client;
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", greeter.port());
    r.tls = true;
    CHECK( perform(client.http(), r, taken, &out) == EBISU_HTTP_ERR_CONNECT );
    CHECK( out.sock_error == EBISU_SOCK_ERROR_TLS );
    CHECK( taken.statuses.empty() );
}
#endif

#ifdef EBISU_TEST_WINHTTP
// What platform's client over WinHTTP does of its own: what it refuses that
// WinHTTP would send otherwise than given, what it sets on the request and
// what it keeps of the session's.

// WinHTTP takes the request as UTF-16, so the client takes ASCII alone, as
// it can give that as it is, and sends a backslash in the path as a slash.
TEST_CASE( "platform's WinHTTP client sends nothing of a request it can't send as given",
        "[winhttp]" ) {
    Server server;
    WinHttpClient client;
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    std::string headers;
    SECTION("in the method") {
        r.method = "G\xc3\x89T";
    }
    SECTION("in the host") {
        r.host = "h\xc3\xa9.example";
    }
    SECTION("in the path") {
        r.path = "/caf\xc3\xa9";
    }
    SECTION("a backslash in the path") {
        r.path = "/a\\b";
    }
    SECTION("in a header") {
        headers = "X-Name: caf\xc3\xa9\r\n";
        r.headers = headers.data();
        r.headers_length = headers.size();
    }
    CHECK( perform(client.http(), r, taken, &out) == EBISU_HTTP_ERR_FAIL );
    CHECK( taken.statuses.empty() );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( server.received().empty() );
}

// ebisu_http.h has the path percent-encoded already, so the client has
// WinHTTP send it as it is, where WinHTTP would escape what it takes for
// unsafe, such as these.
TEST_CASE( "platform's WinHTTP client sends the path as it is given", "[winhttp]" ) {
    Server server;
    WinHttpClient client;
    server.answer(reply(OK_HELLO));
    Taken taken;
    ebisu_http_response_t out;
    const char path[] = "/a\"<b>{c}|d^e`f%41?g=\"<h>\"&i={j}";
    REQUIRE( perform(client.http(), request("GET", path, server.port()), taken, &out) ==
            EBISU_HTTP_OK );
    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    CHECK( got[0].target == path );
}

TEST_CASE( "platform's WinHTTP client sends nothing of a request without a method, host or path",
        "[winhttp]" ) {
    Server server;
    WinHttpClient client;
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    SECTION("an empty method") {
        r.method = "";
    }
    SECTION("an empty host") {
        r.host = "";
    }
    SECTION("a path that doesn't start with /") {
        r.path = "?q=1";
    }
    SECTION("headers of a length, but NULL") {
        r.headers = nullptr;
        r.headers_length = 5;
    }
    CHECK( perform(client.http(), r, taken, &out) == EBISU_HTTP_ERR_FAIL );
    CHECK( taken.statuses.empty() );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( server.received().empty() );
}

TEST_CASE( "platform's WinHTTP client connects to an IPv6 address, in brackets in Host",
        "[winhttp]" ) {
    Server server(true);
    WinHttpClient client;
    server.answer(reply(OK_HELLO));
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    r.host = "::1";
    REQUIRE( perform(client.http(), r, taken, &out) == EBISU_HTTP_OK );
    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    CHECK( got[0].header("Host") == "[::1]:" + std::to_string(server.port()) );
    CHECK( taken.body == "hello" );
}

// Through a proxy, which the server is, the request goes whatever the host,
// which needn't resolve: its target is the whole URL, which has the port only
// if it isn't the scheme's own, as Host does.
TEST_CASE( "platform's WinHTTP client puts the port in Host only if it isn't the scheme's own",
        "[winhttp]" ) {
    Server server;
    const std::wstring proxy = L"127.0.0.1:" + std::to_wstring(server.port());
    WinHttpClient client(WINHTTP_ACCESS_TYPE_NAMED_PROXY, proxy.c_str());
    server.answer(reply(OK_HELLO));
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/a?b=1", 0);
    r.host = "server.invalid";
    std::string target = "http://server.invalid/a?b=1";
    std::string host = "server.invalid";
    SECTION("the scheme's own") {
    }
    SECTION("another") {
        r.port = 8080;
        target = "http://server.invalid:8080/a?b=1";
        host = "server.invalid:8080";
    }
    REQUIRE( perform(client.http(), r, taken, &out) == EBISU_HTTP_OK );
    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 1 );
    CHECK( got[0].target == target );
    CHECK( got[0].header("Host") == host );
}

// The request's time runs from the call to perform, the handler's included.
TEST_CASE( "platform's WinHTTP client times out a request whose handler takes its time",
        "[winhttp]" ) {
    Server server;
    WinHttpClient client;
    server.answer(reply(OK_HELLO));
    Taken taken;
    taken.response_ms = 500;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    r.timeout_ms = 300;
    CHECK( perform(client.http(), r, taken, &out) == EBISU_HTTP_ERR_TIMEOUT );
    CHECK( taken.body.empty() );
}

// Framing that something else on the way may have read another way (RFC 9112,
// section 6.3), as khc refuses it.
TEST_CASE( "platform's WinHTTP client takes no response with both Transfer-Encoding and "
        "Content-Length", "[winhttp]" ) {
    Server server;
    WinHttpClient client;
    server.answer(reply(
            "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 50\r\n\r\n"
            "5\r\nhello\r\n0\r\n\r\n", true));
    Taken taken;
    ebisu_http_response_t out;
    CHECK( perform(client.http(), request("GET", "/", server.port()), taken, &out) ==
            EBISU_HTTP_ERR_INVALID_RESPONSE );
    CHECK( taken.statuses.empty() );
    CHECK( taken.body.empty() );
}

// Each request is the one it is given: a cookie a response set isn't sent.
TEST_CASE( "platform's WinHTTP client keeps no cookie", "[winhttp]" ) {
    Server server;
    WinHttpClient client;
    server.answer(reply("HTTP/1.1 200 OK\r\nSet-Cookie: id=7; Path=/\r\nContent-Length: 0\r\n\r\n"));
    server.answer(reply(OK_HELLO));
    Taken first;
    Taken second;
    ebisu_http_response_t out;
    REQUIRE( perform(client.http(), request("GET", "/", server.port()), first, &out) ==
            EBISU_HTTP_OK );
    CHECK( first.has_header("Set-Cookie: id=7; Path=/") );
    REQUIRE( perform(client.http(), request("GET", "/", server.port()), second, &out) ==
            EBISU_HTTP_OK );
    std::vector<Received> got = server.received();
    REQUIRE( got.size() == 2 );
    CHECK( !got[1].has("Cookie") );
}

// The session's timeouts are the application's: a request's own cuts them
// short, but never makes them longer.
TEST_CASE( "platform's WinHTTP client keeps the session's timeouts where they are shorter",
        "[winhttp]" ) {
    Server server;
    WinHttpClient client;
    REQUIRE( WinHttpSetTimeouts(client.session, 0, 60000, 30000, 300) );
    Reply hang;
    hang.hang = true;
    server.answer(hang);
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", server.port());
    r.timeout_ms = 20000;
    auto start = std::chrono::steady_clock::now();
    CHECK( perform(client.http(), r, taken, &out) == EBISU_HTTP_ERR_TIMEOUT );
    auto took = std::chrono::steady_clock::now() - start;
    CHECK( took >= std::chrono::milliseconds(250) );
    CHECK( took < std::chrono::seconds(10) );
}

// Over TLS the request goes to an https URL, and a server that refuses the
// handshake fails it. One that answers in plain text would leave Schannel
// waiting for the rest of a record as long as its first bytes say.
TEST_CASE( "platform's WinHTTP client says TLS failed where the server refuses the handshake",
        "[winhttp]" ) {
    // A fatal alert, internal_error, of TLS 1.2.
    Greeter greeter(std::string("\x15\x03\x03\x00\x02\x02\x50", 7));
    WinHttpClient client;
    Taken taken;
    ebisu_http_response_t out;
    ebisu_http_request_t r = request("GET", "/", greeter.port());
    r.tls = true;
    const ebisu_http_code_t res = perform(client.http(), r, taken, &out);
    INFO( "sock_error " << out.sock_error << ", detail " << out.sock_error_detail );
    CHECK( res == EBISU_HTTP_ERR_CONNECT );
    CHECK( out.sock_error == EBISU_SOCK_ERROR_TLS );
    CHECK( taken.statuses.empty() );
}
#endif
