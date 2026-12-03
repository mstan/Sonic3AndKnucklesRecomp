#!/usr/bin/env python3
"""Prepare both S3K campaign resources from one owned Sonic CD US disc.

Publishes an immutable content-addressed directory only after both resources
pass their existing validators. A receipt is the last write; failed imports
never replace an installed pair or edit game settings/saves.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
import zipfile

from build_sonic_cd_pack import main as build_pack
from import_campaign import publish_verified, report_error
from trilogy.scd_resource import validate_pack

NAMES = ('sonic-cd-stages.pak', 'sonic-cd-audio.pak')


def progress(value, message):
    print(f'S3K_CD_PROGRESS:{value}:{message}', flush=True)


def file_hash(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def verify_bundle(directory, manifest):
    if (manifest.get('format') != 1 or NAMES[0] not in manifest.get('sha256', {})
            or not set(manifest['sha256']).issubset(NAMES)):
        raise ValueError('incomplete or invalid Sonic CD installation manifest')
    for index, name in enumerate(NAMES):
        if name not in manifest['sha256']:
            continue
        path = directory / name
        validate_pack(path, audio=index == 1)
        if file_hash(path) != manifest['sha256'][name]:
            raise ValueError('cached Sonic CD resource changed; existing installation retained')
    if json.loads((directory / 'manifest.json').read_text()) != manifest:
        raise ValueError('cached Sonic CD manifest does not match its resources')


def owned_inputs(source):
    """Use the shared media reader's dependency set; never parse CUE again."""
    original=source.source_path.resolve()
    paths={original} if original.suffix.lower()=='.zip' else source.input_paths
    if len(paths)>40:raise ValueError('This disc image references too many files')
    result=[]
    for path in sorted(paths):
        path=path.resolve(strict=True);stat=path.stat()
        if not path.is_file() or any(c in str(path) for c in '\r\n'):
            raise ValueError('The selected disc contains an invalid filename')
        result.append((str(path),stat.st_size,stat.st_mtime_ns))
    return tuple(result)


def import_disc(disc, s3k, output, validator, *, source=None, validate_on_install=False):
    inputs=owned_inputs(source) if source is not None else None
    output = Path(output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    # This directory is private generated data. Every cleanup is restricted to
    # the uniquely created child of this resolved output directory.
    staging = Path(tempfile.mkdtemp(prefix='.pending-', dir=output)).resolve()
    if staging.parent != output:
        raise ValueError('temporary import escaped the output directory')
    try:
        progress(0.05, 'Preparing all stages from your disc...')
        common = ['--disc', str(disc), '--s3k', str(s3k)]
        has_audio = source is None or any(t.kind == 'AUDIO' for t in source.track_info)
        for index, kind in enumerate(('content', 'audio') if has_audio else ('content',)):
            if index:
                progress(0.65, 'Preparing music from your disc...')
            args = common + ['--kind', kind, '--out', str(staging / NAMES[index])]
            if validator:
                args += ['--validator', str(validator)]
            if build_pack(args, source=source, validate_on_install=validate_on_install):
                raise ValueError(f'Sonic CD {kind} conversion failed; see the import log for details')
        progress(0.95, 'Checking the complete stage and music installation...')
        installed = NAMES if has_audio else NAMES[:1]
        manifest = {'format': 1, 'sha256': {name: file_hash(staging / name) for name in installed}}
        encoded = (json.dumps(manifest, sort_keys=True, indent=2) + '\n').encode()
        (staging / 'manifest.json').write_bytes(encoded)
        verify_bundle(staging, manifest)
        if inputs is not None and inputs!=owned_inputs(source):
            raise ValueError('The selected disc changed during preparation; the previous selection is unchanged')
        bundle = output / hashlib.sha256(encoded).hexdigest()
        # Reuse an intact generation, or publish a distinct verified repair.
        # A damaged current selection is retained if any later step fails.
        return publish_verified(staging,bundle,manifest,verify_bundle)
    finally:
        if staging.exists():
            if staging.parent != output or not staging.name.startswith('.pending-'):
                raise ValueError('refusing cleanup outside the private import directory')
            shutil.rmtree(staging)


def write_receipt(path, bundle, inputs=()):
    paths = [(bundle / name).resolve() for name in NAMES]
    audio = NAMES[1] in json.loads((bundle / 'manifest.json').read_text())['sha256']
    if any('\n' in str(p) or '\r' in str(p) for p in paths):
        raise ValueError('newline in imported resource path')
    path = Path(path).resolve()
    if path.suffix.lower() in ('.pak', '.bin', '.srm', '.sgcd', '.cue', '.iso', '.img', '.zip'):
        raise ValueError('receipt must be a separate metadata file, not game data')
    if path in paths or path == bundle / 'manifest.json':
        raise ValueError('receipt must not overwrite an imported resource')
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary = tempfile.mkstemp(prefix='.receipt-', dir=path.parent)
    try:
        with os.fdopen(fd, 'w', encoding='utf-8', newline='\n') as stream:
            stream.write(f'format=1\ncontent={paths[0]}\nmusic={paths[1] if audio else ""}\n')
            if not audio:
                stream.write('audio=absent\n')
            for source,size,modified in inputs:
                stream.write(f'input={size}:{modified}:{source}\n')
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def main(argv=None, *, validate_on_install=False):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--disc', type=Path, required=True)
    parser.add_argument('--s3k', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--validator', type=Path)
    parser.add_argument('--receipt', type=Path)
    args = parser.parse_args(argv)
    try:
        # Do not permit the final receipt to clobber any original input.
        from segacd.owned_media import open_disc
        args.out.resolve().mkdir(parents=True, exist_ok=True)
        with open_disc(args.disc, args.out.resolve()) as source:
            if args.receipt and args.receipt.resolve() in source.input_paths | {args.s3k.resolve()}:
                raise ValueError('receipt must differ from every owned input')
            inputs=owned_inputs(source)
            bundle = import_disc(args.disc, args.s3k, args.out, args.validator, source=source, validate_on_install=validate_on_install)
            if inputs!=owned_inputs(source):
                raise ValueError('The selected disc changed during preparation; the previous selection is unchanged')
            if args.receipt:
                write_receipt(args.receipt, bundle, inputs)
        progress(1.0, 'Sonic CD stages and music are ready.' if (bundle / NAMES[1]).is_file() else
                 'Stages, Past PCM music and voices are ready. This data-only image has no CDDA tracks.')
        print(bundle, flush=True)
        return 0
    except (OSError, ValueError, KeyError, ImportError, RuntimeError, zipfile.BadZipFile) as error:
        report_error(error,args.disc)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
