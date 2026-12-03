#ifndef __KHC_CORE_SOCKET
#define __KHC_CORE_SOCKET

#include <ebisu_server_clock.h>
#include <ebisu_socket.h>
#include "khc.h"
#include "kii.h"
#include "ltest_platform.h"

#include <ebisu_platform_socket.h>
#include <ebisu_socket_options.h>

#include <chrono>
#include <functional>
#include <string>

namespace ebisu {
namespace ltest {

// A lock that is a mutex.
struct MutexLock {
    struct Link {
        ebisu_lock_t base;
        MutexLock* owner;
    } link;
    ltest::mutex mutex;

    MutexLock() {
        static const ebisu_lock_ops_t ops = {
            [](ebisu_lock_t* self) { ((Link*)self)->owner->mutex.lock(); },
            [](ebisu_lock_t* self) { ((Link*)self)->owner->mutex.unlock(); },
        };
        link.base.ops = &ops;
        link.owner = this;
    }
    MutexLock(const MutexLock&) = delete;
    MutexLock& operator=(const MutexLock&) = delete;

    ebisu_lock_t* get() {
        return &link.base;
    }
};

// The system the large tests run tasks with: each task is a thread, given to
// keep, delays sleep, and the monotonic clock is steady_ms().
struct ThreadSystem {
    struct Link {
        ebisu_system_t base;
        ThreadSystem* owner;
    } link;
    std::function<void(ltest::thread)> keep;

    ThreadSystem() {
        static const ebisu_system_ops_t ops = {
            [](ebisu_system_t* self, const char*, EBISU_TASK_ENTRY entry, void* entry_param) {
                ((Link*)self)->owner->keep(ltest::thread(entry, entry_param));
                return EBISU_TASK_OK;
            },
            [](ebisu_system_t*, uint32_t msec) {
                sleep_for(std::chrono::milliseconds(msec));
            },
            [](ebisu_system_t*) { return steady_ms(); },
            // No locks or clock of the system's.
            nullptr,
            nullptr,
            nullptr,
        };
        link.base.ops = &ops;
        link.owner = this;
    }
    ThreadSystem(const ThreadSystem&) = delete;
    ThreadSystem& operator=(const ThreadSystem&) = delete;

    ebisu_system_t* get() {
        return &link.base;
    }
};

// The time the server's certificate is checked at, as a device without a
// real-time clock has it: the floor until the first response to a kii_t it is
// set on, the time the server stated from then on. One for every test, with a
// lock, for the push task's thread.
inline ebisu_clock_t* test_clock()
{
    struct Clock {
        ThreadSystem system;
        MutexLock lock;
        ebisu_server_clock_t clock;
        Clock() {
            ebisu_server_clock_init(&clock, system.get());
            ebisu_server_clock_set_lock(&clock, lock.get());
        }
    };
    static Clock c;
    return &c.clock.base;
}

// The TLS configuration every socket shares, of the platform's TLS port,
// set up with the first socket: certificates checked at test_clock()'s time,
// against the system's CA certificates, or on a board as board_tls_init() sets
// it up. NULL if it couldn't be set up.
inline ebisu_platform_tls_t* platform_tls()
{
    struct Tls {
        ebisu_platform_tls_t tls;
        bool ok;
        Tls() {
            ebisu_tls_options_t options;
            ebisu_tls_options_init(&options);
            options.clock = test_clock();
#ifdef EBISU_LTEST_BOARD
            ok = board_tls_init(&tls, &options);
#else
            ok = ebisu_platform_tls_init(&tls, &options, nullptr);
#endif
        }
    };
    static Tls t;
    return t.ok ? &t.tls : nullptr;
}

// The platform's socket, with TLS, set up from options: socket is what ebisu
// is given, NULL until it is set up, or if a port refused an option.
struct platform_socket_t {
    ebisu_platform_tls_socket_t platform;
    ebisu_socket_t* socket = nullptr;
};

// Sets the socket up with the timeouts and the configuration every socket
// shares, and on a board the board's logger.
inline void init_platform_socket(platform_socket_t* sock, unsigned int to_recv,
        unsigned int to_send)
{
    ebisu_socket_options_t options;
    ebisu_socket_options_init(&options);
    options.to_recv = to_recv;
    options.to_send = to_send;
#ifdef EBISU_LTEST_BOARD
    options.logger = board_logger();
#endif
    ebisu_platform_tls_t* tls = platform_tls();
    sock->socket = tls == nullptr ? nullptr :
        ebisu_platform_tls_socket_init(&sock->platform, tls, &options);
}

namespace ssl {
// TLS, through the platform's socket.
extern const ebisu_socket_ops_t ops;
}

namespace tcp {
// Plain TCP, on the platform sample's socket alone.
extern const ebisu_socket_ops_t ops;
}

namespace ssl {

// One connection, as TLS or as plain TCP.
struct SSLData
{
    struct Link {
        ebisu_socket_t base;
        SSLData* owner;
    };
    // The platform's TLS socket, and its plain TCP one, for PLAIN_HTTP.
    platform_socket_t platform;
    ebisu_platform_tcp_socket_t plain_tcp;
    ebisu_socket_t* plain_socket;
    Link tls_link;
    Link tcp_link;
    // khc on http(), for what takes an HTTP client.
    khc_t khc;

