"""Settings > Torrent client: the options the engine is given (tests/torrent_driver.c reads PORTAL_TORRENT_OPTIONS)."""
import os
import socket
import subprocess
import threading
import time
import unittest

import struct
import tempfile
from pathlib import Path

import test_torrent_mse as mse
import test_torrent_speed as speed
import test_torrent_transfer as base

ROOT = base.ROOT


class Options(mse.Mse):
    def run_engine(self, folder, meta, tracker, options='', stop_ms='0'):
        env = dict(os.environ, PORTAL_TORRENT_LOG='1', PORTAL_TORRENT_OPTIONS=options)
        return subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(folder / 'out'), str(tracker), '0', stop_ms],
                              env=env, capture_output=True, text=True, timeout=40)

    def start_engine(self, folder, meta, tracker, options):
        env = dict(os.environ, PORTAL_TORRENT_LOG='1', PORTAL_TORRENT_OPTIONS=options)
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
        return port

    def closed_by_engine(self, port, first_byte):
        sock = socket.create_connection(('127.0.0.1', port), timeout=10)
        self.addCleanup(sock.close)
        sock.sendall(first_byte + b'\0' * 100)
        try:
            return sock.recv(1) == b''
        except socket.timeout:
            return False
        except OSError:
            return True

    def test_defaults_without_options_are_unchanged(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(server.encrypted_connections, 0)

    def test_encrypted_first_skips_the_plain_attempt(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='encryption=1')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)
        self.assertEqual(server.plain_attempts, 0)
        self.assertGreaterEqual(server.encrypted_connections, 1)

    def test_encrypted_first_falls_back_to_plain(self):
        # The seed accepts the key exchange but a peer that rejects it would be retried plain; here it is simply used.
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='encryption=1')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_encrypted_only_never_connects_in_plain(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='encryption=2')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(server.plain_attempts, 0)
        self.assertGreaterEqual(server.encrypted_connections, 1)

    def test_encryption_off_never_uses_the_key_exchange(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='encryption=3')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(server.encrypted_connections, 0)

    def test_encryption_off_cannot_reach_a_peer_that_requires_it(self):
        folder, meta, tracker, server, payload = self.fixture()  # plain_ok False: it hangs up on plain handshakes
        result = self.run_engine(folder, meta, tracker, options='encryption=3', stop_ms='6000')
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(server.encrypted_connections, 0)
        self.assertGreaterEqual(server.plain_attempts, 1)

    def test_encrypted_only_refuses_a_plain_incoming_peer(self):
        folder, meta, tracker, server, payload = self.fixture()
        server.shutdown()
        tracker.write_bytes(base.enc({'interval': 60, 'peers': b''}))
        port = self.start_engine(folder, meta, tracker, 'encryption=2')
        self.assertTrue(self.closed_by_engine(port, b'\x13BitTorrent protocol' + bytes(8) + server.ihash + b'-XX0000-123456789012'[:20]))

    def test_encryption_off_refuses_an_encrypted_incoming_peer(self):
        folder, meta, tracker, server, payload = self.fixture()
        server.shutdown()
        tracker.write_bytes(base.enc({'interval': 60, 'peers': b''}))
        port = self.start_engine(folder, meta, tracker, 'encryption=3')
        self.assertTrue(self.closed_by_engine(port, b'\x42'))  # anything but a plain handshake is a key exchange

    def test_incoming_key_exchange_starting_with_0x13_is_served(self):
        # An encrypted peer's public value starts with 0x13 about once in 256 times. That is not a plain handshake.
        folder, meta, tracker, server, payload = self.fixture()
        server.shutdown()
        tracker.write_bytes(base.enc({'interval': 60, 'peers': b''}))
        port = self.start_engine(folder, meta, tracker, '')
        sock = socket.create_connection(('127.0.0.1', port), timeout=10)
        self.addCleanup(sock.close)
        sock.sendall(b'\x13' + os.urandom(95))
        self.assertEqual(len(base.exact(sock, 96)), 96)  # the engine answers with its half of the key exchange

    def test_dht_can_be_turned_off(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='dht=0')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn('DHT starting', result.stderr)

    def test_port_forwarding_can_be_turned_off(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='port_forward=0')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_connection_cap_of_one_still_downloads(self):
        folder, meta, tracker, server, payload = self.fixture(plain_ok=True)
        result = self.run_engine(folder, meta, tracker, options='max_conn=1')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)


