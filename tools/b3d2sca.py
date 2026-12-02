#!/usr/bin/env python3
"""Skinned, animated Blitz3D .b3d -> the port's .sca (SCPA v2): bind-pose vertices with up to 4 bone weights,
triangle batches of at most 48 bones (SKIN_PAL) per texture, and per frame (0..ANIM frames) each bone's skin
transform (current model-space matrix x inverse bind matrix) as an int16 quaternion, translation and scale.

usage: b3d2sca.py in.b3d out.sca [--tex texdir_out --texsrc dir ...]
"""
import os, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from b3d2scm import quat_matrix, write_stx, find_tex

PAL = 48


class Node:
    def __init__(self, name, pos, scl, rot, parent):
        self.name, self.pos, self.scl, self.rot, self.parent = name, np.array(pos), np.array(scl), np.array(rot), parent
        self.children, self.bone, self.keys = [], None, {'p': {}, 's': {}, 'r': {}}
        self.mesh = None


def parse(path):
    d = open(path, 'rb').read()
    texs, brushes, nodes = [], [], []
    anim = None

    def s_at(p):
        e = d.index(b'\0', p)
        return d[p:e].decode('latin-1'), e + 1

    def chunks(p, end):
        while p < end:
            tag = d[p:p + 4].decode('latin-1'); ln = struct.unpack_from('<i', d, p + 4)[0]
            yield tag, p + 8, p + 8 + ln
            p = p + 8 + ln

    def node(p, end, parent):
        nonlocal anim
        name, p = s_at(p)
        v = struct.unpack_from('<10f', d, p); p += 40
        n = Node(name, v[0:3], v[3:6], v[6:10], parent)
        nodes.append(n)
        if parent: parent.children.append(n)
        for tag, s, e in chunks(p, end):
            if tag == 'MESH':
                brush = struct.unpack_from('<i', d, s)[0]
                mesh = {'brush': brush, 'tris': []}
                for t2, s2, e2 in chunks(s + 4, e):
                    if t2 == 'VRTS':
                        fl, sets, size = struct.unpack_from('<3i', d, s2)
                        stride = 3 + (3 if fl & 1 else 0) + (4 if fl & 2 else 0) + sets * size
                        cnt = (e2 - s2 - 12) // (4 * stride)
                        a = np.frombuffer(d, dtype='<f4', count=cnt * stride, offset=s2 + 12).reshape(cnt, stride).astype(np.float64)
                        o = 3
                        mesh['pos'] = a[:, :3]
                        mesh['nrm'] = a[:, 3:6] if fl & 1 else None
                        o += 3 if fl & 1 else 0
                        o += 4 if fl & 2 else 0
                        mesh['uv'] = a[:, o:o + 2] if sets else np.zeros((cnt, 2))
                    elif t2 == 'TRIS':
                        b = struct.unpack_from('<i', d, s2)[0]
                        cnt = (e2 - s2 - 4) // 12
                        mesh['tris'].append((b if b >= 0 else brush, np.frombuffer(d, dtype='<i4', count=cnt * 3, offset=s2 + 4).reshape(cnt, 3)))
                n.mesh = mesh
            elif tag == 'BONE':
                cnt = (e - s) // 8
                ids = np.frombuffer(d, dtype='<i4', count=cnt * 2, offset=s).reshape(cnt, 2)[:, 0].copy()
                w = np.frombuffer(d, dtype='<f4', count=cnt * 2, offset=s).reshape(cnt, 2)[:, 1].copy()
                n.bone = (ids, w)
            elif tag == 'KEYS':
                fl = struct.unpack_from('<i', d, s)[0]
                q = s + 4
                while q < e:
                    f = struct.unpack_from('<i', d, q)[0]; q += 4
                    if fl & 1: n.keys['p'][f] = np.array(struct.unpack_from('<3f', d, q)); q += 12
                    if fl & 2: n.keys['s'][f] = np.array(struct.unpack_from('<3f', d, q)); q += 12
                    if fl & 4: n.keys['r'][f] = np.array(struct.unpack_from('<4f', d, q)); q += 16
            elif tag == 'ANIM':
                anim = struct.unpack_from('<iif', d, s)
            elif tag == 'NODE':
                node(s, e, n)

    for tag, s, e in chunks(8 + 4, len(d)):
        if tag == 'TEXS':
            p = s
            while p < e:
                f, p = s_at(p); p += 4 + 4 + 16 + 4
                texs.append(f)
        elif tag == 'BRUS':
            nt = struct.unpack_from('<i', d, s)[0]; p = s + 4
            while p < e:
                name, p = s_at(p); col = struct.unpack_from('<4f', d, p); p += 16 + 4 + 4 + 4
                ids = struct.unpack_from('<%di' % nt, d, p); p += 4 * nt
                brushes.append((name, col, ids))
        elif tag == 'NODE':
            node(s, e, None)
    return texs, brushes, nodes, anim


