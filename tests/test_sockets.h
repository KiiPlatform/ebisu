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
