#ifndef EBISU_TEST_X509_H
#define EBISU_TEST_X509_H

// What the TLS ports' suites make of the certificates they issue with
// OpenSSL, for their servers and their configurations: the certificate in PEM
// and in DER, its pins, and a file of PEM. For the suites that test a TLS port
// against servers of OpenSSL's, the OpenSSL port's and tls_over_socket's.
// Include it after OpenSSL's headers, as before PolarSSL's.

#include "catch_amalgamated.hpp"

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include <ebisu_socket.h>

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <string>
#include <vector>

namespace test_x509 {

inline std::string pem_of(X509* cert)
{
    BIO* bio = BIO_new(BIO_s_mem());
    REQUIRE( PEM_write_bio_X509(bio, cert) == 1 );
    char* data = nullptr;
    long length = BIO_get_mem_data(bio, &data);
    std::string pem(data, (size_t)length);
    BIO_free(bio);
    return pem;
}

inline std::string der_of(X509* cert)
{
    int length = i2d_X509(cert, nullptr);
    REQUIRE( length > 0 );
    std::string der((size_t)length, '\0');
    unsigned char* p = (unsigned char*)&der[0];
    REQUIRE( i2d_X509(cert, &p) == length );
    return der;
}

// The SHA-256 of cert in DER, the pin of ebisu_tls_verify_t's
// EBISU_TLS_VERIFY_PIN.
inline std::vector<unsigned char> certificate_pin(X509* cert)
{
    std::vector<unsigned char> pin(EBISU_TLS_PIN_SIZE);
    unsigned int len = 0;
    REQUIRE( X509_digest(cert, EVP_sha256(), pin.data(), &len) == 1 );
    REQUIRE( len == EBISU_TLS_PIN_SIZE );
    return pin;
}

// The SHA-256 of cert's public key, its SubjectPublicKeyInfo in DER.
inline std::vector<unsigned char> public_key_pin(X509* cert)
{
    EVP_PKEY* key = X509_get_pubkey(cert);
    unsigned char* der = nullptr;
    int der_len = i2d_PUBKEY(key, &der);
    REQUIRE( der_len > 0 );
    std::vector<unsigned char> pin(EBISU_TLS_PIN_SIZE);
    unsigned int len = 0;
    REQUIRE( EVP_Digest(der, (size_t)der_len, pin.data(), &len, EVP_sha256(), nullptr) == 1 );
    OPENSSL_free(der);
    EVP_PKEY_free(key);
    return pin;
}

// A file of PEM, a CA's certificates, removed at the end.
struct PemFile {
    char path[64];

    explicit PemFile(const std::string& pem) {
        strcpy(path, "/tmp/ebisu_ca_XXXXXX");
        int fd = mkstemp(path);
        REQUIRE( fd >= 0 );
        REQUIRE( write(fd, pem.data(), pem.size()) == (ssize_t)pem.size() );
        close(fd);
    }

    ~PemFile() {
        unlink(path);
    }

    PemFile(const PemFile&) = delete;
    PemFile& operator=(const PemFile&) = delete;
};

}

#endif // EBISU_TEST_X509_H
