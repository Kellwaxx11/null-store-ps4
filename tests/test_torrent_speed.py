"""Local delayed/batched peers validate pipelining and speed before verification."""
import hashlib
import os
from pathlib import Path
import re
import select
import socket
import socketserver
import struct
import subprocess
import tempfile
import threading
import time
import unittest
from test_torrent_transfer import ROOT, enc, exact

MB = 1024 * 1024
PAYLOAD = bytes((i * 7 + i // 31) % 256 for i in range(1024 * 1024))


class BatchedPeer(socketserver.BaseRequestHandler):
    def handle(self):
        s = self.request
        pending = []
        try:
            s.settimeout(5)
            hs = exact(s, 68)
            if hs[28:48] != self.server.info_hash:
                return
            s.sendall(hs[:48] + b'-SPEED0-123456789012')
            s.sendall(struct.pack('>IBB', 2, 5, 0xff) + struct.pack('>IB', 1, 1))
            while True:
                size = struct.unpack('>I', exact(s, 4))[0]
                msg = exact(s, size)
                if msg and msg[0] == 6:
                    pending.append(struct.unpack('>III', msg[1:13]))
                    self.server.largest_batch = max(self.server.largest_batch, len(pending))
                    if not self.server.batch:
                        # One round trip per flight, regardless of how many requests are pipelined.
                        if len(pending) == 1:
                            time.sleep(self.server.delay)
                        if select.select([s], [], [], 0)[0]:
                            continue
                        self.server.flights.append(len(pending))
                    if len(pending) >= self.server.batch:
                        for piece, offset, length in pending:
                            start = piece * self.server.plen + offset
                            data = self.server.payload[start:start + length]
                            if self.server.batch:
                                time.sleep(self.server.delay)
                            s.sendall(struct.pack('>IBII', len(data) + 9, 7, piece, offset) + data)
                        pending.clear()
        except (EOFError, OSError):
            pass


class PeerServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


class Speed(unittest.TestCase):
    def fixture(self, folder, batch, plen, delay, payload=PAYLOAD):
        info = {'name': 'throughput.bin', 'length': len(payload), 'piece length': plen,
                'pieces': b''.join(hashlib.sha1(payload[i:i + plen]).digest()
                                   for i in range(0, len(payload), plen))}
        server = PeerServer(('127.0.0.1', 0), BatchedPeer)
        server.payload, server.flights = payload, []
        server.info_hash = hashlib.sha1(enc(info)).digest()
        server.batch, server.plen, server.delay, server.largest_batch = batch, plen, delay, 0
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        meta, tracker = folder / 'sample.torrent', folder / 'tracker'
        meta.write_bytes(enc({'announce': 'http://127.0.0.1:1/announce', 'info': info}))
        compact = socket.inet_aton('127.0.0.1') + struct.pack('>H', server.server_address[1])
        tracker.write_bytes(enc({'interval': 1800, 'peers': compact}))
        return meta, tracker, server

    def test_fast_replies_grow_the_window_during_the_first_piece(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            payload = PAYLOAD * 4
            meta, tracker, peer = self.fixture(p, batch=0, plen=len(payload), delay=.12, payload=payload)
            started = time.monotonic()
            result = subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(p / 'out'), str(tracker), '0'],
                                    capture_output=True, text=True, timeout=15)
            elapsed = time.monotonic() - started
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual((p / 'out/throughput.bin').read_bytes(), payload)
            self.assertLessEqual(max(peer.flights), 64)
            self.assertLessEqual(len(peer.flights), 9, (peer.flights, elapsed))

    def test_starts_with_sixteen_requests_before_any_reply(self):
        for compat in (False, True):
            with self.subTest(compat=compat), tempfile.TemporaryDirectory() as folder:
                p = Path(folder).resolve()
                meta, tracker, server = self.fixture(p, batch=16, plen=262144, delay=0)
                env = dict(os.environ, PORTAL_TORRENT_LOG='1')
                if compat:
                    env['PORTAL_TORRENT_FORCE_COMPAT'] = '1'
                result = subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(p / 'out'), str(tracker), '0'],
                                        env=env, capture_output=True, text=True, timeout=8)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertEqual((p / 'out/throughput.bin').read_bytes(), PAYLOAD)
                self.assertEqual(server.largest_batch, 16)

    def test_ui_reports_rate_before_large_piece_is_verified(self):
        for compat in (False, True):
            with self.subTest(compat=compat), tempfile.TemporaryDirectory() as folder:
                p = Path(folder).resolve()
                meta, tracker, _ = self.fixture(p, batch=1, plen=len(PAYLOAD), delay=.03)
                env = dict(os.environ, PORTAL_TORRENT_LOG='1')
                if compat:
                    env['PORTAL_TORRENT_FORCE_COMPAT'] = '1'
                result = subprocess.run([str(ROOT / 'build/queue_driver'), str(p / 'app'), str(meta), str(tracker), 'rate'],
                                        env=env, capture_output=True, text=True, timeout=8)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn('Rate before first verified piece:', result.stdout)