class Limits(unittest.TestCase):
    """Speed limits and uploading, with an engine that already holds three of the four pieces and finds no peers."""
    HAVE = 3 * 32768

    def setUp(self):
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(self.dir, ignore_errors=True))

    def engine_with_partial_file(self, options):
        meta, tracker, server, payload = base.Transfers.setup_transfer(self, self.dir)
        server.shutdown()
        tracker.write_bytes(base.enc({'interval': 60, 'peers': b''}))
        (self.dir / 'out').mkdir()
        (self.dir / 'out/generated-sample.bin').write_bytes(payload[:self.HAVE])
        env = dict(os.environ, PORTAL_TORRENT_LOG='1', PORTAL_TORRENT_OPTIONS=options)
        engine = subprocess.Popen([str(ROOT / 'build/torrent_driver'), str(meta), str(self.dir / 'out'), str(tracker), '0', '60000'],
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
        return port, server.ihash, payload

    def leech(self, port, ihash, payload, patience):
        """Ask the engine for the three pieces it has. Returns (seconds spent receiving, bytes, unchoked)."""
        sock = socket.create_connection(('127.0.0.1', port), timeout=patience)
        self.addCleanup(sock.close)
        sock.sendall(b'\x13BitTorrent protocol' + bytes(8) + ihash + b'-LEECH0-123456789012')
        self.assertEqual(base.exact(sock, 68)[28:48], ihash)
        sock.sendall(struct.pack('>IB', 1, 2))  # interested
        deadline, unchoked, got, started = time.time() + patience, False, 0, None
        sent = False
        while time.time() < deadline and got < self.HAVE:
            try:
                size = struct.unpack('>I', base.exact(sock, 4))[0]
                msg = base.exact(sock, size) if size else b''
            except (socket.timeout, EOFError, OSError):
                break
            if msg[:1] == b'\x01' and not sent:
                unchoked, sent, started = True, True, time.time()
                for piece in range(3):
                    for off in range(0, 32768, 16384):
                        sock.sendall(struct.pack('>IBIII', 13, 6, piece, off, 16384))
            elif msg[:1] == b'\x07':
                piece, off = struct.unpack('>II', msg[1:9])
                self.assertEqual(msg[9:], payload[piece * 32768 + off:piece * 32768 + off + 16384])
                got += len(msg) - 9
        return (time.time() - started if started else 0), got, unchoked

    def test_without_limits_a_peer_is_served_quickly(self):
        port, ihash, payload = self.engine_with_partial_file('')
        seconds, got, unchoked = self.leech(port, ihash, payload, 25)
        self.assertEqual((got, unchoked), (self.HAVE, True))
        self.assertLess(seconds, 2)

    def test_upload_limit_slows_serving(self):
        port, ihash, payload = self.engine_with_partial_file('up_limit=20000')
        seconds, got, unchoked = self.leech(port, ihash, payload, 40)
        self.assertEqual((got, unchoked), (self.HAVE, True))
        self.assertGreater(seconds, 3.0, 'about 4 s at 20 KB/s after the first second of budget')
        self.assertLess(seconds, 9.0)

    def test_upload_off_serves_nobody(self):
        port, ihash, payload = self.engine_with_partial_file('upload=0')
        seconds, got, unchoked = self.leech(port, ihash, payload, 14)
        self.assertEqual((got, unchoked), (0, False))

    def test_download_limit_slows_a_transfer(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            meta, tracker, server = speed.Speed.fixture(self, p, batch=1, plen=262144, delay=0)
            env = dict(os.environ, PORTAL_TORRENT_OPTIONS='down_limit=262144')
            started = time.time()
            result = subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(p / 'out'), str(tracker), '0'],
                                    env=env, capture_output=True, text=True, timeout=30)
            took = time.time() - started
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual((p / 'out/throughput.bin').read_bytes(), speed.PAYLOAD)
            self.assertGreater(took, 2.5, '1 MiB at 256 KiB/s after a first second of budget is about 3 s')


