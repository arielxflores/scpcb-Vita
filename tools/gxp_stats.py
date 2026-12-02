#!/usr/bin/env python3
"""The shader bank's programs, as the Vita's compiler made them (tools/bake_shaders.sh): for each shaders/*.bin, the
vertex and the fragment GXP's instruction counts (primary = per vertex / per pixel, secondary = once per draw for
the uniforms), temporaries and PA (inputs: attributes / varyings) and SA (uniform) registers.
    tools/gxp_stats.py [dir] [other dir]     (two dirs: side by side, the second's change)"""
import os, struct, sys

def gxps(path):
    b = open(path, 'rb').read()
    out, i = [], b.find(b'GXP\0')
    while i >= 0:
        size = struct.unpack_from('<I', b, i + 8)[0]
        g = b[i:i + size]
        pa, sa = struct.unpack_from('<HH', g, 48)
        temps = struct.unpack_from('<I', g, 52)[0]
        instr = struct.unpack_from('<I', g, 60)[0]
        sec = struct.unpack_from('<I', g, 68)[0]
        out.append(dict(pa=pa, sa=sa, temps=temps, instr=instr, sec=sec))
        i = b.find(b'GXP\0', i + max(size, 4))
    return out

def table(d):
    r = {}
    for f in sorted(os.listdir(d)):
        if f.endswith('.bin'):
            g = gxps(os.path.join(d, f))
            if len(g) == 2: r[f[:-4]] = g
    return r

a = table(sys.argv[1] if len(sys.argv) > 1 else 'shaders')
b = table(sys.argv[2]) if len(sys.argv) > 2 else None
fmt = lambda g: 'instr %3d (+%2d)  temps %2d  PA %2d  SA %3d' % (g['instr'], g['sec'], g['temps'], g['pa'], g['sa'])
for name, (v, f) in a.items():
    print('%-13s vertex   %s' % (name, fmt(v)) + ('   ->  ' + fmt(b[name][0]) if b and name in b else ''))
    print('%-13s fragment %s' % ('', fmt(f)) + ('   ->  ' + fmt(b[name][1]) if b and name in b else ''))
