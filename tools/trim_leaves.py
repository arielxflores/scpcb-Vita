"""Trims alpha-tested geometry to the texels that survive the alpha test (the forest's tree leaves).

The forest's leaves are camera-facing grids of quads over one whole-tree texture (treeleaves): on the PC 94% of the
leaf fragments rasterized are discarded by the alpha test, and on the Vita's PowerVR every one of them is shaded.
Each triangle is cut down to a convex polygon (a few corners) that holds every texel of it with alpha >= 0.5
(after a dilation of a few texels, for the bilinear filter, DXT5's alpha and the first mip levels); a triangle with
none is dropped. Positions, both UV sets and the colours are interpolated in the triangle (all affine), so what is
drawn is the same picture.

usage: trim_leaves.py ALPHA_IMAGE TEXNAME IN.scr OUT.scr [--size 512] [--dilate 3] [--k 6] [--px 240] [--tri 20]
(each triangle shape gets the cheapest of: as it is, or trimmed to 3..k corners; see best_trim)
"""
import argparse, sys
import numpy as np
from PIL import Image
import scr


def hull(pts):
    pts = sorted(set(map(tuple, pts)))
    if len(pts) <= 2:
        return pts
    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lo, up = [], []
    for p in pts:
        while len(lo) >= 2 and cross(lo[-2], lo[-1], p) <= 0:
            lo.pop()
        lo.append(p)
    for p in reversed(pts):
        while len(up) >= 2 and cross(up[-2], up[-1], p) <= 0:
            up.pop()
        up.append(p)
    return lo[:-1] + up[:-1]          # counter-clockwise (y up) / clockwise on screen


def area(poly):
    a = 0.0
    for i in range(len(poly)):
        x0, y0 = poly[i]; x1, y1 = poly[(i + 1) % len(poly)]
        a += x0 * y1 - x1 * y0
    return a * 0.5


def line_int(p0, p1, q0, q1):
    d1 = (p1[0] - p0[0], p1[1] - p0[1]); d2 = (q1[0] - q0[0], q1[1] - q0[1])
    den = d1[0] * d2[1] - d1[1] * d2[0]
    if abs(den) < 1e-12:
        return None
    t = ((q0[0] - p0[0]) * d2[1] - (q0[1] - p0[1]) * d2[0]) / den
    return (p0[0] + d1[0] * t, p0[1] + d1[1] * t), t


def simplify(poly, k):
    """fewer corners, still holding the polygon: an edge goes by extending its two neighbours to where they meet
    (the one adding the least area each time; Humus's particle trimming)"""
    poly = list(poly)
    while len(poly) > k:
        best = None
        n = len(poly)
        for i in range(n):
            a, b, c, d = poly[i - 1], poly[i], poly[(i + 1) % n], poly[(i + 2) % n]
            r = line_int(a, b, d, c)
            if r is None:
                continue
            p, t = r
            if t < 1.0:                # (the neighbours do not meet beyond the edge)
                continue
            add = abs(area([b, p, c]))
            if best is None or add < best[0]:
                best = (add, i, p)
        if best is None:
            break
        _, i, p = best
        n = len(poly)
        j = (i + 1) % n
        poly[i] = p
        del poly[j]
    return poly


def clip(poly, a, b):
    """the part of poly on the left of a->b (counter-clockwise inside)"""
    out = []
    n = len(poly)
    def side(p):
        return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])
    for i in range(n):
        p, q = poly[i], poly[(i + 1) % n]
        sp, sq = side(p), side(q)
        if sp >= 0:
            out.append(p)
        if (sp >= 0) != (sq >= 0):
            t = sp / (sp - sq)
            out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return out


def trim_uv_tri(mask, tri_uv, k):
    """the polygon (as barycentric weights of the triangle's corners) for a triangle given in texel units, or []"""
    H, W = mask.shape
    t = [tuple(p) for p in tri_uv]
    ccw = area(t) > 0
    if not ccw:
        t = [t[0], t[2], t[1]]
    x0 = max(int(np.floor(min(p[0] for p in t))), 0); x1 = min(int(np.ceil(max(p[0] for p in t))), W)
    y0 = max(int(np.floor(min(p[1] for p in t))), 0); y1 = min(int(np.ceil(max(p[1] for p in t))), H)
    if x1 <= x0 or y1 <= y0:
        return None
    sub = mask[y0:y1, x0:x1]
    ys, xs = np.nonzero(sub)
    if len(xs) == 0:
        return []
    xs = xs + x0; ys = ys + y0
    # texel squares that overlap the triangle: keep those whose square touches it (test the square's corners
    # and centre against the triangle grown by a texel: cheap and conservative)
    pts = np.concatenate([np.stack([xs, ys], 1), np.stack([xs + 1, ys], 1), np.stack([xs, ys + 1], 1),
                          np.stack([xs + 1, ys + 1], 1)]).astype(np.float64)
    def inside_grown(p, g=1.5):
        res = np.ones(len(p), bool)
        for i in range(3):
            a, b = np.array(t[i]), np.array(t[(i + 1) % 3])
            e = b - a
            ln = np.hypot(*e)
            s = (e[0] * (p[:, 1] - a[1]) - e[1] * (p[:, 0] - a[0])) / ln
            res &= s >= -g
        return res
    pts = pts[inside_grown(pts)]
    if len(pts) == 0:
        return []
    h = hull(pts)
    if len(h) < 3:
        return []
    h = simplify(h, k)
    poly = h
    for i in range(3):
        poly = clip(poly, t[i], t[(i + 1) % 3])
        if len(poly) < 3:
            return []
    # barycentric of each corner in the (original order) triangle
    A, B, C = [np.array(p, float) for p in tri_uv]
    m = np.array([[B[0] - A[0], C[0] - A[0]], [B[1] - A[1], C[1] - A[1]]])
    inv = np.linalg.inv(m)
    out = []
    for p in poly:
        u, v = inv @ (np.array(p) - A)
        out.append((1.0 - u - v, u, v))
    if not ccw:
        out = out[::-1]          # (keep the triangle's own winding)
    return out


