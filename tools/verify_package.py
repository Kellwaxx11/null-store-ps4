#!/usr/bin/env python3
"""Inspect real extracted PKG contents; a GP4 manifest is not proof of inclusion."""
import argparse, hashlib, struct, subprocess, tempfile
from pathlib import Path
from package import RELEASE_VERSION, STORE_APP_VER
ROOT=Path(__file__).resolve().parents[1]
SERVICE_FILES=('compat-jb.prx','daemon.sfo','eboot.bin','sce_module/libc.prx','sce_module/libSceFios2.prx','GOLDHEN-SDK-LICENSE.txt','ITEMZFLOW-LICENSE.txt','cacert.pem','TLS-LICENSE.txt','TLS-PROVENANCE.txt')
def verify_store_version(package):
    """Read the actual store PARAM.SFO entry from the PKG directory."""
    with package.open('rb') as stream:
        header = stream.read(32)
        if len(header) != 32 or header[:4] != b'\x7fCNT':
            raise RuntimeError('Invalid store package header')
        count, table = struct.unpack_from('>I4xI', header, 16)
        stream.seek(table)
        for _ in range(count):
            entry = stream.read(32)
            if len(entry) != 32:
                raise RuntimeError('Truncated package directory')
            kind, offset, size = struct.unpack_from('>I12xII', entry)
            if kind == 0x1000:
                stream.seek(offset)
                sfo = stream.read(size)
                break
        else:
            raise RuntimeError('Missing store PARAM.SFO')
    if len(sfo) != size or len(sfo) < 20 or sfo[:4] != b'\x00PSF':
        raise RuntimeError('Invalid store PARAM.SFO')
    keys, values, fields = struct.unpack_from('<III', sfo, 8)
    if not 20 + fields * 16 <= keys <= values <= len(sfo):
        raise RuntimeError('Invalid store PARAM.SFO offsets')
    info = {}
    for i in range(fields):
        key, fmt, length, capacity, offset = struct.unpack_from('<HHIII', sfo, 20 + i * 16)
        if fmt == 0x204:
            name = sfo[keys + key:values].split(b'\0', 1)[0]
            info[name] = sfo[values + offset:values + offset + length].rstrip(b'\0')
    for key, expected in ((b'TITLE_ID', 'NULL00001'), (b'APP_VER', STORE_APP_VER), (b'VERSION', STORE_APP_VER)):
        if info.get(key) != expected.encode():
            raise RuntimeError(f'Unexpected store {key.decode()}, expected {expected}')
    print(f'Store v{RELEASE_VERSION} verified (PS4 {STORE_APP_VER}).')

def verify_installer_self(data):
    if len(data)<32 or data[:4]!=b'\x4f\x15\x3d\x1d':
        raise RuntimeError('Invalid application SELF header')
    header_size,meta_size=struct.unpack_from('<HH',data,12)
    if meta_size<256 or header_size+meta_size>len(data):
        raise RuntimeError('Truncated application SELF metadata')
    auth=bytes.fromhex((ROOT/'tools/installer-auth.hex').read_text().strip())
    if len(auth)!=136:
        raise RuntimeError('Invalid installer permission descriptor size')
    entries=struct.unpack_from('<H',data,24)[0]
    elf=32+entries*32
    if elf+64>header_size or data[elf:elf+4]!=b'\x7fELF':
        raise RuntimeError('Missing application ELF header')
    count=struct.unpack_from('<H',data,elf+56)[0]
    extended=(elf+64+count*56+15)&~15
    if extended+64>header_size:
        raise RuntimeError('Truncated application SELF extended header')
    paid,kind=struct.unpack_from('<QQ',data,extended)
    if paid!=0x3100000000000002 or kind!=1:
        raise RuntimeError('Application SELF does not use the installer homebrew profile')
    expected=(struct.pack('<QQ',len(auth),paid)+auth[8:]).ljust(256,b'\0')
    signature=data[header_size+meta_size-256:header_size+meta_size]
    if signature!=expected:
        raise RuntimeError('Application SELF is missing its installer permissions')
    print('Installer permissions verified in the extracted application executable.')
