#!/usr/bin/env python3
"""Procedurally draws all of ShopBrew's original 2D art.

  assets/images/icon.png         48x48 HOME Menu icon (flat bag)
  assets/images/banner_flat.png  256x128 fallback banner (rendered bag)
  gfx/sprites/*.png + gfx/sprites.t3s  UI glyphs packed by tex3ds
"""
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "model"))

SS = 4
G = 32  # glyph size
W = (255, 255, 255, 255)


def canvas(size):
    img = Image.new("RGBA", (size * SS, size * SS), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img)


def S(*v):
    return [x * SS for x in v]


def down(img, size):
    return img.resize((size, size), Image.LANCZOS)


def star_pts(cx, cy, ro, ri, n=5, rot=-math.pi / 2):
    pts = []
    for i in range(n * 2):
        a = rot + i * math.pi / n
        r = ro if i % 2 == 0 else ri
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def draw_bag(d, x, y, w, h, body=(255, 140, 20, 255), star=W, handle=(255, 255, 255, 255), lw=None):
    lw = lw or max(1, int(w * 0.08))
    top = y + h * 0.32
    d.arc(S(x + w * 0.28, y, x + w * 0.72, y + h * 0.62), 180, 360, fill=handle, width=lw * SS)
    d.polygon([tuple(S(x + w * 0.08, top)), tuple(S(x + w * 0.92, top)), tuple(S(x + w * 0.86, y + h)), tuple(S(x + w * 0.14, y + h))], fill=body)
    d.polygon([tuple(S(*p)) for p in star_pts(x + w * 0.5, top + (y + h - top) * 0.5, w * 0.22, w * 0.09)], fill=star)


# ---------------------------------------------------------------- glyphs
def g_bag(d):
    draw_bag(d, 3, 2, 26, 28, body=W, star=(0, 0, 0, 0), handle=W, lw=3)


def g_search(d):
    d.ellipse(S(4, 4, 21, 21), outline=W, width=4 * SS)
    d.line(S(18, 18, 28, 28), fill=W, width=5 * SS)


def g_download(d):
    d.rectangle(S(13, 3, 19, 15), fill=W)
    d.polygon([tuple(S(6, 13)), tuple(S(26, 13)), tuple(S(16, 24))], fill=W)
    d.rounded_rectangle(S(4, 25, 28, 29), radius=2 * SS, fill=W)


def g_manage(d):
    d.rounded_rectangle(S(3, 4, 14, 14), radius=3 * SS, fill=W)
    d.rounded_rectangle(S(18, 4, 29, 14), radius=3 * SS, fill=W)
    d.rounded_rectangle(S(3, 18, 14, 28), radius=3 * SS, fill=W)
    d.rounded_rectangle(S(18, 18, 29, 28), radius=3 * SS, outline=W, width=3 * SS)


def g_settings(d):
    cx, cy = 16, 16
    for i in range(8):
        a = i * math.pi / 4
        x, y = cx + 11 * math.cos(a), cy + 11 * math.sin(a)
        d.ellipse(S(x - 3.5, y - 3.5, x + 3.5, y + 3.5), fill=W)
    d.ellipse(S(6, 6, 26, 26), fill=W)
    d.ellipse(S(12, 12, 20, 20), fill=(0, 0, 0, 0))


def g_back(d):
    d.line(S(8, 16, 26, 16), fill=W, width=4 * SS)
    d.polygon([tuple(S(4, 16)), tuple(S(14, 6)), tuple(S(14, 26))], fill=W)


def g_games(d):
    d.rounded_rectangle(S(2, 9, 30, 25), radius=7 * SS, fill=W)
    c = (0, 0, 0, 0)
    d.rectangle(S(7, 15.5, 13, 18.5), fill=c)
    d.rectangle(S(8.5, 14, 11.5, 20), fill=c)
    d.ellipse(S(20, 13, 23, 16), fill=c)
    d.ellipse(S(23, 17, 26, 20), fill=c)


def g_emulators(d):
    d.rounded_rectangle(S(7, 7, 25, 25), radius=3 * SS, fill=W)
    for i in range(4):
        o = 9 + i * 4.5
        for (a, b, c_, e) in ((o, 2, o + 2, 7), (o, 25, o + 2, 30), (2, o, 7, o + 2), (25, o, 30, o + 2)):
            d.rectangle(S(a, b, c_, e), fill=W)
    d.rectangle(S(12, 12, 20, 20), fill=(0, 0, 0, 0))