def best_trim(mask, uv, kmax, px, tri_cost):
    """the cheapest of: the triangle as it is, or trimmed to 3..kmax corners; cost = the share of the triangle
    still rasterized x px (the pixels an average leaf triangle covers) + the triangles x tri_cost"""
    full = abs(area([tuple(p) for p in uv]))
    best = (px + tri_cost, None)
    for k in range(3, kmax + 1):
        poly = trim_uv_tri(mask, uv, k)
        if poly is None:
            return None
        if not poly:
            return []
        a = abs(area([tuple(np.array(w) @ uv) for w in poly])) / full
        c = a * px + (len(poly) - 2) * tri_cost
        if c < best[0]:
            best = (c, poly)
    return best[1]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('alpha'); ap.add_argument('texname'); ap.add_argument('src'); ap.add_argument('dst')
    ap.add_argument('--size', type=int, default=512); ap.add_argument('--dilate', type=int, default=3)
    ap.add_argument('--k', type=int, default=6)
    ap.add_argument('--px', type=float, default=240.0); ap.add_argument('--tri', type=float, default=20.0)
    a = ap.parse_args()
    img = Image.open(a.alpha).convert('RGBA').resize((a.size, a.size), Image.BOX)
    al = np.asarray(img)[:, :, 3].astype(np.float32) / 255.0
    mask = al >= 0.5
    if a.dilate:
        from scipy.ndimage import binary_dilation
        mask = binary_dilation(mask, iterations=a.dilate)
    r = scr.read(a.src)
    if a.texname not in r['tex']:
        print('%s: no %s' % (a.src, a.texname)); scr.write(a.dst, r); return
    tid = r['tex'].index(a.texname)
    verts, idx, batches = r['verts'], r['idx'], r['batches']
    cache = {}
    new_verts, new_idx, new_batches = [], [], []
    nv = group = 0
    tri_in = tri_out = 0
    area_in = area_out = 0.0
    for b in batches:
        b = b.copy()
        ii = idx[b['first_index']:b['first_index'] + b['index_count']].astype(np.int64) + int(b['base_vertex'])
        if b['tex'] == tid and (b['flags'] & scr.BATCH_CUTOUT):
            vs, tris = [], []
            for t in range(0, len(ii), 3):
                c = verts[ii[t:t + 3]]
                uv = c['uv0'] * a.size
                key = tuple(np.round(uv.reshape(-1), 3))
                if key not in cache:
                    cache[key] = best_trim(mask, uv, a.k, a.px, a.tri)
                poly = cache[key]
                tri_in += 1
                full = abs(area([tuple(p) for p in uv]))
                area_in += full
                if poly is None:                      # (kept as it is)
                    poly = [(1, 0, 0), (0, 1, 0), (0, 0, 1)]
                if not poly:
                    continue
                base = len(vs)
                for w in poly:
                    v = np.zeros(1, scr.VERT)[0]
                    v['pos'] = w[0] * c[0]['pos'] + w[1] * c[1]['pos'] + w[2] * c[2]['pos']
                    v['uv0'] = w[0] * c[0]['uv0'] + w[1] * c[1]['uv0'] + w[2] * c[2]['uv0']
                    v['uv1'] = w[0] * c[0]['uv1'] + w[1] * c[1]['uv1'] + w[2] * c[2]['uv1']
                    v['color'] = np.clip(np.round(w[0] * c[0]['color'].astype(float) + w[1] * c[1]['color'] + w[2] * c[2]['color']), 0, 255)
                    vs.append(v)
                pa = abs(area([tuple(np.array(w) @ uv) for w in poly]))
                area_out += pa
                for j in range(1, len(poly) - 1):
                    tris += [base, base + j, base + j + 1]
                    tri_out += 1
            if not tris:
                continue
            vs = np.array(vs, dtype=scr.VERT)
            local = np.array(tris, np.int64)
        else:
            lo = int(ii.min()) if len(ii) else 0
            hi = int(ii.max()) + 1 if len(ii) else 0
            vs = verts[lo:hi]
            local = ii - lo
        assert len(vs) < 65536
        # one base vertex for as many batches as the 16-bit indices reach, so the engine can still merge
        # neighbouring batches into one draw (it joins runs with the same base vertex)
        if nv + len(vs) - group > 65535:
            group = nv
        b['first_index'] = sum(len(x) for x in new_idx)
        b['index_count'] = len(local)
        b['base_vertex'] = group
        local = local + (nv - group)
        b['vertex_span'] = nv + len(vs) - group
        p = vs['pos']
        b['bmin'] = p.min(0); b['bmax'] = p.max(0)
        new_verts.append(vs); new_idx.append(local.astype(np.uint16)); new_batches.append(b)
        nv += len(vs)
    r['verts'] = np.concatenate(new_verts)
    r['idx'] = np.concatenate(new_idx)
    r['batches'] = np.array(new_batches, dtype=scr.BATCH)
    scr.write(a.dst, r)
    print('%s: %s triangles %d -> %d, texel area %.0f%% (%d shapes)' % (a.src, a.texname, tri_in, tri_out,
          100.0 * area_out / max(area_in, 1e-9), len(cache)))


if __name__ == '__main__':
    main()
