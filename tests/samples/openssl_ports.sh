#!/bin/bash
# Builds platform's OpenSSL and POSIX ports against the oldest OpenSSL of each
# series the target devices have, which no runner has, and runs their tests.
# The OpenSSL is built from its release tarball, checked against the SHA-256
# openssl.org publishes, and the ports as the libraries' CMake builds them --
# C99, -pedantic-errors, -Wall -Werror, hidden visibility -- in Ubuntu 18.04.
# By hand, as CMake there is too old for the project.
#
# Usage: openssl_ports.sh <version>
#   1.0.2p, the oldest 1.0.2 of the targets, or 1.1.1i, the oldest 1.1.1. A
#   later release of the same series has the same API. Or 4.1.0, the newest,
#   which systems such as Homebrew ship, and whose API and host name checks
#   differ from 3.x's.
# DOCKER names the container tool, docker by default; DOCKER_OPTS adds options
# to its run, such as --security-opt label=disable for podman with SELinux.
# UBUNTU_MIRROR, such as http://azure.archive.ubuntu.com/ubuntu, is where the
# container gets its packages, archive.ubuntu.com by default.
set -euo pipefail
version=$1
root=$(cd "$(dirname "$0")/../.." && pwd)

case $version in
    1.0.2p) sha256=50a98e07b1a89eb8f6a99477f262df71c6fa7bef77df4dc83025a2845c827d00 ;;
    1.1.1i) sha256=e8be6a35fe41d10603c3cc635e93289ed00bf34b79671a3a4de64fcee00d5242 ;;
    # From the release's own .sha256, which openssl-library.org links to.
    4.1.0) sha256=50c17baf54cb008f6ce42d50deb4b28050a1aad711636cabd4b241c7e90cc2fd ;;
    *) echo "no checksum for OpenSSL $version" >&2; exit 2 ;;
esac

if [ "${OPENSSL_PORTS_INSIDE:-}" != 1 ]; then
    # The version header, which needs git, is written out here.
    out=$(mktemp -d)
    trap 'rm -rf "$out"' EXIT
    "$root/version/ebisu_version.sh" "$out/ebisu_version.h"
    # shellcheck disable=SC2086
    "${DOCKER:-docker}" run --rm ${DOCKER_OPTS:-} -e OPENSSL_PORTS_INSIDE=1 -e UBUNTU_MIRROR \
        -v "$root:/src:ro" -v "$out:/out" docker.io/library/ubuntu:18.04 \
        bash /src/tests/samples/openssl_ports.sh "$version"
    exit
fi

if [ -n "${UBUNTU_MIRROR:-}" ]; then
    sed -i -e "s|http://archive.ubuntu.com/ubuntu/|${UBUNTU_MIRROR%/}/|" \
        -e "s|http://security.ubuntu.com/ubuntu/|${UBUNTU_MIRROR%/}/|" /etc/apt/sources.list
fi

# The archive has been unreachable from the runners for minutes at a time:
# apt-get update then goes on without the lists it couldn't fetch, and install
# fails. It has also sent its files at a few kB/s, which apt-get takes for a
# connection that still works, so that the job ran out of time with nothing
# in its log. Each attempt is bounded, and tried again, after a while, before
# giving up.
apt=(apt-get -o Acquire::Retries=3 -o Acquire::http::Timeout=30)
for attempt in 1 2 3 4 5; do
    if timeout 120 "${apt[@]}" update -qq >/dev/null &&
            timeout 300 "${apt[@]}" install -y -qq --no-install-recommends \
                build-essential perl wget ca-certificates >/dev/null; then
        break
    fi
    if [ "$attempt" = 5 ]; then
        echo "apt-get failed $attempt times" >&2
        exit 1
    fi
    echo "apt-get failed, trying again in 30 seconds" >&2
    sleep 30
done

series=${version%[a-z]}
cd /tmp
case $series in
    # Releases from 3.0 on are published on GitHub.
    [34].*) url="https://github.com/openssl/openssl/releases/download/openssl-$version/openssl-$version.tar.gz" ;;
    *) url="https://www.openssl.org/source/old/$series/openssl-$version.tar.gz" ;;
esac
# Bounded for the same reason, and tried again by wget.
timeout 300 wget -q --tries=3 --timeout=30 "$url"
echo "$sha256  openssl-$version.tar.gz" | sha256sum -c -
tar xzf "openssl-$version.tar.gz"
cd "openssl-$version"
# lib, where 3.0 and later would take lib64 on x86-64.
./config --prefix=/opt/openssl --openssldir=/opt/openssl/ssl --libdir=lib no-shared -fPIC \
    > /tmp/openssl-config.log