def g_utilities(d):
    d.line(S(8, 24, 20, 12), fill=W, width=5 * SS)
    d.ellipse(S(16, 3, 29, 16), fill=W)
    d.polygon([tuple(S(22, 4)), tuple(S(28, 10)), tuple(S(30, 2))], fill=(0, 0, 0, 0))
    d.ellipse(S(4, 21, 11, 28), fill=W)


def g_themes(d):
    d.ellipse(S(2, 4, 30, 28), fill=W)
    c = (0, 0, 0, 0)
    for (x, y) in ((9, 11), (16, 8), (23, 11), (24, 18)):
        d.ellipse(S(x - 2.5, y - 2.5, x + 2.5, y + 2.5), fill=c)
    d.ellipse(S(8, 17, 15, 24), fill=c)


def g_home(d):
    d.polygon([tuple(S(16, 3)), tuple(S(30, 16)), tuple(S(2, 16))], fill=W)
    d.rectangle(S(6, 15, 26, 29), fill=W)
    d.rectangle(S(13, 20, 19, 29), fill=(0, 0, 0, 0))


def g_folder(d):
    d.rounded_rectangle(S(2, 6, 14, 12), radius=2 * SS, fill=W)
    d.rounded_rectangle(S(2, 9, 30, 27), radius=3 * SS, fill=W)


def g_file(d):
    d.polygon([tuple(S(6, 2)), tuple(S(20, 2)), tuple(S(27, 9)), tuple(S(27, 30)), tuple(S(6, 30))], fill=W)
    d.polygon([tuple(S(20, 2)), tuple(S(20, 9)), tuple(S(27, 9))], fill=(0, 0, 0, 0))


def g_cia(d):
    d.polygon([tuple(S(16, 2)), tuple(S(29, 9)), tuple(S(16, 16)), tuple(S(3, 9))], fill=W)
    d.polygon([tuple(S(3, 11)), tuple(S(15, 18)), tuple(S(15, 30)), tuple(S(3, 23))], fill=W)
    d.polygon([tuple(S(29, 11)), tuple(S(17, 18)), tuple(S(17, 30)), tuple(S(29, 23))], fill=W)


def g_ticket(d):
    d.rounded_rectangle(S(2, 8, 30, 24), radius=2 * SS, fill=W)
    c = (0, 0, 0, 0)
    d.ellipse(S(-2, 13, 4, 19), fill=c)
    d.ellipse(S(28, 13, 34, 19), fill=c)
    for y in range(9, 24, 4):
        d.rectangle(S(21, y, 22.5, y + 2), fill=c)


def g_app(d):
    d.rounded_rectangle(S(3, 3, 29, 29), radius=7 * SS, fill=W)
    d.polygon([tuple(S(*p)) for p in star_pts(16, 17, 9, 3.8)], fill=(0, 0, 0, 0))


def g_sd(d):
    d.polygon([tuple(S(8, 2)), tuple(S(26, 2)), tuple(S(26, 30)), tuple(S(6, 30)), tuple(S(6, 8))], fill=W)
    for x in (11, 15, 19, 23):
        d.rectangle(S(x - 1, 4, x + 1, 10), fill=(0, 0, 0, 0))


def g_nand(d):
    g_emulators(d)
    d.rectangle(S(12, 12, 20, 20), fill=W)


def g_save(d):
    d.polygon([tuple(S(3, 3)), tuple(S(24, 3)), tuple(S(29, 8)), tuple(S(29, 29)), tuple(S(3, 29))], fill=W)
    c = (0, 0, 0, 0)
    d.rectangle(S(8, 3, 22, 11), fill=c)
    d.rectangle(S(17, 4, 20, 10), fill=W)
    d.rounded_rectangle(S(8, 17, 24, 29), radius=2 * SS, fill=c)


def g_qr(d):
    for (x, y) in ((3, 3), (19, 3), (3, 19)):
        d.rectangle(S(x, y, x + 10, y + 10), outline=W, width=3 * SS)
        d.rectangle(S(x + 3.5, y + 3.5, x + 6.5, y + 6.5), fill=W)
    for (x, y) in ((19, 19), (25, 19), (22, 23), (19, 26), (26, 26)):
        d.rectangle(S(x, y, x + 3.5, y + 3.5), fill=W)


def g_url(d):
    d.ellipse(S(3, 3, 29, 29), outline=W, width=3 * SS)
    d.ellipse(S(10, 3, 22, 29), outline=W, width=2 * SS)
    d.line(S(3, 16, 29, 16), fill=W, width=2 * SS)
    d.line(S(16, 3, 16, 29), fill=W, width=2 * SS)


def g_network(d):
    for r, w in ((14, 3), (9.5, 3), (5, 3)):
        d.arc(S(16 - r, 24 - r, 16 + r, 24 + r), 220, 320, fill=W, width=w * SS)
    d.ellipse(S(13.5, 23, 18.5, 28), fill=W)


