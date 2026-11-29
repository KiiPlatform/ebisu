// What every MQTT client does, as core's ebisu_mqtt.h has it, whichever it is:
// kmqtt over the POSIX port's socket, and where libmosquitto is, platform's
// client over it. Each case runs on each, against a broker of the test's own
// on 127.0.0.1, which answers as the case says and records what it got.
//
// What a client does of its own, such as kmqtt's buffer, how it times the
// keep-alive, or when it acknowledges a message received, is in its own suite.

#include "catch_amalgamated.hpp"
#include "test_sockets.h"

#include <ebisu_mqtt.h>
#include <ebisu_posix.h>
#include <kmqtt.h>
#ifdef EBISU_TEST_MOSQUITTO
#include <ebisu_mosquitto.h>
#endif

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>
#include <errno.h>
#include <string.h>

namespace {

std::string bytes(std::initializer_list<int> list) {
    std::string s;
    for (int b : list) {
        s.push_back((char)b);
    }
    return s;
}

std::string string_field(const std::string& s) {
    return bytes({ (int)(s.size() >> 8), (int)(s.size() & 0xff) }) + s;
}

std::string packet(int byte1, const std::string& rest) {
    std::string p(1, (char)byte1);
    size_t length = rest.size();
    do {
        unsigned char d = (unsigned char)(length % 128);
        length /= 128;
        if (length > 0) {
            d |= 0x80;
        }
        p.push_back((char)d);
    } while (length > 0);
    return p + rest;
}

// A packet as the broker read it.
struct Packet {
    unsigned char byte1 = 0;
    std::string rest;
    unsigned type() const { return byte1 >> 4; }
    // The packet identifier where it starts the variable header, as in
    // SUBSCRIBE and PUBACK.
    uint16_t id_at(size_t at) const {
        return (uint16_t)(((unsigned char)rest[at] << 8) | (unsigned char)rest[at + 1]);
    }
};

// CONNECT's fields, as the broker read them.
struct Connect {
    std::string protocol;
    int level = 0;
    int flags = 0;
    int keep_alive = 0;
    std::string client_id;
    std::string will_topic;
    std::string will_payload;
    std::string username;
    std::string password;
};

Connect parse_connect(const Packet& p) {
    Connect c;
    size_t at = 0;
    auto field = [&p, &at]() {
        size_t n = ((unsigned char)p.rest[at] << 8) | (unsigned char)p.rest[at + 1];
        std::string s = p.rest.substr(at + 2, n);
        at += 2 + n;
        return s;
    };
    c.protocol = field();
    c.level = (unsigned char)p.rest[at];
    c.flags = (unsigned char)p.rest[at + 1];
    c.keep_alive = ((unsigned char)p.rest[at + 2] << 8) | (unsigned char)p.rest[at + 3];
    at += 4;
    c.client_id = field();
    if (c.flags & 0x04) {
        c.will_topic = field();
        c.will_payload = field();
    }
    if (c.flags & 0x80) {
        c.username = field();
    }
    if (c.flags & 0x40) {
        c.password = field();
    }
    return c;
}

const int CONNECT = 1, PUBLISH = 3, PUBACK = 4, SUBSCRIBE = 8, PINGREQ = 12, DISCONNECT = 14;

class Broker {
public:
    // CONNACK's return code, or -1 for no CONNACK, and its Session Present.
    std::atomic<int> connack{0};
    bool session_present = false;
    // Sent right behind CONNACK, in the same write, as a broker sends what a
    // session kept.
    std::string after_connack;
    // SUBACK's codes, one for each filter, or as many as given.
    std::string suback_codes = std::string(1, '\0');
    // Whether SUBACK grants each filter the QoS asked for, whatever
    // suback_codes says.
    bool grant_asked = false;
    // Sent before SUBACK.
    std::string before_suback;
    // Whether a PUBLISH at QoS 1 gets its PUBACK, and PINGREQ its PINGRESP.
    std::atomic<bool> pubacks{true};
    bool pingresps = true;

