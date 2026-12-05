#!/usr/bin/env python3
"""Replace (or add) one regular file in a newc cpio archive without extracting it
(boot ramdisks hold device nodes, which need root to unpack). Usage:
  cpio_replace.py in.cpio out.cpio <path-in-archive> <file> [octal mode]"""
import sys
def entries(b):
    o = 0
    while True:
        h = b[o:o+110]; assert h[:6] == b'070701', 'not newc'
        f = [int(h[6+8*i:14+8*i], 16) for i in range(13)]
        ns, fs = f[11], f[6]
        name = b[o+110:o+110+ns-1].decode()
        do = (o + 110 + ns + 3) & ~3
        yield name, f, b[do:do+fs]
        if name == 'TRAILER!!!': return
        o = (do + fs + 3) & ~3
def pack(name, f, data):
    f = list(f); f[6] = len(data); f[11] = len(name) + 1
    h = b'070701' + b''.join(b'%08X' % x for x in f) + name.encode() + b'\0'
    h += b'\0' * (-len(h) % 4); return h + data + b'\0' * (-len(data) % 4)
src, dst, path, new = sys.argv[1:5]; mode = int(sys.argv[5], 8) if len(sys.argv) > 5 else 0o750
data = open(new, 'rb').read(); out = b''; done = False
for name, f, d in entries(open(src, 'rb').read()):
    if name == 'TRAILER!!!' and not done:
        out += pack(path, [0, 0o100000 | mode, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0], data)
    if name == path:
        f[1] = 0o100000 | mode; f[4] = 1; d = data; done = True
    out += pack(name, f, d)
out += b'\0' * (-len(out) % 512)
open(dst, 'wb').write(out)
