#!/usr/bin/env python3
"""Legacy QCOM Android boot image (header v0 with dt_size in the header_version slot).

  bootimg.py unpack boot.img outdir/
  bootimg.py pack outdir/ new.img [--kernel zImage] [--dt dt.img] [--ramdisk rd] [--cmdline-append "..."]

unpack writes kernel, ramdisk, second, dt and header.json; pack rebuilds from those,
optionally replacing parts. Pack of an unmodified unpack reproduces the input byte for byte
(verified on the amami lin18 boot.img), apart from trailing zero padding of the partition.
"""
import argparse, hashlib, json, os, struct, sys

HDR = struct.Struct('<8s10I16s512s32s1024s')  # magic, 10 u32, name, cmdline, id, extra_cmdline
FIELDS = ('kernel_size', 'kernel_addr', 'ramdisk_size', 'ramdisk_addr', 'second_size',
          'second_addr', 'tags_addr', 'page_size', 'dt_size', 'unused')
PARTS = ('kernel', 'ramdisk', 'second', 'dt')


def pages(n, ps):
    return (n + ps - 1) // ps * ps


def unpack(img, out):
    data = open(img, 'rb').read()
    h = HDR.unpack_from(data)
    if h[0] != b'ANDROID!':
        sys.exit('not an Android boot image')
    hdr = dict(zip(FIELDS, h[1:11]))
    ps = hdr['page_size']
    meta = dict(hdr, name=h[11].rstrip(b'\0').decode('latin1'),
                cmdline=h[12].rstrip(b'\0').decode('latin1'),
                extra_cmdline=h[14].rstrip(b'\0').decode('latin1'))
    os.makedirs(out, exist_ok=True)
    off = ps
    for p in PARTS:
        n = hdr[p + '_size']
        open(os.path.join(out, p), 'wb').write(data[off:off + n])
        off += pages(n, ps)
    json.dump(meta, open(os.path.join(out, 'header.json'), 'w'), indent=1)
    for k in FIELDS[:-1]:
        print(f'{k:13} {hdr[k]:#010x}  ({hdr[k]})')
    print('cmdline      ', meta['cmdline'] + meta['extra_cmdline'])


def pack(src, img, kernel=None, dt=None, ramdisk=None, cmdline_append=''):
    meta = json.load(open(os.path.join(src, 'header.json')))
    ps = meta['page_size']
    blobs = {p: open(os.path.join(src, p), 'rb').read() for p in PARTS}
    for p, f in (('kernel', kernel), ('dt', dt), ('ramdisk', ramdisk)):
        if f:
            blobs[p] = open(f, 'rb').read()
    cmd = meta['cmdline'] + meta['extra_cmdline'] + (' ' + cmdline_append if cmdline_append else '')
    cmd = cmd.encode('latin1')
    if len(cmd) > 512 + 1024 - 1:
        sys.exit('cmdline too long')
    sizes = {p + '_size': len(blobs[p]) for p in PARTS}
    # id = sha1(kernel, kernel_size, ramdisk, ramdisk_size, second, second_size, dt, dt_size)
    sha = hashlib.sha1()
    for p in PARTS:
        sha.update(blobs[p]); sha.update(struct.pack('<I', len(blobs[p])))
    hdr = HDR.pack(b'ANDROID!', sizes['kernel_size'], meta['kernel_addr'], sizes['ramdisk_size'],
                   meta['ramdisk_addr'], sizes['second_size'], meta['second_addr'], meta['tags_addr'],
                   ps, sizes['dt_size'], meta['unused'], meta['name'].encode('latin1'),
                   cmd[:512], sha.digest().ljust(32, b'\0'), cmd[512:])
    out = bytearray(hdr.ljust(ps, b'\0'))
    for p in PARTS:
        out += blobs[p].ljust(pages(len(blobs[p]), ps), b'\0')
    open(img, 'wb').write(out)
    print(f'wrote {img}: {len(out)} bytes')


def main():
    ap = argparse.ArgumentParser()
    sp = ap.add_subparsers(dest='cmd', required=True)
    u = sp.add_parser('unpack'); u.add_argument('img'); u.add_argument('out')
    p = sp.add_parser('pack'); p.add_argument('src'); p.add_argument('img')
    p.add_argument('--kernel'); p.add_argument('--dt'); p.add_argument('--ramdisk')
    p.add_argument('--cmdline-append', default='')
    a = ap.parse_args()
    if a.cmd == 'unpack':
        unpack(a.img, a.out)
    else:
        pack(a.src, a.img, a.kernel, a.dt, a.ramdisk, a.cmdline_append)


if __name__ == '__main__':
    main()