    Broker() {
        listener_ = socket(AF_INET, SOCK_STREAM, 0);
        REQUIRE( listener_ >= 0 );
        int on = 1;
        setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
        sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        REQUIRE( bind(listener_, (sockaddr*)&addr, sizeof(addr)) == 0 );
        REQUIRE( listen(listener_, 4) == 0 );
        socklen_t len = sizeof(addr);
        REQUIRE( getsockname(listener_, (sockaddr*)&addr, &len) == 0 );
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this] { run(); });
    }
    ~Broker() {
        stop_ = true;
        thread_.join();
        close(listener_);
    }
    Broker(const Broker&) = delete;
    Broker& operator=(const Broker&) = delete;

    uint16_t port() const { return port_; }

    std::vector<Packet> received() {
        std::lock_guard<std::mutex> lock(mutex_);
        return received_;
    }
    // The packets of a type received, in order.
    std::vector<Packet> received(int type) {
        std::vector<Packet> of;
        for (const Packet& p : received()) {
            if ((int)p.type() == type) {
                of.push_back(p);
            }
        }
        return of;
    }
    // Waits until a packet of the type has come, as many as count.
    bool wait_for(int type, size_t count = 1) {
        for (int i = 0; i < 300; ++i) {
            if (received(type).size() >= count) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }
    // Sends bytes to the client on the connection, once there is one.
    void send_to_client(const std::string& b) {
        std::lock_guard<std::mutex> lock(mutex_);
        outbox_.push_back(b);
    }
    // Closes the connection, as a broker going away would.
    void drop() { drop_ = true; }
    bool closed_by_client() const { return closed_by_client_; }
    int connections() const { return connections_; }

private:
    bool readable(int fd, int ms) {
        pollfd p = { fd, POLLIN, 0 };
        return poll(&p, 1, ms) > 0;
    }
    void write_all(int fd, const std::string& b) {
        size_t sent = 0;
        while (sent < b.size()) {
            ssize_t n = ::send(fd, b.data() + sent, b.size() - sent, MSG_NOSIGNAL);
            if (n <= 0) {
                return;
            }
            sent += (size_t)n;
        }
    }
    // The next packet in buf, if it is whole.
    bool take(std::string& buf, Packet* out) {
        if (buf.size() < 2) {
            return false;
        }
        size_t length = 0, mult = 1, at = 1;
        while (true) {
            if (at >= buf.size()) {
                return false;
            }
            unsigned char d = (unsigned char)buf[at++];
            length += (d & 0x7f) * mult;
            mult *= 128;
            if (!(d & 0x80)) {
                break;
            }
        }
        if (buf.size() < at + length) {
            return false;
        }
        out->byte1 = (unsigned char)buf[0];
        out->rest = buf.substr(at, length);
        buf.erase(0, at + length);
        return true;
    }
    void answer(int fd, const Packet& p) {
        switch (p.type()) {
            case CONNECT:
                if (connack >= 0) {
                    write_all(fd, bytes({ 0x20, 0x02, session_present ? 1 : 0, connack }) +
                            after_connack);
                }
                break;
            case SUBSCRIBE: {
                std::string codes = suback_codes;
                if (grant_asked) {
                    // Each filter's length, the filter, and its QoS.
                    codes.clear();
                    size_t at = 2;
                    while (at + 2 <= p.rest.size()) {
                        size_t n = ((unsigned char)p.rest[at] << 8) | (unsigned char)p.rest[at + 1];
                        at += 2 + n;
                        codes.push_back(p.rest[at++]);
                    }
                }
                write_all(fd, before_suback);
                write_all(fd, packet(0x90, p.rest.substr(0, 2) + codes));
                break;
            }
            case PUBLISH:
                if (((p.byte1 >> 1) & 3) == 1 && pubacks) {
                    size_t n = ((unsigned char)p.rest[0] << 8) | (unsigned char)p.rest[1];
                    write_all(fd, bytes({ 0x40, 0x02 }) + p.rest.substr(2 + n, 2));
                }
                break;
            case PINGREQ:
                if (pingresps) {
                    write_all(fd, bytes({ 0xd0, 0x00 }));
                }
                break;
            default:
                break;
        }
    }
    void serve(int fd) {
        std::string buf;
        while (!stop_ && !drop_) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                while (!outbox_.empty()) {
                    write_all(fd, outbox_.front());
                    outbox_.pop_front();
                }
            }
            if (!readable(fd, 10)) {
                continue;
            }
            char chunk[4096];
            ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
            if (n <= 0) {
                closed_by_client_ = true;
                return;
            }
            buf.append(chunk, (size_t)n);
            Packet p;
            while (take(buf, &p)) {
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    received_.push_back(p);
                }
                answer(fd, p);
            }
        }
    }
    void run() {
        while (!stop_) {
            if (!readable(listener_, 10)) {
                continue;
            }
            int fd = accept(listener_, nullptr, nullptr);
            if (fd < 0) {
                continue;
            }
            ++connections_;
            drop_ = false;
            serve(fd);
            close(fd);
        }
    }

    int listener_ = -1;
    uint16_t port_ = 0;
    std::atomic<bool> stop_{false};
    std::atomic<bool> drop_{false};
    std::atomic<bool> closed_by_client_{false};
    std::atomic<int> connections_{0};
    std::mutex mutex_;
    std::vector<Packet> received_;
    std::deque<std::string> outbox_;
    std::thread thread_;
};

uint16_t closed_port() {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    bind(fd, (sockaddr*)&addr, sizeof(addr));
    socklen_t len = sizeof(addr);
    getsockname(fd, (sockaddr*)&addr, &len);
    close(fd);
    return ntohs(addr.sin_port);
}

// What the handler is given.
struct Handled {
    struct Message {
        std::string topic;
        std::string payload;
        uint8_t qos;
        bool retain;
        uint16_t packet_id;
    };
    std::vector<Message> messages;
    std::vector<uint16_t> pubacks;
    ebisu_mqtt_handler_t handler;

    Handled() {
        handler.on_message = [](const ebisu_mqtt_message_t* m, void* userdata) {
            ((Handled*)userdata)->messages.push_back({ std::string(m->topic, m->topic_length),
                    std::string(m->payload, m->payload_length), m->qos, m->retain, m->packet_id });
        };
        handler.on_puback = [](uint16_t id, void* userdata) {
            ((Handled*)userdata)->pubacks.push_back(id);
        };
        handler.on_dropped = nullptr;
        handler.userdata = this;
    }
};

// kmqtt over the POSIX port's socket of plain TCP, with a receive timeout of
// a second, which the keep-alive is longer than.
struct KmqttClient {
    ebisu_posix_tcp_socket_t sock;
    char buff[2048];
    kmqtt_t kmqtt;
    KmqttClient() {
        ebisu_posix_tcp_socket_init(&sock, 1, 1);
        kmqtt_init(&kmqtt);
        kmqtt_set_socket(&kmqtt, &sock.base, 1);
        kmqtt_set_buff(&kmqtt, buff, sizeof(buff));
        kmqtt_set_system(&kmqtt, ebisu_posix_system());
    }
    ~KmqttClient() { kmqtt.base.ops->disconnect(&kmqtt.base); }
    ebisu_mqtt_t* mqtt() { return &kmqtt.base; }
};

