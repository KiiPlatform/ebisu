// The socket callbacks of secure_socket_impl.h: TLS through the platform's
// TLS socket, of ebisu_platform_socket.h, so the large tests run it against
// the live server, and PLAIN_HTTP through its TCP socket alone. With
// SOCKET_LOG, what is sent and received is printed.

#include "secure_socket_impl.h"

#ifdef _WIN32
#include <winsock2.h>
#endif

#include <stdio.h>

namespace {

#ifdef _WIN32
// Winsock has to be started before the first socket is made, and the suites'
// main() is Catch's.
struct WinsockStartup {
    WinsockStartup() {
        WSADATA data;
        int err = WSAStartup(MAKEWORD(2, 2), &data);
        if (err != 0) {
            printf("WSAStartup failed: %d\n", err);
        }
    }
    ~WinsockStartup() {
        WSACleanup();
    }
} winsock_startup;
#endif

ebisu_socket_t* tls_socket(ebisu_socket_t* self)
{
    return ebisu::ltest::ssl::data_of(self)->sample();
}

ebisu_socket_t* tcp_socket(ebisu_socket_t* self)
{
    return ebisu::ltest::ssl::data_of(self)->plain();
}

void log_data(ebisu_sock_code_t res, const char* buffer, size_t length)
{
#ifdef SOCKET_LOG
    if (res == EBISU_SOCK_OK) {
        printf("%.*s", (int)length, buffer);
    }
#else
    (void)res;
    (void)buffer;
    (void)length;
#endif
}

void log_close()
{
#ifdef SOCKET_LOG
    printf("\n----------------------------------------------------------------------------------------------------\n\n\n");
#endif
}

ebisu_sock_code_t connect_on(ebisu_socket_t* sock, const char* host, uint16_t port)
{
    return sock == nullptr ? EBISU_SOCK_FAIL : sock->ops->connect(sock, host, port);
}

ebisu_sock_code_t send_on(ebisu_socket_t* sock, const char* buffer, size_t length,
        size_t* out_sent_length)
{
    ebisu_sock_code_t res = sock->ops->send(sock, buffer, length, out_sent_length);
    log_data(res, buffer, *out_sent_length);
    return res;
}

ebisu_sock_code_t recv_on(ebisu_socket_t* sock, char* buffer, size_t length_to_read,
        size_t* out_actual_length)
{
    ebisu_sock_code_t res = sock->ops->recv(sock, buffer, length_to_read, out_actual_length);
    log_data(res, buffer, *out_actual_length);
    return res;
}

ebisu_sock_code_t close_on(ebisu_socket_t* sock)
{
    ebisu_sock_code_t res = sock == nullptr ? EBISU_SOCK_OK : sock->ops->close(sock);
    log_close();
    return res;
}

ebisu_sock_code_t connect_tls(ebisu_socket_t* self, const char* host, uint16_t port)
{
    return connect_on(tls_socket(self), host, port);
}

ebisu_sock_code_t send_tls(ebisu_socket_t* self, const char* buffer, size_t length,
        size_t* out_sent_length)
{
    return send_on(tls_socket(self), buffer, length, out_sent_length);
}

ebisu_sock_code_t recv_tls(ebisu_socket_t* self, char* buffer, size_t length_to_read,
        size_t* out_actual_length)
{
    return recv_on(tls_socket(self), buffer, length_to_read, out_actual_length);
}

ebisu_sock_code_t close_tls(ebisu_socket_t* self)
{
    return close_on(tls_socket(self));
}

ebisu_sock_code_t connect_tcp(ebisu_socket_t* self, const char* host, uint16_t port)
{
    return connect_on(tcp_socket(self), host, port);
}

ebisu_sock_code_t send_tcp(ebisu_socket_t* self, const char* buffer, size_t length,
        size_t* out_sent_length)
{
    return send_on(tcp_socket(self), buffer, length, out_sent_length);
}

ebisu_sock_code_t recv_tcp(ebisu_socket_t* self, char* buffer, size_t length_to_read,
        size_t* out_actual_length)
{
    return recv_on(tcp_socket(self), buffer, length_to_read, out_actual_length);
}

ebisu_sock_code_t close_tcp(ebisu_socket_t* self)
{
    return close_on(tcp_socket(self));
}

}

const ebisu_socket_ops_t ebisu::ltest::ssl::ops = {
    connect_tls, send_tls, recv_tls, close_tls, NULL, NULL, NULL
};

const ebisu_socket_ops_t ebisu::ltest::tcp::ops = {
    connect_tcp, send_tcp, recv_tcp, close_tcp, NULL, NULL, NULL
};
