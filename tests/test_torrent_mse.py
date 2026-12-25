"""Message stream encryption against an independent implementation of the specification written in Python."""
import hashlib
import os
import socket
import socketserver
import struct
import subprocess
import tempfile
import threading
import time
import unittest
from pathlib import Path
import test_torrent_transfer as base

ROOT = base.ROOT
P = int('FFFFFFFFFFFFFFFFC90FDAA22168C234C4C6628B80DC1CD129024E088A67CC74020BBEA63B139B22514A08798E3404DDEF9519B3CD3A431'
        'B302B0A6DF25F14374FE1356D6D51C245E485B576625E7EC6F44C42E9A63A36210000000000090563', 16)
sha1 = lambda *parts: hashlib.sha1(b''.join(parts)).digest()
xor = lambda a, b: bytes(x ^ y for x, y in zip(a, b))


class RC4:
    def __init__(self, key):
        s = list(range(256))
        j = 0
        for i in range(256):
            j = (j + s[i] + key[i % len(key)]) % 256
            s[i], s[j] = s[j], s[i]
        self.s, self.i, self.j = s, 0, 0
        self.crypt(bytes(1024))  # the protocol discards the first kilobyte of keystream

    def crypt(self, data):
        s, i, j = self.s, self.i, self.j
        out = bytearray(len(data))
        for k, byte in enumerate(data):
            i = (i + 1) % 256
            j = (j + s[i]) % 256
            s[i], s[j] = s[j], s[i]
            out[k] = byte ^ s[(s[i] + s[j]) % 256]
        self.i, self.j = i, j
        return bytes(out)


class Stream:
    """A socket whose bytes may be RC4 encrypted in either direction."""

    def __init__(self, sock, rx=None, tx=None):
        self.sock, self.rx, self.tx = sock, rx, tx

    def read(self, n):
        data = base.exact(self.sock, n)
        return self.rx.crypt(data) if self.rx else data

    def write(self, data):
        self.sock.sendall(self.tx.crypt(data) if self.tx else data)


def keys(secret, skey, initiator):
    key_a, key_b = sha1(b'keyA', secret, skey), sha1(b'keyB', secret, skey)
    return (RC4(key_b), RC4(key_a)) if initiator else (RC4(key_a), RC4(key_b))  # (rx, tx)


