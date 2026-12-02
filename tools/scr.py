"""read / write the engine's room files (rooms/*.scr: "SCRZ" + raw size + zlib of the SCPR blob; see src/room.h)"""
import struct, zlib
import numpy as np

HDR = struct.Struct('<4sI' + 'I' * 5 + 'I' * 2 + 'I' * 3 + 'f' * 3 + 'I' + 'f' * 3 + 'f' * 3 + 'f' * 3 + 'f' + 'I' * 2 + 'I' * 4)
assert HDR.size == 128
BATCH = np.dtype([('tex', '<u2'), ('lm', '<i2'), ('flags', '<u4'), ('first_index', '<u4'), ('index_count', '<u4'),
                  ('base_vertex', '<u4'), ('vertex_span', '<u4'), ('bmin', '<f4', 3), ('bmax', '<f4', 3)])
VERT = np.dtype([('pos', '<f4', 3), ('uv0', '<f4', 2), ('uv1', '<f4', 2), ('color', 'u1', 4)])
assert BATCH.itemsize == 48 and VERT.itemsize == 32
FIELDS = ['magic', 'version', 'num_textures', 'num_lightmaps', 'num_batches', 'num_vertices', 'num_indices',
          'num_coll_verts', 'num_coll_tris', 'grid_w', 'grid_h', 'num_grid_refs', 'gmx', 'gmz', 'gcell', 'flags',
          'b0', 'b1', 'b2', 'b3', 'b4', 'b5', 's0', 's1', 's2', 'syaw', 'num_lights', 'num_waypoints', 'r0', 'r1', 'r2', 'r3']
BATCH_ALPHA, BATCH_CUTOUT = 1, 2


def read(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'SCRZ'
    need = struct.unpack('<I', d[4:8])[0]
    u = zlib.decompress(d[8:])
    assert len(u) == need
    h = dict(zip(FIELDS, HDR.unpack_from(u, 0)))
    o = 128
    tex = [u[o + 32 * i:o + 32 * i + 32].split(b'\0')[0].decode() for i in range(h['num_textures'])]
    o += 32 * h['num_textures']
    lms = u[o:o + 32 * h['num_lightmaps']]
    o += 32 * h['num_lightmaps']
    batches = np.frombuffer(u, BATCH, h['num_batches'], o).copy()
    o += 48 * h['num_batches']
    verts = np.frombuffer(u, VERT, h['num_vertices'], o).copy()
    o += 32 * h['num_vertices']
    idx = np.frombuffer(u, '<u2', h['num_indices'], o).copy()
    o += (2 * h['num_indices'] + 3) & ~3
    return dict(h=h, raw=u, tex=tex, lms=lms, batches=batches, verts=verts, idx=idx, rest=u[o:])


def write(path, r):
    h = dict(r['h'])
    h['num_batches'] = len(r['batches'])
    h['num_vertices'] = len(r['verts'])
    h['num_indices'] = len(r['idx'])
    out = bytearray(HDR.pack(*[h[f] for f in FIELDS]))
    for t in r['tex']:
        out += t.encode().ljust(32, b'\0')[:32]
    out += r['lms']
    out += r['batches'].tobytes()
    out += r['verts'].tobytes()
    ib = r['idx'].astype('<u2').tobytes()
    out += ib + b'\0' * (((len(ib) + 3) & ~3) - len(ib))
    out += r['rest']
    z = zlib.compress(bytes(out), 9)
    open(path, 'wb').write(b'SCRZ' + struct.pack('<I', len(out)) + z)
