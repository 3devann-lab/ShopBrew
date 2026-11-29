#!/usr/bin/env python3
"""Tiny software rasterizer for the bag: previews, the flat fallback banner
and README screenshots. Pure Python + Pillow so it runs anywhere."""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bagmesh  # noqa: E402


def _rot_y(p, a):
    c, s = math.cos(a), math.sin(a)
    return (p[0] * c + p[2] * s, p[1], -p[0] * s + p[2] * c)


def _rot_x(p, a):
    c, s = math.cos(a), math.sin(a)
    return (p[0], p[1] * c - p[2] * s, p[1] * s + p[2] * c)


def render_bag(width, height, yaw=0.45, pitch=0.18, scale=None, center=(0.5, 0.55), bg=(0, 0, 0, 0), ss=2):
    from PIL import Image

    W, H = width * ss, height * ss
    mesh = bagmesh.build_bag()
    atlas = bagmesh.make_atlas().convert("RGBA")
    apx = atlas.load()
    A = atlas.size[0]
    img = Image.new("RGBA", (W, H), bg)
    px = img.load()
    zbuf = [[-1e9] * W for _ in range(H)]
    scale = (scale or min(width, height) * 0.62) * ss
    light = (0.35, 0.55, 0.75)
    ll = math.sqrt(sum(c * c for c in light))
    light = tuple(c / ll for c in light)
    cx, cy = W * center[0], H * center[1]

    def tf(p):
        q = (p[0], p[1] - 0.6, p[2])
        q = _rot_x(_rot_y(q, yaw), pitch)
        persp = 1.0 / (1.0 - q[2] * 0.18)
        return (cx + q[0] * scale * persp, cy - q[1] * scale * persp, q[2])

    for tri in mesh.tris:
        pts = [tf(v[0]) for v in tri]
        area = (pts[1][0] - pts[0][0]) * (pts[2][1] - pts[0][1]) - (pts[2][0] - pts[0][0]) * (pts[1][1] - pts[0][1])
        if area >= 0:
            continue
        ns = [_rot_x(_rot_y(v[2], yaw), pitch) for v in tri]
        uvs = [v[1] for v in tri]
        minx, maxx = max(0, int(min(p[0] for p in pts))), min(W - 1, int(max(p[0] for p in pts)) + 1)
        miny, maxy = max(0, int(min(p[1] for p in pts))), min(H - 1, int(max(p[1] for p in pts)) + 1)
        (x0, y0, _), (x1, y1, _), (x2, y2, _) = pts
        for y in range(miny, maxy + 1):
            for x in range(minx, maxx + 1):
                fx, fy = x + 0.5, y + 0.5
                w0 = ((x1 - fx) * (y2 - fy) - (x2 - fx) * (y1 - fy)) / area
                w1 = ((x2 - fx) * (y0 - fy) - (x0 - fx) * (y2 - fy)) / area
                w2 = 1 - w0 - w1
                if w0 < 0 or w1 < 0 or w2 < 0:
                    continue
                z = w0 * pts[0][2] + w1 * pts[1][2] + w2 * pts[2][2]
                if z <= zbuf[y][x]:
                    continue
                zbuf[y][x] = z
                u = w0 * uvs[0][0] + w1 * uvs[1][0] + w2 * uvs[2][0]
                v = w0 * uvs[0][1] + w1 * uvs[1][1] + w2 * uvs[2][1]
                tc = apx[min(A - 1, max(0, int(u * A))), min(A - 1, max(0, int(v * A)))]
                n = [w0 * ns[0][i] + w1 * ns[1][i] + w2 * ns[2][i] for i in range(3)]
                nl = math.sqrt(sum(c * c for c in n)) or 1
                n = [c / nl for c in n]
                d = max(0.0, sum(n[i] * light[i] for i in range(3)))
                hv = (light[0], light[1], light[2] + 1)
                hl = math.sqrt(sum(c * c for c in hv))
                spec = max(0.0, sum(n[i] * hv[i] / hl for i in range(3))) ** 24 * 0.35
                k = 0.45 + 0.65 * d
                px[x, y] = tuple(min(255, int(tc[i] * k + 255 * spec)) for i in range(3)) + (255,)
    return img.resize((width, height), Image.LANCZOS)


def main():
    from PIL import Image

    out = sys.argv[1] if len(sys.argv) > 1 else "bag_preview.png"
    render_bag(256, 256, scale=150).save(out)


if __name__ == "__main__":
    main()