def g_pending(d):
    d.polygon([tuple(S(7, 3)), tuple(S(25, 3)), tuple(S(16, 16))], fill=W)
    d.polygon([tuple(S(16, 16)), tuple(S(25, 29)), tuple(S(7, 29))], outline=W, width=3 * SS)
    d.rectangle(S(5, 2, 27, 4), fill=W)
    d.rectangle(S(5, 28, 27, 30), fill=W)


def g_titles(d):
    for x in (3, 18):
        for y in (3, 18):
            d.rounded_rectangle(S(x, y, x + 11, y + 11), radius=3 * SS, fill=W)


def g_check(d):
    d.line(S(5, 17, 13, 25), fill=W, width=5 * SS)
    d.line(S(12, 25, 27, 8), fill=W, width=5 * SS)


def g_cross(d):
    d.line(S(7, 7, 25, 25), fill=W, width=5 * SS)
    d.line(S(25, 7, 7, 25), fill=W, width=5 * SS)


def g_trash(d):
    d.rounded_rectangle(S(4, 6, 28, 9), radius=1 * SS, fill=W)
    d.rectangle(S(12, 3, 20, 6), fill=W)
    d.polygon([tuple(S(6, 11)), tuple(S(26, 11)), tuple(S(24, 30)), tuple(S(8, 30))], fill=W)
    for x in (12, 16, 20):
        d.rectangle(S(x - 1, 14, x + 1, 27), fill=(0, 0, 0, 0))


def g_info(d):
    d.ellipse(S(2, 2, 30, 30), fill=W)
    c = (0, 0, 0, 0)
    d.ellipse(S(14, 7, 18, 11), fill=c)
    d.rounded_rectangle(S(14, 13, 18, 25), radius=1 * SS, fill=c)


def g_star(d):
    d.polygon([tuple(S(*p)) for p in star_pts(16, 17, 15, 6.3)], fill=W)


def g_play(d):
    d.polygon([tuple(S(8, 4)), tuple(S(28, 16)), tuple(S(8, 28))], fill=W)


def g_pause(d):
    d.rounded_rectangle(S(7, 5, 13, 27), radius=2 * SS, fill=W)
    d.rounded_rectangle(S(19, 5, 25, 27), radius=2 * SS, fill=W)


def g_update(d):
    d.arc(S(4, 4, 28, 28), 200, 340, fill=W, width=4 * SS)
    d.arc(S(4, 4, 28, 28), 20, 160, fill=W, width=4 * SS)
    d.polygon([tuple(S(22, 2)), tuple(S(29, 10)), tuple(S(20, 12))], fill=W)
    d.polygon([tuple(S(10, 30)), tuple(S(3, 22)), tuple(S(12, 20))], fill=W)


def g_music(d):
    d.rectangle(S(12, 4, 15, 24), fill=W)
    d.polygon([tuple(S(12, 4)), tuple(S(26, 2)), tuple(S(26, 8)), tuple(S(15, 10))], fill=W)
    d.rectangle(S(23, 2, 26, 21), fill=W)
    d.ellipse(S(5, 20, 15, 28), fill=W)
    d.ellipse(S(16, 17, 26, 25), fill=W)


def g_sort(d):
    for i, w in enumerate((24, 17, 10)):
        d.rounded_rectangle(S(4, 6 + i * 8, 4 + w, 10 + i * 8), radius=2 * SS, fill=W)


def g_select(d):
    d.rounded_rectangle(S(3, 3, 29, 29), radius=6 * SS, outline=W, width=3 * SS)
    d.line(S(9, 16, 14, 21), fill=W, width=4 * SS)
    d.line(S(13, 21, 23, 10), fill=W, width=4 * SS)


def g_plus(d):
    d.rounded_rectangle(S(13, 4, 19, 28), radius=2 * SS, fill=W)
    d.rounded_rectangle(S(4, 13, 28, 19), radius=2 * SS, fill=W)


def g_up(d):
    d.polygon([tuple(S(16, 5)), tuple(S(28, 20)), tuple(S(4, 20))], fill=W)


def g_down(d):
    d.polygon([tuple(S(16, 27)), tuple(S(28, 12)), tuple(S(4, 12))], fill=W)


def g_cart(d):
    d.polygon([tuple(S(5, 3)), tuple(S(27, 3)), tuple(S(27, 29)), tuple(S(5, 29))], fill=W)
    d.rectangle(S(9, 7, 23, 18), fill=(0, 0, 0, 0))
    d.rectangle(S(9, 22, 23, 25), fill=(0, 0, 0, 0))