def slerp(a, b, t):
    dt = float(np.dot(a, b))
    if dt < 0: b, dt = -b, -dt
    if dt > 0.9995:
        r = a + (b - a) * t
    else:
        th = np.arccos(dt); r = (np.sin((1 - t) * th) * a + np.sin(t * th) * b) / np.sin(th)
    return r / np.linalg.norm(r)


def channel(keys, f, rest, rot=False):
    if not keys: return rest
    if f in keys: return keys[f]
    ks = sorted(keys)
    if f <= ks[0]: return keys[ks[0]]
    if f >= ks[-1]: return keys[ks[-1]]
    import bisect
    i = bisect.bisect_left(ks, f)
    a, b = ks[i - 1], ks[i]
    t = (f - a) / (b - a)
    return slerp(keys[a], keys[b], t) if rot else keys[a] + (keys[b] - keys[a]) * t


def local(n, f=None):
    if f is None: p, s, r = n.pos, n.scl, n.rot
    else:
        p = channel(n.keys['p'], f, n.pos); s = channel(n.keys['s'], f, n.scl); r = channel(n.keys['r'], f, n.rot, True)
    m = np.eye(4)
    m[:3, :3] = quat_matrix(*r) @ np.diag(s)
    m[:3, 3] = p
    return m


def mat_quat(m):
    """3x3 rotation (columns = basis) -> (x, y, z, w)"""
    t = m[0, 0] + m[1, 1] + m[2, 2]
    if t > 0:
        s = np.sqrt(t + 1.0) * 2; w = 0.25 * s
        x = (m[2, 1] - m[1, 2]) / s; y = (m[0, 2] - m[2, 0]) / s; z = (m[1, 0] - m[0, 1]) / s
    elif m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = np.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2]) * 2; w = (m[2, 1] - m[1, 2]) / s
        x = 0.25 * s; y = (m[0, 1] + m[1, 0]) / s; z = (m[0, 2] + m[2, 0]) / s
    elif m[1, 1] > m[2, 2]:
        s = np.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2]) * 2; w = (m[0, 2] - m[2, 0]) / s
        x = (m[0, 1] + m[1, 0]) / s; y = 0.25 * s; z = (m[1, 2] + m[2, 1]) / s
    else:
        s = np.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1]) * 2; w = (m[1, 0] - m[0, 1]) / s
        x = (m[0, 2] + m[2, 0]) / s; y = (m[1, 2] + m[2, 1]) / s; z = 0.25 * s
    q = np.array([x, y, z, w]); return q / np.linalg.norm(q)


