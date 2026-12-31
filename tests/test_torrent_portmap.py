"""The engine asks a (fake) router to forward its listening port, renews nothing it does not need, and releases it."""
import http.server
import os
import socket
import struct
import subprocess
import tempfile
import threading
import unittest
from pathlib import Path
import test_torrent_transfer as base

ROOT = base.ROOT

LEASE = 3600
DESCRIPTION = b"""<?xml version="1.0"?><root><device><deviceList><device><deviceList><device><serviceList>
<service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType>
<serviceId>urn:upnp-org:serviceId:WANIPConn1</serviceId><controlURL>/ctl/IPConn</controlURL></service>
</serviceList></device></deviceList></device></deviceList></device></root>"""


class PortMap(unittest.TestCase):
    def transfer(self, extra_env):
        folder = Path(tempfile.mkdtemp()).resolve()
        self.addCleanup(lambda: __import__('shutil').rmtree(folder, ignore_errors=True))
        meta, tracker, server, payload = base.Transfers.setup_transfer(self, folder)
        server.block_delay = .05  # keep the swarm alive long enough for the router conversation
        env = dict(os.environ, PORTAL_TORRENT_LOG='1', **extra_env)
        result = subprocess.run([str(ROOT / 'build/torrent_driver'), str(meta), str(folder / 'out'), str(tracker), '0'],
                                env=env, capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((folder / 'out/generated-sample.bin').read_bytes(), payload)
        return result

    def udp_router(self, handler):
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.bind(('127.0.0.1', 0))
        sock.settimeout(.2)
        stop = threading.Event()
        self.addCleanup(sock.close)
        self.addCleanup(stop.set)

        def serve():
            while not stop.is_set():
                try:
                    data, addr = sock.recvfrom(2048)
                except (socket.timeout, OSError):
                    continue
                handler(sock, data, addr)
        threading.Thread(target=serve, daemon=True).start()
        return sock.getsockname()[1]

    def closed_udp_port(self):
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.bind(('127.0.0.1', 0))
        port = sock.getsockname()[1]
        sock.close()
        return port

    def test_nat_pmp_maps_renumbers_and_releases(self):
        requests = []

        def router(sock, data, addr):
            version, opcode, _, internal, suggested, lifetime = struct.unpack('>BBHHHI', data)
            requests.append((opcode, internal, lifetime))
            external = internal + 1000  # the router picks another external port
            sock.sendto(struct.pack('>BBHIHHI', 0, 128 + opcode, 0, 1, internal, external if lifetime else 0, lifetime), addr)

        port = self.udp_router(router)
        result = self.transfer({'PORTAL_TORRENT_NATPMP': f'127.0.0.1:{port}',
                                'PORTAL_TORRENT_SSDP': f'127.0.0.1:{self.closed_udp_port()}'})
        self.assertGreaterEqual(len(requests), 2, requests)
        opcode, internal, lifetime = requests[0]
        self.assertEqual((opcode, lifetime), (2, LEASE), 'maps TCP for an hour')
        self.assertEqual(requests[-1], (2, internal, 0), 'the mapping is released when the torrent ends')
        self.assertIn(f'external TCP {internal + 1000}', result.stderr)
        self.assertIn('Port mapping: released', result.stderr)

    def test_upnp_maps_and_releases(self):
        calls = []

        class Control(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                self.send_response(200)
                self.send_header('Content-Length', str(len(DESCRIPTION)))
                self.end_headers()
                self.wfile.write(DESCRIPTION)

            def do_POST(self):
                body = self.rfile.read(int(self.headers['Content-Length'])).decode()
                calls.append((self.path, self.headers['SOAPAction'], body))
                self.send_response(200)
                self.send_header('Content-Length', '0')
                self.end_headers()

        web = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Control)
        threading.Thread(target=web.serve_forever, daemon=True).start()
        self.addCleanup(web.server_close)
        self.addCleanup(web.shutdown)
        location = f'http://127.0.0.1:{web.server_address[1]}/desc.xml'

        def ssdp(sock, data, addr):
            self.assertIn(b'M-SEARCH', data)
            sock.sendto(f'HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nLOCATION: {location}\r\n'
                        f'ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n'.encode(), addr)

        ssdp_port = self.udp_router(ssdp)
        result = self.transfer({'PORTAL_TORRENT_SSDP': f'127.0.0.1:{ssdp_port}',
                                'PORTAL_TORRENT_NATPMP': f'127.0.0.1:{self.closed_udp_port()}'})
        self.assertEqual([c[1] for c in calls],
                         ['"urn:schemas-upnp-org:service:WANIPConnection:1#AddPortMapping"',
                          '"urn:schemas-upnp-org:service:WANIPConnection:1#DeletePortMapping"'], calls)
        self.assertTrue(all(c[0] == '/ctl/IPConn' for c in calls))
        add, delete = calls[0][2], calls[1][2]
        self.assertIn('<NewProtocol>TCP</NewProtocol>', add)
        self.assertIn(f'<NewLeaseDuration>{LEASE}</NewLeaseDuration>', add)
        self.assertIn('<NewInternalClient>127.0.0.1</NewInternalClient>', add)
        port = add.split('<NewInternalPort>')[1].split('<')[0]
        self.assertIn(f'<NewExternalPort>{port}</NewExternalPort>', delete)
        self.assertIn('Port mapping: UPnP forwards', result.stderr)

    def test_unanswered_router_does_not_stop_the_download(self):
        result = self.transfer({'PORTAL_TORRENT_NATPMP': f'127.0.0.1:{self.closed_udp_port()}',
                                'PORTAL_TORRENT_SSDP': f'127.0.0.1:{self.closed_udp_port()}'})
        self.assertIn('no NAT-PMP or UPnP router answered', result.stderr)


if __name__ == '__main__':
    unittest.main()
