#!/usr/bin/env python3
"""Tests platform's Schannel port, ebisu_schannel.c, under wine or on Windows.

Runs schannel_socket_test.exe against TLS servers on 127.0.0.1 that this script
controls down to how the ciphertext is cut into TCP segments: large and
fragmented records, receive timeouts, resets, close_notify, the end of the TCP
stream, and certificates that must be refused.

Wine's root store is the CA bundle of the system it runs on, so the test makes
a CA of its own with the openssl command and a wine prefix of its own, whose
root store it adds the CA to. Nothing outside a temporary directory is touched.

Wine looks hosts up with the C library's getaddrinfo(), so the tests of the
connect timeout hold lookups back with lookup_gate.c, built with the system's
C compiler and preloaded into wine. Without a compiler, they are skipped.

With --windows, the test program runs on the Windows machine this script runs
on, which has to be one of the run's own, such as a CI runner: until the test
ends, its CA is in the machine's root store, and Windows' DNS client sends the
names lookup_gate.c would hold back to a DNS server of the script's own, on
127.0.0.1, by a rule of the name resolution policy table. Both need an
administrator.

    tls_test.py <schannel_socket_test.exe> [--wine <wine>] [--workdir <directory>]
    tls_test.py <schannel_socket_test.exe> --windows [--workdir <directory>]
"""
import argparse
import hashlib
import itertools
import os
import random
import re
import shutil
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import warnings
import time

TIMEOUT = 120

HERE = os.path.dirname(os.path.abspath(__file__))

# The domain of the names whose lookups the test holds back. See lookup_gate.c
# and DnsGate.
GATED_DOMAIN = 'lookup-gate.invalid'


def fnv1a(data):
    h = 0xcbf29ce484222325
    for b in data:
        h = ((h ^ b) * 0x100000001b3) & 0xffffffffffffffff
    return '%016x' % h


