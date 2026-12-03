#!/bin/bash
# Builds ebisu against the oldest OpenSSL of each series the target devices
# have, which no runner has, with the oldest toolchain of theirs, Ubuntu 18.04's
# GCC 7 and glibc 2.27, and runs its small tests and the OpenSSL port's large
# ones. The OpenSSL is built from its release tarball, checked against the
# SHA-256 openssl.org publishes, and ebisu with its own CMake, as every other
# job builds it: CMake's release, checked against the SHA-256 Kitware
# publishes, as 18.04's CMake, 3.10, is older than the 3.15 the project takes.
#
# Usage: openssl_ports.sh <version>
#   1.0.2p, the oldest 1.0.2 of the targets, or 1.1.1i, the oldest 1.1.1. A
#   later release of the same series has the same API. Or 4.1.0, the newest,
#   which systems such as Homebrew ship, and whose API and host name checks
#   differ from 3.x's.
# DOCKER names the container tool, docker by default; DOCKER_OPTS adds options
# to its run, such as --security-opt label=disable for podman with SELinux.
# UBUNTU_MIRROR, such as http://azure.archive.ubuntu.com/ubuntu, is where the
# container gets its packages first, and archive.ubuntu.com if it fails;
# archive.ubuntu.com alone by default.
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
    # The version, which the container has no git to tell, is told here, as
    # version/VERSION says it for a copy without git.
    out=$(mktemp -d)
    trap 'rm -rf "$out"' EXIT
    git -C "$root" describe --tags > "$out/VERSION"
    # shellcheck disable=SC2086
    "${DOCKER:-docker}" run --rm ${DOCKER_OPTS:-} -e OPENSSL_PORTS_INSIDE=1 -e UBUNTU_MIRROR \
        -v "$root:/src:ro" -v "$out:/out" docker.io/library/ubuntu:18.04 \
        bash /src/tests/samples/openssl_ports.sh "$version"
    exit
fi

# The mirrors the packages come from, in turn: UBUNTU_MIRROR, if given, and
# the archive. A mirror has been unreachable from the runners for minutes at a
# time, and the runners' own for longer than the job has: apt-get update then
# goes on without the lists it couldn't fetch, and install fails. One has
# also sent its files at a few kB/s, which apt-get takes for a connection that
# still works, so that the job ran out of time with nothing in its log. So an
# attempt's downloads are bounded, and one that fails is tried again from the
# next mirror, until the time the downloads have, 12 minutes, which leaves the
# job's 20 the build and the tests, is up. Installing what was downloaded
# isn't bounded: dpkg cut short leaves the packages half configured, and every
# apt-get after it fails until dpkg --configure -a has finished the job, which
# each attempt starts with.
mirrors=()
if [ -n "${UBUNTU_MIRROR:-}" ]; then
    mirrors+=("${UBUNTU_MIRROR%/}")
fi
mirrors+=(http://archive.ubuntu.com/ubuntu)
cp /etc/apt/sources.list /etc/apt/sources.list.image
use_mirror() {
    sed -e "s|http://archive.ubuntu.com/ubuntu/|$1/|" \
        -e "s|http://security.ubuntu.com/ubuntu/|$1/|" \
        /etc/apt/sources.list.image > /etc/apt/sources.list
}
deadline=$((SECONDS + 12 * 60))
# The seconds given, or fewer, if the deadline is closer.
bounded() {
    local left=$((deadline - SECONDS))
    echo $((left < $1 ? (left > 1 ? left : 1) : $1))
}
export DEBIAN_FRONTEND=noninteractive
apt=(apt-get -o Acquire::Retries=3 -o Acquire::http::Timeout=30)
packages=(build-essential perl wget ca-certificates)
attempt=0
while :; do
    mirror=${mirrors[attempt % ${#mirrors[@]}]}
    attempt=$((attempt + 1))
    use_mirror "$mirror"
    if dpkg --configure -a >/dev/null &&
            timeout "$(bounded 120)" "${apt[@]}" update -qq >/dev/null &&
            timeout "$(bounded 300)" "${apt[@]}" install -y -qq --no-install-recommends \
                --download-only "${packages[@]}" >/dev/null &&
            "${apt[@]}" install -y -qq --no-install-recommends "${packages[@]}" >/dev/null; then
        break
    fi
    # Not worth another attempt in less than a minute.
    if [ $((deadline - SECONDS)) -lt 70 ]; then
        echo "apt-get failed $attempt times, the last from $mirror" >&2
        exit 1
    fi
    echo "apt-get failed from $mirror, trying ${mirrors[attempt % ${#mirrors[@]}]} in 10 seconds" >&2
    sleep 10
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

# CMake's release, for x86-64 Linux, which runs on a glibc as old as 18.04's.
cmake_version=3.31.12
cmake_sha256=0dc2e9a6860f06bf10bd8fadc03e35d9eeb4df46e33763a7e480e987758f385c
cmake_tarball=cmake-$cmake_version-linux-x86_64.tar.gz
cd /tmp
timeout 300 wget -q --tries=3 --timeout=30 \
    "https://github.com/Kitware/CMake/releases/download/v$cmake_version/$cmake_tarball"
echo "$cmake_sha256  $cmake_tarball" | sha256sum -c -
tar xzf "$cmake_tarball" -C /opt
export PATH="/opt/cmake-$cmake_version-linux-x86_64/bin:$PATH"
cmake --version | head -1

# The source, with the version told outside, and without the build trees and
# worktrees a checkout of one's own may hold.
mkdir /tmp/src
tar -C /src --exclude=./build --exclude=./.claude --exclude=./.git -cf - . | tar -C /tmp/src -xf -
cp /out/VERSION /tmp/src/version/VERSION

# The large tests are configured with an application of no one's, for them to
# be built against this OpenSSL: none of them runs, as each needs the live
# application.
configure() {
    local build=$1
    shift
    cmake -S /tmp/src -B "$build" -DCMAKE_BUILD_TYPE=Debug -DEBISU_WERROR=ON \
        -DOPENSSL_ROOT_DIR=/opt/openssl -DOPENSSL_USE_STATIC_LIBS=TRUE \
        -DEBISU_APP_ID=placeholder -DEBISU_DEFAULT_SITE=api.example.com "$@" \
        > "$build.log" 2>&1 || { cat "$build.log"; exit 1; }
}
configure /tmp/b
cmake --build /tmp/b --parallel "$(nproc)" > /tmp/build.log 2>&1 || { tail -60 /tmp/build.log; exit 1; }
# And without logging, as -DEBISU_LOG=OFF builds it, whose OpenSSL tests check
# that nothing is logged.
configure /tmp/b-no-log -DEBISU_LOG=OFF
cmake --build /tmp/b-no-log --parallel "$(nproc)" --target small_test_openssl \
    > /tmp/build-no-log.log 2>&1 || { tail -60 /tmp/build-no-log.log; exit 1; }

echo "The small tests, the OpenSSL port's among them:"
ctest --test-dir /tmp/b -L small --parallel "$(nproc)" --output-on-failure
echo "The OpenSSL port's tests, without logging:"
ctest --test-dir /tmp/b-no-log -R '^small_test_openssl$' --output-on-failure
