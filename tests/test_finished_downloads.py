"""A finished download stays finished: pausing, resuming, verifying and seeding it, through the worker's own protocol.

Uses generated content and loopback peers only."""
import os, re, shutil, socket, struct, subprocess, tempfile, time, unittest
from pathlib import Path

import test_torrent_transfer as base
from test_service import queue, rpc, string, u32

ROOT = Path(__file__).resolve().parents[1]
QUEUED, ACTIVE, PAUSING, PAUSED, COMPLETE, FAILED, CANCELLED = range(7)
SHUTDOWN, PAUSE, RESUME, VERIFY, SET_METHOD = 9, 6, 7, 15, 16
SOURCES = ('{"version":1,"sources":[{"id":"test","label":"Test","base":"https://example.org","listing":"/","shape":'
           '{"item":".card","title":".title","linkClasses":["dl__btn"],"linkMarkers":[".torrent"]}}]}\n')


def with_checksum(rows):
    checksum = 2166136261
    for byte in rows.encode():
        checksum = (checksum ^ byte) * 16777619 & 0xffffffff
    return f'PORTAL_QUEUE_V2\t{checksum:08x}\n{rows}'


class FinishedDownloads(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)
        self.meta, self.tracker, self.peer, self.payload = base.Transfers.setup_transfer(self, self.root)
        self.app = self.root / 'app'
        self.app.mkdir()
        (self.app / 'sources.json').write_text(SOURCES)
        self.file = self.app / 'downloads/1/generated-sample.bin'
        self.log = self.root / 'service.log'
        self.service = None
        self.start()

    def start(self):
        with socket.socket() as sock:
            sock.bind(('127.0.0.1', 0))
            self.port = sock.getsockname()[1]
        env = dict(os.environ, PORTAL_TEST_META=str(self.meta), PORTAL_TEST_TRACKER=str(self.tracker), PORTAL_TORRENT_LOG='1')
        with self.log.open('ab') as log:
            self.service = subprocess.Popen([str(ROOT / 'build/portal-service-host'), str(self.app), str(self.port)],
                                            env=env, stdout=log, stderr=log)
        self.addCleanup(self.kill, self.service)
        for _ in range(200):
            try:
                rpc(self.port, u32(1))
                return
            except OSError:
                time.sleep(.02)
        self.fail(self.log.read_text(errors='replace'))

    @staticmethod
    def kill(service):
        if service.poll() is None:
            service.kill()
        service.wait()

    def stop(self):
        rpc(self.port, u32(SHUTDOWN))
        self.assertEqual(self.service.wait(timeout=10), 0)

    def command(self, code, job=1):
        rpc(self.port, u32(code) + u32(job))

    def job(self):
        return queue(self.port)[0]

    def wait_for(self, condition, seconds=20):
        end = time.time() + seconds
        while time.time() < end:
            job = self.job()
            if condition(job):
                return job
            time.sleep(.02)
        self.fail(f'{self.job()}\n{self.log.read_text(errors="replace")[-3000:]}')

    def enqueue(self):
        game = u32(773) + b''.join(string(s) for s in ('Generated test', '', '', 'https://example.org/773-test.html', ''))
        rpc(self.port, u32(5) + game + string('generated.torrent') +
            string('https://example.org/index.php?do=download&id=775') + string(self.meta.read_bytes()))

    def finish(self):
        self.enqueue()
        self.wait_for(lambda job: job['state'] == COMPLETE)
        self.assertEqual(self.file.read_bytes(), self.payload)
        self.peer.requested.clear()

    def assert_installable(self):
        job = self.job()
        self.assertEqual((job['state'], job['done'], job['total']), (COMPLETE, len(self.payload), len(self.payload)), job)

    def test_pause_and_resume_never_make_it_uninstallable(self):
        self.finish()
        for code in (PAUSE, RESUME, PAUSE, PAUSE, RESUME, RESUME, PAUSE):
            self.command(code)
            for _ in range(10):
                self.assert_installable()
                time.sleep(.02)
        self.stop()
        self.start()
        self.assert_installable()
        self.assertEqual(self.peer.requested, [], 'nothing is downloaded again')

    def test_a_finished_game_an_older_version_left_paused_is_repaired_on_start(self):
        self.finish()
        self.stop()
        saved = self.app / 'downloads.tsv'
        row = saved.read_text().split('\n', 1)[1].split('\t')
        self.assertEqual(row[4], str(COMPLETE))
        row[4] = str(PAUSED)
        saved.write_text(with_checksum('\t'.join(row)))
        self.start()
        self.assert_installable()
        self.command(RESUME)
        self.assert_installable()
        self.assertEqual(self.peer.requested, [])

    def test_complete_debrid_files_need_no_service_and_no_check(self):
        self.finish()
        self.stop()
        saved = self.app / 'downloads.tsv'
        for state in (PAUSED, FAILED):
            # What an earlier version left behind: every byte, no record of a check, and a service that is unusable.
            row = saved.read_text().split('\n', 1)[1].split('\t')
            row[4] = str(state)
            saved.write_text(with_checksum('\t'.join(row)))
            (self.app / 'torrents/1.torrent.transport').write_text('4\n')
            receipt = self.app / 'torrents/1.torrent.verified'
            receipt.unlink(missing_ok=True)
            self.start()
            if state == FAILED:
                self.command(RESUME)
                self.wait_for(lambda job: job['state'] == COMPLETE)
            self.assert_installable()
            self.assertFalse(receipt.exists(), 'nobody asked for a check')
            self.command(VERIFY)
            self.wait_for(lambda job: job['phase'] == 'Files verified. No damage found.')
            self.assert_installable()
            self.assertRegex(receipt.read_text(), rf'\A[0-9a-f]{{40}}\ngenerated-sample\.bin\t{len(self.payload)}\n\Z')
            self.command(PAUSE)
            self.command(RESUME)
            self.assert_installable()
            self.stop()
        self.assertEqual(self.peer.requested, [])

    def test_a_stuck_debrid_download_goes_on_as_a_torrent_and_keeps_its_data(self):
        self.finish()
        self.stop()
        saved = self.app / 'downloads.tsv'
        row = saved.read_text().split('\n', 1)[1].split('\t')
        for state in (PAUSED, FAILED):
            # Half of the file came from a service that is switched off now.
            row[4] = str(state)
            row[10] = str(len(self.payload) // 2)
            saved.write_text(with_checksum('\t'.join(row)))
            half = len(self.payload) // 2 // 32768 * 32768
            self.file.write_bytes(self.payload[:half] + bytes(len(self.payload) - half))
            Path(f'{self.file}.parts').write_text('0')
            (self.app / 'torrents/1.torrent.transport').write_text('4\n')
            for suffix in ('resume', 'verified'):
                (self.app / f'torrents/1.torrent.{suffix}').unlink(missing_ok=True)
            self.start()
            self.command(RESUME)
            self.assertIn('Debrid', self.wait_for(lambda job: job['state'] == FAILED)['error'])
            with self.assertRaises(RuntimeError):
                rpc(self.port, u32(SET_METHOD) + u32(1) + u32(6))
            self.assertIn('direct torrent', rpc(self.port, u32(SET_METHOD) + u32(1) + u32(0)).s())
            self.wait_for(lambda job: job['state'] == COMPLETE)
            self.assert_installable()
            self.assertEqual(self.file.read_bytes(), self.payload)
            self.assertFalse(Path(f'{self.file}.parts').exists())
            self.assertTrue(self.peer.requested)
            self.assertGreaterEqual(min(self.peer.requested) * self.peer.plen, half, 'data that is here is kept')
            self.peer.requested.clear()
            with self.assertRaises(RuntimeError):
                rpc(self.port, u32(SET_METHOD) + u32(1) + u32(4))
            self.stop()

    def test_pausing_around_the_last_piece_ends_paused_or_complete(self):
        self.peer.block_delay = .05
        self.enqueue()
        self.wait_for(lambda job: job['total'] and job['done'] * 10 >= job['total'] * 6)
        for _ in range(40):
            self.command(PAUSE)
            job = self.wait_for(lambda job: job['state'] in (PAUSED, COMPLETE))
            if job['state'] == COMPLETE:
                break
            self.assertLess(job['done'], job['total'], 'every piece is here, so it must be installable')
            self.command(RESUME)
            time.sleep(.08)
        self.wait_for(lambda job: job['state'] == COMPLETE)
        self.assertEqual(self.file.read_bytes(), self.payload)

    def test_verifying_good_files_downloads_nothing(self):
        self.finish()
        self.command(VERIFY)
        self.wait_for(lambda job: job['phase'] == 'Files verified. No damage found.')
        self.assert_installable()
        self.assertEqual(self.peer.requested, [])
        self.assertEqual(self.file.read_bytes(), self.payload)

    def test_verifying_repairs_only_the_damaged_piece(self):
        self.finish()
        damaged = bytearray(self.payload)
        damaged[40000] ^= 1  # piece 1
        self.file.write_bytes(damaged)
        self.assert_installable()  # nothing checks the files until asked
        self.command(VERIFY)
        self.wait_for(lambda job: job['phase'] == 'Files repaired and verified.')
        self.assert_installable()
        self.assertEqual(set(self.peer.requested), {1})
        self.assertEqual(self.file.read_bytes(), self.payload)

    def test_verifying_restores_missing_and_cut_files(self):
        self.finish()
        for damage in (lambda: self.file.unlink(), lambda: os.truncate(self.file, 70000)):
            damage()
            self.command(VERIFY)
            self.wait_for(lambda job: job['phase'] == 'Files repaired and verified.')
            self.assert_installable()
            self.assertEqual(self.file.read_bytes(), self.payload)

    def test_stopping_a_verify_leaves_it_installable(self):
        self.finish()
        for turn in range(40):
            self.command(VERIFY)
            time.sleep(.001 * (turn % 8))
            self.command(PAUSE)
            self.wait_for(lambda job: job['state'] == COMPLETE)
        self.assert_installable()
        self.assertEqual(self.peer.requested, [])

    def test_restarting_during_a_verify_leaves_it_installable(self):
        self.finish()
        self.command(VERIFY)
        self.service.kill()
        self.service.wait()
        self.start()
        self.assert_installable()

    def test_seeding_starts_and_stops_by_hand_and_serves_the_data(self):
        self.finish()
        before = self.log.stat().st_size
        self.command(RESUME)
        self.wait_for(lambda job: job['phase'].startswith('Seeding'))
        self.assert_installable()
        ports = []
        for _ in range(200):
            ports = re.findall(r'Listening for incoming peers on TCP port (\d+)', self.log.read_text(errors='replace')[before:])
            if ports:
                break
            time.sleep(.02)
        self.assertTrue(ports)
        self.assertEqual(self.leech(int(ports[-1])), self.payload)
        self.command(PAUSE)
        self.wait_for(lambda job: not job['phase'].startswith(('Seeding', 'Waiting to seed')))
        self.assert_installable()
        self.assertEqual(self.peer.requested, [])

    def test_seeding_continues_after_a_restart_until_stopped(self):
        self.finish()
        self.command(RESUME)
        self.wait_for(lambda job: job['phase'].startswith('Seeding'))
        self.stop()
        self.start()
        self.wait_for(lambda job: job['phase'].startswith('Seeding'))
        self.command(PAUSE)
        self.wait_for(lambda job: not job['phase'].startswith(('Seeding', 'Waiting to seed')))
        self.stop()
        self.start()
        time.sleep(.5)
        self.assertFalse(self.job()['phase'].startswith(('Seeding', 'Waiting to seed')), self.job())
        self.assert_installable()

    def test_seeding_never_shares_a_damaged_piece(self):
        self.finish()
        damaged = bytearray(self.payload)
        damaged[40000] ^= 1
        self.file.write_bytes(damaged)
        before = self.log.stat().st_size
        self.command(RESUME)
        self.wait_for(lambda job: job['phase'].startswith('Seeding'))
        ports = re.findall(r'Listening for incoming peers on TCP port (\d+)', self.log.read_text(errors='replace')[before:])
        try:
            received = self.leech(int(ports[-1]), patience=20)
        except (EOFError, OSError):
            received = b''
        self.assertNotEqual(received, bytes(damaged))
        job = self.wait_for(lambda job: 'Verify the files' in job['phase'])
        self.assertEqual(job['state'], COMPLETE)
        self.command(VERIFY)
        self.wait_for(lambda job: job['phase'] == 'Files repaired and verified.')
        self.assertEqual(self.file.read_bytes(), self.payload)

    def leech(self, port, patience=30):
        sock = socket.create_connection(('127.0.0.1', port), timeout=patience)
        self.addCleanup(sock.close)
        sock.sendall(b'\x13BitTorrent protocol' + bytes(8) + self.peer.ihash + b'-LEECH0-123456789012')
        self.assertEqual(base.exact(sock, 68)[28:48], self.peer.ihash)
        sock.sendall(struct.pack('>IB', 1, 2))
        total, blocks, asked = len(self.payload), {}, False
        while sum(map(len, blocks.values())) < total:
            size = struct.unpack('>I', base.exact(sock, 4))[0]
            message = base.exact(sock, size) if size else b''
            if message[:1] == b'\x01' and not asked:
                asked = True
                for start in range(0, total, 16384):
                    sock.sendall(struct.pack('>IBIII', 13, 6, start // 32768, start % 32768, min(16384, total - start)))
            elif message[:1] == b'\x07':
                piece, offset = struct.unpack('>II', message[1:9])
                blocks[piece * 32768 + offset] = message[9:]
        return b''.join(blocks[start] for start in sorted(blocks))


if __name__ == '__main__':
    unittest.main()
