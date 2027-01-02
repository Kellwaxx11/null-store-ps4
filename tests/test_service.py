"""Independent service/client process tests using generated payloads and local peers."""
import hashlib, os, re, socket, struct, subprocess, tempfile, threading, time, unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from unittest import mock
import test_torrent_transfer as transfer_fixture
ROOT=transfer_fixture.ROOT
# The protocol version comes from the shared header, so the test cannot drift from the service.
PROTOCOL_VERSION=int(re.search(r'VERSION=(\d+)',(Path(ROOT)/'src/service_protocol.h').read_text()).group(1))

def u32(n):return struct.pack('>I',n)
def string(s):
    b=s.encode() if isinstance(s,str) else s;return u32(len(b))+b
def exact(sock,n):
    out=b''
    while len(out)<n:
        b=sock.recv(n-len(out))
        if not b:raise EOFError
        out+=b
    return out
class Read:
    def __init__(self,b):self.b=b;self.p=0
    def n(self):v=struct.unpack_from('>I',self.b,self.p)[0];self.p+=4;return v
    def q(self):v=struct.unpack_from('>Q',self.b,self.p)[0];self.p+=8;return v
    def s(self):n=self.n();v=self.b[self.p:self.p+n].decode();self.p+=n;return v

def rpc(port,body):
    with socket.create_connection(('127.0.0.1',port),timeout=2) as sock:
        sock.sendall(u32(len(body))+body);data=exact(sock,struct.unpack('>I',exact(sock,4))[0]);r=Read(data);code=r.n()
        if code:raise RuntimeError(r.s())
        return r

def queue(port):
    r=rpc(port,u32(2));rows=[]
    for _ in range(r.n()):
        j={'id':r.n(),'game':r.n(),'state':r.n()}
        for name in ('title','url','page','phase','error','outputDir'):j[name]=r.s()
        j.update(done=r.q(),total=r.q(),rate=r.q(),peers=r.n());rows.append(j)
    return rows
