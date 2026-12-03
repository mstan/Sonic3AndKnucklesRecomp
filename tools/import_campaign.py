"""Prepare one campaign from its owner's media; publish only verified output."""
import argparse
import errno
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import zlib
import zipfile

TOOLS=Path(__file__).resolve().parent
sys.path.insert(0,str(TOOLS))
from trilogy.owned_rom import read_rom
from split_campaign_packs import validate_imported_data

KINDS={'sonic1':('s1',1),'sonic2':('s2',2),'megamix':('megamix',3)}
MAX_PACK=64*1024*1024
FINGERPRINT_SCRIPTS=(
    'import_campaign.py','build_stage_pack.py','build_megamix_pack.py',
    'split_campaign_packs.py','import_sonic_cd.py','build_sonic_cd_pack.py',
    'import_sound_donor.py','import_cd_sound_donor.py','import_custom_music.py',
    'custom_smps.py','custom_vgm.py',
)
FINGERPRINT_EXTENSIONS=('.py','.json','.txt','.png')
FINGERPRINT_IGNORED=('__pycache__','.cache','generated')
FINGERPRINT_MEDIA=('disc_image.py','owned_media.py','sgcd_owned_extract.py')

def progress(value,message):
    # Reuse the existing launcher worker's progress protocol.
    print(f'S3K_CD_PROGRESS:{value}:{message}',flush=True)

def digest(path):
    with Path(path).open('rb')as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def converter_fingerprint(engine=None):
    files=[TOOLS/name for name in FINGERPRINT_SCRIPTS]
    for directory in ('trilogy','megamix'):
        files += [p for p in (TOOLS/directory).rglob('*') if p.is_file() and
                  p.suffix in FINGERPRINT_EXTENSIONS and not
                  any(part in FINGERPRINT_IGNORED for part in p.relative_to(TOOLS).parts)]
    files={p.relative_to(TOOLS).as_posix():p for p in files}
    media=TOOLS/'segacd'
    if engine is not None:
        media=Path(engine)/'tools'/'segacd'
    elif not all((media/name).is_file() for name in FINGERPRINT_MEDIA):
        media=Path(os.environ.get('GENESIS_RECOMP_ROOT',TOOLS.parent/'segagenesisrecomp'))/'tools'/'segacd'
    files.update(('segacd/'+name,media/name) for name in FINGERPRINT_MEDIA)
    # Relative POSIX names and canonical text bytes make one recipe identity
    # across Windows checkouts, AppImage mounts, frozen tools and Android.
    # The generated Android .idx is not a source input; its original PNG is.
    value=hashlib.sha256(b'S3K-owned-campaign-import-2\0')
    for name,p in sorted(files.items()):
        name=name.encode('utf-8');data=p.read_bytes()
        if p.suffix in ('.py','.json','.txt'):data=data.replace(b'\r\n',b'\n').replace(b'\r',b'\n')
        value.update(name+b'\0'+str(len(data)).encode('ascii')+b'\0'+data+b'\0')
    return value.hexdigest()

def write_fingerprint_header(path,engine=None):
    """The native readiness ticket and converter cache share this identity."""
    fingerprint=converter_fingerprint(engine)
    text=('/* Generated from the preparation recipes; do not edit. */\n'
          '#ifndef SONIC3_CAMPAIGN_FINGERPRINT_H\n#define SONIC3_CAMPAIGN_FINGERPRINT_H\n'
          f'/* SHA-256: {fingerprint} */\n'
          f'#define S3_PREPARATION_FINGERPRINT 0x{fingerprint[:16]}ull\n#endif\n')
    path=Path(path);path.parent.mkdir(parents=True,exist_ok=True)
    if not path.is_file() or path.read_bytes()!=text.encode('utf-8'):
        path.write_text(text,encoding='utf-8',newline='\n')

def validate_pack(path,content):
    path=Path(path)
    if path.stat().st_size>MAX_PACK:raise ValueError('Campaign pack is oversized')
    data=path.read_bytes()
    if len(data)<0x204C or data[:6]!=b'TRLG\0\1' or data[0x28:0x2D]!=b'CPK1'+bytes((content,)):
        raise ValueError('Wrong campaign resource')
    if data[0x2D]!=(3 if content==2 else 2) or data[0x2E:0x30]!=bytes(2):
        raise ValueError('Campaign data is outdated; reimport your original cartridge')
    if data[-12:-8] not in (b'SPK1',b'SPK2'):raise ValueError('Campaign resource lacks its checksum')
    validate_imported_data(data,content)
    if content==3 and data[-12:-8]!=b'SPK2':raise ValueError('Megamix needs its versioned character/stage graph')
    size,crc=struct.unpack_from('>II',data,len(data)-8)
    if size!=len(data)-12 or zlib.crc32(data[:-12])!=crc:raise ValueError('Campaign resource checksum mismatch')
    found=0
    for n in range(128):
        entry=data[0x40+n*0x40:0x80+n*0x40]
        if any(entry):
            if entry[0x25]!=content or not any(entry[:4]):raise ValueError('Campaign has an unrelated or incomplete stage')
            found+=1
    if found!=(20 if content==2 else 19):raise ValueError('Campaign is incomplete')