def g_tool(d):
    g_utilities(d)


def g_shield(d):
    d.polygon([tuple(S(16, 2)), tuple(S(28, 7)), tuple(S(26, 20)), tuple(S(16, 30)), tuple(S(6, 20)), tuple(S(4, 7))], fill=W)
    d.rectangle(S(14.5, 8, 17.5, 19), fill=(0, 0, 0, 0))
    d.ellipse(S(14.5, 21, 17.5, 24), fill=(0, 0, 0, 0))


def g_camera(d):
    d.rounded_rectangle(S(2, 8, 30, 28), radius=4 * SS, fill=W)
    d.rectangle(S(10, 4, 22, 9), fill=W)
    d.ellipse(S(9, 11, 23, 25), fill=(0, 0, 0, 0))
    d.ellipse(S(12.5, 14.5, 19.5, 21.5), fill=W)


def g_paste(d):
    d.rounded_rectangle(S(5, 5, 27, 30), radius=3 * SS, fill=W)
    d.rounded_rectangle(S(11, 2, 21, 8), radius=2 * SS, fill=W)
    d.rectangle(S(9, 12, 23, 26), fill=(0, 0, 0, 0))


def g_copy(d):
    d.rounded_rectangle(S(3, 3, 20, 22), radius=3 * SS, outline=W, width=3 * SS)
    d.rounded_rectangle(S(11, 10, 29, 29), radius=3 * SS, fill=W)


def g_rename(d):
    d.polygon([tuple(S(22, 3)), tuple(S(29, 10)), tuple(S(11, 28)), tuple(S(4, 28)), tuple(S(4, 21))], fill=W)


def g_lock(d):
    d.arc(S(8, 3, 24, 19), 180, 360, fill=W, width=4 * SS)
    d.rectangle(S(8, 10, 10, 15), fill=W)
    d.rectangle(S(22, 10, 24, 15), fill=W)
    d.rounded_rectangle(S(5, 14, 27, 30), radius=3 * SS, fill=W)


GLYPHS = [(n[2:], f) for n, f in sorted(globals().items()) if n.startswith("g_") and callable(f)]


def make_glyphs(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    names = []
    for name, fn in GLYPHS:
        img, d = canvas(G)
        fn(d)
        down(img, G).save(os.path.join(out_dir, name + ".png"))
        names.append(name)
    return names


def make_shadow_blob(out_dir):
    """Soft radial blob used for tile shadows and the bag's ground shadow."""
    s = 64
    img = Image.new("L", (s, s), 0)
    d = ImageDraw.Draw(img)
    d.ellipse((8, 8, s - 8, s - 8), fill=255)
    img = img.filter(ImageFilter.GaussianBlur(7))
    out = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    out.putalpha(img)
    out.save(os.path.join(out_dir, "blob.png"))


def make_icon(path):
    s = 48
    img, d = canvas(s)
    d.rounded_rectangle(S(1, 1, 47, 47), radius=10 * SS, fill=(255, 250, 240, 255))
    d.rounded_rectangle(S(1, 30, 47, 47), radius=10 * SS, fill=(255, 226, 190, 255))
    d.rectangle(S(1, 30, 47, 36), fill=(255, 226, 190, 255))
    draw_bag(d, 8, 5, 32, 38, body=(255, 132, 10, 255), star=W, handle=(230, 110, 0, 255), lw=3)
    down(img, s).save(path)


def make_flat_banner(path):
    import render

    img = Image.new("RGBA", (256, 128), (0, 0, 0, 0))
    bag = render.render_bag(110, 110, scale=70)
    img.alpha_composite(bag, (8, 10))
    d = ImageDraw.Draw(img)
    font = ImageFont.load_default(size=25)
    d.text((116, 46), "ShopBrew", font=font, fill=(255, 255, 255, 255), stroke_width=4, stroke_fill=(235, 100, 0, 255))
    img.save(path)


def main():
    images = os.path.join(ROOT, "assets", "images")
    os.makedirs(images, exist_ok=True)
    make_icon(os.path.join(images, "icon.png"))
    make_flat_banner(os.path.join(images, "banner_flat.png"))

    sprite_dir = os.path.join(ROOT, "gfx", "sprites")
    names = make_glyphs(sprite_dir)
    make_shadow_blob(sprite_dir)
    names.append("blob")
    with open(os.path.join(ROOT, "gfx", "sprites.t3s"), "w") as f:
        f.write("--atlas -f rgba8888 -z auto\n")
        for n in names:
            f.write("sprites/%s.png\n" % n)
    print("glyphs:", len(names))


if __name__ == "__main__":
    main()