#ifdef EBISU_TEST_MOSQUITTO
struct MosquittoGlobal {
    MosquittoGlobal() { mosquitto_lib_init(); }
    ~MosquittoGlobal() { mosquitto_lib_cleanup(); }
};

// platform's client, as an application sets one up.
struct MosquittoClient {
    ebisu_mosquitto_mqtt_t client;
    MosquittoClient() {
        static MosquittoGlobal global;
        ebisu_mosquitto_mqtt_init(&client);
        ebisu_mosquitto_mqtt_set_timeout(&client, 2000);
    }
    ~MosquittoClient() { ebisu_mosquitto_mqtt_destroy(&client); }
    ebisu_mqtt_t* mqtt() { return &client.base; }
};

using Clients = std::tuple<KmqttClient, MosquittoClient>;
#else
using Clients = std::tuple<KmqttClient>;
#endif

ebisu_mqtt_connect_t connect_to(uint16_t port) {
    ebisu_mqtt_connect_t c;
    memset(&c, 0, sizeof(c));
    c.host = "127.0.0.1";
    c.port = port;
    c.tls = false;
    c.version = EBISU_MQTT_VERSION_3_1_1;
    c.client_id = "client-1";
    c.username = "user";
    c.password = "secret";
    c.keep_alive_sec = 60;
    c.clean_session = true;
    c.will = nullptr;
    return c;
}

template <class Client>
ebisu_mqtt_code_t connect(Client& client, const ebisu_mqtt_connect_t& c,
        ebisu_mqtt_status_t* status) {
    return client.mqtt()->ops->connect(client.mqtt(), &c, status);
}

// Waits until the handler has had something, a wait at a time, or a few
// seconds have gone.
template <class Client>
ebisu_mqtt_code_t wait_until(Client& client, Handled& handled,
        const std::function<bool()>& done) {
    ebisu_mqtt_status_t status;
    for (int i = 0; i < 30 && !done(); ++i) {
        ebisu_mqtt_code_t res = client.mqtt()->ops->wait(client.mqtt(), 100, &handled.handler,
                &status);
        if (res != EBISU_MQTT_OK) {
            return res;
        }
    }
    return EBISU_MQTT_OK;
}

}

TEMPLATE_LIST_TEST_CASE( "An MQTT client connects with what CONNECT is given",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_connect_t c = connect_to(broker.port());
    ebisu_mqtt_message_t will;
    memset(&will, 0, sizeof(will));
    std::string expected_protocol = "MQTT";
    int expected_level = 4;

    bool session_present = false;
    SECTION("MQTT 3.1.1, a clean session") {
    }
    // A keep-alive of 0 is none, which MQTT allows.
    SECTION("MQTT 3.1.1, with no keep-alive, user name or password") {
        c.keep_alive_sec = 0;
        c.username = nullptr;
        c.password = nullptr;
    }
    SECTION("MQTT 3.1.1, a session the broker kept") {
        c.clean_session = false;
        broker.session_present = true;
        session_present = true;
    }
    // Which has no Session Present: that bit of CONNACK is reserved.
    SECTION("MQTT 3.1, a session the broker keeps, and a will") {
        c.version = EBISU_MQTT_VERSION_3_1;
        c.clean_session = false;
        will.topic = "devices/1/gone";
        will.topic_length = strlen(will.topic);
        will.payload = "bye";
        will.payload_length = 3;
        will.qos = 1;
        will.retain = true;
        c.will = &will;
        expected_protocol = "MQIsdp";
        expected_level = 3;
        broker.session_present = true;
    }

    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, c, &status) == EBISU_MQTT_OK );
    CHECK( status.connack == 0 );
    CHECK( status.session_present == session_present );
    REQUIRE( broker.wait_for(CONNECT) );
    Connect got = parse_connect(broker.received(CONNECT)[0]);
    CHECK( got.protocol == expected_protocol );
    CHECK( got.level == expected_level );
    CHECK( got.client_id == "client-1" );
    CHECK( ((got.flags & 0x80) != 0) == (c.username != nullptr) );
    CHECK( ((got.flags & 0x40) != 0) == (c.password != nullptr) );
    CHECK( got.username == std::string(c.username != nullptr ? "user" : "") );
    CHECK( got.password == std::string(c.password != nullptr ? "secret" : "") );
    CHECK( got.keep_alive == c.keep_alive_sec );
    CHECK( ((got.flags & 0x02) != 0) == c.clean_session );
    if (c.will != nullptr) {
        CHECK( (got.flags & 0x04) != 0 );
        CHECK( ((got.flags >> 3) & 3) == 1 );
        CHECK( (got.flags & 0x20) != 0 );
        CHECK( got.will_topic == "devices/1/gone" );
        CHECK( got.will_payload == "bye" );
    } else {
        CHECK( (got.flags & 0x04) == 0 );
    }
}