def verify_bundle(bundle,manifest):
    if not isinstance(manifest,dict) or not isinstance(manifest.get('files'),dict):
        raise ValueError('Invalid campaign cache manifest')
    kind=manifest['campaign'];name=kind+'-stages.pak'
    expected_names={name,'megamix.bin'} if kind=='megamix' else {name}
    if set(manifest['files'])!=expected_names:raise ValueError('Incomplete campaign cache manifest')
    validate_pack(bundle/name,KINDS[kind][1])
    for filename,expected in manifest['files'].items():
        if filename not in (name,'megamix.bin') or digest(bundle/filename)!=expected:
            raise ValueError('Cached campaign changed; previous installation retained')
    if kind=='megamix':read_rom(bundle/'megamix.bin','megamix')
    if json.loads((bundle/'manifest.json').read_text())!=manifest:raise ValueError('Campaign cache manifest mismatch')

def prepared_candidates(bundle):
    """Internal generations only; an invalid older selection is never moved."""
    yield bundle
    for generation in sorted(bundle.parent.glob(bundle.name+'.repair-*')):
        yield generation/'ready'

def publish_verified(stage,bundle,manifest,verify):
    """Publish an already validated candidate without replacing old data."""
    for candidate in prepared_candidates(bundle):
        try:
            if not candidate.is_dir():continue
            verify(candidate,manifest)
        except (OSError,ValueError,KeyError,TypeError):continue
        return candidate
    try:present=bundle.exists()
    except OSError:present=True
    if not present:
        try:os.rename(stage,bundle);return bundle
        except OSError:pass
    # The unique parent belongs to this attempt. Its ready child is absent,
    # so publication cannot overwrite an original or a previous selection.
    repair=Path(tempfile.mkdtemp(prefix=bundle.name+'.repair-',dir=bundle.parent)).resolve()
    destination=repair/'ready'
    try:os.rename(stage,destination)
    except OSError:
        try:repair.rmdir()
        except OSError:pass
        raise
    return destination

def report_error(error,source=None):
    """Keep engineering details in the private log, outside the UI protocol."""
    print(str(error),file=sys.stderr,flush=True)
    try:missing=source is not None and not Path(source).is_file()
    except OSError:missing=True
    if isinstance(error,OSError) and error.errno==errno.ENOSPC:
        message='There is not enough free space to prepare this game. Your previous selection is unchanged.'
    elif isinstance(error,PermissionError):
        message='Unable to access the selected game image or settings folder. Your previous selection is unchanged.'
    elif missing:message='The selected original game image is unavailable. Choose its current location to continue.'
    else:message='Unable to prepare the selected game image. Check that it is the supported original cartridge or complete disc image. Your previous selection is unchanged.'
    print('S3K_CD_ERROR:'+message,flush=True)