def verify_daemon_self(data):
    if len(data)<32 or data[:4]!=b'\x4f\x15\x3d\x1d':raise RuntimeError('Invalid service SELF header')
    entries=struct.unpack_from('<H',data,24)[0];elf=32+entries*32
    if elf+64>len(data) or data[elf:elf+4]!=b'\x7fELF':raise RuntimeError('Missing embedded service ELF header')
    count=struct.unpack_from('<H',data,elf+56)[0];extended=(elf+64+count*56+15)&~15
    if extended+64>len(data):raise RuntimeError('Truncated service SELF extended header')
    paid,kind=struct.unpack_from('<QQ',data,extended)
    if kind!=1 or paid!=0x3100000000000002:raise RuntimeError(f'Service must use homebrew fake SELF type and daemon PAID, got type={kind:#x} paid={paid:#x}')
    print('Daemon SELF verified: fake program type and daemon authentication ID.')
def verify(folder,catalog=False):
    required = ['assets/worker/download-worker.pkg', 'assets/worker/build-id.txt', 'assets/worker/mode.txt',
                'assets/service/cacert.pem', 'sce_module/libc.prx', 'sce_module/libSceFios2.prx']
    if catalog:
        required.extend(['eboot.bin', 'assets/catalog.tsv', 'assets/covers.pack', 'assets/covers.idx',
                         'assets/font.ttf', 'assets/font-fallback.ttf'])
    for name in required:
        actual, expected = folder / name, ROOT / name
        if not actual.is_file() or hashlib.sha256(actual.read_bytes()).digest() != hashlib.sha256(expected.read_bytes()).digest():
            raise RuntimeError(f'Package payload mismatch: {name}')
    if catalog:
        rows = (folder / 'assets/catalog.tsv').read_text().splitlines()
        index = (folder / 'assets/covers.idx').read_text().splitlines()
        size = (folder / 'assets/covers.pack').stat().st_size
        if len(rows) <= 24 or not index or not size:
            raise RuntimeError('Missing bundled catalogue or cover art')
        for row in index:
            _, offset, length = map(int, row.split())
            if offset < 0 or length <= 0 or offset + length > size:
                raise RuntimeError('Invalid cover pack index')
        print(f'Bundled catalogue verified: {len(rows)} listings and {len(index)} covers.')
        verify_installer_self((folder / 'eboot.bin').read_bytes())
    print('Bundled download worker, build ID and runtime files verified.')
def extract(tool, package, folder):
    result = subprocess.run([str(tool.resolve()), 'pkg_extract', str(package.resolve()), str(folder)],
                            capture_output=True, text=True, timeout=90)
    if result.returncode:
        raise RuntimeError('Package extraction failed: ' + (result.stderr or result.stdout)[-1500:])
    return folder / 'uroot' if (folder / 'uroot').is_dir() else folder

def verify_worker(folder, tool):
    worker = folder / 'assets/worker'
    package = worker / 'download-worker.pkg'
    build = (worker / 'build-id.txt').read_bytes()
    mode = (worker / 'mode.txt').read_bytes()
    if len(build) != 64 or build.strip(b'0123456789abcdef') or mode not in (b'engine\n', b'probe\n'):
        raise RuntimeError('Invalid worker build ID or mode')
    with package.open('rb') as f:
        header = f.read(0x1000)
    if header[0x40:0x64] != b'IV0000-NULL00003_00-NULLSTOREWORKER0' or not any(header[0x440:0x460]):
        raise RuntimeError('Invalid download worker title or package digest')
    with tempfile.TemporaryDirectory(prefix='nullstore-worker-verify-') as temporary:
        nested = extract(tool, package, Path(temporary))
        executable = (nested / 'eboot.bin').read_bytes()
        if executable != (ROOT / 'build/packaged-worker.bin').read_bytes():
            raise RuntimeError('Stale executable inside the bundled worker')
        if build != (nested / 'assets/service/build-id.txt').read_bytes() or build + b'\0' not in executable:
            raise RuntimeError('Worker build does not match the store handshake')
        if (b'Heartbeat probe entered' in executable) != (mode == b'probe\n'):
            raise RuntimeError('Worker mode does not match the bundled executable')
    print(f'Embedded {mode.decode().strip()} worker verified against store build {build.decode()}.')

def main():
    p=argparse.ArgumentParser();p.add_argument('--catalog',action='store_true');p.add_argument('package',type=Path);p.add_argument('--tool',type=Path,required=True);args=p.parse_args()
    if args.catalog:
        verify_store_version(args.package)
    with tempfile.TemporaryDirectory(prefix='portal-pkg-verify-') as temporary:
        folder = extract(args.tool, args.package, Path(temporary))
        verify(folder, args.catalog)
        verify_worker(folder, args.tool)
if __name__=='__main__':main()