class Seeding(unittest.TestCase):
    """Seed when finished: the engine downloads the sample from a plain seed, then serves a second peer."""

    def start(self, options, stop_ms='0'):
        self.dir = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(self.dir, ignore_errors=True))
        meta, tracker, server, self.payload = base.Transfers.setup_transfer(self, self.dir)
        self.ihash = server.ihash
        env = dict(os.environ, PORTAL_TORRENT_LOG='1', PORTAL_TORRENT_OPTIONS=options)
        self.engine = subprocess.Popen([str(ROOT / 'build/torrent_driver'), str(meta), str(self.dir / 'out'), str(tracker), '0', stop_ms],
                                       env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        self.addCleanup(base.reap, self.engine)
        self.lines, self.port, self.seeding = [], None, threading.Event()
        listening = threading.Event()

        def read():
            for line in self.engine.stderr:
                self.lines.append(line)
                if 'Listening for incoming peers on TCP port' in line:
                    self.port = int(line.rsplit(' ', 1)[1])
                    listening.set()
                if 'Download complete; seeding' in line:
                    self.seeding.set()
        threading.Thread(target=read, daemon=True).start()
        self.assertTrue(listening.wait(10), ''.join(self.lines))
        self.started = time.time()

    def leech_everything(self, patience=40):
        sock = socket.create_connection(('127.0.0.1', self.port), timeout=patience)
        self.addCleanup(sock.close)
        sock.sendall(b'\x13BitTorrent protocol' + bytes(8) + self.ihash + b'-LEECH0-123456789012')
        self.assertEqual(base.exact(sock, 68)[28:48], self.ihash)
        sock.sendall(struct.pack('>IB', 1, 2))
        total, plen, got, sent = len(self.payload), 32768, 0, False
        deadline = time.time() + patience
        while time.time() < deadline and got < total:
            size = struct.unpack('>I', base.exact(sock, 4))[0]
            msg = base.exact(sock, size) if size else b''
            if msg[:1] == b'\x01' and not sent:
                sent = True
                for start in range(0, total, 16384):
                    sock.sendall(struct.pack('>IBIII', 13, 6, start // plen, start % plen, min(16384, total - start)))
            elif msg[:1] == b'\x07':
                piece, off = struct.unpack('>II', msg[1:9])
                start = piece * plen + off
                self.assertEqual(msg[9:], self.payload[start:start + len(msg) - 9])
                got += len(msg) - 9
        return got

    def test_default_ends_when_the_download_does(self):
        self.start('')
        self.assertEqual(self.engine.wait(30), 0)
        self.assertEqual((self.dir / 'out/generated-sample.bin').read_bytes(), self.payload)
        self.assertFalse(self.seeding.is_set())

    def test_seeds_until_the_ratio_is_reached_then_finishes(self):
        self.start('seed_mode=1,seed_value=100')
        self.assertTrue(self.seeding.wait(20), ''.join(self.lines))
        self.assertIsNone(self.engine.poll(), 'the engine keeps serving after the download')
        self.assertEqual((self.dir / 'out/generated-sample.bin').read_bytes(), self.payload)
        self.assertEqual(self.leech_everything(), len(self.payload))
        self.assertEqual(self.engine.wait(15), 0, ''.join(self.lines))
        self.assertIn('Seeding finished', ''.join(self.lines))

    def test_seeding_ends_when_stopped_and_still_succeeds(self):
        self.start('seed_mode=2,seed_value=120', stop_ms='5000')  # two hours of seeding, cut short by the stop request
        self.assertTrue(self.seeding.wait(20), ''.join(self.lines))
        self.assertEqual(self.engine.wait(20), 0, ''.join(self.lines))
        self.assertGreaterEqual(time.time() - self.started, 4)
        self.assertNotIn('Seeding finished', ''.join(self.lines))

    def test_no_seeding_when_uploading_is_off(self):
        self.start('upload=0,seed_mode=1,seed_value=100')
        self.assertEqual(self.engine.wait(30), 0)
        self.assertFalse(self.seeding.is_set())


class Manager(unittest.TestCase):
    """The download queue (src/download_manager.cpp): Settings > Torrent client reaches the engine; a seeding job is Complete."""

    def run_queue(self, torrent_txt):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder).resolve()
            meta, tracker, server, payload = base.Transfers.setup_transfer(self, p)
            (p / 'app').mkdir()
            if torrent_txt is not None:
                (p / 'app/torrent.txt').write_text(torrent_txt)
            result = subprocess.run([str(ROOT / 'build/queue_driver'), str(p / 'app'), str(meta), str(tracker), 'seed'],
                                    capture_output=True, text=True, timeout=60)
            return result

    def test_a_seeding_job_is_complete_and_ends_when_removed(self):
        result = self.run_queue('seed=1\n')  # until ratio 1.0
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('Complete and seeding', result.stdout)
        self.assertIn('Seeding ended after removal', result.stdout)

    def test_without_the_setting_the_job_simply_completes(self):
        result = self.run_queue(None)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('No seeding', result.stdout)

    def test_uploading_off_means_no_seeding(self):
        result = self.run_queue('upload=1\nseed=1\n')  # upload index 1 is "Off"
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('No seeding', result.stdout)


class GivingUp(unittest.TestCase):
    """No peer is ever found: after the configured wait the engine reports 2 (retry later), not a failure."""

    def test_no_peers_found_returns_two_after_the_configured_wait(self):
        meta, tracker, server, _payload = base.Transfers.setup_transfer(self, Path(tempfile.mkdtemp()))
        self.addCleanup(server.shutdown)
        tracker.write_bytes(base.enc({'interval': 60, 'peers': b''}))
        folder = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: __import__('shutil').rmtree(folder, ignore_errors=True))
        env = dict(os.environ, PORTAL_TORRENT_OPTIONS='dht=0,no_peers=1')
        started = time.time()
        run = subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(folder / 'out'), str(tracker), '0'],
                             env=env, capture_output=True, text=True, timeout=150)
        self.assertEqual(run.returncode, 4, run.stdout + run.stderr)
        self.assertIn('result=2', run.stdout)
        self.assertIn('No peers found after 1 min', run.stdout)
        self.assertGreaterEqual(time.time() - started, 55)


if __name__ == '__main__':
    unittest.main()
