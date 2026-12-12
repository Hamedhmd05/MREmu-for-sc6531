#!/usr/bin/env python3
"""test_img.py - compare les décodeurs PNG/GIF/BMP de mreimg.c avec Pillow (pixel par pixel, en RGB565)."""
import os, struct, subprocess, sys, tempfile
from PIL import Image, ImageDraw
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
os.chdir(ROOT)
subprocess.check_call(["gcc", "-std=gnu99", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", "-Wall", "-Wextra",
                       "-Isrc", "-o", "imgtest", "test/imgtest.c", "src/mreimg.c", "src/zinf.c"])
tmp = tempfile.mkdtemp()
fails = 0

def make():
    im = Image.new("RGB", (37, 23))          # largeur impaire : teste le remplissage des lignes (BMP) et les profondeurs faibles
    for y in range(23):
        for x in range(37): im.putpixel((x, y), (x * 6, y * 10, (x * y) & 255))
    ImageDraw.Draw(im).rectangle((2, 2, 9, 9), fill=(255, 0, 0))
    ImageDraw.Draw(im).rectangle((20, 5, 30, 15), fill=(255, 0, 255))     # proche de la couleur de transparence (F81F)
    out = {}
    out["rgb.png"] = (im, None)
    out["rgba.png"] = (im.convert("RGBA"), None)
    a = im.convert("RGBA")
    for y in range(23):
        for x in range(18, 37): a.putpixel((x, y), (0, 0, 0, 0))
    out["rgba_half.png"] = (a, None)
    out["gray.png"] = (im.convert("L"), None)
    out["bw.png"] = (im.convert("1"), None)
    out["pal4.png"] = (im.convert("P", palette=Image.ADAPTIVE, colors=16), None)
    p = im.convert("P", palette=Image.ADAPTIVE, colors=200)
    out["pal8.png"] = (p, None)
    out["pal_trans.png"] = (p, {"transparency": 0})
    out["rgb.bmp"] = (im, None)
    out["pal8.bmp"] = (p, None)
    out["pal4.bmp"] = (im.convert("P", palette=Image.ADAPTIVE, colors=16), {"bits": 4}) if False else (im.convert("P", palette=Image.ADAPTIVE, colors=16), None)
    out["pal.gif"] = (p, None)
    out["pal_il.gif"] = (p, {"interlace": True})
    out["pal_t.gif"] = (p, {"transparency": 0})
    return out

def to565(px):
    r, g, b = px[:3]
    c = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
    return 0xF81E if c == 0xF81F else c

for name, (im, kw) in make().items():
    path = os.path.join(tmp, name)
    im.save(path, **(kw or {}))
    outp = path + ".raw"
    r = subprocess.run(["./imgtest", path, outp], capture_output=True, text=True)
    if r.returncode != 0:
        print("  [ÉCHEC] %-16s décodage : %s %s" % (name, r.stdout.strip(), r.stderr.strip()[:200])); fails += 1; continue
    d = open(outp, "rb").read()
    w, h, tr = struct.unpack_from("<iii", d, 0)
    ref = Image.open(path).convert("RGBA")
    bad = 0
    for y in range(h):
        for x in range(w):
            got = struct.unpack_from("<H", d, 12 + 2 * (y * w + x))[0]
            p = ref.getpixel((x, y))
            exp = 0xF81F if p[3] < 128 else to565(p)
            if got != exp: bad += 1
    ok = (w, h) == im.size and bad == 0
    print("  [%s] %-16s %dx%d, %d pixel(s) faux, transparence=%d" % ("OK" if ok else "ÉCHEC", name, w, h, bad, tr))
    fails += 0 if ok else 1
sys.exit(1 if fails else 0)