def decimate(pos, uv, tris, target):
    """a LOD: quadric decimation (pyfqmr) of the welded mesh, each new corner snapped back to an original vertex
    (so the uv, normal and bone weights stay the original's); at uv seams the corners of a face pick the copies
    whose uvs lie closest together"""
    import pyfqmr
    from scipy.spatial import cKDTree
    key = np.round(pos, 4)
    uniq, inv = np.unique(key, axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    welded = inv[tris]
    s = pyfqmr.Simplify()
    s.setMesh(uniq.astype(np.float64), welded.astype(np.int32))
    s.simplify_mesh(target_count=target, aggressiveness=7, preserve_border=False, verbose=0)
    nv, nf, _ = s.getMesh()
    tree = cKDTree(uniq)
    _, snap = tree.query(nv)
    copies = {}
    for v in range(len(pos)):
        copies.setdefault(int(inv[v]), []).append(v)
    out = []
    import itertools
    for f in nf:
        w = [int(snap[k]) for k in f]
        if len(set(w)) < 3: continue
        best, bd = None, 1e30
        for combo in itertools.product(*[copies[k][:4] for k in w]):
            u = uv[list(combo)]
            dd = np.abs(u[0] - u[1]).sum() + np.abs(u[1] - u[2]).sum() + np.abs(u[0] - u[2]).sum()
            if dd < bd: bd, best = dd, combo
        out.append(best)
    return np.array(out, dtype=np.int64)


def convert(src, dst, texout, texdirs, lod=0):
    texs, brushes, nodes, anim = parse(src)
    meshnode = next(n for n in nodes if n.mesh is not None)
    mesh = meshnode.mesh
    if lod:
        allt = np.vstack([t for _, t in mesh['tris']])
        mesh['tris'] = [(mesh['tris'][0][0], decimate(mesh['pos'], mesh['uv'], allt, lod))]
    # bones: every node below the mesh node, depth first
    bones = []
    def walk(n):
        for c in n.children:
            bones.append(c); walk(c)
    walk(meshnode)
    bidx = {id(b): i for i, b in enumerate(bones)}
    nf = (anim[1] if anim else max([max(b.keys[k]) for b in bones for k in 'psr' if b.keys[k]] + [0])) + 1

    def model_mats(f):
        out = {}
        for b in bones:
            m = local(b, f)
            p = b.parent
            out[id(b)] = (out[id(p)] @ m) if p is not meshnode else m
        return out
    bind = model_mats(None)
    inv_bind = {k: np.linalg.inv(v) for k, v in bind.items()}

    nv = len(mesh['pos'])
    infl = [[] for _ in range(nv)]
    for b in bones:
        if b.bone is None: continue
        for vid, w in zip(*b.bone):
            if 0 <= vid < nv and w > 0: infl[vid].append((w, bidx[id(b)]))
    bi = np.zeros((nv, 4), np.int32); bw = np.zeros((nv, 4), np.float32)
    unbound = 0
    for v in range(nv):
        l = sorted(infl[v], reverse=True)[:4]
        if not l: unbound += 1; continue
        s = sum(w for w, _ in l)
        for k, (w, b) in enumerate(l):
            bi[v, k] = b; bw[v, k] = w / s
    # only the bones that move vertices go in the file (the others still shape their children's matrices)
    used = sorted({int(bi[v, k]) for v in range(nv) for k in range(4) if bw[v, k] > 0})
    remap = {b: i for i, b in enumerate(used)}
    for v in range(nv):
        for k in range(4):
            if bw[v, k] > 0: bi[v, k] = remap[int(bi[v, k])]
    if unbound:
        # vertices no bone moves: stay with the mesh (a bone with identity skin would be needed); give them bone 0's
        print('warning: %d vertices without bones' % unbound, file=sys.stderr)
        bw[bw.sum(1) == 0, 0] = 1.0

    pos = mesh['pos']; nrm = mesh['nrm']; uv = mesh['uv']
    if nrm is None:
        nrm = np.zeros_like(pos)
        for _, tr in mesh['tris']:
            fn = np.cross(pos[tr[:, 1]] - pos[tr[:, 0]], pos[tr[:, 2]] - pos[tr[:, 0]])
            for k in range(3): np.add.at(nrm, tr[:, k], fn)
        nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)

    # batches: per brush, greedy groups of triangles using at most PAL distinct bones
    out_v = []      # (orig vertex, palette tuple)
    vmap = {}
    batches = []
    idx_all = []
    for brush, tris in mesh['tris']:
        tex = ''
        if 0 <= brush < len(brushes):
            for t in brushes[brush][2]:
                if 0 <= t < len(texs): tex = texs[t]; break
        tname = os.path.splitext(os.path.basename(tex.replace('\\', '/')))[0].lower() if tex else ''
        if tex and texout:
            s = find_tex(tex, texdirs)
            if s:
                dpath = os.path.join(texout, tname + '.stx')
                if not os.path.exists(dpath): write_stx(s, dpath)
            else: print('texture not found', tex, file=sys.stderr)
        remaining = list(range(len(tris)))
        while remaining:
            pal = []; pals = set(); take = []; rest = []
            for t in remaining:
                need = set()
                for v in tris[t]:
                    for k in range(4):
                        if bw[v, k] > 0: need.add(int(bi[v, k]))
                new = need - pals
                if len(pals) + len(new) <= PAL:
                    for b in sorted(new): pal.append(b); pals.add(b)
                    take.append(t)
                else: rest.append(t)
            remaining = rest
            first = len(idx_all)
            local_of = {b: i for i, b in enumerate(pal)}
            bkey = len(batches)
            for t in take:
                for v in tris[t]:
                    key = (int(v), bkey if len(used) > PAL else 0)
                    if key not in vmap:
                        vmap[key] = len(out_v); out_v.append((int(v), local_of))
                    idx_all.append(vmap[key])
            batches.append((first, len(idx_all) - first, pal, tname))
    assert len(out_v) < 65536
    vb = bytearray()
    for v, lo in out_v:
        b4 = [lo.get(int(bi[v, k]), 0) if bw[v, k] > 0 else 0 for k in range(4)]
        vb += struct.pack('<8f', *pos[v], *nrm[v], *uv[v]) + bytes(b4) + struct.pack('<4f', *bw[v])
    P = np.array([pos[v] for v, _ in out_v])
    bmin, bmax = P.min(0), P.max(0)
    hdr = b'SCPA' + struct.pack('<8I', 2, len(out_v), len(idx_all), len(used), 0, nf, len(batches), 1)
    hdr += struct.pack('<6f', *bmin, *bmax)
    for first, cnt, pal, tname in batches:
        hdr += struct.pack('<3I', first, cnt, len(pal)) + bytes(pal + [0] * (PAL - len(pal))) + tname.encode()[:31].ljust(32, b'\0')
    ib = struct.pack('<%dH' % len(idx_all), *idx_all)
    if len(ib) % 4: ib += b'\0' * (4 - len(ib) % 4)
    fr = bytearray()
    for f in range(nf):
        mm = model_mats(f)
        for b in [bones[u] for u in used]:
            sk = mm[id(b)] @ inv_bind[id(b)]
            r = sk[:3, :3]
            s = float(np.cbrt(abs(np.linalg.det(r)))) or 1.0
            q = mat_quat(r / s)
            qi = np.clip(np.round(q * 32767), -32767, 32767).astype(int)
            fr += struct.pack('<4h3ff', *qi, *sk[:3, 3], s)
    with open(dst, 'wb') as f:
        f.write(hdr); f.write(vb); f.write(ib); f.write(fr)
    print(dst, 'verts', len(out_v), 'tris', len(idx_all) // 3, 'bones', len(used), 'of', len(bones), 'frames', nf, 'batches', len(batches),
          [(b[3], len(b[2])) for b in batches], 'bounds', bmin.round(2), bmax.round(2))


if __name__ == '__main__':
    a = sys.argv[1:]
    texout, texdirs = None, []
    if '--tex' in a:
        k = a.index('--tex'); texout = a[k + 1]; del a[k:k + 2]
    while '--texsrc' in a:
        k = a.index('--texsrc'); texdirs.append(a[k + 1]); del a[k:k + 2]
    lod = 0
    if '--lod' in a:
        k = a.index('--lod'); lod = int(a[k + 1]); del a[k:k + 2]
    if not texdirs: texdirs = [os.path.dirname(a[0])]
    convert(a[0], a[1], texout, texdirs, lod)
