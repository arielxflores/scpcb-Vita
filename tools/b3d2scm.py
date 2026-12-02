#!/usr/bin/env python3
"""Static Blitz3D .b3d meshes -> the port's .scm (SCPM v2) models, plus their textures as .stx (STEX v1,
DXT1/DXT5 with mipmaps). Positions are in the mesh's own units times `scale` (the game's ScaleEntity), so the
models draw at scale 1 like the others in data/models.

usage: b3d2scm.py in.b3d out.scm [scale] [--tex texdir_out] [--texsrc dir ...] [--maxsurf n]
       [--only texname | --skip texname]   (keep only / leave out the surfaces with that texture)
"""
import os, struct, sys
import numpy as np
from PIL import Image

MAX_TEX = 512


def quat_matrix(w, x, y, z):
    xx, yy, zz = x * x, y * y, z * z
    xy, xz, yz = x * y, x * z, y * z
    wx, wy, wz = w * x, w * y, w * z
    i = (1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy))
    j = (2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx))
    k = (2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy))
    return np.array([i, j, k], dtype=np.float64).T


class R:
    def __init__(self, d, p=0, end=None):
        self.d, self.p, self.end = d, p, len(d) if end is None else end
    def i(self):
        v = struct.unpack_from('<i', self.d, self.p)[0]; self.p += 4; return v
    def f(self, n=1):
        v = struct.unpack_from('<%df' % n, self.d, self.p); self.p += 4 * n; return v if n > 1 else v[0]
    def s(self):
        e = self.d.index(b'\0', self.p); v = self.d[self.p:e].decode('latin-1'); self.p = e + 1; return v
    def chunk(self):
        tag = self.d[self.p:self.p + 4].decode('latin-1'); ln = struct.unpack_from('<i', self.d, self.p + 4)[0]
        self.p += 8
        return tag, self.p, self.p + ln


def load_b3d(path):
    d = open(path, 'rb').read()
    r = R(d)
    tag, s, e = r.chunk()
    assert tag == 'BB3D', path
    r.i()
    texs, brushes, surfs = [], [], []

    def node(r, end, parent):
        name = r.s()
        pos = r.f(3); scl = r.f(3); rot = r.f(4)
        m = np.eye(4)
        m[:3, :3] = quat_matrix(*rot) @ np.diag(scl)
        m[:3, 3] = pos
        world = parent @ m
        while r.p < end:
            tag, s, e = r.chunk()
            if tag == 'MESH':
                brush = r.i()
                verts = None
                while r.p < e:
                    t2, s2, e2 = r.chunk()
                    if t2 == 'VRTS':
                        flags = r.i(); sets = r.i(); size = r.i()
                        stride = 3 + (3 if flags & 1 else 0) + (4 if flags & 2 else 0) + sets * size
                        n = (e2 - r.p) // (4 * stride)
                        a = np.frombuffer(d, dtype='<f4', count=n * stride, offset=r.p).reshape(n, stride).astype(np.float64)
                        o = 3
                        nrm = a[:, o:o + 3] if flags & 1 else None
                        o += 3 if flags & 1 else 0
                        o += 4 if flags & 2 else 0
                        uv = a[:, o:o + 2] if sets else np.zeros((n, 2))
                        verts = (a[:, :3], nrm, uv)
                        r.p = e2
                    elif t2 == 'TRIS':
                        b = r.i()
                        n = (e2 - r.p) // 12
                        tris = np.frombuffer(d, dtype='<i4', count=n * 3, offset=r.p).reshape(n, 3)
                        surfs.append((world.copy(), verts, tris, b if b >= 0 else brush))
                        r.p = e2
                    else:
                        r.p = e2
                r.p = e
            elif tag == 'NODE':
                node(r, e, world)
                r.p = e
            else:
                r.p = e

    while r.p < e:
        tag, s2, e2 = r.chunk()
        if tag == 'TEXS':
            while r.p < e2:
                f = r.s(); r.i(); r.i(); r.f(4); r.f()
                texs.append(f)
        elif tag == 'BRUS':
            n = r.i()
            while r.p < e2:
                name = r.s(); col = r.f(4); r.f(); r.i(); r.i()
                ids = [r.i() for _ in range(n)]
                brushes.append((name, col, ids))
        elif tag == 'NODE':
            node(r, e2, np.eye(4))
        r.p = e2
    return texs, brushes, surfs