if [ "$series" = 1.0.2 ]; then
    make depend > /tmp/openssl-depend.log 2>&1
fi
make -j"$(nproc)" > /tmp/openssl-build.log 2>&1 || { tail -30 /tmp/openssl-build.log; exit 1; }
make install_sw > /tmp/openssl-install.log
/opt/openssl/bin/openssl version

cflags=(-std=c99 -pedantic-errors -Wall -Werror -fvisibility=hidden -fPIC -D_DEFAULT_SOURCE)
inc=(-I/opt/openssl/include -I/src/core/include -I/src/platform/openssl/include
    -I/src/platform/posix/include -I/out)
tinc=("${inc[@]}" -I/src/tests -I/src/tests/large_test -I/src/kii/include -I/src/kii
    -I/src/khc/include -I/src/jkii/include)
libs=(/opt/openssl/lib/libssl.a /opt/openssl/lib/libcrypto.a -ldl -lpthread)
mkdir -p /tmp/b
cd /tmp/b
gcc "${cflags[@]}" "${inc[@]}" -c /src/core/src/ebisu_clock.c -o clock.o
gcc "${cflags[@]}" "${inc[@]}" -c /src/core/src/ebisu_dns.c -o dns.o
gcc "${cflags[@]}" "${inc[@]}" -c /src/core/src/ebisu_log.c -o log.o
gcc "${cflags[@]}" "${inc[@]}" -c /src/core/src/ebisu_server_clock.c -o server_clock.o
gcc "${cflags[@]}" "${inc[@]}" -c /src/platform/openssl/src/ebisu_openssl.c -o openssl.o
gcc "${cflags[@]}" "${inc[@]}" -c /src/platform/posix/src/ebisu_posix.c -o posix.o
gcc "${cflags[@]}" "${inc[@]}" -c /src/platform/posix/src/ebisu_posix_tcp.c -o posix_tcp.o

# Catch2, as tests/CMakeLists.txt builds it: once, and its main() apart.
g++ -std=c++14 -DCATCH_AMALGAMATED_CUSTOM_MAIN -I/src/tests -c /src/tests/catch_amalgamated.cpp \
    -o catch.o
g++ -std=c++14 -I/src/tests -c /src/tests/catch_main.cpp -o catch_main.o
g++ -std=c++14 "${tinc[@]}" -c /src/tests/large_test/kii/openssl_socket_test.cpp -o openssl_test.o
g++ -std=c++14 "${tinc[@]}" -c /src/tests/small_test/tio/posix_test.cpp -o posix_test.o
g++ catch_main.o catch.o openssl_test.o clock.o dns.o log.o openssl.o posix.o server_clock.o \
    "${libs[@]}" -o openssl_test
g++ catch_main.o catch.o posix_test.o posix.o clock.o -lpthread -o posix_test
# What every socket does, tests/small_test/socket_contract, on the OpenSSL
# port's socket and the POSIX port's of plain TCP.
g++ -std=c++14 "${tinc[@]}" -DEBISU_TEST_SOCKET_OPENSSL \
    -c /src/tests/small_test/socket_contract/socket_contract_test.cpp -o contract_openssl.o
g++ catch_main.o catch.o contract_openssl.o clock.o dns.o log.o openssl.o posix.o \
    server_clock.o "${libs[@]}" -o contract_openssl
g++ -std=c++14 "${tinc[@]}" -c /src/tests/small_test/socket_contract/socket_contract_test.cpp \
    -o contract_posix.o
g++ catch_main.o catch.o contract_posix.o clock.o dns.o log.o posix.o posix_tcp.o \
    -lpthread -o contract_posix
# And without logging, as -DEBISU_LOG=OFF builds it, whose test checks that
# nothing is logged.
gcc "${cflags[@]}" -DEBISU_NO_LOG "${inc[@]}" -c /src/platform/openssl/src/ebisu_openssl.c \
    -o openssl_no_log.o
g++ -std=c++14 -DEBISU_NO_LOG "${tinc[@]}" -c /src/tests/large_test/kii/openssl_socket_test.cpp \
    -o openssl_no_log_test.o
g++ catch_main.o catch.o openssl_no_log_test.o clock.o dns.o openssl_no_log.o posix.o \
    server_clock.o "${libs[@]}" -o openssl_no_log_test

echo "OpenSSL port:"
timeout 300 ./openssl_test
echo "OpenSSL port, without logging:"
timeout 300 ./openssl_no_log_test
echo "POSIX port:"
timeout 120 ./posix_test
echo "What every socket does, the OpenSSL port's:"
timeout 300 ./contract_openssl
echo "What every socket does, the POSIX port's:"
timeout 300 ./contract_posix
