#!/usr/bin/env python3
import os, datetime, re, sys, struct, xml.etree.ElementTree as ET
import subprocess, tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
PKG_LOCK=ROOT/'build/.pkg-build.lock'
CID='IV0000-NULL00001_00-NULLSTOR00000000'
# ./VERSION (major.minor.patch) is the one place the version is set; the Makefile, the store,
# CI and the box scripts all take it from here. PARAM.SFO gets major.minor as NN.NN.
def release_version():
    text = (ROOT / 'VERSION').read_text(encoding='utf-8').strip()
    match = re.fullmatch(r'(\d{1,2})\.(\d{1,2})\.(\d+)', text)
    if not match:
        raise SystemExit(f'VERSION must be major.minor.patch (for example 1.2.0), got {text!r}')
    major, minor, patch = map(int, match.groups())
    return f'{major}.{minor}.{patch}', f'{major:02d}.{minor:02d}'

RELEASE_VERSION, STORE_APP_VER = release_version()

def git(*args):
    try:return subprocess.run(['git','-C',str(ROOT),*args],capture_output=True,text=True,check=True).stdout.strip()
    except (OSError,subprocess.CalledProcessError):return ''
def version():
    """Release version or, with DEV=1, major.minor.patch-dev.<UTC time>+<branch>.<hash>[.dirty] (the PARAM.SFO keeps NN.NN).
    NULLSTORE_VERSION, when set, wins: one build then uses one value."""
    if os.environ.get('NULLSTORE_VERSION'):return os.environ['NULLSTORE_VERSION']
    base=RELEASE_VERSION
    if os.environ.get('DEV','0') in ('','0'):return base
    stamp=datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d%H%M%S')
    branch=re.sub(r'[^0-9A-Za-z-]+','-',git('rev-parse','--abbrev-ref','HEAD')).strip('-') or 'nogit'
    commit=git('rev-parse','--short=7','HEAD') or 'nogit'
    dirty='.dirty' if git('status','--porcelain','--untracked-files=no') else ''
    return f'{base}-dev.{stamp}+{branch}.{commit}{dirty}'

def lock_exclusive(handle):
    """Hold the build lock until the file is closed (POSIX flock, or the Windows equivalent)."""
    try:
        import fcntl
        fcntl.flock(handle,fcntl.LOCK_EX)
    except ImportError:
        import msvcrt
        handle.seek(0);msvcrt.locking(handle.fileno(),msvcrt.LK_LOCK,1)
def build_package(project,output,tool):
    project=Path(project).resolve();output=Path(output).resolve();output.mkdir(parents=True,exist_ok=True)
    # Concurrent native packagers produced zero-filled assets despite valid PKG
    # digests. Serialize them and give each build its own output staging folder.
    PKG_LOCK.parent.mkdir(parents=True,exist_ok=True)
    with PKG_LOCK.open('a') as lock:
        lock_exclusive(lock)
        with tempfile.TemporaryDirectory(prefix='pkg-stage-',dir=output) as temporary:
            subprocess.run([str(Path(tool).resolve()),'pkg_build',str(project),temporary],cwd=project.parent,check=True)
            packages=list(Path(temporary).glob('*.pkg'))
            if len(packages)!=1:raise RuntimeError('Expected one completed package')
            packages[0].replace(output/packages[0].name)
def build():
    build_package(ROOT/'pkg.gp4',ROOT/'build',sys.argv[2])
