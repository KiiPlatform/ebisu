// What tls_test_helper.cpp and tls_test_remote.cpp say to one another, over
// the connection the test makes to the helper: a line for each call, its name
// and its arguments separated by spaces, which the helper answers with a line
// of "ok" and the call's results, or of "error" and what failed. A string is
// in hex, or "-" if empty; a number, an enumerator of tls_test_server.h's or a
// bool in decimal.
//
//   now                                 ok <seconds>
//   ca                                  ok <PEM>
//   certificate <name> <not_before> <not_after> <self_signed> <alt_name>
//       <alt_names>                     ok <certificate>
//   pin <certificate>                   ok <SHA-256>
//   public_key_pin <certificate>        ok <SHA-256>
//   free_certificate <certificate>      ok
//   server <certificate> <serve> <payload> <alert> <connections>
//       <min_version> <max_version> <ciphers> <server_preference> <plain>
//       <note_name> <server whose ticket keys it takes, or 0>
//                                       ok <server> <port>
//   handshakes <server>                 ok <count>
//   release <server>                    ok
//   progress <server>                   ok <whether it did> <how it went>
//   name_sent <server>                  ok <name>
//   resumptions <server>                ok <a 0 or 1 for each connection>
//   free_server <server>                ok, once it has ended as ~TlsServer()
//                                       does
#ifndef EBISU_TLS_TEST_WIRE_H
#define EBISU_TLS_TEST_WIRE_H

#include <cstdio>
#include <string>
#include <vector>

namespace tls_test {
namespace wire {

inline std::string hex(const std::string& data)
{
    if (data.empty()) {
        return "-";
    }
    std::string out;
    for (unsigned char c : data) {
        char two[3];
        std::snprintf(two, sizeof(two), "%02x", c);
        out += two;
    }
    return out;
}

// What hex() made, or false for what it can't have.
inline bool unhex(const std::string& text, std::string* data)
{
    data->clear();
    if (text == "-") {
        return true;
    }
    if (text.empty() || text.size() % 2 != 0) {
        return false;
    }
    for (size_t i = 0; i < text.size(); i += 2) {
        unsigned int c = 0;
        if (std::sscanf(text.c_str() + i, "%2x", &c) != 1) {
            return false;
        }
        data->push_back((char)c);
    }
    return true;
}

inline std::vector<std::string> split(const std::string& line)
{
    std::vector<std::string> words;
    size_t start = 0;
    while (start < line.size()) {
        size_t end = line.find(' ', start);
        if (end == std::string::npos) {
            end = line.size();
        }
        if (end > start) {
            words.push_back(line.substr(start, end - start));
        }
        start = end + 1;
    }
    return words;
}

} // namespace wire
} // namespace tls_test

#endif /* EBISU_TLS_TEST_WIRE_H */