def import_campaign(kind,source,s3k,output):
    donor,content=KINDS[kind]
    progress(.02,'Checking your cartridge...')
    raw=read_rom(source,donor);host=read_rom(s3k,'s3k')
    identity=dict(format=1,campaign=kind,source_sha256=hashlib.sha256(raw).hexdigest(),
                  s3k_sha256=hashlib.sha256(host).hexdigest(),converter_sha256=converter_fingerprint())
    output=Path(output).resolve();output.mkdir(parents=True,exist_ok=True)
    bundle=output/hashlib.sha256(json.dumps(identity,sort_keys=True).encode()).hexdigest()
    for candidate in prepared_candidates(bundle):
        try:
            if not candidate.is_dir():continue
            manifest=json.loads((candidate/'manifest.json').read_text())
            if not isinstance(manifest,dict) or {k:manifest.get(k) for k in identity}!=identity:continue
            verify_bundle(candidate,manifest)
        except (OSError,ValueError,KeyError,TypeError):continue
        progress(1,'Your campaign is ready');return candidate
    stage=Path(tempfile.mkdtemp(prefix='.pending-',dir=output)).resolve()
    if stage.parent!=output:raise ValueError('Import staging escaped its cache')
    try:
        source_copy=stage/(donor+'.bin');source_copy.write_bytes(raw)
        # Conversion consumes the verified, normalized buffer even when its
        # length matches the original file (as with the Steam region alias).
        host_path=stage/'s3k.bin';host_path.write_bytes(host)
        bank=stage/'converted.bin'
        progress(.1,'Preparing the complete campaign from your cartridge...')
        if kind=='megamix':
            from build_megamix_pack import main as build
            args=['--megamix',str(source_copy),'--s3k',str(host_path),'--out',str(bank)]
        else:
            from build_stage_pack import main as build
            args=['--'+donor,str(source_copy),'--s3k',str(host_path),'--out',str(bank)]
        if build(args):
            raise ValueError('Campaign conversion failed; previous installation retained')
        from split_campaign_packs import split
        name=kind+'-stages.pak';(stage/name).write_bytes(split(bank.read_bytes(),content))
        validate_pack(stage/name,content)
        # Only the derived resource is installed. Raw owner inputs remain
        # untouched and are not retained for Sonic 1/2 after conversion.
        if kind!='megamix':source_copy.unlink()
        bank.unlink()
        if bank.with_suffix('.manifest.json').exists():bank.with_suffix('.manifest.json').unlink()
        if host_path.parent==stage:host_path.unlink()
        files={name:digest(stage/name)}
        if kind=='megamix':files['megamix.bin']=digest(source_copy)
        manifest=dict(identity,files=files)
        (stage/'manifest.json').write_text(json.dumps(manifest,sort_keys=True,indent=2)+'\n')
        verify_bundle(stage,manifest)
        bundle=publish_verified(stage,bundle,manifest,verify_bundle)
        progress(1,'Your campaign is ready');return bundle
    finally:
        if stage.exists():
            if stage.parent!=output or not stage.name.startswith('.pending-'):raise ValueError('Unsafe import cleanup path')
            shutil.rmtree(stage)

def write_receipt(path,bundle,kind):
    path=Path(path).resolve();resource=(bundle/(kind+'-stages.pak')).resolve()
    if path.suffix.lower() in ('.bin','.pak','.srm','.zip','.cue','.sgcd') or path in (resource,bundle/'manifest.json'):
        raise ValueError('Receipt must be separate import metadata')
    if any(c in str(resource) for c in '\r\n'):raise ValueError('Newline in campaign resource path')
    path.parent.mkdir(parents=True,exist_ok=True)
    fd,temp=tempfile.mkstemp(prefix='.receipt-',dir=path.parent)
    try:
        with os.fdopen(fd,'w',encoding='utf-8',newline='\n')as stream:
            stream.write(f'format=1\ncontent={resource}\n')
            if kind=='megamix':stream.write(f'rom={(bundle/"megamix.bin").resolve()}\n')
        os.replace(temp,path)
    finally:
        if os.path.exists(temp):os.unlink(temp)

def main(argv=None, *, validate_on_install=False):
    # Build metadata does not require any owner image or conversion arguments.
    argv=list(sys.argv[1:] if argv is None else argv)
    if '--fingerprint-header' in argv:
        metadata=argparse.ArgumentParser(description='Write native preparation recipe identity')
        metadata.add_argument('--fingerprint-header',required=True,type=Path)
        metadata.add_argument('--fingerprint-engine',type=Path)
        arguments=metadata.parse_args(argv)
        write_fingerprint_header(arguments.fingerprint_header,arguments.fingerprint_engine)
        return 0
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--campaign',required=True,choices=tuple(KINDS)+('sonic_cd','sound','custom'))
    for n in ('source','s3k','out'):p.add_argument('--'+n,required=True,type=Path)
    p.add_argument('--receipt',type=Path);p.add_argument('--validator',type=Path)
    a=p.parse_args(argv)
    try:
        if a.campaign=='custom':
            from import_custom_music import import_custom
            import_custom(a.source,a.out,a.receipt,str(a.s3k))
            return 0
        if a.campaign=='sound':
            from import_sound_donor import import_donor
            import_donor(a.source,a.out,a.receipt,str(a.s3k).split(','))
            return 0
        if a.campaign=='sonic_cd':
            from import_sonic_cd import main as cd
            args=['--disc',str(a.source),'--s3k',str(a.s3k),'--out',str(a.out)]
            if a.receipt:args+=['--receipt',str(a.receipt)]
            if a.validator:args+=['--validator',str(a.validator)]
            return cd(args, validate_on_install=validate_on_install)
        bundle=import_campaign(a.campaign,a.source,a.s3k,a.out)
        if a.receipt:write_receipt(a.receipt,bundle,a.campaign)
        return 0
    except (OSError,ValueError,KeyError,zipfile.BadZipFile,RuntimeError)as error:
        report_error(error,a.source);return 1

if __name__=='__main__':raise SystemExit(main())