    SSLData() {
        // No timeouts.
        init_platform_socket(&platform, 0, 0);
        ebisu_socket_options_t options;
        ebisu_socket_options_init(&options);
        plain_socket = ebisu_platform_tcp_socket_init(&plain_tcp, &options);
        tls_link.base.ops = &ssl::ops;
        tls_link.owner = this;
        tcp_link.base.ops = &tcp::ops;
        tcp_link.owner = this;
        khc_init(&khc);
        khc_set_socket(&khc, http());
    }
    SSLData(const SSLData&) = delete;
    SSLData& operator=(const SSLData&) = delete;

    // The platform's socket, with its TLS, and its plain one: NULL if not
    // set up.
    ebisu_socket_t* sample() {
        return platform.socket;
    }
    ebisu_socket_t* plain() {
        return plain_socket;
    }
    ebisu_socket_t* tls() {
        return &tls_link.base;
    }
    ebisu_socket_t* tcp() {
        return &tcp_link.base;
    }
    // What HTTP requests go on: plain TCP in a PLAIN_HTTP build.
    ebisu_socket_t* http() {
#ifdef PLAIN_HTTP
        return tcp();
#else
        return tls();
#endif
    }
    // khc on http().
    ebisu_http_t* client() {
        return &khc.base;
    }
};

inline SSLData* data_of(ebisu_socket_t* self)
{
    return ((SSLData::Link*)self)->owner;
}

}

// A socket passing everything on to another, and giving each send's data to
// on_sent.
struct ObservedSocket {
    struct Link {
        ebisu_socket_t base;
        ObservedSocket* owner;
    } link;
    ebisu_socket_t* inner;
    std::function<void(const char* data, size_t length)> on_sent;

    explicit ObservedSocket(ebisu_socket_t* inner) : inner(inner) {
        static const ebisu_socket_ops_t ops = {
            [](ebisu_socket_t* self, const char* host, uint16_t port) {
                ebisu_socket_t* in = ((Link*)self)->owner->inner;
                return in->ops->connect(in, host, port);
            },
            [](ebisu_socket_t* self, const char* buffer, size_t length, size_t* out_sent_length) {
                ObservedSocket* o = ((Link*)self)->owner;
                ebisu_sock_code_t res = o->inner->ops->send(o->inner, buffer, length, out_sent_length);
                if (res == EBISU_SOCK_OK && o->on_sent) {
                    o->on_sent(buffer, *out_sent_length);
                }
                return res;
            },
            [](ebisu_socket_t* self, char* buffer, size_t length_to_read, size_t* out_actual_length) {
                ebisu_socket_t* in = ((Link*)self)->owner->inner;
                return in->ops->recv(in, buffer, length_to_read, out_actual_length);
            },
            [](ebisu_socket_t* self) {
                ebisu_socket_t* in = ((Link*)self)->owner->inner;
                return in->ops->close(in);
            },
            NULL,
            NULL,
            NULL,
        };
        link.base.ops = &ops;
        link.owner = this;
    }
    ObservedSocket(const ObservedSocket&) = delete;
    ObservedSocket& operator=(const ObservedSocket&) = delete;

    ebisu_socket_t* get() {
        return &link.base;
    }
};

// khc on an ObservedSocket, for what takes an HTTP client.
struct ObservedHttp {
    ObservedSocket socket;
    khc_t khc;

    explicit ObservedHttp(ebisu_socket_t* inner) : socket(inner) {
        khc_init(&khc);
        khc_set_socket(&khc, socket.get());
    }
    ObservedHttp(const ObservedHttp&) = delete;
    ObservedHttp& operator=(const ObservedHttp&) = delete;

    ebisu_http_t* get() {
        return &khc.base;
    }
};

}
}

#endif /* __KHC_CORE_SOCKET */
