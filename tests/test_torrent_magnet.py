"""Magnet links: the engine reads the info dictionary from a local peer, saves a torrent
file over the stored magnet and downloads from it. Local generated content only."""
import base64, hashlib, os, socket, socketserver, struct, subprocess, tempfile, threading, unittest
from pathlib import Path
from urllib.parse import quote

ROOT = Path(__file__).resolve().parents[1]
META_PIECE = 16384


def enc(x):
    if isinstance(x, int): return b'i' + str(x).encode() + b'e'
    if isinstance(x, str): x = x.encode()
    if isinstance(x, bytes): return str(len(x)).encode() + b':' + x
    if isinstance(x, list): return b'l' + b''.join(map(enc, x)) + b'e'
    return b'd' + b''.join(enc(k) + enc(v) for k, v in sorted(x.items())) + b'e'


def exact(sock, n):
    data = b''
    while len(data) < n:
        chunk = sock.recv(n - len(data))
        if not chunk: raise EOFError
        data += chunk
    return data


class Peer(socketserver.BaseRequestHandler):
    def send(self, kind, body=b''):
        self.request.sendall(struct.pack('>IB', len(body) + 1, kind) + body)

    def handle(self):
        server = self.server
        try:
            self.request.settimeout(10)
            hello = exact(self.request, 68)
            if hello[28:48] != server.ihash: return
            reserved = bytearray(8)
            if server.extended: reserved[5] = 0x10
            self.request.sendall(hello[:20] + bytes(reserved) + server.ihash + b'-TEST00-123456789012')
            pieces = (len(server.payload) + server.plen - 1) // server.plen
            self.send(5, bytes([255]) * ((pieces + 7) // 8))
            self.send(1)
            remote = 0
            while True:
                size = struct.unpack('>I', exact(self.request, 4))[0]
                if not size: continue
                message = exact(self.request, size)
                if message[0] == 6:
                    piece, offset, length = struct.unpack('>III', message[1:])
                    start = piece * server.plen + offset
                    server.blocks += 1
                    self.send(7, struct.pack('>II', piece, offset) + server.payload[start:start + length])
                elif message[0] == 20 and message[1] == 0:
                    # The engine advertises the id it wants metadata replies on.
                    # The transfer engine's own handshake does not ask for metadata.
                    at = message.find(b'11:ut_metadatai')
                    if at >= 0: remote = int(message[at + 15:message.index(b'e', at + 15)])
                    self.send(20, b'\x00' + enc({'m': {'ut_metadata': 3}, 'metadata_size': len(server.info)}))
                elif message[0] == 20 and message[1] == 3:
                    at = message.index(b'5:piecei') + 8
                    index = int(message[at:message.index(b'e', at)])
                    server.metadata_requests.append(index)
                    if server.reject:
                        self.send(20, bytes([remote]) + enc({'msg_type': 2, 'piece': index}))
                        continue
                    chunk = bytearray(server.info[index * META_PIECE:(index + 1) * META_PIECE])
                    if server.corrupt: chunk[0] ^= 1
                    head = enc({'msg_type': 1, 'piece': index, 'total_size': len(server.info)})
                    self.send(20, bytes([remote]) + head + bytes(chunk))
        except (EOFError, OSError, ValueError):
            pass


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def handle_error(self, request, client_address): pass


class Magnets(unittest.TestCase):
    def setUp(self):
        self.payload = bytes((i * 31 + i // 7) % 256 for i in range(150000))
        self.plen = 32768
        pieces = b''.join(hashlib.sha1(self.payload[i:i + self.plen]).digest()
                          for i in range(0, len(self.payload), self.plen))
        # The padding makes the info dictionary span three metadata pieces.
        self.info = enc({'length': len(self.payload), 'name': 'generated-sample.bin', 'piece length': self.plen,
                         'pieces': pieces, 'x-padding': b'p' * 40000})
        self.ihash = hashlib.sha1(self.info).digest()

    def peer(self, extended=True, corrupt=False, reject=False):
        server = Server(('127.0.0.1', 0), Peer)
        server.info, server.ihash, server.payload, server.plen = self.info, self.ihash, self.payload, self.plen
        server.extended, server.corrupt, server.reject = extended, corrupt, reject
        server.metadata_requests, server.blocks = [], 0
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        return server

    def setup(self, folder, servers, name=None):
        tracker = folder / 'tracker.bin'
        compact = b''.join(socket.inet_aton('127.0.0.1') + struct.pack('>H', s.server_address[1]) for s in servers)
        tracker.write_bytes(enc({'interval': 60, 'peers': compact}))
        meta = folder / 'job.torrent'
        meta.write_text('magnet:?xt=urn:btih:' + (name or self.ihash.hex()) + '&dn=generated-sample.bin&tr=' +
                        quote('http://127.0.0.1/announce', safe='') + '\n')
        return meta, tracker

    def run_engine(self, meta, dest, tracker, stop=0, stop_ms=0, log=False):
        env = dict(os.environ, PORTAL_TORRENT_LOG='1') if log else None
        return subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(dest), str(tracker), str(stop), str(stop_ms)],
                              capture_output=True, text=True, timeout=60, env=env)

    def assertSavedTorrent(self, meta):
        saved = meta.read_bytes()
        self.assertEqual(saved[:1], b'd')
        self.assertIn(b'4:info' + self.info, saved)
        self.assertIn(b'8:announce25:http://127.0.0.1/announce', saved)

    def test_magnet_fetches_metadata_then_downloads(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d).resolve()
            server = self.peer()
            meta, tracker = self.setup(p, [server])
            r = self.run_engine(meta, p / 'out', tracker)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertEqual(server.metadata_requests, [0, 1, 2])
            self.assertEqual((p / 'out/generated-sample.bin').read_bytes(), self.payload)
            self.assertSavedTorrent(meta)
            # A second run starts from the saved file and asks no peer for metadata.
            server.metadata_requests.clear()
            r = self.run_engine(meta, p / 'out', tracker)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertEqual(server.metadata_requests, [])

    def test_base32_hash_and_unhelpful_peers(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d).resolve()
            plain, liar, refuser, good = self.peer(extended=False), self.peer(corrupt=True), self.peer(reject=True), self.peer()
            meta, tracker = self.setup(p, [plain, liar, refuser, good], base64.b32encode(self.ihash).decode().lower())
            r = self.run_engine(meta, p / 'out', tracker)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertEqual((p / 'out/generated-sample.bin').read_bytes(), self.payload)
            self.assertSavedTorrent(meta)
            self.assertEqual(plain.metadata_requests, [])
            # The lookup workers run in parallel: the good peer may answer before the refuser is asked at all.
            self.assertIn(refuser.metadata_requests, ([], [0]))

    def test_log_names_why_each_peer_failed(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d).resolve()
            plain, liar, refuser = self.peer(extended=False), self.peer(corrupt=True), self.peer(reject=True)
            closed = socket.socket()
            closed.bind(('127.0.0.1', 0))
            dead = type('Dead', (), {'server_address': closed.getsockname()})()
            closed.close()
            meta, tracker = self.setup(p, [plain, liar, refuser, dead])
            r = self.run_engine(meta, p / 'out', tracker, stop_ms=4000, log=True)
            self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
            def line(server, why):
                self.assertIn('Magnet peer 127.0.0.1:%d: %s' % (server.server_address[1], why), r.stderr)
            line(plain, 'peer has no extension protocol')
            line(liar, 'details do not match the magnet hash')
            line(refuser, 'peer rejected the details request')
            line(dead, 'connect failed (errno ')
            self.assertNotIn('sent the torrent details', r.stderr)

    def test_log_names_the_peer_that_helped(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d).resolve()
            good = self.peer()
            meta, tracker = self.setup(p, [good])
            r = self.run_engine(meta, p / 'out', tracker, log=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn('Magnet peer 127.0.0.1:%d: sent the torrent details (%d bytes)' % (good.server_address[1], len(self.info)), r.stderr)

    def test_stop_during_lookup_keeps_the_magnet(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d).resolve()
            meta, tracker = self.setup(p, [])
            before = meta.read_bytes()
            r = self.run_engine(meta, p / 'out', tracker, stop_ms=1500)
            self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
            self.assertEqual(meta.read_bytes(), before)
            self.assertFalse((p / 'out').exists() and any((p / 'out').iterdir()))

    def test_rejects_magnet_without_bittorrent_hash(self):
        with tempfile.TemporaryDirectory() as d:
            p = Path(d).resolve()
            meta, tracker = self.setup(p, [], 'nothex')
            r = self.run_engine(meta, p / 'out', tracker)
            self.assertEqual(r.returncode, 1, r.stdout + r.stderr)


if __name__ == '__main__':
    unittest.main()
