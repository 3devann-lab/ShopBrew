"""Procedural low-poly ShopBrew shopping bag.

Everything (in-app model, HOME Menu banner, icon, previews) is generated from
this one description so the bag looks identical everywhere.
"""
import math

ORANGE_TOP = (255, 160, 40)
ORANGE_BOTTOM = (240, 110, 10)
STAR = (255, 255, 255)
HANDLE = (255, 244, 225)
INTERIOR = (178, 70, 0)

ATLAS_SIZE = 128

# atlas regions (u0, v0, u1, v1) in glTF convention (v=0 is the top row)
R_BODY = (0.0, 0.0, 0.5, 0.5)
R_STAR = (0.5, 0.0, 1.0, 0.5)
R_HANDLE = (0.0, 0.5, 0.5, 1.0)
R_INTERIOR = (0.5, 0.5, 1.0, 1.0)

HEIGHT = 1.0
W_BOTTOM = 0.78
W_TOP = 0.86
DEPTH = 0.44
RIM = 0.025
INNER_DEPTH = 0.22


def _inset(region, px=3):
    u0, v0, u1, v1 = region
    e = px / ATLAS_SIZE
    return (u0 + e, v0 + e, u1 - e, v1 - e)


def _region_uv(region, s, t):
    u0, v0, u1, v1 = _inset(region)
    return (u0 + (u1 - u0) * s, v0 + (v1 - v0) * t)


def _sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def _norm(v):
    l = math.sqrt(v[0] ** 2 + v[1] ** 2 + v[2] ** 2) or 1.0
    return (v[0] / l, v[1] / l, v[2] / l)


class Mesh:
    def __init__(self):
        self.tris = []  # list of 3 vertices, vertex = (pos, uv, normal)

    def tri(self, a, b, c):
        self.tris.append((a, b, c))

    def quad(self, p, uv, n=None):
        """p: 4 positions counter-clockwise seen from the front."""
        if n is None:
            n = _norm(_cross(_sub(p[1], p[0]), _sub(p[2], p[0])))
        v = [(p[i], uv[i], n) for i in range(4)]
        self.tri(v[0], v[1], v[2])
        self.tri(v[0], v[2], v[3])


def _wall(mesh, a, b, c, d, region):
    """a=bottom-left b=bottom-right c=top-right d=top-left, CCW from outside."""
    uv = [_region_uv(region, 0, 1), _region_uv(region, 1, 1), _region_uv(region, 1, 0), _region_uv(region, 0, 0)]
    mesh.quad([a, b, c, d], uv)


def _body(mesh):
    hb, ht, hd = W_BOTTOM / 2, W_TOP / 2, DEPTH / 2
    # outer corners
    b = [(-hb, 0, hd), (hb, 0, hd), (hb, 0, -hd), (-hb, 0, -hd)]
    t = [(-ht, HEIGHT, hd), (ht, HEIGHT, hd), (ht, HEIGHT, -hd), (-ht, HEIGHT, -hd)]
    _wall(mesh, b[0], b[1], t[1], t[0], R_BODY)  # front
    _wall(mesh, b[2], b[3], t[3], t[2], R_BODY)  # back
    _wall(mesh, b[1], b[2], t[2], t[1], R_BODY)  # right
    _wall(mesh, b[3], b[0], t[0], t[3], R_BODY)  # left
    uv = [_region_uv(R_INTERIOR, s, t_) for s, t_ in ((0, 0), (1, 0), (1, 1), (0, 1))]
    mesh.quad([b[3], b[2], b[1], b[0]], uv)  # bottom

    # inner walls (facing inward) and floor of the opening
    it = [(x - math.copysign(RIM, x), y, z - math.copysign(RIM, z)) for x, y, z in t]
    ib = [(x, HEIGHT - INNER_DEPTH, z) for x, y, z in it]
    for i in range(4):
        j = (i + 1) % 4
        _wall(mesh, ib[j], ib[i], it[i], it[j], R_INTERIOR)
    mesh.quad([ib[0], ib[1], ib[2], ib[3]], uv)

    # rim ring between outer and inner top edges
    for i in range(4):
        j = (i + 1) % 4
        rim_uv = [_region_uv(R_BODY, s, 0.02) for s in (0, 1, 1, 0)]
        mesh.quad([t[i], t[j], it[j], it[i]], rim_uv, (0.0, 1.0, 0.0))