TEMPLATE_LIST_TEST_CASE( "An MQTT client says why a connection didn't come about",
        "[mqtt]", Clients ) {
    TestType client;
    ebisu_mqtt_status_t status;

    SECTION("refused, with CONNACK's code, the connection closed") {
        Broker broker;
        broker.connack = 5;
        CHECK( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_ERR_REFUSED );
        CHECK( status.connack == 5 );
        for (int i = 0; i < 100 && !broker.closed_by_client(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK( broker.closed_by_client() );
        // Without a connection, it can make the next.
        broker.connack = 0;
        CHECK( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
        CHECK( broker.connections() == 2 );
    }
    SECTION("no broker") {
        CHECK( connect(client, connect_to(closed_port()), &status) == EBISU_MQTT_ERR_CONNECT );
        CHECK( status.connack == -1 );
        // As errno has it.
        CHECK( status.sock_error == EBISU_SOCK_ERROR_CONNECT );
        CHECK( status.sock_error_detail == ECONNREFUSED );
    }
    // Each client's timeout, of a second or two here, bounds connecting.
    SECTION("no answer to connecting") {
        test_sockets::unanswered_port unanswering;
        REQUIRE( unanswering.ready() );
        auto start = std::chrono::steady_clock::now();
        CHECK( connect(client, connect_to(unanswering.port), &status) == EBISU_MQTT_ERR_CONNECT );
        CHECK( std::chrono::steady_clock::now() - start < std::chrono::seconds(10) );
        CHECK( status.connack == -1 );
        CHECK( status.sock_error == EBISU_SOCK_ERROR_TIMEOUT );
    }
    SECTION("no CONNACK, the connection closed") {
        Broker broker;
        broker.connack = -1;
        CHECK( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_ERR_RECV );
        CHECK( status.connack == -1 );
        CHECK( status.sock_error == EBISU_SOCK_ERROR_TIMEOUT );
        for (int i = 0; i < 100 && !broker.closed_by_client(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK( broker.closed_by_client() );
    }
}

TEMPLATE_LIST_TEST_CASE( "An MQTT client subscribes, with SUBACK's code for each filter",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    broker.suback_codes = bytes({ 0x01, 0x80 });
    ebisu_mqtt_subscription_t subs[] = { { "devices/1/#", 1 }, { "devices/2/#", 1 } };
    uint8_t granted[2] = { 7, 7 };
    Handled handled;
    REQUIRE( client.mqtt()->ops->subscribe(client.mqtt(), subs, 2, &handled.handler, granted,
                &status) == EBISU_MQTT_OK );
    CHECK( granted[0] == 1 );
    CHECK( granted[1] == 0x80 );
    std::vector<Packet> got = broker.received(SUBSCRIBE);
    REQUIRE( got.size() == 1 );
    CHECK( got[0].byte1 == 0x82 );
    CHECK( got[0].rest.substr(2) ==
            string_field("devices/1/#") + bytes({ 1 }) + string_field("devices/2/#") + bytes({ 1 }) );
}

// In one SUBSCRIBE or in one each, as the client sends them: each filter at
// the QoS asked for it, and its own code back.
TEMPLATE_LIST_TEST_CASE( "An MQTT client subscribes to filters at different QoS",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    broker.grant_asked = true;
    ebisu_mqtt_subscription_t subs[] = { { "a/#", 0 }, { "b/#", 1 }, { "c/#", 0 } };
    uint8_t granted[3] = { 7, 7, 7 };
    Handled handled;
    REQUIRE( client.mqtt()->ops->subscribe(client.mqtt(), subs, 3, &handled.handler, granted,
                &status) == EBISU_MQTT_OK );
    CHECK( granted[0] == 0 );
    CHECK( granted[1] == 1 );
    CHECK( granted[2] == 0 );
    std::string filters;
    for (const Packet& p : broker.received(SUBSCRIBE)) {
        filters += p.rest.substr(2);
    }
    CHECK( filters == string_field("a/#") + bytes({ 0 }) + string_field("b/#") + bytes({ 1 }) +
            string_field("c/#") + bytes({ 0 }) );
}

// MQTT has the broker answer each filter, with the QoS asked for or lower, or
// 0x80: a SUBACK that doesn't is a broken protocol, and the client closes the
// connection.
TEMPLATE_LIST_TEST_CASE( "An MQTT client takes no SUBACK that doesn't answer its SUBSCRIBE",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    ebisu_mqtt_subscription_t subs[] = { { "a/#", 0 }, { "b/#", 0 } };
    size_t count = 2;
    SECTION("fewer codes than filters") {
        broker.suback_codes = bytes({ 0x00 });
    }
    SECTION("a QoS higher than asked") {
        count = 1;
        broker.suback_codes = bytes({ 0x01 });
    }
    uint8_t granted[2] = { 7, 7 };
    Handled handled;
    CHECK( client.mqtt()->ops->subscribe(client.mqtt(), subs, count, &handled.handler, granted,
                &status) == EBISU_MQTT_ERR_PROTOCOL );
    // SUBACK's first byte.
    CHECK( status.detail == 0x90 );
    for (int i = 0; i < 100 && !broker.closed_by_client(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK( broker.closed_by_client() );
}

TEMPLATE_LIST_TEST_CASE( "An MQTT client publishes at QoS 0 and 1, and hands over PUBACK",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    ebisu_mqtt_message_t m;
    memset(&m, 0, sizeof(m));
    m.topic = "devices/1/state";
    m.topic_length = strlen(m.topic);
    m.payload = "{\"on\":true}";
    m.payload_length = strlen(m.payload);
    uint16_t id = 7;

    SECTION("at QoS 0, without an identifier") {
        m.retain = true;
        REQUIRE( client.mqtt()->ops->publish(client.mqtt(), &m, &id, &status) == EBISU_MQTT_OK );
        CHECK( id == 0 );
        REQUIRE( broker.wait_for(PUBLISH) );
        Packet p = broker.received(PUBLISH)[0];
        CHECK( p.byte1 == 0x31 );
        CHECK( p.rest == string_field("devices/1/state") + "{\"on\":true}" );
        // Which no PUBACK is of.
        Handled handled;
        CHECK( client.mqtt()->ops->wait(client.mqtt(), 100, &handled.handler, &status) ==
                EBISU_MQTT_OK );
        CHECK( handled.pubacks.empty() );
    }
    SECTION("at QoS 1, with an identifier its PUBACK has") {
        m.qos = 1;
        REQUIRE( client.mqtt()->ops->publish(client.mqtt(), &m, &id, &status) == EBISU_MQTT_OK );
        CHECK( id != 0 );
        REQUIRE( broker.wait_for(PUBLISH) );
        Packet p = broker.received(PUBLISH)[0];
        CHECK( p.byte1 == 0x32 );
        const size_t n = strlen("devices/1/state");
        CHECK( p.id_at(2 + n) == id );
        CHECK( p.rest.substr(2 + n + 2) == "{\"on\":true}" );
        // Handed over by the wait it came in, as wait returns after it.
        Handled handled;
        CHECK( client.mqtt()->ops->wait(client.mqtt(), 1000, &handled.handler, &status) ==
                EBISU_MQTT_OK );
        CHECK( handled.pubacks == std::vector<uint16_t>{ id } );
    }
    SECTION("two at QoS 1, each with its PUBACK") {
        m.qos = 1;
        uint16_t other = 0;
        REQUIRE( client.mqtt()->ops->publish(client.mqtt(), &m, &id, &status) == EBISU_MQTT_OK );
        REQUIRE( client.mqtt()->ops->publish(client.mqtt(), &m, &other, &status) ==
                EBISU_MQTT_OK );
        CHECK( other != id );
        Handled handled;
        CHECK( wait_until(client, handled, [&handled] { return handled.pubacks.size() >= 2; }) ==
                EBISU_MQTT_OK );
        CHECK( handled.pubacks == std::vector<uint16_t>{ id, other } );
    }
}

TEMPLATE_LIST_TEST_CASE( "An MQTT client's wait hands over what the broker sends",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    Handled handled;

    // Handed over by the wait it came in, as wait returns after it.
    SECTION("a message at QoS 0") {
        broker.send_to_client(packet(0x31, string_field("t/1") + "hello"));
        CHECK( client.mqtt()->ops->wait(client.mqtt(), 1000, &handled.handler, &status) ==
                EBISU_MQTT_OK );
        REQUIRE( handled.messages.size() == 1 );
        CHECK( handled.messages[0].topic == "t/1" );
        CHECK( handled.messages[0].payload == "hello" );
        CHECK( handled.messages[0].qos == 0 );
        CHECK( handled.messages[0].retain );
    }
    SECTION("a message at QoS 1, which it acknowledges") {
        broker.send_to_client(packet(0x32, string_field("t/2") + bytes({ 0x12, 0x34 }) + "x"));
        CHECK( wait_until(client, handled, [&handled] { return !handled.messages.empty(); }) ==
                EBISU_MQTT_OK );
        REQUIRE( handled.messages.size() == 1 );
        CHECK( handled.messages[0].payload == "x" );
        CHECK( handled.messages[0].qos == 1 );
        CHECK( handled.messages[0].packet_id == 0x1234 );
        REQUIRE( broker.wait_for(PUBACK) );
        CHECK( broker.received(PUBACK)[0].rest == bytes({ 0x12, 0x34 }) );
    }
    SECTION("a message before SUBACK, to subscribe's handler") {
        broker.before_suback = packet(0x30, string_field("t/3") + "early");
        ebisu_mqtt_subscription_t sub = { "t/#", 0 };
        uint8_t granted = 7;
        REQUIRE( client.mqtt()->ops->subscribe(client.mqtt(), &sub, 1, &handled.handler,
                    &granted, &status) == EBISU_MQTT_OK );
        REQUIRE( handled.messages.size() == 1 );
        CHECK( handled.messages[0].payload == "early" );
    }
    SECTION("nothing, within its timeout, saying how long it waited") {
        auto start = std::chrono::steady_clock::now();
        CHECK( client.mqtt()->ops->wait(client.mqtt(), 300, &handled.handler, &status) ==
                EBISU_MQTT_OK );
        auto took = std::chrono::steady_clock::now() - start;
        CHECK( took < std::chrono::seconds(2) );
        CHECK( status.waited_ms > 0 );
        CHECK( status.waited_ms < 2000 );
        CHECK( handled.messages.empty() );
    }
}

// A broker that kept a session sends its messages as soon as it accepts
// CONNECT, in the same write as CONNACK, before the client asks for anything.
TEMPLATE_LIST_TEST_CASE( "An MQTT client hands over the messages that come behind CONNACK",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    broker.session_present = true;
    broker.after_connack = packet(0x30, string_field("s/1") + "one") +
        packet(0x32, string_field("s/2") + bytes({ 0x00, 0x05 }) + "two") +
        packet(0x31, string_field("s/3") + "three");
    ebisu_mqtt_connect_t c = connect_to(broker.port());
    c.clean_session = false;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, c, &status) == EBISU_MQTT_OK );
    Handled handled;
    SECTION("to wait") {
        CHECK( wait_until(client, handled, [&handled] { return handled.messages.size() >= 3; }) ==
                EBISU_MQTT_OK );
    }
    SECTION("to subscribe, before SUBACK") {
        ebisu_mqtt_subscription_t sub = { "s/#", 1 };
        uint8_t granted = 7;
        REQUIRE( client.mqtt()->ops->subscribe(client.mqtt(), &sub, 1, &handled.handler,
                    &granted, &status) == EBISU_MQTT_OK );
    }
    // Each whole, in the order they came.
    REQUIRE( handled.messages.size() == 3 );
    CHECK( handled.messages[0].topic == "s/1" );
    CHECK( handled.messages[0].payload == "one" );
    CHECK( handled.messages[0].qos == 0 );
    CHECK( handled.messages[1].topic == "s/2" );
    CHECK( handled.messages[1].payload == "two" );
    CHECK( handled.messages[1].qos == 1 );
    CHECK( handled.messages[1].packet_id == 5 );
    CHECK( handled.messages[2].payload == "three" );
    CHECK( handled.messages[2].retain );
}

// What MQTT doesn't let a broker send ends the connection, as nothing read
// after it can be trusted.
TEMPLATE_LIST_TEST_CASE( "An MQTT client's wait takes nothing MQTT doesn't let a broker send",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    ebisu_mqtt_code_t expected = EBISU_MQTT_OK;
    SECTION("a packet only a client sends") {
        broker.send_to_client(packet(0x82, bytes({ 0x00, 0x01 }) + string_field("t") +
                    bytes({ 0 })));
        expected = EBISU_MQTT_ERR_PROTOCOL;
    }
    SECTION("a message whose topic doesn't fit in it") {
        broker.send_to_client(packet(0x30, bytes({ 0x00, 0x10 }) + "abc"));
        expected = EBISU_MQTT_ERR_MALFORMED;
    }
    Handled handled;
    CHECK( wait_until(client, handled, [] { return false; }) == expected );
    CHECK( handled.messages.empty() );
    for (int i = 0; i < 100 && !broker.closed_by_client(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK( broker.closed_by_client() );
}

TEMPLATE_LIST_TEST_CASE( "An MQTT client ends its connection, or finds it ended",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );

    SECTION("with DISCONNECT, and closes it") {
        // A message at QoS 1 whose PUBACK doesn't come on this connection.
        broker.pubacks = false;
        ebisu_mqtt_message_t m;
        memset(&m, 0, sizeof(m));
        m.topic = "t";
        m.topic_length = 1;
        m.qos = 1;
        REQUIRE( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_OK );
        REQUIRE( broker.wait_for(PUBLISH) );
        client.mqtt()->ops->disconnect(client.mqtt());
        CHECK( broker.wait_for(DISCONNECT) );
        for (int i = 0; i < 100 && !broker.closed_by_client(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        CHECK( broker.closed_by_client() );
        // And can connect again, with what the next CONNECT is given.
        ebisu_mqtt_connect_t again = connect_to(broker.port());
        again.client_id = "client-2";
        again.clean_session = false;
        CHECK( connect(client, again, &status) == EBISU_MQTT_OK );
        CHECK( broker.connections() == 2 );
        REQUIRE( broker.wait_for(CONNECT, 2) );
        Connect got = parse_connect(broker.received(CONNECT)[1]);
        CHECK( got.client_id == "client-2" );
        CHECK( (got.flags & 0x02) == 0 );
        // The last connection's message no longer waits for its PUBACK, so
        // that nothing on this one is taken for it: not a message at QoS 0,
        // which a client may number as it numbers the others.
        m.qos = 0;
        REQUIRE( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_OK );
        Handled handled;
        CHECK( client.mqtt()->ops->wait(client.mqtt(), 100, &handled.handler, &status) ==
                EBISU_MQTT_OK );
        CHECK( handled.pubacks.empty() );
    }
    SECTION("closed by the broker") {
        broker.drop();
        Handled handled;
        CHECK( wait_until(client, handled, [] { return false; }) == EBISU_MQTT_ERR_CLOSED );
        // Not connected any more.
        ebisu_mqtt_message_t m;
        memset(&m, 0, sizeof(m));
        m.topic = "t";
        m.topic_length = 1;
        CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_ERR_FAIL );
    }
    // The first send after the broker closed may still go, into a connection
    // the broker answers with a reset; one after that fails.
    SECTION("closed by the broker, found by publish") {
        broker.drop();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        ebisu_mqtt_message_t m;
        memset(&m, 0, sizeof(m));
        m.topic = "t";
        m.topic_length = 1;
        ebisu_mqtt_code_t res = EBISU_MQTT_OK;
        for (int i = 0; i < 10 && res == EBISU_MQTT_OK; ++i) {
            res = client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        CHECK( res == EBISU_MQTT_ERR_SEND );
        // Not connected any more.
        CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_ERR_FAIL );
    }
}

TEMPLATE_LIST_TEST_CASE( "An MQTT client does nothing it can't", "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_status_t status;
    Handled handled;
    ebisu_mqtt_message_t m;
    memset(&m, 0, sizeof(m));
    m.topic = "t/+";
    m.topic_length = 3;

    SECTION("unconnected") {
        m.topic = "t";
        m.topic_length = 1;
        CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_ERR_FAIL );
        CHECK( client.mqtt()->ops->wait(client.mqtt(), 10, &handled.handler, &status) ==
                EBISU_MQTT_ERR_FAIL );
    }
    SECTION("publish on a filter, or at QoS 2") {
        REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
        CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_ERR_FAIL );
        m.topic = "t";
        m.topic_length = 1;
        m.qos = 2;
        CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_ERR_FAIL );
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK( broker.received(PUBLISH).empty() );
    }
    SECTION("connect again while connected") {
        REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
        CHECK( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_ERR_FAIL );
    }
    // Strings in a packet have two bytes for their length, so 65535 at most.
    SECTION("subscribe at QoS 2, or to a filter longer than MQTT carries") {
        REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
        std::string longest(65536, 'a');
        ebisu_mqtt_subscription_t sub = { "t/#", 2 };
        uint8_t granted = 7;
        CHECK( client.mqtt()->ops->subscribe(client.mqtt(), &sub, 1, &handled.handler, &granted,
                    &status) == EBISU_MQTT_ERR_FAIL );
        sub.topic = longest.c_str();
        sub.qos = 0;
        CHECK( client.mqtt()->ops->subscribe(client.mqtt(), &sub, 1, &handled.handler, &granted,
                    &status) == EBISU_MQTT_ERR_FAIL );
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK( broker.received(SUBSCRIBE).empty() );
        // Still connected.
        m.topic = "t";
        m.topic_length = 1;
        CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_OK );
    }
    SECTION("publish a payload that is NULL, of a length") {
        REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
        m.topic = "t";
        m.topic_length = 1;
        m.payload = nullptr;
        m.payload_length = 3;
        CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
                EBISU_MQTT_ERR_FAIL );
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK( broker.received(PUBLISH).empty() );
    }
}

// Nothing is sent, nor a connection made, for a CONNECT that MQTT can't carry.
TEMPLATE_LIST_TEST_CASE( "An MQTT client makes no connection for a CONNECT MQTT can't carry",
        "[mqtt]", Clients ) {
    Broker broker;
    TestType client;
    ebisu_mqtt_connect_t c = connect_to(broker.port());
    ebisu_mqtt_message_t will;
    memset(&will, 0, sizeof(will));
    will.topic = "devices/1/gone";
    will.topic_length = strlen(will.topic);
    // Strings in a packet have two bytes for their length, so 65535 at most.
    std::string longest(65536, 'a');
    SECTION("a version that isn't 3.1 or 3.1.1") {
        c.version = (ebisu_mqtt_version_t)5;
    }
    SECTION("a client identifier longer than MQTT carries") {
        c.client_id = longest.c_str();
    }
    SECTION("a user name longer than MQTT carries") {
        c.username = longest.c_str();
    }
    SECTION("a password longer than MQTT carries") {
        c.password = longest.c_str();
    }
    SECTION("a will at QoS 2") {
        will.qos = 2;
        c.will = &will;
    }
    SECTION("a will on a topic filter") {
        will.topic = "devices/+/gone";
        will.topic_length = strlen(will.topic);
        c.will = &will;
    }
    SECTION("a will longer than MQTT carries") {
        will.payload = longest.data();
        will.payload_length = longest.size();
        c.will = &will;
    }
    ebisu_mqtt_status_t status;
    CHECK( connect(client, c, &status) == EBISU_MQTT_ERR_FAIL );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( broker.connections() == 0 );
}

#ifdef EBISU_TEST_MOSQUITTO
// What platform's client over libmosquitto does of its own: what it refuses
// that libmosquitto would take otherwise, what it sets up on the libmosquitto
// client it makes, and how long it waits.

TEST_CASE( "platform's mosquitto client makes no connection libmosquitto would make otherwise",
        "[mosquitto]" ) {
    Broker broker;
    MosquittoClient client;
    ebisu_mqtt_connect_t c = connect_to(broker.port());
    ebisu_mqtt_message_t will;
    memset(&will, 0, sizeof(will));
    // libmosquitto takes none shorter than 5 seconds, and would fail it as a
    // connection that didn't come about.
    SECTION("a keep-alive of 1 to 4 seconds") {
        c.keep_alive_sec = 4;
    }
    // libmosquitto would connect without TLS.
    SECTION("TLS without a CA") {
        c.tls = true;
    }
    // libmosquitto takes the topic as a string, so a length that says
    // otherwise isn't the topic it would send.
    SECTION("a will whose topic's length isn't its string's") {
        will.topic = "devices/1/gone";
        will.topic_length = 7;
        c.will = &will;
    }
    ebisu_mqtt_status_t status;
    CHECK( connect(client, c, &status) == EBISU_MQTT_ERR_FAIL );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( broker.connections() == 0 );
}

TEST_CASE( "platform's mosquitto client publishes a topic only as long as its string",
        "[mosquitto]" ) {
    Broker broker;
    MosquittoClient client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    ebisu_mqtt_message_t m;
    memset(&m, 0, sizeof(m));
    m.topic = "t/1";
    m.topic_length = 1;
    CHECK( client.mqtt()->ops->publish(client.mqtt(), &m, nullptr, &status) ==
            EBISU_MQTT_ERR_FAIL );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( broker.received(PUBLISH).empty() );
}

TEST_CASE( "platform's mosquitto client has the application set up each libmosquitto client",
        "[mosquitto]" ) {
    Broker broker;
    MosquittoClient client;
    struct SetUp {
        int calls = 0;
        bool ok = true;
    } set_up;
    ebisu_mosquitto_mqtt_set_cb_set_up(&client.client,
            [](struct mosquitto* mosq, void* userdata) {
                SetUp* s = (SetUp*)userdata;
                ++s->calls;
                return mosq != nullptr && s->ok;
            }, &set_up);
    ebisu_mqtt_status_t status;
    SECTION("before it connects") {
        CHECK( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
        CHECK( broker.connections() == 1 );
    }
    SECTION("which can refuse the connection") {
        set_up.ok = false;
        CHECK( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_ERR_FAIL );
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK( broker.connections() == 0 );
    }
    CHECK( set_up.calls == 1 );
}

TEST_CASE( "platform's mosquitto client disconnects when destroyed", "[mosquitto]" ) {
    Broker broker;
    {
        MosquittoClient client;
        ebisu_mqtt_status_t status;
        REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    }
    CHECK( broker.wait_for(DISCONNECT) );
}

// Its timeout is for CONNACK and SUBACK, and is never 0, which would leave no
// time for either.
TEST_CASE( "platform's mosquitto client waits for CONNACK as long as it is set to",
        "[mosquitto]" ) {
    Broker broker;
    ebisu_mosquitto_mqtt_t client;
    ebisu_mosquitto_mqtt_init(&client);
    SECTION("unset") {
    }
    SECTION("set to 0, which keeps the one it had") {
        ebisu_mosquitto_mqtt_set_timeout(&client, 0);
    }
    ebisu_mqtt_connect_t c = connect_to(broker.port());
    CHECK( client.base.ops->connect(&client.base, &c, nullptr) == EBISU_MQTT_OK );
    ebisu_mosquitto_mqtt_destroy(&client);
}

// libmosquitto's loop runs a turn at a time, which wait cuts to the time it
// is given.
// How many descriptors the process has open, of the first 1024.
int open_descriptors() {
    int open = 0;
    for (int fd = 0; fd < 1024; ++fd) {
        if (fcntl(fd, F_GETFD) != -1) {
            ++open;
        }
    }
    return open;
}

// A connection refused only after it began, which libmosquitto leaves to its
// caller to wait for: the port drops the first SYN, then closes, so that the
// one sent again, a second later, is refused.
TEST_CASE( "platform's mosquitto client says a connection was refused after it began",
        "[mosquitto]" ) {
    ebisu_mosquitto_mqtt_t client;
    ebisu_mosquitto_mqtt_init(&client);
    ebisu_mosquitto_mqtt_set_timeout(&client, 10000);
    const int descriptors = open_descriptors();
    test_sockets::unanswered_port unanswering;
    REQUIRE( unanswering.ready() );
    std::thread closer([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        unanswering.end();
    });
    ebisu_mqtt_connect_t c = connect_to(unanswering.port);
    ebisu_mqtt_status_t status;
    auto start = std::chrono::steady_clock::now();
    CHECK( client.base.ops->connect(&client.base, &c, &status) == EBISU_MQTT_ERR_CONNECT );
    CHECK( std::chrono::steady_clock::now() - start < std::chrono::seconds(8) );
    closer.join();
    CHECK( status.connack == -1 );
    CHECK( status.sock_error == EBISU_SOCK_ERROR_CONNECT );
    CHECK( status.sock_error_detail == ECONNREFUSED );
    // Its socket closed with it.
    CHECK( open_descriptors() == descriptors );
    // And the next connect makes a connection.
    Broker broker;
    c = connect_to(broker.port());
    CHECK( client.base.ops->connect(&client.base, &c, &status) == EBISU_MQTT_OK );
    CHECK( broker.connections() == 1 );
    ebisu_mosquitto_mqtt_destroy(&client);
}

TEST_CASE( "platform's mosquitto client waits no longer than it is asked", "[mosquitto]" ) {
    Broker broker;
    MosquittoClient client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    Handled handled;
    auto start = std::chrono::steady_clock::now();
    CHECK( client.mqtt()->ops->wait(client.mqtt(), 300, &handled.handler, &status) ==
            EBISU_MQTT_OK );
    auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
    CHECK( took >= 250 );
    CHECK( took < 800 );
    // As its own clock had it.
    CHECK( status.waited_ms >= 250 );
    CHECK( status.waited_ms <= took + 50 );
}

// libmosquitto's shortest keep-alive is 5 seconds: it sends PINGREQ once that
// has gone without a packet, and takes the connection for lost after as long
// again without PINGRESP.
TEST_CASE( "platform's mosquitto client says a PINGREQ went unanswered", "[mosquitto]" ) {
    Broker broker;
    broker.pingresps = false;
    MosquittoClient client;
    ebisu_mqtt_connect_t c = connect_to(broker.port());
    c.keep_alive_sec = 5;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, c, &status) == EBISU_MQTT_OK );
    Handled handled;
    ebisu_mqtt_code_t res = EBISU_MQTT_OK;
    for (int i = 0; i < 30 && res == EBISU_MQTT_OK; ++i) {
        res = client.mqtt()->ops->wait(client.mqtt(), 1000, &handled.handler, &status);
    }
    CHECK( res == EBISU_MQTT_ERR_PING_TIMEOUT );
    CHECK( broker.received(PINGREQ).size() == 1 );
}
// libmosquitto refuses a filter MQTT doesn't allow, which kmqtt leaves to the
// broker: nothing is sent, and the connection stays as it was.
TEST_CASE( "platform's mosquitto client subscribes to no filter MQTT doesn't allow",
        "[mosquitto]" ) {
    Broker broker;
    MosquittoClient client;
    ebisu_mqtt_status_t status;
    REQUIRE( connect(client, connect_to(broker.port()), &status) == EBISU_MQTT_OK );
    Handled handled;
    const char* filter = GENERATE("a/#/b", "a+/b", "");
    CAPTURE( filter );
    // The first allowed, so that none is subscribed to rather than some.
    ebisu_mqtt_subscription_t subs[] = { { "ok/#", 0 }, { filter, 1 } };
    uint8_t granted[2];
    CHECK( client.mqtt()->ops->subscribe(client.mqtt(), subs, 2, &handled.handler, granted,
                &status) == EBISU_MQTT_ERR_FAIL );
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK( broker.received(SUBSCRIBE).empty() );
    CHECK_FALSE( broker.closed_by_client() );
    // Still connected.
    CHECK( client.mqtt()->ops->wait(client.mqtt(), 50, &handled.handler, &status) ==
            EBISU_MQTT_OK );
}

#endif