def sfo(title="NULL_store",title_id="NULL00001",category="gde", worker_build=None, app_version=STORE_APP_VER):
    # CATEGORY gde: Piglet draws through the system compositor, which a game
    # title (gd) cannot open - eglGetDisplay fails there.
    # ATTRIBUTE 32 (0x20): the system's dialogs (the keyboard) use the console's
    # own confirm button; with 0 they confirm with Circle, the Japanese layout.
    # The independently installed worker has its own package and app versions.
    version = '01.01' if worker_build is not None else app_version
    entries={'APP_TYPE':1,'APP_VER':app_version,'ATTRIBUTE':32,'CATEGORY':category,'CONTENT_ID':CID,'DOWNLOAD_DATA_SIZE':0,'SYSTEM_VER':0,'TITLE':title,'TITLE_ID':title_id,'VERSION':version}
    caps={'APP_VER':8,'VERSION':8,'CATEGORY':4,'CONTENT_ID':48,'TITLE':128,'TITLE_ID':12}
    if worker_build is not None:
        if len(worker_build) != 64 or any(c not in "0123456789abcdef" for c in worker_build):
            raise ValueError("Invalid worker build ID")
        entries['NULL_BUILD'] = worker_build
        caps['NULL_BUILD'] = 68
    keys=bytearray(); data=bytearray(); rows=[]
    for k,v in sorted(entries.items()):
        ko=len(keys); keys.extend(k.encode()+b'\0'); off=len(data)
        if isinstance(v,int): raw=struct.pack('<I',v); cap=4; fmt=0x404
        else: raw=v.encode()+b'\0';cap=caps[k];fmt=0x204
        rows.append((ko,fmt,len(raw),cap,off));data.extend(raw+b'\0'*(cap-len(raw)))
        data.extend(b'\0'*((-len(data))%4))
    keyoff=20+16*len(rows);dataoff=(keyoff+len(keys)+3)&~3
    header=struct.pack('<5I',0x46535000,0x101,keyoff,dataoff,len(rows))
    result=header+b''.join(struct.pack('<HHIII',*r) for r in rows)+keys
    result+=b'\0'*(dataoff-len(result))+data
    (ROOT/'sce_sys/param.sfo').write_bytes(result)
def gp4():
    root=ET.Element('psproject',fmt='gp4',version='1000');v=ET.SubElement(root,'volume');ET.SubElement(v,'volume_type').text='pkg_ps4_app';ET.SubElement(v,'volume_id').text='PS4VOLUME';ET.SubElement(v,'volume_ts').text='2026-11-05 00:00:00';ET.SubElement(v,'package',content_id=CID,passcode='00000000000000000000000000000000',storage_type='digital50',app_type='full',app_path='')
    files=ET.SubElement(root,'files',img_no='0')
    paths=[ROOT/'eboot.bin']
    for folder in ('assets','sce_sys','sce_module'):
        paths.extend(p for p in (ROOT/folder).rglob('*') if p.is_file() and not p.name.startswith('.') and p.suffix not in ('.json',) and p.parent!=ROOT/'assets/covers' and p.name not in ('store-icon.png','service-icon.png','COMPAT-PROVENANCE.txt'))
    excluded = {"assets/service/eboot.bin", "assets/service/daemon.sfo", "assets/service/compat-jb.prx"}
    paths = [p for p in paths if p.relative_to(ROOT).as_posix() not in excluded and
             not p.relative_to(ROOT).as_posix().startswith("assets/service/sce_module/")]
    for p in paths:
        name=p.relative_to(ROOT).as_posix()
        if p.name=='param.sfo' and name!='sce_sys/param.sfo':
            raise RuntimeError(f'Nested param.sfo is omitted by LibOrbisPkg; rename this asset: {name}')
    for p in sorted(paths):
        name=p.relative_to(ROOT).as_posix();ET.SubElement(files,'file',targ_path=name,orig_path=name)
    rd=ET.SubElement(root,'rootdir');dirs={}
    for p in sorted(paths):
        parent=rd;parts=p.relative_to(ROOT).parts[:-1];prefix=''
        for part in parts:
            prefix+='/'+part
            if prefix not in dirs:dirs[prefix]=ET.SubElement(parent,'dir',targ_name=part)
            parent=dirs[prefix]
    ET.indent(root);ET.ElementTree(root).write(ROOT/'pkg.gp4',encoding='utf-8',xml_declaration=True)
if __name__=='__main__': {'sfo':sfo,'gp4':gp4,'build':build,'version':lambda: print(version())}[sys.argv[1]]()