def dxt1(img):
    """img: HxWx4 uint8 (H, W multiples of 4) -> DXT1 bytes (1-bit alpha when any pixel's alpha < 128)"""
    h, w = img.shape[:2]
    b = img.reshape(h // 4, 4, w // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4).astype(np.int32)
    rgb = b[:, :, :3]
    hi, lo = rgb.max(1), rgb.min(1)
    def to565(c):
        return ((c[:, 0] >> 3) << 11) | ((c[:, 1] >> 2) << 5) | (c[:, 2] >> 3)
    def from565(v):
        r = ((v >> 11) & 31) * 255 // 31; g = ((v >> 5) & 63) * 255 // 63; bb = (v & 31) * 255 // 31
        return np.stack([r, g, bb], 1)
    c0, c1 = to565(hi), to565(lo)
    alpha = (b[:, :, 3] < 128).any(1)
    # 4-colour blocks need c0 > c1, 3-colour + transparent blocks need c0 <= c1
    swap = np.where(alpha, c0 > c1, c0 < c1)
    c0, c1 = np.where(swap, c1, c0), np.where(swap, c0, c1)
    eq = (c0 == c1) & ~alpha
    c1 = np.where(eq & (c0 > 0), c0 - 1, c1)
    c0 = np.where(eq & (c0 == 0), 1, c0)
    p0, p1 = from565(c0), from565(c1)
    pal4 = np.stack([p0, p1, (2 * p0 + p1) // 3, (p0 + 2 * p1) // 3], 1)
    pal3 = np.stack([p0, p1, (p0 + p1) // 2, np.zeros_like(p0)], 1)
    pal = np.where(alpha[:, None, None], pal3, pal4)
    dist = ((rgb[:, :, None, :] - pal[:, None, :, :]) ** 2).sum(-1)
    if alpha.any():
        dist[alpha, :, 3] = 1 << 30
    idx = dist.argmin(2)
    tr = (b[:, :, 3] < 128) & alpha[:, None]
    idx = np.where(tr, 3, idx)
    bits = (idx.astype(np.uint32) << (2 * np.arange(16, dtype=np.uint32))).sum(1).astype(np.uint32)
    out = np.zeros((len(b), 8), dtype=np.uint8)
    out[:, 0] = c0 & 255; out[:, 1] = c0 >> 8; out[:, 2] = c1 & 255; out[:, 3] = c1 >> 8
    for k in range(4):
        out[:, 4 + k] = (bits >> (8 * k)) & 255
    return out.tobytes()


def write_stx(src, dst):
    im = Image.open(src).convert('RGBA')
    w, h = im.size
    p2 = lambda v: 1 << max(2, min(MAX_TEX.bit_length() - 1, (v - 1).bit_length()))
    w2, h2 = p2(w), p2(h)
    im = im.resize((w2, h2), Image.LANCZOS)
    mips = []
    cur = im
    while True:
        a = np.array(cur)
        hh, ww = a.shape[:2]
        if hh < 4 or ww < 4:
            pa = np.zeros((max(hh, 4), max(ww, 4), 4), np.uint8); pa[:hh, :ww] = a; a = pa
        mips.append(dxt1(a))
        if cur.size == (1, 1) or len(mips) >= 12:
            break
        cur = cur.resize((max(1, cur.size[0] // 2), max(1, cur.size[1] // 2)), Image.LANCZOS)
    with open(dst, 'wb') as f:
        f.write(b'STEX' + struct.pack('<IHHBBH', 1, w2, h2, 1, len(mips), 0))
        for m in mips:
            f.write(m)


def find_tex(name, dirs):
    base = os.path.basename(name.replace('\\', '/'))
    for d in dirs:
        for cand in os.listdir(d):
            if cand.lower() == base.lower():
                return os.path.join(d, cand)
    return None


def convert(src, dst, scale, texout, texdirs, lightmapped=False, maxsurf=0, only=None, skip=None):
    texs, brushes, surfs = load_b3d(src)
    groups = {}
    for world, verts, tris, b in surfs:
        tex = ''
        col = (1.0, 1.0, 1.0)
        if 0 <= b < len(brushes):
            name, c, ids = brushes[b]
            col = c[:3]
            for t in ids:
                if 0 <= t < len(texs) and '_lm' not in texs[t].lower():
                    tex = texs[t]
                    break
        tn = os.path.splitext(os.path.basename(tex.replace('\\', '/')))[0].lower()
        if (only is not None and tn != only) or (skip is not None and tn == skip):
            continue
        key = (tex, col)
        groups.setdefault(key, []).append((world, verts, tris))
    out_surfs, vbuf, ibuf = [], [], []
    vstart, istart = 0, 0
    bmin, bmax = np.full(3, 1e30), np.full(3, -1e30)
    for (tex, col), parts in groups.items():
        vs, idx = [], []
        base = 0
        for world, (pos, nrm, uv), tris in parts:
            p = (np.c_[pos, np.ones(len(pos))] @ world.T)[:, :3] * scale
            if nrm is None:
                nrm = np.zeros_like(pos)
                tri = tris
                fn = np.cross(p[tri[:, 1]] - p[tri[:, 0]], p[tri[:, 2]] - p[tri[:, 0]])
                for k in range(3):
                    np.add.at(nrm, tri[:, k], fn)
            n = nrm @ world[:3, :3].T
            n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
            vs.append(np.c_[p, n, uv])
            idx.append(tris + base)
            base += len(p)
        v = np.vstack(vs).astype('<f4'); ix = np.vstack(idx)
        if maxsurf and len(ix) > maxsurf:
            # a dense surface (the medibay trolley: 11500 triangles) cut down for the Vita
            from b3d2sca import decimate
            n0 = len(ix)
            ix = decimate(v[:, :3].astype(np.float64), v[:, 6:8].astype(np.float64), ix, maxsurf)
            used = np.unique(ix)
            remap = np.full(len(v), -1, np.int64); remap[used] = np.arange(len(used))
            v = v[used]; ix = remap[ix]
            print('  %s: %d -> %d triangles' % (tex, n0, len(ix)), file=sys.stderr)
        # split into chunks under 65536 vertices (u16 indices relative to vstart)
        assert len(v) < 65536, 'too many vertices in one surface'
        bmin = np.minimum(bmin, v[:, :3].min(0)); bmax = np.maximum(bmax, v[:, :3].max(0))
        tname = os.path.splitext(os.path.basename(tex.replace('\\', '/')))[0].lower() if tex else ''
        if tex and texout:
            s = find_tex(tex, texdirs)
            if s:
                d = os.path.join(texout, tname + '.stx')
                if not os.path.exists(d):
                    write_stx(s, d)
            else:
                print('texture not found', tex, file=sys.stderr)
        out_surfs.append((tname, vstart, len(v), istart, ix.size, col))
        vbuf.append(v.tobytes()); ibuf.append(ix.astype('<u2').tobytes())
        vstart += len(v); istart += ix.size
    with open(dst, 'wb') as f:
        f.write(b'SCPM' + struct.pack('<4I', 2, len(out_surfs), vstart, istart))
        f.write(struct.pack('<6f', *bmin, *bmax))
        for tname, vs_, vc, is_, ic, col in out_surfs:
            f.write(tname.encode()[:31].ljust(32, b'\0'))
            f.write(struct.pack('<4I', vs_, vc, is_, ic))
            f.write(struct.pack('<3f', *col))
        for b in vbuf: f.write(b)
        for b in ibuf: f.write(b)
    print(dst, len(out_surfs), 'surfaces', vstart, 'verts', istart // 3, 'tris', 'bounds', bmin.round(3), bmax.round(3))


if __name__ == '__main__':
    a = sys.argv[1:]
    texout, texdirs, maxsurf, only, skip = None, [], 0, None, None
    if '--only' in a:
        k = a.index('--only'); only = a[k + 1].lower(); del a[k:k + 2]
    if '--skip' in a:
        k = a.index('--skip'); skip = a[k + 1].lower(); del a[k:k + 2]
    if '--maxsurf' in a:
        k = a.index('--maxsurf'); maxsurf = int(a[k + 1]); del a[k:k + 2]
    if '--tex' in a:
        k = a.index('--tex'); texout = a[k + 1]; del a[k:k + 2]
    while '--texsrc' in a:
        k = a.index('--texsrc'); texdirs.append(a[k + 1]); del a[k:k + 2]
    src, dst = a[0], a[1]
    scale = float(a[2]) if len(a) > 2 else 1.0
    if not texdirs: texdirs = [os.path.dirname(src)]
    convert(src, dst, scale, texout, texdirs, maxsurf=maxsurf, only=only, skip=skip)
