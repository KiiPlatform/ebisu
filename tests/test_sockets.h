// The tests' own sockets, for the servers and peers they run on the loopback,
// as Winsock or POSIX has them: the suites of what every HTTP client and every
// socket does share them.
#ifndef EBISU_TEST_SOCKETS_H
#define EBISU_TEST_SOCKETS_H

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

#endif // EBISU_TEST_SOCKETS_H