def _star_points(cx, cy, r_out, r_in, n=5):
    pts = []
    for i in range(n * 2):
        a = math.pi / 2 + i * math.pi / n
        r = r_out if i % 2 == 0 else r_in
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def _star(mesh, front=True):
    zf = DEPTH / 2 + 0.028
    zb = DEPTH / 2 + 0.002
    sgn = 1 if front else -1
    pts = _star_points(0.0, 0.47, 0.22, 0.092)
    cx, cy = 0.0, 0.47
    n_face = (0.0, 0.0, float(sgn))

    def P(x, y, z):
        return (x * sgn, y, z * sgn)

    def suv(x, y):
        return _region_uv(R_STAR, 0.5 + (x - cx) / 0.5, 0.5 - (y - cy) / 0.5)

    center = (P(cx, cy, zf), suv(cx, cy), n_face)
    for i in range(len(pts)):
        a, b = pts[i], pts[(i + 1) % len(pts)]
        mesh.tri(center, (P(a[0], a[1], zf), suv(*a), n_face), (P(b[0], b[1], zf), suv(*b), n_face))
        # extruded side
        q = [P(a[0], a[1], zb), P(b[0], b[1], zb), P(b[0], b[1], zf), P(a[0], a[1], zf)]
        uvs = [_region_uv(R_STAR, 0.5, 0.5)] * 4
        mesh.quad(q, uvs)


def _handle(mesh, z):
    segs, sides = 14, 6
    rad = 0.022
    span = 0.19
    rise = 0.30
    base_y = HEIGHT - 0.06

    def center(t):
        a = math.pi * t
        return (-span * math.cos(a), base_y + rise * math.sin(a), z)

    rings = []
    for i in range(segs + 1):
        t = i / segs
        c = center(t)
        c2 = center(min(1, t + 1e-3)) if t < 1 else center(t)
        c1 = center(max(0, t - 1e-3))
        tan = _norm(_sub(c2, c1))
        side = (0.0, 0.0, 1.0)
        up = _norm(_cross(side, tan))
        ring = []
        for k in range(sides):
            ang = 2 * math.pi * k / sides
            n = tuple(math.cos(ang) * up[m] + math.sin(ang) * side[m] for m in range(3))
            p = tuple(c[m] + rad * n[m] for m in range(3))
            ring.append((p, n))
        rings.append(ring)
    for i in range(segs):
        for k in range(sides):
            k2 = (k + 1) % sides
            a, b = rings[i][k], rings[i][k2]
            c, d = rings[i + 1][k2], rings[i + 1][k]
            uv = lambda s: _region_uv(R_HANDLE, s, 0.5)
            va = (a[0], uv(0.2), a[1])
            vb = (b[0], uv(0.4), b[1])
            vc = (c[0], uv(0.6), c[1])
            vd = (d[0], uv(0.8), d[1])
            mesh.tri(va, vc, vb)
            mesh.tri(va, vd, vc)


def build_bag():
    m = Mesh()
    _body(m)
    _star(m, True)
    _star(m, False)
    _handle(m, DEPTH / 2 - 0.035)
    _handle(m, -(DEPTH / 2 - 0.035))
    fixed = []
    for a, b, c in m.tris:
        g = _cross(_sub(b[0], a[0]), _sub(c[0], a[0]))
        n = tuple(a[2][i] + b[2][i] + c[2][i] for i in range(3))
        fixed.append((a, c, b) if sum(g[i] * n[i] for i in range(3)) < 0 else (a, b, c))
    m.tris = fixed
    return m


def make_atlas():
    from PIL import Image, ImageDraw

    S = ATLAS_SIZE
    img = Image.new("RGBA", (S, S))
    px = img.load()
    h = S // 2
    for y in range(h):
        t = y / (h - 1)
        base = tuple(int(ORANGE_TOP[i] + (ORANGE_BOTTOM[i] - ORANGE_TOP[i]) * t) for i in range(3))
        for x in range(h):
            # soft paper fold shading near the vertical edges
            edge = min(x, h - 1 - x) / (h / 2)
            shade = 0.9 + 0.1 * min(1.0, edge * 3)
            if 3 <= y <= 5:
                shade *= 1.12
            px[x, y] = tuple(min(255, int(c * shade)) for c in base) + (255,)
    d = ImageDraw.Draw(img)
    d.rectangle([h, 0, S - 1, h - 1], fill=STAR + (255,))
    d.rectangle([0, h, h - 1, S - 1], fill=HANDLE + (255,))
    d.rectangle([h, h, S - 1, S - 1], fill=INTERIOR + (255,))
    return img