def serve_wire(stream, server):
    """The seed side of the peer wire protocol: everything available, never choked, blocks on request."""
    n = (len(server.payload) + server.plen - 1) // server.plen
    bitfield = bytes([255]) * ((n + 7) // 8)
    stream.write(struct.pack('>I', len(bitfield) + 1) + b'\x05' + bitfield + struct.pack('>IB', 1, 1))
    while True:
        size = struct.unpack('>I', stream.read(4))[0]
        message = stream.read(size)
        if message and message[0] == 6:
            piece, offset, length = struct.unpack('>III', message[1:])
            server.requested.append(piece)
            start = piece * server.plen + offset
            data = server.payload[start:start + length]
            stream.write(struct.pack('>I', len(data) + 9) + b'\x07' + struct.pack('>II', piece, offset) + data)


def bittorrent_handshake(ihash):
    return b'\x13BitTorrent protocol' + bytes(8) + ihash + b'-PYMSE0-123456789012'


class EncryptedSeed(socketserver.BaseRequestHandler):
    """A seed that wants message stream encryption. server.plain_ok lets it also talk plaintext,
    server.choose_plain makes it select the plaintext payload after the key exchange."""

    def handle(self):
        sock, server = self.request, self.server
        try:
            sock.settimeout(8)
            # A key exchange starts with a random public value, so its first byte is 0x13 about 1 time in 256.
            # Only the whole plaintext prefix identifies a plain handshake.
            first = base.exact(sock, 20)
            if first == b'\x13BitTorrent protocol':
                server.plain_attempts += 1
                if not server.plain_ok:
                    if server.silent:  # many clients just ignore a plain handshake
                        sock.settimeout(30)
                        try:
                            sock.recv(1 << 16)
                            sock.recv(1 << 16)
                        except OSError:
                            pass
                    return  # clients that insist on encryption simply hang up
                hs = first + base.exact(sock, 48)
                sock.sendall(bittorrent_handshake(server.ihash))
                return serve_wire(Stream(sock), server)
            ya = int.from_bytes(first + base.exact(sock, 76), 'big')
            y = int.from_bytes(os.urandom(20), 'big')
            secret = pow(ya, y, P).to_bytes(96, 'big')
            sock.sendall(pow(2, y, P).to_bytes(96, 'big') + os.urandom(37))
            req1, window = sha1(b'req1', secret), b''
            while req1 not in window:  # PadA is random and variable
                window += base.exact(sock, 1)
                assert len(window) < 512 + 20 + 1
            self.assertion = xor(sha1(b'req2', server.ihash), sha1(b'req3', secret))
            assert base.exact(sock, 20) == self.assertion, 'wrong SKEY proof'
            rx, tx = keys(secret, server.ihash, False)
            stream = Stream(sock, rx=rx)
            assert stream.read(8) == bytes(8), 'bad VC'
            provide = struct.unpack('>I', stream.read(4))[0]
            stream.read(struct.unpack('>H', stream.read(2))[0])  # PadC
            ia = stream.read(struct.unpack('>H', stream.read(2))[0])
            select = 1 if server.choose_plain and provide & 1 else 2
            assert provide & select, provide
            server.encrypted_connections += 1
            server.selected.append(select)
            pad = os.urandom(11)
            sock.sendall(tx.crypt(bytes(8) + struct.pack('>IH', select, len(pad)) + pad))
            out = Stream(sock, rx=rx if select == 2 else None, tx=tx if select == 2 else None)
            assert ia[:20] == b'\x13BitTorrent protocol', ia
            out.write(bittorrent_handshake(server.ihash))
            serve_wire(out, server)
        except (EOFError, OSError, AssertionError):
            pass


class Mse(unittest.TestCase):
    def fixture(self, **options):
        folder = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(folder, ignore_errors=True))
        meta, tracker, plain_server, payload = base.Transfers.setup_transfer(self, folder)
        plain_server.shutdown()  # the helper's plaintext seed is replaced by ours
        plain_server.server_close()
        info_hash = plain_server.ihash
        server = socketserver.ThreadingTCPServer(('127.0.0.1', 0), EncryptedSeed)
        server.daemon_threads = True
        server.allow_reuse_address = True
        server.handle_error = lambda *a: None
        server.payload, server.plen, server.ihash, server.requested = payload, plain_server.plen, info_hash, []
        server.plain_ok = options.get('plain_ok', False)
        server.choose_plain = options.get('choose_plain', False)
        server.silent = options.get('silent', False)
        server.plain_attempts = server.encrypted_connections = 0
        server.selected = []
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        compact = socket.inet_aton('127.0.0.1') + struct.pack('>H', server.server_address[1])
        tracker.write_bytes(base.enc({'interval': 60, 'peers': compact}))
        return folder, meta, tracker, server, payload

    def run_engine(self, folder, meta, tracker):
        env = dict(os.environ, PORTAL_TORRENT_LOG='1')
        return subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(folder / 'out'), str(tracker), '0'],
                              env=env, capture_output=True, text=True, timeout=40)

    def test_peer_that_requires_encryption_is_retried_with_it(self):
        folder, meta, tracker, server, payload = self.fixture()
        result = self.run_engine(folder, meta, tracker)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)
        self.assertGreaterEqual(server.plain_attempts, 1, 'plaintext is tried first')
        self.assertGreaterEqual(server.encrypted_connections, 1)
        self.assertEqual(set(server.selected), {2})
        self.assertIn('encryption handshake done (RC4)', result.stderr)

    def test_peer_that_ignores_a_plain_handshake_is_retried_with_encryption(self):
        folder, meta, tracker, server, payload = self.fixture(silent=True)
        result = self.run_engine(folder, meta, tracker)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)
        self.assertGreaterEqual(server.plain_attempts, 1, 'plaintext is tried first')
        self.assertGreaterEqual(server.encrypted_connections, 1)

    def test_plaintext_payload_after_the_key_exchange(self):
        folder, meta, tracker, server, payload = self.fixture(choose_plain=True)
        result = self.run_engine(folder, meta, tracker)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)
        self.assertEqual(set(server.selected), {1})
        self.assertIn('plaintext payload', result.stderr)

    def test_peer_that_allows_plaintext_stays_plaintext(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)
        self.assertEqual(server.encrypted_connections, 0)

    def test_incoming_encrypted_connection_is_served(self):
        folder, meta, tracker, server, payload = self.fixture()
        server.shutdown()
        tracker.write_bytes(base.enc({'interval': 60, 'peers': b''}))  # nobody to dial: the peer must come to us
        env = dict(os.environ, PORTAL_TORRENT_LOG='1')
        engine = subprocess.Popen([str(ROOT / 'build/torrent_driver'), str(meta), str(folder / 'out'), str(tracker), '0'],
                                  env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.addCleanup(base.reap, engine)
        port, lines = None, []
        deadline = time.time() + 10
        while port is None and time.time() < deadline:
            line = engine.stderr.readline()
            lines.append(line)
            if 'Listening for incoming peers on TCP port' in line:
                port = int(line.rsplit(' ', 1)[1])
        self.assertIsNotNone(port, ''.join(lines))
        threading.Thread(target=lambda: [lines.append(l) for l in engine.stderr], daemon=True).start()
        sock = socket.create_connection(('127.0.0.1', port), timeout=10)
        self.addCleanup(sock.close)
        x = int.from_bytes(os.urandom(20), 'big')
        sock.sendall(pow(2, x, P).to_bytes(96, 'big') + os.urandom(23))
        secret = pow(int.from_bytes(base.exact(sock, 96), 'big'), x, P).to_bytes(96, 'big')
        rx, tx = keys(secret, server.ihash, True)
        probe = RC4(sha1(b'keyB', secret, server.ihash)).crypt(bytes(8))  # what the responder's VC looks like on the wire
        body = bytes(8) + struct.pack('>IHH', 2, 0, 68) + bittorrent_handshake(server.ihash)
        sock.sendall(sha1(b'req1', secret) + xor(sha1(b'req2', server.ihash), sha1(b'req3', secret)) + tx.crypt(body))
        window = b''
        while probe not in window:
            window += base.exact(sock, 1)
            self.assertLess(len(window), 600)
        stream = Stream(sock, rx=rx, tx=tx)
        rx.crypt(bytes(8))  # the verification constant itself
        select, padlen = struct.unpack('>IH', stream.read(6))
        self.assertEqual(select, 2)
        stream.read(padlen)
        self.assertEqual(stream.read(68)[:20], b'\x13BitTorrent protocol')
        sock.settimeout(20)
        def seed():
            try:
                serve_wire(stream, server)
            except (EOFError, OSError):
                pass  # the engine hangs up once it has the whole file
        threading.Thread(target=seed, daemon=True).start()
        self.assertEqual(engine.wait(timeout=30), 0, ''.join(lines))
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)


if __name__ == '__main__':
    unittest.main()