def openssl(cwd, *args):
    subprocess.run(['openssl'] + list(args), cwd=cwd, check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


CA_CONFIG = '''
[ ca ]
default_ca = test_ca
[ test_ca ]
database = index.txt
new_certs_dir = .
serial = serial
default_md = sha256
policy = policy_any
unique_subject = no
[ policy_any ]
commonName = supplied
[ v3_ca ]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
'''

SERVER_EXTENSIONS = '''
[ server ]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature, keyEncipherment
extendedKeyUsage = serverAuth
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
subjectAltName = @names
[ names ]
'''


def make_certificates(d):
    """A CA, and server certificates: good, larger than a TLS record, issued
    for another name, expired, and self-signed."""
    with open(os.path.join(d, 'ca.cnf'), 'w') as f:
        f.write(CA_CONFIG)
    open(os.path.join(d, 'index.txt'), 'w').close()
    with open(os.path.join(d, 'serial'), 'w') as f:
        f.write('1000\n')
    openssl(d, 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'ca.key', '-out', 'ca.pem',
            '-days', '2', '-subj', '/CN=ebisu Schannel test CA', '-config', 'ca.cnf', '-extensions', 'v3_ca')
    openssl(d, 'x509', '-in', 'ca.pem', '-outform', 'der', '-out', 'ca.der')

    def issue(name, dns, dates, more_names=()):
        # The names in a file, as big's would make a command line longer than
        # Windows takes.
        with open(os.path.join(d, name + '.ext'), 'w') as f:
            f.write(SERVER_EXTENSIONS)
            for i, n in enumerate([dns] + list(more_names)):
                # An address, after "IP:", or a name.
                f.write('IP.%d = %s\n' % (i, n[3:]) if n.startswith('IP:') else 'DNS.%d = %s\n' % (i, n))
        openssl(d, 'req', '-newkey', 'rsa:2048', '-nodes', '-keyout', name + '.key', '-out', name + '.csr',
                '-subj', '/CN=' + dns)
        # openssl ca rather than x509 -req, which cannot backdate.
        openssl(d, 'ca', '-batch', '-config', 'ca.cnf', '-cert', 'ca.pem', '-keyfile', 'ca.key',
                '-in', name + '.csr', '-out', name + '.pem', '-extfile', name + '.ext', '-extensions', 'server',
                '-notext', *dates)

    issue('good', 'localhost', ['-days', '2'])
    # Some 24 kB, so that the Certificate message spans two records. Windows'
    # Schannel refuses one larger than 32 kB unless told otherwise.
    issue('big', 'localhost', ['-days', '2'], ['name%04d.some-long-subdomain.example.org' % i for i in range(540)])
    issue('wrongname', 'wrong.example', ['-days', '2'])
    # For a host given as an address: issued for it, for another, and for a
    # name of the address's text.
    issue('address', 'other.invalid', ['-days', '2'], ['IP:127.0.0.1'])
    issue('otheraddress', 'other.invalid', ['-days', '2'], ['IP:127.0.0.2'])
    issue('addressname', '127.0.0.1', ['-days', '2'])
    issue('expired', 'localhost', ['-startdate', '20200101000000Z', '-enddate', '20200201000000Z'])
    # Not valid for 12 hours yet, and for a day then, within the CA's two: by
    # itself, for another name, and self-signed.
    def stamp(hours):
        return time.strftime('%Y%m%d%H%M%SZ', time.gmtime(time.time() + hours * 3600))
    not_yet = ['-startdate', stamp(12), '-enddate', stamp(36)]
    issue('notyet', 'localhost', not_yet)
    issue('notyetwrongname', 'wrong.example', not_yet)
    with open(os.path.join(d, 'notyetself.ext'), 'w') as f:
        f.write(SERVER_EXTENSIONS + 'DNS.0 = localhost\n')
    openssl(d, 'req', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'notyetself.key', '-out', 'notyetself.csr',
            '-subj', '/CN=localhost')
    openssl(d, 'ca', '-batch', '-config', 'ca.cnf', '-selfsign', '-keyfile', 'notyetself.key',
            '-in', 'notyetself.csr', '-out', 'notyetself.pem', '-extfile', 'notyetself.ext',
            '-extensions', 'server', '-notext', *not_yet)
    openssl(d, 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'self.key', '-out', 'self.pem',
            '-days', '2', '-subj', '/CN=localhost', '-addext', 'subjectAltName=DNS:localhost')


def payload(n, seed):
    return random.Random(seed).randbytes(n)


def alphabet(n):
    return bytes(ord('a') + i % 26 for i in range(n))


class TlsConnection:
    """The server end of one connection, over memory BIOs, so that the
    ciphertext goes out in whatever pieces a test asks for."""

    def __init__(self, sock, ctx):
        self.sock = sock
        self.incoming = ssl.MemoryBIO()
        self.outgoing = ssl.MemoryBIO()
        self.tls = ctx.wrap_bio(self.incoming, self.outgoing, server_side=True)
        self.plain = b''

    def flush(self):
        data = self.outgoing.read()
        if data:
            self.sock.sendall(data)

    def feed(self):
        data = self.sock.recv(65536)
        if not data:
            raise EOFError('end of TCP stream')
        self.incoming.write(data)

    def handshake(self):
        while True:
            try:
                self.tls.do_handshake()
                break
            except ssl.SSLWantReadError:
                self.flush()
                self.feed()
            except ssl.SSLError:
                # The alert OpenSSL wrote, saying why, goes to the client.
                self.flush()
                raise
        self.flush()

    def read_until(self, done):
        """Plaintext until done(plain) holds. None for close_notify."""
        while not done(self.plain):
            try:
                data = self.tls.read(65536)
            except ssl.SSLWantReadError:
                self.flush()
                self.feed()
                continue
            except ssl.SSLZeroReturnError:
                return None
            if not data:
                return None
            self.plain += data
        return self.plain

    def readline(self):
        if self.read_until(lambda p: b'\n' in p) is None:
            return None
        line, self.plain = self.plain.split(b'\n', 1)
        return line.decode()

    def read_exact(self, n):
        if self.read_until(lambda p: len(p) >= n) is None:
            raise EOFError('close_notify')
        data, self.plain = self.plain[:n], self.plain[n:]
        return data

    def encrypt(self, data):
        self.flush()
        self.tls.write(data)
        return self.outgoing.read()

    def send_close_notify(self, before=b''):
        try:
            self.tls.unwrap()
        except ssl.SSLWantReadError:
            pass
        self.sock.sendall(before + self.outgoing.read())

    def wait_for_client_close(self):
        """How the client ended: 'close_notify', or 'eof' without one."""
        try:
            while True:
                try:
                    if self.tls.read(65536) == b'':
                        return 'close_notify'
                except ssl.SSLWantReadError:
                    self.feed()
                except ssl.SSLZeroReturnError:
                    return 'close_notify'
        except EOFError:
            return 'eof'


def split_records(ciphertext):
    records = []
    while ciphertext:
        n = 5 + struct.unpack('>H', ciphertext[3:5])[0]
        records.append(ciphertext[:n])
        ciphertext = ciphertext[n:]
    return records


def send_pieces(sock, data, mode, rng):
    if mode == 'whole':
        sock.sendall(data)
    elif mode == 'byte':
        for i in range(len(data)):
            sock.sendall(data[i:i + 1])
    elif mode == 'random':
        pos = 0
        while pos < len(data):
            n = rng.randint(1, 3000)
            sock.sendall(data[pos:pos + n])
            pos += n
            if rng.random() < 0.05:
                time.sleep(0.002)
    elif mode == 'halves':
        for record in split_records(data):
            sock.sendall(record[:len(record) // 2])
            time.sleep(0.01)
            sock.sendall(record[len(record) // 2:])
    else:
        raise ValueError(mode)


def serve_commands(conn):
    """Carries out the commands the client sends, a line each, and returns how
    the connection ended."""
    sock = conn.sock
    while True:
        line = conn.readline()
        if line is None:
            return 'close_notify'
        cmd, _, arg = line.partition(' ')
        if cmd == 'echo':
            sock.sendall(conn.encrypt(arg.encode() + b'\n'))
        elif cmd == 'sleep':
            time.sleep(int(arg) / 1000)
        elif cmd == 'partial':
            # One record, in two halves, with a pause between.
            ms, text = arg.split(' ', 1)
            data = conn.encrypt(text.encode() + b'\n')
            sock.sendall(data[:len(data) // 2])
            time.sleep(int(ms) / 1000)
            sock.sendall(data[len(data) // 2:])
        elif cmd == 'big':
            size, mode, seed = arg.split()
            send_pieces(sock, conn.encrypt(payload(int(size), int(seed))), mode, random.Random(seed))
        elif cmd == 'digest':
            data = conn.read_exact(int(arg))
            sock.sendall(conn.encrypt(('%d %s\n' % (len(data), fnv1a(data))).encode()))
        elif cmd == 'close_notify':
            # The data and close_notify in one segment, then wait for the
            # client's close_notify, as a server closing cleanly does,
            # without ending the TCP stream first.
            conn.send_close_notify(conn.encrypt(arg.encode() + b'\n') if arg else b'')
            return conn.wait_for_client_close()
        elif cmd == 'fin':
            # The end of the TCP stream, without close_notify.
            sock.shutdown(socket.SHUT_WR)
            return conn.wait_for_client_close()
        elif cmd == 'fin_mid':
            data = conn.encrypt(arg.encode() + b'\n')
            sock.sendall(data[:len(data) // 2])
            sock.shutdown(socket.SHUT_WR)
            return conn.wait_for_client_close()
        elif cmd == 'reset':
            # Winsock's struct linger is two u_shorts, the C library's two ints.
            linger = struct.pack('HH' if sys.platform == 'win32' else 'ii', 1, 0)
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, linger)
            return 'reset'
        else:
            raise ValueError(cmd)


class Server:
    """Listens on 127.0.0.1 and records how each connection went."""

    def __init__(self, cert=None, key=None, silent=False, canned=None, drip=False):
        """With canned, bytes, answers the ClientHello with them, and waits for
        the client to close. With drip, answers it with the start of a
        handshake record of 16384 bytes, then a byte of it every 100 ms."""
        self.ctx = None
        if cert:
            self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            self.ctx.load_cert_chain(cert, key)
            self.ctx.sni_callback = lambda sslobj, name, ctx: self.server_names.append(name)
        self.silent = silent
        self.canned = canned
        self.drip = drip
        self.listener = socket.socket()
        self.listener.bind(('127.0.0.1', 0))
        self.listener.listen(16)
        self.port = self.listener.getsockname()[1]
        # The server name of each ClientHello, None for one without.
        self.server_names = []
        self.ends = []
        self.versions = []
        # Whether each connection's handshake resumed a session.
        self.reused = []
        self.lock = threading.Lock()
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            sock, _ = self.listener.accept()
            threading.Thread(target=self.handle, args=(sock,), daemon=True).start()

    def handle(self, sock):
        end = None
        try:
            if self.silent:
                # Takes the ClientHello, and never answers it.
                sock.settimeout(TIMEOUT)
                while sock.recv(65536):
                    pass
                end = 'eof'
                return
            if self.drip:
                sock.settimeout(TIMEOUT)
                sock.recv(65536)
                sock.sendall(bytes([0x16, 0x03, 0x03, 0x40, 0x00]))
                for _ in range(100):
                    sock.sendall(b'\x02')
                    time.sleep(0.1)
                end = 'drip'
                return
            if self.canned is not None:
                sock.settimeout(TIMEOUT)
                sock.recv(65536)
                sock.sendall(self.canned)
                while sock.recv(65536):
                    pass
                end = 'canned'
                return
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            conn = TlsConnection(sock, self.ctx)
            conn.handshake()
            with self.lock:
                self.versions.append(conn.tls.version())
                self.reused.append(conn.tls.session_reused)
            end = serve_commands(conn)
        except (EOFError, ConnectionError, ssl.SSLError, socket.timeout) as e:
            end = 'error: %r' % e
        finally:
            sock.close()
            with self.lock:
                self.ends.append(end)

    def end(self, n, wait=10):
        """How connection n, counting from 0, ended."""
        deadline = time.time() + wait
        while time.time() < deadline:
            with self.lock:
                if len(self.ends) > n:
                    return self.ends[n]
            time.sleep(0.05)
        return None


def build_lookup_gate(d):
    """lookup_gate.c built for the system wine runs on, or None without a C
    compiler for it. Not $CC, which may well be mingw-w64's."""
    cc = shutil.which('cc') or shutil.which('gcc')
    if cc is None:
        return None
    gate = os.path.join(d, 'lookup_gate.so')
    subprocess.run([cc, '-shared', '-fPIC', '-o', gate, os.path.join(HERE, 'lookup_gate.c'), '-ldl'],
                   check=True)
    return gate


class DnsGate:
    """lookup_gate.c's part on Windows: a DNS server on address, port 53, that
    Windows' DNS client is to send the names under GATED_DOMAIN to. A query for
    <ms>.<anything>.lookup-gate.invalid it answers ms milliseconds after it
    came, with 127.0.0.1 for the name's address, to be cached for no time."""

    def __init__(self, address, port=53):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.bind((address, port))
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                query, peer = self.sock.recvfrom(4096)
            except ConnectionResetError:
                # Winsock's way of saying that an answer went to a port no
                # longer open: the DNS client's, which had given up on it.
                continue
            threading.Thread(target=self.answer, args=(query, peer), daemon=True).start()

    def answer(self, query, peer):
        labels = []
        pos = 12
        while pos < len(query) and query[pos] != 0:
            labels.append(query[pos + 1:pos + 1 + query[pos]].decode('ascii', 'replace'))
            pos += 1 + query[pos]
        if pos + 5 > len(query):
            return
        qtype = struct.unpack('>H', query[pos + 1:pos + 3])[0]
        name = '.'.join(labels).lower()
        ms = re.match(r'(\d+)\.', name)
        records = b''
        if ms is None or not name.endswith('.' + GATED_DOMAIN):
            rcode = 3  # NXDOMAIN
        else:
            rcode = 0
            time.sleep(int(ms.group(1)) / 1000)
            if qtype == 1:  # A
                records = b'\xc0\x0c' + struct.pack('>HHIH', 1, 1, 0, 4) + socket.inet_aton('127.0.0.1')
        # A response, authoritative, recursion as the query desired and
        # available.
        flags = 0x8000 | 0x0400 | (query[2] & 0x01) << 8 | 0x0080 | rcode
        header = query[:2] + struct.pack('>HHHHH', flags, 1, 1 if records else 0, 0, 0)
        self.sock.sendto(header + query[12:pos + 5] + records, peer)


class Test:
    def __init__(self, command, env, gated_env):
        """command, a list, runs schannel_socket_test.exe, in env. gated_env is
        the environment in which its lookups of gated_host()s are held back,
        or None if they can't be."""
        self.command = command
        self.env = env
        self.gated_env = gated_env
        self.names = itertools.count(1)
        self.failures = 0
        # On Windows itself, rather than under wine.
        self.windows = False

    def gated_host(self, ms):
        """A name no other run looks up, whose lookup ends ms milliseconds
        later, with an address of localhost's. Of its own, so that no cache
        has it."""
        return '%d.%d.%s' % (ms, next(self.names), GATED_DOMAIN)

    def run(self, port, to_recv, *steps, host='localhost', stderr=False, gated=False, timeout=TIMEOUT):
        """The output of schannel_socket_test.exe, and the STEP lines in it, split
        into the step and the rest. With stderr, what it writes there is in the
        output too. With gated, its lookups of gated_host()s are held back.
        Killed after timeout seconds, it fails the checks of the steps it
        didn't finish, rather than stop the test. A run that came to no step
        at all says how it ended, and what it wrote to stderr: on CI, one
        under wine printed nothing, once, and said nothing of why."""
        env = self.gated_env if gated else self.env
        try:
            run = subprocess.run(self.command + [host, str(port), str(to_recv)] + list(steps),
                                 env=env, stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT if stderr else subprocess.PIPE,
                                 text=True, timeout=timeout)
            out = run.stdout
            if not any(line.startswith('STEP ') for line in out.replace('\r', '').splitlines()):
                out += '\nno step, exit status %d, stderr: %r\n' % (run.returncode, run.stderr or '')
        except subprocess.TimeoutExpired as e:
            out = e.stdout.decode() if isinstance(e.stdout, bytes) else e.stdout or ''
            out += '\nkilled after %d s\n' % timeout
        out = out.replace('\r', '')
        steps = [(line.split(' ', 2) + [''])[1:3] for line in out.splitlines() if line.startswith('STEP ')]
        return out, [tuple(s) for s in steps]

    def check(self, name, ok, out):
        print('%s: %s' % ('ok' if ok else 'FAILED', name), flush=True)
        if not ok:
            self.failures += 1
            print('    ' + out.rstrip().replace('\n', '\n    '), flush=True)


def field(result, key):
    m = re.search(r'\b%s=(\S*)' % key, result)
    return m.group(1) if m else None


def step(steps, i):
    return steps[i] if i < len(steps) else ('', '')


def result_code(steps, i):
    """(step, code) of steps[i], whatever follows the code."""
    name, rest = step(steps, i)
    return name, rest.split(' ')[0]


def last_error(steps, i):
    """(error, detail) of steps[i], as last_error said after it failed."""
    rest = step(steps, i)[1]
    return field(rest, 'error'), field(rest, 'detail')


def recv_result(steps, i):
    """(code, length, timed_out, ms, data) of steps[i], a recv step, or a
    tuple that matches nothing."""
    name, rest = step(steps, i)
    if name != 'recv':
        return ('', -1, '', -1, '')
    code, length = rest.split(' ')[:2]
    return code, int(length), field(rest, 'timed_out'), int(field(rest, 'ms')), rest.split('data=', 1)[1]


def connect_ms(steps, i):
    """How long the connect of steps[i] took, or -1."""
    return int(field(step(steps, i)[1], 'ms') or -1)


def wait_result(steps, i):
    """(ready, ms) of steps[i], a wait step, or a tuple that matches nothing."""
    name, rest = step(steps, i)
    if name != 'wait':
        return ('', -1)
    return rest.split(' ')[0], int(field(rest, 'ms'))


def run_tests(t, d):
    good = Server(os.path.join(d, 'good.pem'), os.path.join(d, 'good.key'))
    port = good.port

    n = len(good.ends)
    out, steps = t.run(port, 5, 'connect', 'send:echo hello\\n', 'recv:100', 'close')
    t.check('round trip, TLS version %s' % (good.versions[-1] if good.versions else None),
            result_code(steps, 0) == ('connect', 'OK') and step(steps, 1) == ('send', 'OK 11') and
            recv_result(steps, 2)[::4] == ('OK', 'hello\\n') and step(steps, 3) == ('close', 'OK'), out)
    t.check('close sends close_notify', good.end(n) == 'close_notify', out + '\nserver: %s' % good.end(n))

    # Two connections of one socket: the second resumes the first's session,
    # which Schannel does only on a connection made with the same
    # credentials. Wine's Schannel needn't resume at all, so under wine only
    # the connections are checked, and whether it resumed is said.
    n = len(good.ends)
    with good.lock:
        r = len(good.reused)
    out, steps = t.run(port, 5, 'connect', 'send:echo one\\n', 'recv:100', 'close',
                       'connect', 'send:echo two\\n', 'recv:100', 'close')
    good.end(n + 1)
    with good.lock:
        reused = good.reused[r:]
    both = (result_code(steps, 0) == ('connect', 'OK') and recv_result(steps, 2)[::4] == ('OK', 'one\\n') and
            result_code(steps, 4) == ('connect', 'OK') and recv_result(steps, 6)[::4] == ('OK', 'two\\n'))
    if t.windows:
        t.check('the second connection resumes the first one\'s session, and says so',
                both and reused == [False, True] and 'resumed the TLS session with localhost' in out,
                out + '\nserver: resumed %s' % reused)
    else:
        t.check('two connections of one socket (resumed under wine: %s)' % reused, both, out)

    # (bytes, how the server cuts the ciphertext up, the client's buffer)
    for size, mode, bufsize in ((1000000, 'whole', 65536), (1000000, 'random', 4096),
                                (300000, 'halves', 100), (100000, 'byte', 1000), (70000, 'random', 1)):
        seed = size + bufsize
        out, steps = t.run(port, 10, 'connect', 'send:big %d %s %d\\nclose_notify\\n' % (size, mode, seed),
                           'drain:%d' % bufsize, 'close')
        drain = step(steps, 2)[1]
        t.check('%d bytes cut up %s, read %d at a time' % (size, mode, bufsize),
                drain.startswith('OK bytes=%d ' % size) and field(drain, 'fnv') == fnv1a(payload(size, seed)),
                out)

    out, steps = t.run(port, 10, 'connect', 'send:digest 200000\\n', 'sendbig:200000', 'recv:100', 'close')
    t.check('200000 bytes sent, in several records',
            step(steps, 2)[1].startswith('OK 200000 ') and
            recv_result(steps, 3)[4] == '200000 %s\\n' % fnv1a(alphabet(200000)), out)

    # The MQTT task's idle wait: the receive times out, and the connection is
    # still there for the next one. With a 2 s timeout, the data comes in the
    # middle of the third receive.
    out, steps = t.run(port, 2, 'connect', 'send:sleep 5000\\necho late\\n', 'recv:100', 'recv:100',
                       'recv:100', 'close')
    r = [recv_result(steps, i) for i in (2, 3, 4)]
    t.check('receive timeout: FAIL, timed out after %s ms, and the data still arrives' % [x[3] for x in r[:2]],
            r[0][:3] == ('FAIL', 0, '1') and r[1][:3] == ('FAIL', 0, '1') and
            all(1900 <= x[3] <= 4000 for x in r[:2]) and r[2][::4] == ('OK', 'late\\n'), out)
    t.check('receive timeout: last_error TIMEOUT, and nothing logged',
            last_error(steps, 2) == ('TIMEOUT', '0') and 'LOG ' not in out, out)

    # The connect timeout is the handshake's: a receive after it waits for the
    # receive timeout, not for what was left of the handshake's time.
    out, steps = t.run(port, 2, 'to_connect:1', 'connect', 'send:sleep 5000\\necho late\\n', 'recv:100',
                       'close')
    r = recv_result(steps, 3)
    t.check('receive after a handshake with a 1 s connect timeout: times out after the receive timeout, %s ms' % r[3],
            result_code(steps, 1) == ('connect', 'OK') and r[:3] == ('FAIL', 0, '1') and
            1900 <= r[3] <= 4000, out)

    # The MQTT task's wait in turns, so as to send what it is given meanwhile:
    # recv_wait waits for its timeout, and leaves the data to come for recv.
    out, steps = t.run(port, 10, 'connect', 'send:sleep 3000\\necho late\\n', 'wait:500', 'wait:10000',
                       'recv:100', 'close')
    w = [wait_result(steps, i) for i in (2, 3)]
    t.check('recv_wait: false after its timeout of 500 ms, %s ms, then true when the data comes, %s ms later'
            % (w[0][1], w[1][1]),
            w[0][0] == '0' and 400 <= w[0][1] <= 2000 and w[1][0] == '1' and w[1][1] < 9000 and
            recv_result(steps, 4)[::4] == ('OK', 'late\\n'), out)

    out, steps = t.run(port, 10, 'connect', 'send:echo hello\\n', 'recv:2', 'wait:0', 'recv:100', 'close')
    t.check('recv_wait: true at once for what is decrypted and not yet returned',
            recv_result(steps, 2)[::4] == ('OK', 'he') and wait_result(steps, 3)[0] == '1' and
            recv_result(steps, 4)[::4] == ('OK', 'llo\\n'), out)

    # Half a record is no data yet: recv would wait for the rest. recv_wait
    # took it for data, and so would khc's look for an early response while a
    # body is being sent.
    out, steps = t.run(port, 10, 'connect', 'send:partial 3000 split record\\n', 'wait:500', 'wait:10000',
                       'recv:100', 'close')
    w = [wait_result(steps, i) for i in (2, 3)]
    r = recv_result(steps, 4)
    t.check('recv_wait: false for half a record, %s ms, then true once the rest comes, %s ms later, '
            'which recv returns at once, %s ms' % (w[0][1], w[1][1], r[3]),
            w[0][0] == '0' and 400 <= w[0][1] <= 2000 and w[1][0] == '1' and 1500 <= w[1][1] < 9000 and
            r[::4] == ('OK', 'split record\\n') and r[3] < 1000, out)

    # recv_wait reads ahead of recv, so it comes to the end of the stream or a
    # failure first. recv returns what reading it would have: read again
    # after a reset, the socket gives the end of the stream, which a body that
    # ends with the connection takes for its end.
    out, steps = t.run(port, 10, 'connect', 'send:fin_mid cut short\\n', 'wait:10000', 'recv:100', 'close')
    t.check('recv_wait: true for a connection closed in the middle of a record, which recv fails',
            wait_result(steps, 2)[0] == '1' and recv_result(steps, 3)[:3] == ('FAIL', 0, '0'), out)

    out, steps = t.run(port, 10, 'connect', 'send:echo x\\n', 'recv:100', 'send:reset\\n', 'wait:10000',
                       'recv:100', 'close')
    t.check('recv_wait: true for a reset, which recv fails as such, %s' % (last_error(steps, 5),),
            wait_result(steps, 4)[0] == '1' and recv_result(steps, 5)[:3] == ('FAIL', 0, '0') and
            last_error(steps, 5)[0] == 'CLOSED', out)

    out, steps = t.run(port, 10, 'connect', 'send:close_notify bye\\n', 'recv:100', 'wait:10000',
                       'recv:100', 'close')
    t.check('recv_wait: true for the end of the stream',
            recv_result(steps, 2)[::4] == ('OK', 'bye\\n') and wait_result(steps, 3)[0] == '1' and
            wait_result(steps, 3)[1] < 5000 and recv_result(steps, 4)[:3] == ('OK', 0, '0'), out)

    out, steps = t.run(port, 2, 'connect', 'send:partial 5000 split record\\n', 'recv:100', 'recv:100',
                       'recv:100', 'close')
    r = [recv_result(steps, i) for i in (2, 3, 4)]
    t.check('receive timeout with half a record received keeps the half',
            r[0][:3] == ('FAIL', 0, '1') and r[1][:3] == ('FAIL', 0, '1') and
            r[2][::4] == ('OK', 'split record\\n'), out)

    out, steps = t.run(port, 10, 'connect', 'send:sleep 300\\nreset\\n', 'recv:100', 'close')
    r = recv_result(steps, 2)
    t.check('reset: FAIL, not timed out', r[:3] == ('FAIL', 0, '0') and r[3] < 5000, out)
    t.check('reset: last_error CLOSED, with WSAECONNRESET', last_error(steps, 2) == ('CLOSED', '2746'), out)

    n = len(good.ends)
    out, steps = t.run(port, 10, 'connect', 'send:close_notify bye\\n', 'recv:100', 'recv:100', 'recv:100',
                       'close')
    r = [recv_result(steps, i) for i in (2, 3, 4)]
    t.check('close_notify: OK with 0 bytes, at once, and again',
            r[0][::4] == ('OK', 'bye\\n') and r[1][:3] == ('OK', 0, '0') and r[1][3] < 5000 and
            r[2][:3] == ('OK', 0, '0') and step(steps, 5) == ('close', 'OK'), out)
    t.check('close_notify answered with close_notify', good.end(n) == 'close_notify',
            out + '\nserver: %s' % good.end(n))

    out, steps = t.run(port, 10, 'connect', 'send:echo bye\\nfin\\n', 'recv:100', 'recv:100', 'recv:100',
                       'close')
    r = [recv_result(steps, i) for i in (2, 3, 4)]
    t.check('end of the TCP stream without close_notify: OK with 0 bytes',
            r[0][::4] == ('OK', 'bye\\n') and r[1][:3] == ('OK', 0, '0') and
            r[2][:3] == ('OK', 0, '0') and step(steps, 5) == ('close', 'OK'), out)

    out, steps = t.run(port, 10, 'connect', 'send:fin_mid truncated\\n', 'recv:100', 'close')
    r = recv_result(steps, 2)
    t.check('end of the TCP stream inside a record: FAIL, not timed out',
            r[:3] == ('FAIL', 0, '0'), out)
    t.check('end of the TCP stream inside a record: last_error CLOSED',
            last_error(steps, 2)[0] == 'CLOSED', out)

    big = Server(os.path.join(d, 'big.pem'), os.path.join(d, 'big.key'))
    out, steps = t.run(big.port, 10, 'connect', 'send:echo hello\\n', 'recv:100', 'close')
    t.check('certificate larger than a record',
            result_code(steps, 0) == ('connect', 'OK') and recv_result(steps, 2)[::4] == ('OK', 'hello\\n'), out)

    for name, error in (('self', '0x800b0109'), ('wrongname', '0x800b010f'), ('expired', '0x800b0101')):
        srv = Server(os.path.join(d, name + '.pem'), os.path.join(d, name + '.key'))
        out, steps = t.run(srv.port, 10, 'connect', 'close')
        t.check('certificate %s refused with %s, logged' % (name, error),
                result_code(steps, 0) == ('connect', 'FAIL') and
                'LOG error server certificate for localhost rejected' in out and error in out, out)
        t.check('certificate %s refused: last_error VERIFY, %s' % (name, error),
                last_error(steps, 0) == ('VERIFY', error[2:]), out)

    # A host given as an address: checked against the addresses the
    # certificate is issued for, not its names, and sent as no server name.
    address = {name: Server(os.path.join(d, name + '.pem'), os.path.join(d, name + '.key'))
               for name in ('address', 'otheraddress', 'addressname', 'good')}
    out, steps = t.run(address['address'].port, 10, 'connect', 'close', host='127.0.0.1')
    t.check('address: a certificate issued for it taken, with no server name sent',
            result_code(steps, 0) == ('connect', 'OK') and address['address'].server_names[-1:] == [None],
            out + '\nserver names: %s' % address['address'].server_names)
    for name, what in (('otheraddress', 'another address'), ('addressname', "a name of the address's text"),
                       ('good', 'the name alone')):
        out, steps = t.run(address[name].port, 10, 'connect', 'close', host='127.0.0.1')
        t.check('address: a certificate issued for %s refused with 0x800b010f, logged' % what,
                result_code(steps, 0) == ('connect', 'FAIL') and last_error(steps, 0) == ('VERIFY', '800b010f')
                and 'LOG error server certificate for 127.0.0.1 rejected' in out and
                address[name].server_names[-1:] == [None],
                out + '\nserver names: %s' % address[name].server_names)
    out, steps = t.run(address['otheraddress'].port, 10, 'verify:chain', 'connect', 'close', host='127.0.0.1')
    t.check('address: any certificate of the chain taken without the name',
            result_code(steps, 1) == ('connect', 'OK'), out)
    out, steps = t.run(address['address'].port, 10, 'connect', 'close')
    t.check('a name is still checked against the names, and sent',
            result_code(steps, 0) == ('connect', 'FAIL') and last_error(steps, 0) == ('VERIFY', '800b010f')
            and address['address'].server_names[-1:] == ['localhost'],
            out + '\nserver names: %s' % address['address'].server_names)

    # ebisu_schannel_socket_set_verify(): a chain without its name, a pin, or
    # no check.
    def cert_der(name):
        with open(os.path.join(d, name + '.pem')) as f:
            return ssl.PEM_cert_to_DER_cert(f.read())

    def public_key_der(name):
        pem = subprocess.run(['openssl', 'x509', '-in', name + '.pem', '-pubkey', '-noout'],
                             cwd=d, check=True, capture_output=True).stdout
        return subprocess.run(['openssl', 'pkey', '-pubin', '-outform', 'der'], input=pem,
                              cwd=d, check=True, capture_output=True).stdout

    def pin(data):
        return 'verify:pin:' + hashlib.sha256(data).hexdigest()

    servers = {name: Server(os.path.join(d, name + '.pem'), os.path.join(d, name + '.key'))
               for name in ('wrongname', 'self', 'expired')}
    out, steps = t.run(servers['wrongname'].port, 10, 'verify:chain', 'connect', 'close')
    t.check('chain without the name: a certificate for another name taken',
            step(steps, 0) == ('verify', 'OK') and result_code(steps, 1) == ('connect', 'OK'), out)
    for name, error in (('self', '0x800b0109'), ('expired', '0x800b0101')):
        out, steps = t.run(servers[name].port, 10, 'verify:chain', 'connect', 'close')
        t.check('chain without the name: certificate %s still refused with %s' % (name, error),
                result_code(steps, 1) == ('connect', 'FAIL') and last_error(steps, 1) == ('VERIFY', error[2:]),
                out)
    for name in ('self', 'expired'):
        for what, data in (('itself', cert_der(name)), ('its public key', public_key_der(name))):
            out, steps = t.run(servers[name].port, 10, pin(data), 'connect', 'close')
            t.check('certificate %s taken by a pin of %s' % (name, what),
                    step(steps, 0) == ('verify', 'OK') and result_code(steps, 1) == ('connect', 'OK'), out)
    out, steps = t.run(servers['self'].port, 10, pin(cert_der('good')), 'connect', 'close')
    t.check('another pin: certificate refused, logged, last_error VERIFY, TRUST_E_EXPLICIT_DISTRUST',
            result_code(steps, 1) == ('connect', 'FAIL') and
            'LOG error server certificate for localhost rejected: neither it nor its public key has the pin' in out
            and last_error(steps, 1) == ('VERIFY', '800b0111'), out)
    out, steps = t.run(servers['self'].port, 10, 'verify:pin', 'verify:chain', 'connect', 'close')
    t.check('a pin refused without one, the mode as it was',
            step(steps, 0) == ('verify', 'FAIL') and step(steps, 1) == ('verify', 'OK') and
            last_error(steps, 2) == ('VERIFY', '800b0109'), out)
    out, steps = t.run(servers['expired'].port, 10, 'verify:none', 'connect', 'send:echo hello\\n',
                       'recv:100', 'close', 'connect', 'close')
    t.check('no check: any certificate taken, with a warning on each connection',
            result_code(steps, 1) == ('connect', 'OK') and recv_result(steps, 3)[::4] == ('OK', 'hello\\n') and
            result_code(steps, 5) == ('connect', 'OK') and
            out.count('LOG warning connected to localhost without verifying its certificate.') == 2, out)
    out, steps = t.run(servers['self'].port, 10, 'verify:none', 'verify:full', 'connect', 'close')
    t.check('in full again once set to',
            result_code(steps, 2) == ('connect', 'FAIL') and last_error(steps, 2) == ('VERIFY', '800b0109'), out)

    # ebisu_schannel_socket_set_clock(): the certificates' dates checked at a
    # clock's time. While the clock has only a lower bound, one not valid yet
    # is taken, as it may have been issued since. One not valid yet at a time
    # the clock had is refused and the time forgotten, the time more likely
    # having fallen behind, unless it is refused for more than its dates:
    # anyone can make a certificate of any dates.
    HOUR = 3600
    for name in ('notyet', 'notyetwrongname', 'notyetself', 'good'):
        servers[name] = Server(os.path.join(d, name + '.pem'), os.path.join(d, name + '.key'))

    def clocked(name, *before):
        out, steps = t.run(servers[name].port, 10, *before, 'connect', 'clockstate', 'close',
                           'connect', 'close')
        n = len(before)
        return out, result_code(steps, n), last_error(steps, n), step(steps, n + 1)[1], result_code(steps, n + 3)

    out, first, error, state, second = clocked('notyet', 'clock:exact:0')
    t.check('clock: a certificate not valid yet at its time refused, and the time forgotten',
            first == ('connect', 'FAIL') and error == ('VERIFY', '800b0101') and state == 'bound', out)
    t.check('clock: the next connection, at the lower bound that leaves, goes through',
            second == ('connect', 'OK'), out)
    out, first, error, state, second = clocked('notyet', 'clock:floor:0')
    t.check('clock: a certificate not valid yet taken at a lower bound',
            first == ('connect', 'OK') and state == 'bound', out)
    out, first, error, state, second = clocked('notyet', 'clock:exact:%d' % (24 * HOUR))
    t.check("clock: a certificate not valid yet at the system's time, valid at the clock's, taken",
            first == ('connect', 'OK') and state == 'exact', out)
    out, first, error, state, second = clocked('notyet', 'clock:system')
    t.check("clock: a certificate not valid yet refused at the system's clock's time, which it keeps",
            first == ('connect', 'FAIL') and error == ('VERIFY', '800b0101') and state == 'exact' and
            second == ('connect', 'FAIL'), out)
    out, first, error, state, second = clocked('expired', 'clock:exact:0')
    t.check('clock: an expired certificate refused at its time, which it keeps',
            first == ('connect', 'FAIL') and error == ('VERIFY', '800b0101') and state == 'exact', out)
    out, first, error, state, second = clocked('expired', 'clock:floor:0')
    t.check('clock: a certificate expired before a lower bound refused',
            first == ('connect', 'FAIL') and error == ('VERIFY', '800b0101') and state == 'bound', out)
    out, first, error, state, second = clocked('good', 'clock:exact:%d' % (72 * HOUR))
    t.check("clock: a certificate valid at the system's time, expired at the clock's, refused",
            first == ('connect', 'FAIL') and error == ('VERIFY', '800b0101') and state == 'exact', out)
    out, first, error, state, second = clocked('notyetself', 'clock:exact:0')
    t.check("clock: a certificate not valid yet that no CA leads to refused, and the time kept",
            first == ('connect', 'FAIL') and error[0] == 'VERIFY' and state == 'exact' and
            second == ('connect', 'FAIL'), out)
    out, first, error, state, second = clocked('notyetwrongname', 'clock:exact:0')
    t.check('clock: a certificate not valid yet for another name refused, and the time kept',
            first == ('connect', 'FAIL') and error[0] == 'VERIFY' and state == 'exact' and
            second == ('connect', 'FAIL'), out)
    out, first, error, state, second = clocked('notyetwrongname', 'verify:chain', 'clock:exact:0')
    t.check('clock: a certificate not valid yet for another name, the name not checked, refused, and the time forgotten',
            first == ('connect', 'FAIL') and error == ('VERIFY', '800b0101') and state == 'bound' and
            second == ('connect', 'OK'), out)
    out, steps = t.run(servers['notyet'].port, 10, 'clock:exact:0', 'connect', 'clockstate', 'close',
                       host='127.0.0.1')
    t.check('clock: a certificate not valid yet, and not issued for the address connected to, refused, and the time kept',
            result_code(steps, 1) == ('connect', 'FAIL') and last_error(steps, 1)[0] == 'VERIFY' and
            step(steps, 2)[1] == 'exact', out)

    # ebisu_schannel_socket_set_keepalive() and _set_nodelay(): neither as the
    # socket starts, both from the next connect once set, and neither again
    # once off.
    out, steps = t.run(port, 10, 'connect', 'options', 'keepalive:30,5,4', 'nodelay:1', 'options',
                       'close', 'connect', 'options', 'send:echo hello\\n', 'recv:100', 'close',
                       'keepalive:0,5,4', 'nodelay:0', 'connect', 'options', 'close')
    off = 'keepalive=0 idle='
    t.check('keepalive and TCP_NODELAY: neither as the socket starts',
            result_code(steps, 0) == ('connect', 'OK') and step(steps, 1)[1].startswith(off) and
            step(steps, 1)[1].endswith(' nodelay=0') and step(steps, 4) == step(steps, 1), out)
    t.check('keepalive and TCP_NODELAY: both from the next connect',
            result_code(steps, 6) == ('connect', 'OK') and
            step(steps, 7) == ('options', 'keepalive=1 idle=30 interval=5 count=4 nodelay=1') and
            recv_result(steps, 9)[::4] == ('OK', 'hello\\n') and 'LOG warning' not in out, out)
    t.check('keepalive and TCP_NODELAY: neither again once off',
            result_code(steps, 13) == ('connect', 'OK') and step(steps, 14)[1].startswith(off) and
            step(steps, 14)[1].endswith(' nodelay=0'), out)

    # ebisu_schannel_socket_get_protocol() and _get_cipher(). wine's Schannel
    # names some suites wrongly, as TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA384.
    windows = sys.platform == 'win32'
    none = ('negotiated', 'protocol=(null) cipher=(null)')
    out, steps = t.run(port, 10, 'negotiated', 'connect', 'negotiated', 'close', 'negotiated')
    protocol, cipher = field(step(steps, 2)[1], 'protocol'), field(step(steps, 2)[1], 'cipher')
    t.check('negotiated: nothing before a connect, nor once closed',
            step(steps, 0) == none and step(steps, 4) == none, out)
    t.check('negotiated: the version and the suite of the connection',
            result_code(steps, 1) == ('connect', 'OK') and protocol in ('TLSv1.2', 'TLSv1.3') and
            (cipher or '').startswith('TLS_'), out)
    tls12 = Server(os.path.join(d, 'good.pem'), os.path.join(d, 'good.key'))
    tls12.ctx.maximum_version = ssl.TLSVersion.TLSv1_2
    tls12.ctx.set_ciphers('ECDHE-RSA-AES128-GCM-SHA256')
    out, steps = t.run(tls12.port, 10, 'connect', 'negotiated', 'close')
    t.check('negotiated: TLS 1.2, and its suite by its standard name',
            result_code(steps, 0) == ('connect', 'OK') and
            field(step(steps, 1)[1], 'protocol') == 'TLSv1.2' and
            (field(step(steps, 1)[1], 'cipher') == 'TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256' if windows else
             (field(step(steps, 1)[1], 'cipher') or '').startswith('TLS_ECDHE_RSA_WITH_AES_128_GCM')), out)

    # A server with no TLS version or suite in common: last_error TLS_MISMATCH,
    # and a line saying what Windows needs.
    hint = 'localhost may take only TLS older than 1.2, or none of the cipher suites Windows enables.'
    for description, mismatch in ((40, True), (70, True), (71, True), (80, False)):
        alerting = Server(canned=bytes([0x15, 3, 3, 0, 2, 2, description]))
        out, steps = t.run(alerting.port, 10, 'connect', 'close')
        expected = 'TLS_MISMATCH' if mismatch else 'TLS'
        t.check('a fatal alert %d: last_error %s%s' % (description, expected, ', and the hint' if mismatch else ''),
                result_code(steps, 0) == ('connect', 'FAIL') and last_error(steps, 0)[0] == expected and
                (('LOG error ' + hint) in out) == mismatch, out)
    camellia = Server(os.path.join(d, 'good.pem'), os.path.join(d, 'good.key'))
    camellia.ctx.maximum_version = ssl.TLSVersion.TLSv1_2
    camellia.ctx.set_ciphers('CAMELLIA128-SHA:@SECLEVEL=0')
    out, steps = t.run(camellia.port, 10, 'connect', 'close')
    t.check('a server of a suite Windows has none of: last_error TLS_MISMATCH, and the hint',
            result_code(steps, 0) == ('connect', 'FAIL') and last_error(steps, 0)[0] == 'TLS_MISMATCH' and
            ('LOG error ' + hint) in out, out)
    # The socket offers TLS 1.2 alone, whatever older versions the system
    # enables for clients, as wine's Schannel, over GnuTLS, does TLS 1.0 and
    # 1.1: a server of either alone refuses it with an alert. Windows, as it is
    # set up by default, enables neither, nor AES128-SHA, and refuses a
    # TLS 1.0 ServerHello itself.
    old = [('TLS 1.0 alone', ssl.TLSVersion.TLSv1, 'AES128-SHA'),
           ('TLS 1.1 alone', ssl.TLSVersion.TLSv1_1, 'AES128-SHA')]
    if windows:
        old.append(('TLS 1.2 with AES128-SHA alone', ssl.TLSVersion.TLSv1_2, 'AES128-SHA'))
    for what, version, ciphers in old:
        srv = Server(os.path.join(d, 'good.pem'), os.path.join(d, 'good.key'))
        with warnings.catch_warnings():
            warnings.simplefilter('ignore', DeprecationWarning)
            srv.ctx.minimum_version = version
            srv.ctx.maximum_version = version
        srv.ctx.set_ciphers(ciphers + ':@SECLEVEL=0')
        out, steps = t.run(srv.port, 10, 'connect', 'negotiated', 'close')
        t.check('a server of %s: last_error TLS_MISMATCH, and the hint' % what,
                result_code(steps, 0) == ('connect', 'FAIL') and
                last_error(steps, 0)[0] == 'TLS_MISMATCH' and ('LOG error ' + hint) in out and
                step(steps, 1) == none, out)
    if windows:
        tls10_hello = (bytes([0x16, 3, 1, 0, 0x2a, 2, 0, 0, 0x26, 3, 1]) + bytes(range(32)) +
                       bytes([0, 0, 0x2f, 0]))
        canned = Server(canned=tls10_hello)
        out, steps = t.run(canned.port, 3, 'connect', 'close')
        t.check('a TLS 1.0 ServerHello, which Windows refuses itself: last_error TLS_MISMATCH, and the hint',
                result_code(steps, 0) == ('connect', 'FAIL') and
                last_error(steps, 0)[0] == 'TLS_MISMATCH' and ('LOG error ' + hint) in out, out)

    # Without a logger, the port writes nothing, to stdout or stderr, and
    # last_error still says why.
    srv = Server(os.path.join(d, 'self.pem'), os.path.join(d, 'self.key'))
    out, steps = t.run(srv.port, 10, 'nologger', 'connect', 'close', stderr=True)
    t.check('certificate refused without a logger: nothing written, last_error VERIFY',
            step(steps, 0) == ('nologger', 'OK') and result_code(steps, 1) == ('connect', 'FAIL') and
            'server certificate' not in out and '0x800b0109' not in out and
            last_error(steps, 1) == ('VERIFY', '800b0109'), out)

    silent = Server(silent=True)
    out, steps = t.run(silent.port, 1, 'connect', 'close')
    t.check('server that never answers the ClientHello: connect FAILs after the receive timeout',
            result_code(steps, 0) == ('connect', 'FAIL') and 'LOG error TLS handshake timed out' in out, out)
    t.check('server that never answers the ClientHello: last_error TIMEOUT',
            last_error(steps, 0)[0] == 'TIMEOUT', out)

    # The receive timeout bounds each wait for the server, and not how many of
    # them a handshake takes: the connect timeout bounds the handshake.
    silent = Server(silent=True)
    out, steps = t.run(silent.port, 0, 'to_connect:1', 'connect', 'close')
    t.check('silent server, no receive timeout: connect FAILs at the connect timeout, %s ms' % connect_ms(steps, 1),
            result_code(steps, 1) == ('connect', 'FAIL') and 900 <= connect_ms(steps, 1) <= 4000 and
            last_error(steps, 1)[0] == 'TIMEOUT', out)

    dripping = Server(drip=True)
    out, steps = t.run(dripping.port, 5, 'to_connect:1', 'connect', 'close')
    t.check('server that sends a byte at a time: connect FAILs at the connect timeout, %s ms' % connect_ms(steps, 1),
            result_code(steps, 1) == ('connect', 'FAIL') and 900 <= connect_ms(steps, 1) <= 4000 and
            last_error(steps, 1)[0] == 'TIMEOUT', out)

    silent = Server(silent=True)
    out, steps = t.run(silent.port, 1, 'to_connect:30', 'connect', 'close')
    t.check('silent server: connect FAILs at the receive timeout, if that comes first, %s ms' % connect_ms(steps, 1),
            result_code(steps, 1) == ('connect', 'FAIL') and 900 <= connect_ms(steps, 1) <= 4000 and
            last_error(steps, 1)[0] == 'TIMEOUT', out)

    silent = Server(silent=True)
    out, steps = t.run(silent.port, 1, 'to_connect:0', 'connect', 'close')
    t.check('silent server, no connect timeout: connect FAILs at the receive timeout, as before, %s ms' % connect_ms(steps, 1),
            result_code(steps, 1) == ('connect', 'FAIL') and 900 <= connect_ms(steps, 1) <= 4000 and
            last_error(steps, 1)[0] == 'TIMEOUT', out)

    # ebisu_schannel_socket_set_handshake_timeout(): in place of the connect
    # timeout, which bounds the handshake unless it is set.
    silent = Server(silent=True)
    out, steps = t.run(silent.port, 0, 'to_connect:30', 'handshake:1', 'connect', 'close')
    t.check('silent server, handshake timeout: connect FAILs at it, not the connect timeout, %s ms' % connect_ms(steps, 2),
            result_code(steps, 2) == ('connect', 'FAIL') and 900 <= connect_ms(steps, 2) <= 4000 and
            last_error(steps, 2)[0] == 'TIMEOUT', out)

    # ebisu_schannel_tls_init_options() and ebisu_schannel_socket_init_options():
    # the verification of the TLS options, and the socket's own options.
    wrongname = Server(os.path.join(d, 'wrongname.pem'), os.path.join(d, 'wrongname.key'))
    out, steps = t.run(wrongname.port, 10, 'fromoptions:chain', 'connect', 'options', 'close',
                       'fromoptions:full', 'connect', 'close')
    t.check('from options: the chain alone, as the TLS options say, and keepalive and TCP_NODELAY',
            step(steps, 0) == ('fromoptions', 'OK') and result_code(steps, 1) == ('connect', 'OK') and
            step(steps, 2) == ('options', 'keepalive=1 idle=30 interval=5 count=4 nodelay=1') and
            'LOG warning' not in out, out)
    t.check('from options: in full, as the TLS options say',
            step(steps, 4) == ('fromoptions', 'OK') and result_code(steps, 5) == ('connect', 'FAIL') and
            last_error(steps, 5)[0] == 'VERIFY', out)
    for what in ('ca', 'ca_file', 'resumption', 'pin'):
        out, steps = t.run(port, 10, 'refuse:' + what)
        t.check('from options: %s refused, and said' % what,
                step(steps, 0) == ('refuse', 'OK') and
                ("LOG error the port can't take the option %s." % what) in out, out)

    # ebisu_schannel_socket_set_setup(): at the TCP stage with the SOCKET, for
    # each address tried, then at the TLS stage with the credentials; a
    # refusal at either fails the connect with SETUP.
    out, steps = t.run(port, 10, 'setup:1,1', 'connect', 'send:echo hello\\n', 'recv:100', 'close')
    tcp_line = 'SETUP tcp host=localhost port=%d native=1 address=1' % port
    tls_line = 'SETUP tls host=localhost port=%d native=1 address=0' % port
    t.check('setup: the socket, then the credentials, and the connection made',
            result_code(steps, 1) == ('connect', 'OK') and tcp_line in out and tls_line in out and
            out.rindex(tcp_line) < out.index(tls_line) and recv_result(steps, 3)[::4] == ('OK', 'hello\\n'), out)
    out, steps = t.run(port, 10, 'setup:0,1', 'connect', 'close')
    t.check('setup: refused at the TCP stage, with SETUP, and no TLS stage',
            result_code(steps, 1) == ('connect', 'FAIL') and last_error(steps, 1) == ('SETUP', '0') and
            out.count('SETUP tcp ') == 1 and 'SETUP tls ' not in out and
            'LOG error the setup refused the connection to localhost.' in out, out)
    out, steps = t.run(port, 10, 'setup:1,0', 'connect', 'close')
    t.check('setup: refused at the TLS stage, with SETUP',
            result_code(steps, 1) == ('connect', 'FAIL') and last_error(steps, 1) == ('SETUP', '0') and
            tls_line in out and 'LOG error the setup refused the connection to localhost.' in out, out)

    closed = socket.socket()
    closed.bind(('127.0.0.1', 0))
    closed_port = closed.getsockname()[1]
    closed.close()
    out, steps = t.run(closed_port, 1, 'connect', 'recv:10', 'close')
    t.check('connection refused: connect FAILs, and so does recv',
            result_code(steps, 0) == ('connect', 'FAIL') and recv_result(steps, 1)[:3] == ('FAIL', 0, '0') and
            step(steps, 2) == ('close', 'OK'), out)
    t.check('connection refused: last_error CONNECT, with WSAECONNREFUSED',
            last_error(steps, 0) == ('CONNECT', '274d'), out)

    # .invalid never resolves (RFC 6761), but the lookup still asks the system's
    # name servers: those of /etc/resolv.conf under wine, the machine's on
    # Windows. One that doesn't answer has the lookup outlast the connect
    # timeout, 10 seconds, and connect fail with TIMEOUT rather than DNS, as on
    # a development machine whose network's name server had stopped answering:
    # the check needs a name server that answers.
    out, steps = t.run(443, 1, 'connect', 'close', host='ebisu-test.invalid')
    t.check('host that does not resolve: last_error DNS',
            result_code(steps, 0) == ('connect', 'FAIL') and last_error(steps, 0)[0] == 'DNS', out)

    # A listener with a full backlog drops the SYNs of another connection, as
    # an address that doesn't answer does.
    full = socket.socket()
    full.bind(('127.0.0.1', 0))
    full.listen(0)
    fillers = []
    for _ in range(2):
        filler = socket.socket()
        filler.setblocking(False)
        filler.connect_ex(full.getsockname())
        fillers.append(filler)
    out, steps = t.run(full.getsockname()[1], 1, 'to_connect:1', 'connect', 'close', host='127.0.0.1',
                       timeout=30)
    t.check('address that does not answer: connect FAILs after the connect timeout, %s ms' % connect_ms(steps, 1),
            result_code(steps, 1) == ('connect', 'FAIL') and 900 <= connect_ms(steps, 1) <= 3000 and
            'LOG error failed to connect to 127.0.0.1' in out, out)
    t.check('address that does not answer: last_error TIMEOUT, with WSAETIMEDOUT',
            last_error(steps, 1) == ('TIMEOUT', '274c'), out)
    for filler in fillers:
        filler.close()
    full.close()

    if t.gated_env is None:
        print('skipped: the lookup timeout, without a C compiler to build lookup_gate.c with', flush=True)
        return
    host = t.gated_host(3000)
    out, steps = t.run(port, 1, 'to_connect:1', 'connect', 'pause:3000', 'host:localhost', 'connect', 'close',
                       host=host, gated=True)
    t.check('lookup that outlasts the connect timeout: connect FAILs after the timeout, %s ms' % connect_ms(steps, 1),
            result_code(steps, 1) == ('connect', 'FAIL') and 900 <= connect_ms(steps, 1) <= 2500 and
            'LOG error failed to look up %s in time.' % host in out, out)
    t.check('lookup that outlasts the connect timeout: last_error TIMEOUT',
            last_error(steps, 1) == ('TIMEOUT', '0'), out)
    t.check('lookup given up on ends while the socket connects again',
            result_code(steps, 4) == ('connect', 'OK') and step(steps, 5) == ('close', 'OK'), out)

    # The certificate is issued for localhost, not the name connected to: the
    # lookup ended, and the connect went on to the handshake.
    out, steps = t.run(port, 1, 'to_connect:5', 'connect', 'close', host=t.gated_host(1000),
                       gated=True)
    t.check('lookup that ends within the connect timeout: connects, %s ms' % connect_ms(steps, 1),
            last_error(steps, 1) == ('VERIFY', '800b010f') and connect_ms(steps, 1) >= 1000, out)

    out, steps = t.run(port, 1, 'to_connect:0', 'connect', 'close', host=t.gated_host(2500),
                       gated=True)
    t.check('connect timeout 0: the lookup takes as long as it does, %s ms' % connect_ms(steps, 1),
            last_error(steps, 1) == ('VERIFY', '800b010f') and connect_ms(steps, 1) >= 2500, out)

    out, steps = t.run(port, 1, 'to_send:1', 'connect', 'close', host=t.gated_host(3000),
                       gated=True)
    t.check('send timeout bounds the lookup, without a connect timeout set, %s ms' % connect_ms(steps, 1),
            last_error(steps, 1) == ('TIMEOUT', '0') and 900 <= connect_ms(steps, 1) <= 2500, out)


def powershell(command, check=True):
    subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-Command', command], check=check,
                   stdout=subprocess.DEVNULL, timeout=TIMEOUT)


def on_windows(exe, d):
    """Runs the tests on this machine, as --windows says."""
    ca = os.path.join(d, 'ca.der')
    with open(ca, 'rb') as f:
        thumbprint = hashlib.sha1(f.read()).hexdigest()
    rule = "Get-DnsClientNrptRule | Where-Object { $_.Namespace -contains '.%s' }" % GATED_DOMAIN
    try:
        subprocess.run(['certutil', '-addstore', '-f', 'Root', ca], check=True, stdout=subprocess.DEVNULL,
                       timeout=TIMEOUT)
        DnsGate('127.0.0.1')
        powershell("Add-DnsClientNrptRule -Namespace '.%s' -NameServers 127.0.0.1; Clear-DnsClientCache"
                   % GATED_DOMAIN)
        t = Test([exe], dict(os.environ), dict(os.environ))
        t.windows = True
        run_tests(t, d)
        return t
    finally:
        powershell(rule + ' | Remove-DnsClientNrptRule -Force; Clear-DnsClientCache', check=False)
        subprocess.run(['certutil', '-delstore', 'Root', thumbprint], stdout=subprocess.DEVNULL, timeout=TIMEOUT)


def under_wine(exe, wine, d):
    """Runs the tests in a wine prefix of their own, made in d. None if the
    test's CA can't be added to its root store."""
    prefix = os.path.join(d, 'wineprefix')
    # Without Mono and Gecko, which wineboot would otherwise offer to install.
    env = dict(os.environ, WINEPREFIX=prefix, WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=')
    try:
        subprocess.run([wine, 'wineboot', '-i'], env=env, check=True, timeout=600,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        out = subprocess.run([wine, exe, 'trust', os.path.join(d, 'ca.der')], env=env,
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                             timeout=TIMEOUT).stdout
        if 'trusted' not in out:
            print('cannot add the test CA to the wine prefix: ' + out)
            return None
        test_env = dict(os.environ, WINEPREFIX=prefix, WINEDEBUG='-all')
        gate = build_lookup_gate(d)
        t = Test([wine, exe], test_env, dict(test_env, LD_PRELOAD=gate) if gate else None)
        run_tests(t, d)
        return t
    finally:
        # The prefix's wineserver lingers for a few seconds after the last
        # process, holding the prefix.
        try:
            subprocess.run(['wineserver', '-k'], env=env, timeout=TIMEOUT,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except (OSError, subprocess.TimeoutExpired):
            pass


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('exe', help='schannel_socket_test.exe')
    parser.add_argument('--wine', default='wine')
    parser.add_argument('--windows', action='store_true',
                        help='run the test program on this machine, which has to be a Windows one of the '
                        "run's own, such as a CI runner, with an administrator's rights: until the test ends, its "
                        "CA is in the machine's root store, and the names it holds lookups back for are sent to a "
                        "DNS server of the script's own")
    parser.add_argument('--workdir', help='where to make the temporary directory, which holds a wine prefix '
                        'of some hundreds of megabytes; the system default if left out')
    args = parser.parse_args()

    if args.workdir:
        os.makedirs(args.workdir, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix='ebisu-schannel-tls-', dir=args.workdir)
    try:
        make_certificates(tmp)
        t = on_windows(args.exe, tmp) if args.windows else under_wine(args.exe, args.wine, tmp)
        if t is None:
            return 1
        print('%d failed' % t.failures)
        return 1 if t.failures else 0
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