class ServiceTests(unittest.TestCase):
    def test_http_transfer_resumes_after_worker_restart(self):
        with tempfile.TemporaryDirectory() as d:
            fixture=Path(d)/'fixture.pkg'
            fixture.write_bytes(b'r'*4096)
            offsets=[]
            class FixtureHandler(BaseHTTPRequestHandler):
                def do_GET(self):
                    found=re.fullmatch(r'bytes=(\d{1,4})-',self.headers.get('Range',''))
                    if self.path!='/fixture.pkg' or not found or int(found[1])>=4096:
                        self.send_error(416)
                        return
                    start=int(found[1])
                    content=fixture.read_bytes()[start:]
                    offsets.append(start)
                    self.send_response(206)
                    self.send_header('Content-Range',f'bytes {start}-4095/4096')
                    self.send_header('Content-Length',str(len(content)))
                    self.end_headers()
                    self.wfile.write(content)

                def log_message(self,*args):
                    pass

            with ThreadingHTTPServer(('127.0.0.1',0),FixtureHandler) as server:
                serving=threading.Thread(target=server.serve_forever,daemon=True)
                serving.start()
                try:
                    env=dict(os.environ,NULLSTORE_WORKER_HTTP_PORT=str(server.server_port))
                    run=subprocess.run([str(ROOT/'build/test_queue_handoff'),'--http-background'],
                                       env=env,capture_output=True,text=True,timeout=25)
                    self.assertEqual(run.returncode,0,run.stdout+run.stderr)
                    self.assertEqual(len(offsets),2)
                    self.assertEqual(offsets[0],0)
                    self.assertGreater(offsets[1],0)
                finally:
                    server.shutdown()
                    serving.join()

    def fixture(self,root,port,prepare=None,*,fast_idle=False):
        # Reuse the generated-content peer fixture without running other test methods.
        helper=transfer_fixture.Transfers();self.addCleanup(helper.doCleanups)
        meta,tracker,peer,payload=helper.setup_transfer(root);peer.block_delay=.18
        env=os.environ.copy();env.update(PORTAL_TEST_META=str(meta),PORTAL_TEST_TRACKER=str(tracker))
        if fast_idle: env['PORTAL_TEST_FAST_IDLE']='1'
        app=root/'app';app.mkdir()
        (app/'sources.json').write_text('{"version":1,"sources":[{"id":"test","label":"Test","base":"https://example.org","listing":"/","shape":{"item":".card","title":".title","linkClasses":["dl__btn"],"linkMarkers":[".torrent"]}}]}\n')
        if prepare is not None: prepare(app,meta,payload)
        log=(root/'service.log').open('wb');self.addCleanup(log.close)
        process=subprocess.Popen([str(ROOT/'build/portal-service-host'),str(app),str(port)],env=env,stdout=log,stderr=log)
        def stop():
            if process.poll() is None:
                process.terminate()
                try:process.wait(timeout=8)
                except subprocess.TimeoutExpired:process.kill();process.wait()
        self.addCleanup(stop)
        for _ in range(150):
            if process.poll() is not None:self.fail((root/'service.log').read_text())
            try:r=rpc(port,u32(1));self.assertEqual(r.n(),PROTOCOL_VERSION);self.assertEqual(r.s(),'1.1');pid=r.n();break
            except OSError:time.sleep(.02)
        else:self.fail('Service did not start')
        identity = rpc(port, u32(12))
        self.assertEqual((identity.n(), identity.s()), (PROTOCOL_VERSION, 'host-test'))
        return app,process,peer,payload,pid

    def test_late_seed_completes_but_connection_test_still_times_out(self):
        from test_torrent_swarm import INFO, Swarm, compact
        swarm=Swarm()
        self.addCleanup(swarm.doCleanups)
        # A known peer withholds data past the accelerated 30-minute window (3 seconds).
        seed=swarm.peer(unchoke_delay=4)
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory).resolve()
            with socket.socket() as sock:
                sock.bind(('127.0.0.1',0))
                port=sock.getsockname()[1]
            app,service,_,payload,_=self.fixture(root,port,fast_idle=True)
            tracker={'interval':60,'peers':compact(seed.server_address[1])}
            (root/'tracker.bencode').write_bytes(transfer_fixture.enc(tracker))
            game=u32(773)+b''.join(string(s) for s in ('Generated test','','','https://example.org/773-test.html',''))
            # The diagnostic has a distinct info hash. Only the ordinary job has a matching seed.
            probe=transfer_fixture.enc({'announce':'http://127.0.0.1/announce','info':dict(INFO,name='probe.bin')})
            try:
                for url,data in [('https://example.org/file.torrent',(root/'sample.torrent').read_bytes()),
                                 ('https://webtorrent.io/torrents/big-buck-bunny.torrent',probe)]:
                    rpc(port,u32(5)+game+string('fixture.torrent')+string(url)+string(data))
                deadline=time.monotonic()+10
                while time.monotonic()<deadline:
                    job,diagnostic=queue(port)
                    self.assertFalse(job['error'],job)
                    if job['state']==4 and diagnostic['state']==5: break
                    time.sleep(.05)
                self.assertEqual((job['state'], diagnostic['state']),(4,5))
                self.assertIn('No peers answered',diagnostic['error'])
                self.assertEqual(seed.stats['handshakes'],1)
                self.assertEqual((app/'downloads/1/generated-sample.bin').read_bytes(),payload)
            finally:
                rpc(port,u32(9))
                self.assertEqual(service.wait(timeout=8),0)

    def test_idle_torrents_yield_to_new_job_and_resume_saved_pieces(self):
        from test_torrent_swarm import INFO, PLEN, compact
        helper=transfer_fixture.Transfers()
        self.addCleanup(helper.doCleanups)
        seeds={}

        def prepare(app,meta,payload):
            # Recover two distinct torrents, each with its first piece already on disk.
            (app/'torrents').mkdir()
            for job in (1,2):
                folder=app/'downloads'/str(job)
                folder.mkdir(parents=True)
                info=dict(INFO,name=f'saved-{job}.bin')
                (folder/info['name']).write_bytes(payload[:PLEN])
                data=transfer_fixture.enc({'announce':'http://127.0.0.1/announce','info':info})
                (app/f'torrents/{job}.torrent').write_bytes(data)
                _,_,seed,_=helper.setup_transfer(folder)
                seed.ihash=hashlib.sha1(transfer_fixture.enc(info)).digest()
                seeds[job]=seed
            (meta.parent/'tracker.bencode').write_bytes(transfer_fixture.enc({'interval':60,'peers':b''}))

        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory).resolve()
            with socket.socket() as sock:
                sock.bind(('127.0.0.1',0))
                port=sock.getsockname()[1]
            app,service,peer,payload,_=self.fixture(root,port,prepare,fast_idle=True)

            def wait_for(condition):
                deadline=time.monotonic()+8
                while time.monotonic()<deadline:
                    jobs={row['id']:row for row in queue(port)}
                    self.assertTrue(all(j['state'] in (0,1,4) and not j['error'] for j in jobs.values()),jobs)
                    if condition(jobs): return jobs
                    time.sleep(.025)
                self.fail(f'Timed out waiting for downloads: {jobs}')

            try:
                for job in seeds: rpc(port,u32(7)+u32(job))
                wait_for(lambda jobs: all(jobs[i]['done']==PLEN and jobs[i]['state']==1 for i in seeds))
                # With no other work, both slots should still be searching after the 1s idle window.
                time.sleep(1.1)
                self.assertEqual([(j['state'],j['peers'],j['done']) for j in queue(port)],[(1,0,PLEN)]*2)

                # Only a new swarm sees these peers before the tracker's 60s reannounce.
                peers=b''.join(compact(p.server_address[1]) for p in (peer,*seeds.values()))
                (root/'tracker.bencode').write_bytes(transfer_fixture.enc({'interval':60,'peers':peers}))
                game=u32(773)+b''.join(string(s) for s in ('Generated test','','','https://example.org/773-test.html',''))
                rpc(port,u32(5)+game+string('generated.torrent')+string('https://example.org/index.php?do=download&id=775')+string((root/'sample.torrent').read_bytes()))
                jobs=wait_for(lambda jobs: jobs[3]['state']==4 and any(jobs[i]['state']==4 for i in seeds))
                self.assertEqual((app/'downloads/3/generated-sample.bin').read_bytes(),payload)
                for job,seed in seeds.items():
                    if jobs[job]['state']==4:
                        self.assertEqual((app/f'downloads/{job}/saved-{job}.bin').read_bytes(),payload)
                        self.assertNotIn(0,seed.requested)
            finally:
                rpc(port,u32(9))
                self.assertEqual(service.wait(timeout=8),0)

    def test_worker_recovers_damaged_queue_without_starting_or_deleting_files(self):
        def prepare(app, meta, payload):
            (app/'downloads.tsv').write_bytes(b'torn queue')
            (app/'downloads.tsv.bak').write_bytes(b'')
            (app/'torrents').mkdir()
            (app/'torrents/24.torrent').write_bytes(meta.read_bytes())
            target=app/'downloads/24'
            target.mkdir(parents=True)
            (target/'generated-sample.bin').write_bytes(payload[:103])

        with tempfile.TemporaryDirectory() as directory:
            with socket.socket() as sock:
                sock.bind(('127.0.0.1',0))
                port=sock.getsockname()[1]
            app,service,_,payload,_=self.fixture(Path(directory).resolve(),port,prepare)
            jobs=queue(port)
            self.assertEqual([(job['id'],job['state']) for job in jobs],[(24,3)])
            self.assertEqual(jobs[0]['outputDir'], str(app/'downloads/24'))
            rpc(port,u32(9))
            self.assertEqual(service.wait(timeout=8),0)
            self.assertEqual((app/'downloads/24/generated-sample.bin').read_bytes(),payload[:103])
            self.assertEqual(next(app.glob('queue-recovery-*/downloads.tsv')).read_bytes(),b'torn queue')

    def test_transfer_continues_after_client_process_exits(self):
        # Actual C++ client uses the default loopback port used on PS4.
        with tempfile.TemporaryDirectory() as d:
            root=Path(d).resolve();app,service,peer,payload,pid=self.fixture(root,17941)
            result=subprocess.run([str(ROOT/'build/service-client-driver'),str(app),'enqueue'],capture_output=True,text=True,timeout=12)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            target=app/'downloads/1/generated-sample.bin'
            for _ in range(30):
                if target.exists():break
                time.sleep(.01)
            self.assertTrue(target.exists());self.assertLess(target.stat().st_size,len(payload))
            # No UI client is alive or connected during this interval.
            heartbeat=app/'worker.heartbeat'
            before=heartbeat.read_text().split()
            self.assertEqual(int(before[1]),pid)
            time.sleep(2)
            self.assertIsNone(service.poll());self.assertEqual(target.read_bytes(),payload)
            for _ in range(70):
                after=heartbeat.read_text().split()
                if int(after[2])>int(before[2]):break
                time.sleep(.1)
            self.assertEqual(int(after[1]),pid)
            self.assertGreater(int(after[2]),int(before[2]))
            fresh=subprocess.run([str(ROOT/'build/service-client-driver'),str(app),'snapshot'],capture_output=True,text=True,timeout=10)
            self.assertEqual(fresh.returncode,0,fresh.stderr);self.assertIn('Complete',fresh.stdout)
            r=rpc(17941,u32(1));r.n();r.s();self.assertEqual(r.n(),pid)
    def test_optional_controller_uses_existing_service(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d).resolve();app,service,peer,payload,pid=self.fixture(root,17941)
            result=subprocess.run([str(ROOT/'build/controller-driver'),str(app),str(root/'sample.torrent'),str(root/'tracker.bencode'),'enqueue-exit'],capture_output=True,text=True,timeout=15)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr);self.assertIn('Background service connected',result.stdout);time.sleep(2)
            self.assertEqual((app/'downloads/1/generated-sample.bin').read_bytes(),payload);self.assertIsNone(service.poll())
    def test_downloads_work_without_installed_service(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d).resolve();helper=transfer_fixture.Transfers();self.addCleanup(helper.doCleanups);meta,tracker,peer,payload=helper.setup_transfer(root)
            result=subprocess.run([str(ROOT/'build/controller-driver'),str(root/'foreground'),str(meta),str(tracker),'finish'],capture_output=True,text=True,timeout=20)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr);self.assertIn('In-app downloads',result.stdout);self.assertEqual((root/'foreground/downloads/1/generated-sample.bin').read_bytes(),payload)
    def test_failed_background_setup_returns_to_in_app_downloads(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d).resolve();helper=transfer_fixture.Transfers();self.addCleanup(helper.doCleanups);meta,tracker,peer,payload=helper.setup_transfer(root);peer.block_delay=.1
            result=subprocess.run([str(ROOT/'build/controller-driver'),str(root/'foreground'),str(meta),str(tracker),'setup-failure'],capture_output=True,text=True,timeout=25)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr);self.assertIn('In-app downloads',result.stdout);self.assertEqual((root/'foreground/downloads/1/generated-sample.bin').read_bytes(),payload)
    def test_exclusive_owner_and_invalid_protocol(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d).resolve()
            with socket.socket() as s:s.bind(('127.0.0.1',0));port=s.getsockname()[1]
            app,service,peer,payload,pid=self.fixture(root,port)
            duplicate=subprocess.run([str(ROOT/'build/portal-service-host'),str(app),str(port+1)],capture_output=True,text=True,timeout=8)
            self.assertEqual(duplicate.returncode,2)
            with self.assertRaises(RuntimeError):rpc(port,u32(999))
            with self.assertRaises(RuntimeError):rpc(port,u32(1)+b'junk')
            for body in (b'',b'x',u32(0x7fffffff)):
                with socket.create_connection(('127.0.0.1',port),timeout=2) as client:
                    # The service may reject the frame and reset the connection before
                    # these calls finish: that is the behaviour under test, not a failure.
                    try:client.sendall(body if len(body)==4 else u32(len(body))+body);client.shutdown(socket.SHUT_WR)
                    except OSError:pass
                    try:client.recv(1024)
                    except ConnectionResetError:pass
            self.assertIsNone(service.poll());self.assertEqual(rpc(port,u32(1)).n(),PROTOCOL_VERSION)
            rpc(port,u32(9));self.assertEqual(service.wait(timeout=8),0)
    def test_a_slow_flush_does_not_stop_a_download_of_the_worker(self):
        import test_torrent_speed as speed
        helper=speed.Waiting()
        self.addCleanup(helper.doCleanups)
        payload,seeds=speed.PAYLOAD*4,[]
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory).resolve()
            with socket.socket() as sock:
                sock.bind(('127.0.0.1',0))
                port=sock.getsockname()[1]
            steady=root/'steady'
            steady.mkdir()

            def prepare(app,meta,_):
                source,tracker,peers=helper.fixture(steady,payload,262144,[(.01,False)])
                meta.write_bytes(source.read_bytes())
                (meta.parent/'tracker.bencode').write_bytes(tracker.read_bytes())
                seeds.extend(peers)

            with mock.patch.dict(os.environ,PORTAL_TEST_FSYNC_MS='800'):
                self.fixture(root,port,prepare)
            game=u32(773)+b''.join(string(s) for s in ('Generated test','','','https://example.org/773-test.html',''))
            rpc(port,u32(5)+game+string('steady.torrent')+string('https://example.org/index.php?do=download&id=775')+
                string((root/'sample.torrent').read_bytes()))
            deadline=time.monotonic()+30
            while queue(port)[0]['state']!=4 and time.monotonic()<deadline:
                time.sleep(.05)
            self.assertEqual(queue(port)[0]['state'],4)
            self.assertLess(speed.longest_gap(seeds[0]),.7)

    def test_pause_resume_commands_are_idempotent(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d).resolve()
            with socket.socket() as s:s.bind(('127.0.0.1',0));port=s.getsockname()[1]
            app,service,peer,payload,pid=self.fixture(root,port)
            game=u32(773)+b''.join(string(s) for s in ('Generated test','','','https://example.org/773-test.html',''))
            rpc(port,u32(5)+game+string('generated.torrent')+string('https://example.org/index.php?do=download&id=775')+string((root/'sample.torrent').read_bytes()))
            rpc(port,u32(6)+u32(1));rpc(port,u32(6)+u32(1))
            for _ in range(100):
                state=queue(port)[0]['state']
                if state==3:break
                time.sleep(.02)
            self.assertEqual(state,3)
            rpc(port,u32(7)+u32(1));rpc(port,u32(7)+u32(1))
            self.assertIn(queue(port)[0]['state'],(0,1,4))
            rpc(port,u32(8)+u32(1));self.assertEqual(queue(port)[0]['state'],6)
            rpc(port,u32(10)+u32(1));self.assertEqual(queue(port),[])
            rpc(port,u32(5)+game+string('generated.torrent')+string('https://example.org/index.php?do=download&id=775')+string((root/'sample.torrent').read_bytes()))
            self.assertEqual(queue(port)[0]['id'],1)
            rpc(port,u32(9));self.assertEqual(service.wait(timeout=8),0)
if __name__=='__main__':unittest.main()
