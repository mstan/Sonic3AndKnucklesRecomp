#!/usr/bin/env python3
"""Export independent private campaign packs from a verified converted bank.

No source ROMs or derived assets are distributed. Shared conversion tables
are retained in each self-contained pack; only its own stages are enrolled.
Absolute guest pointers stay intact, avoiding guesses about pointer-like art.
"""
import argparse,os,struct,zlib
from pathlib import Path

S2_BG_BYTES=365

def validate_imported_data(data,content):
    """Bound the new donor records before either installing or loading them."""
    size = len(data) - 12
    count, = struct.unpack_from('>I', data, 0x30)
    table, = struct.unpack_from('>I', data, 0x20)
    def region(address, length):
        at = address - 0x400000
        if at < 0x2040 or length < 0 or at > size or length > size - at:
            raise ValueError('Campaign data is missing; reimport your original cartridge')
        return at
    if count < 56 or count > size // 4:
        raise ValueError('Campaign data needs reimport from your original cartridge')
    table = region(table, count * 4)
    def blob(index, length):
        address, = struct.unpack_from('>I', data, table + index * 4)
        return region(address, length)
    if content in (0, 1, 3):
        blob(54, 128)
    if content in (0, 2):
        blob(55, S2_BG_BYTES)
        ss = blob(49, 59 * 8)
        for item in range(53, 59):
            offset, length = struct.unpack_from('>II', data, ss + item * 8)
            if offset < 59 * 8 or ss + offset > size or length > size - ss - offset:
                raise ValueError('Special-stage data needs reimport from your original cartridge')
            if item == 58:
                valid = length == 8
            else:
                valid = length >= 2 and 0 < data[ss + offset] <= length - 1
            if not valid:
                raise ValueError('Special-stage data needs reimport from your original cartridge')

def split(data,content):
    if data[:6]!=b'TRLG\0\1' or data[-12:-8] not in (b'SPK1',b'SPK2'):
        raise ValueError('Expected a converted SPK1/SPK2 bank')
    size,crc=struct.unpack_from('>II',data,len(data)-8)
    if size!=len(data)-12 or zlib.crc32(data[:-12])!=crc:raise ValueError('Bank checksum mismatch')
    if content==3 and data[-12:-8]!=b'SPK2':raise ValueError('Megamix needs an extended bank')
    validate_imported_data(data,content)
    out=bytearray(data[:-12]);out[0x28:0x30]=b'CPK1'+bytes([content,3 if content==2 else 2,0,0])
    found=0
    for i in range(128):
        p=0x40+i*0x40
        if out[p+0x25]!=content:out[p:p+0x40]=bytes(0x40)
        elif any(out[p:p+4]):found+=1
    if found!=(19 if content!=2 else 20):raise ValueError(f'Incomplete campaign: {found} acts')
    out+=struct.pack('>4sII',data[-12:-8],len(out),zlib.crc32(out))
    return out

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--bank',required=True,type=Path)
    p.add_argument('--out',required=True,type=Path);p.add_argument('--content',choices=['all','sonic1','sonic2','megamix'],default='all')
    a=p.parse_args();data=a.bank.read_bytes();a.out.mkdir(parents=True,exist_ok=True)
    for i,name in enumerate(('sonic1','sonic2','megamix'),1):
        if a.content not in ('all',name):continue
        dst=a.out/(name+'-stages.pak')
        if dst.resolve()==a.bank.resolve():raise ValueError('Output must differ from source')
        tmp=dst.with_suffix('.pak.tmp');tmp.write_bytes(split(data,i));os.replace(tmp,dst)
        print(f'{name}: {dst.stat().st_size} bytes; self-contained experimental content')

if __name__=='__main__':main()