class SteadyPeer(socketserver.BaseRequestHandler):
    """Serves each request at once, notes when it arrived, or takes requests and never answers them."""
    def handle(self):
        s, server = self.request, self.server
        try:
            s.settimeout(60)
            hs = exact(s, 68)
            if hs[28:48] != server.info_hash:
                return
            s.sendall(hs[:48] + server.peer_id)
            bits = b'\xff' * ((server.count + 7) // 8)
            s.sendall(struct.pack('>IB', len(bits) + 1, 5) + bits + struct.pack('>IB', 1, 1))
            while True:
                size = struct.unpack('>I', exact(s, 4))[0]
                msg = exact(s, size)
                if not msg or msg[0] != 6:
                    continue
                server.arrivals.append(time.monotonic())
                if server.mute:
                    continue
                piece, offset, length = struct.unpack('>III', msg[1:13])
                if piece == server.withheld and len(server.served) < server.count - 1:
                    server.ignored += 1
                    continue
                server.served.add(piece)
                start = piece * server.plen + offset
                time.sleep(server.delay)
                s.sendall(struct.pack('>IBII', length + 9, 7, piece, offset) + server.payload[start:start + length])
        except (EOFError, OSError):
            pass


def longest_gap(peer):
    return max(b - a for a, b in zip(peer.arrivals, peer.arrivals[1:]))


class Waiting(unittest.TestCase):
    """One slow part, a drive or a peer, must not hold up the rest of the transfer."""
    def fixture(self, folder, payload, plen, peers):
        info = {'name': 'steady.bin', 'length': len(payload), 'piece length': plen, 'private': 1,
                'pieces': b''.join(hashlib.sha1(payload[i:i + plen]).digest()
                                   for i in range(0, len(payload), plen))}
        servers, compact = [], b''
        for number, (delay, mute) in enumerate(peers):
            server = PeerServer(('127.0.0.1', 0), SteadyPeer)
            server.info_hash, server.peer_id = hashlib.sha1(enc(info)).digest(), b'-STEAD%d-123456789012' % number
            server.payload, server.plen, server.count = payload, plen, (len(payload) + plen - 1) // plen
            server.delay, server.mute, server.arrivals = delay, mute, []
            server.withheld, server.ignored, server.served = None, 0, set()
            threading.Thread(target=server.serve_forever, daemon=True).start()
            self.addCleanup(server.server_close)
            self.addCleanup(server.shutdown)
            servers.append(server)
            compact += socket.inet_aton('127.0.0.1') + struct.pack('>H', server.server_address[1])
        meta, tracker = folder / 'sample.torrent', folder / 'tracker'
        meta.write_bytes(enc({'announce': 'http://127.0.0.1:1/announce', 'info': info}))
        tracker.write_bytes(enc({'interval': 1800, 'peers': compact}))
        return meta, tracker, servers

    def run_driver(self, folder, meta, tracker, timeout, **env):
        return subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(folder / 'out'), str(tracker), '0'],
                              env=dict(os.environ, PORTAL_TORRENT_LOG='1', **env), capture_output=True, text=True,
                              timeout=timeout)

    def test_a_slow_flush_does_not_stop_the_transfer(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            payload = PAYLOAD * 4
            meta, tracker, (peer,) = self.fixture(p, payload, 262144, [(.01, False)])
            result = self.run_driver(p, meta, tracker, 40, PORTAL_TEST_FSYNC_MS='800')
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual((p / 'out/steady.bin').read_bytes(), payload)
            self.assertLess(longest_gap(peer), .7, result.stderr)
            # The save ran while blocks kept arriving, not only before and after the transfer.
            saves = re.findall(r'Resume saved: (\d+) verified pieces, (\d+) partial blocks', result.stderr)
            self.assertTrue([1 for pieces, blocks in saves if int(pieces) < 16 and int(pieces) + int(blocks)], result.stderr)

    def test_a_slow_flush_does_not_stop_a_download_of_the_store(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            payload = PAYLOAD * 4
            meta, tracker, (peer,) = self.fixture(p, payload, 262144, [(.01, False)])
            result = subprocess.run([str(ROOT / 'build/queue_driver'), str(p / 'app'), str(meta), str(tracker), 'finish'],
                                    env=dict(os.environ, PORTAL_TORRENT_LOG='1', PORTAL_TEST_FSYNC_MS='800'),
                                    capture_output=True, text=True, timeout=40)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertLess(longest_gap(peer), .7, result.stderr)

    def test_a_peer_that_sends_nothing_does_not_hold_the_full_window(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            payload = PAYLOAD * 18
            # Pieces this large leave room for one at a time, so the blocks the silent peer holds stop everything.
            meta, tracker, (fast, mute) = self.fixture(p, payload, 9 * MB, [(.002, False), (0, True)])
            started = time.monotonic()
            result = self.run_driver(p, meta, tracker, 90)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(hashlib.sha1((p / 'out/steady.bin').read_bytes()).digest(), hashlib.sha1(payload).digest())
            self.assertGreater(len(mute.arrivals), 0)
            self.assertLess(time.monotonic() - started, 18, result.stderr)
            # Only what the silent peer held is asked for twice.
            self.assertLess(len(fast.arrivals), len(payload) // 16384 + 64)

    def test_silent_peer_does_not_keep_getting_a_full_queue(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            payload = PAYLOAD * 27
            meta, tracker, (fast, mute) = self.fixture(p, payload, 9 * MB, [(.001, False), (0, True)])
            result = self.run_driver(p, meta, tracker, 40)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual((p / 'out/steady.bin').read_bytes(), payload)
            self.assertGreaterEqual(len(mute.arrivals), 16)
            self.assertLess(longest_gap(fast), 3.5, (longest_gap(fast), len(mute.arrivals)))
            self.assertLess(len(mute.arrivals), 32)
            self.assertRegex(result.stderr, r'Swarm end: .* [1-9]\d* late requests')

    def test_a_piece_the_only_peer_withholds_does_not_stop_the_others(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            payload = PAYLOAD * 12
            # A piece holds as many blocks as the largest queue, so every request waits for the withheld one.
            meta, tracker, (peer,) = self.fixture(p, payload, 2 * MB, [(0, False)])
            peer.withheld = 2
            result = self.run_driver(p, meta, tracker, 40, PORTAL_TEST_FAST_TIMEOUT='1')
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual((p / 'out/steady.bin').read_bytes(), payload)
            self.assertGreater(peer.ignored, 0)
            # The peer has the piece after all; it is asked for again once nothing else is missing.
            self.assertEqual(re.findall(r'Piece (\d+) ok', result.stderr)[-1], '2', result.stderr)

    def test_the_size_grows_inside_a_piece_and_is_whole_only_at_the_end(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            meta, tracker, _ = self.fixture(p, PAYLOAD, MB, [(.03, False)])
            result = self.run_driver(p, meta, tracker, 20, PORTAL_TORRENT_SIZE_LOG='1')
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            sizes = [int(line[5:].split('/')[0]) for line in result.stderr.splitlines() if line.startswith('size=')]
            self.assertGreaterEqual(len({size for size in sizes if 0 < size < MB}), 2, sizes)
            self.assertEqual(sizes, sorted(sizes))
            verified = result.stderr.index('Piece 0 ok')
            self.assertNotIn('size=%d/' % MB, result.stderr[:verified])
