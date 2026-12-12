#!/usr/bin/env python3
"""Tests de fplynx avec la maquette FAT. Prérequis : sh test/build_host.sh. Usage : python3 tools/test_lynx.py"""
import os, shutil, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
CARD = "/tmp/lxcard_t"; SH = "/tmp/lxs_t"
def fresh():
    shutil.rmtree(CARD, ignore_errors=True); os.makedirs(CARD + "/lynx"); shutil.rmtree(SH, ignore_errors=True); os.makedirs(SH)
    subprocess.run([sys.executable, HERE + "/mkhomebrew.py", CARD + "/lynx/TEST.O"], check=True, capture_output=True)
def run(script, w=240, h=320, rom=None):
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1")
    if rom: env["LX_ROM"] = rom
    r = subprocess.run(["./test_lynx_asan", CARD, script, SH, str(w), str(h)], capture_output=True, text=True, timeout=300, env=env, cwd=os.path.join(HERE, ".."))
    if r.returncode: print((r.stdout + r.stderr)[-1000:])
    return r.returncode == 0
def shot(n):
    d = open("%s/%s.raw" % (SH, n), "rb").read(); w, h = struct.unpack_from("<ii", d, 0)
    return w, h, struct.unpack_from("<%dH" % (w * h), d, 8)
def bbox(px, w, h):
    xs = [i % w for i, v in enumerate(px) if v]; ys = [i // w for i, v in enumerate(px) if v]
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None
ok = True
def check(label, cond):
    global ok; ok &= bool(cond); print("  [%s] %s" % ("OK" if cond else "ÉCHEC", label))
D, S = "press:DOWN", "press:RSOFT"

print("Sélecteur et affichage")
fresh()
check("lancement sans plantage", run("press:DOWN press:OK wait:400 snap:a down:OK wait:300 snap:b up:OK wait:200 snap:c"))
w, h, a = shot("a"); _, _, b = shot("b"); _, _, c = shot("c")
bb = bbox(a, w, h)
check("image ajustée à la largeur (240 px) et centrée : %s" % (bb,), bb and bb[2] - bb[0] >= 230)
black = [i for i, v in enumerate(a) if v == 0 and bb[1] < i // w < bb[3] and bb[0] < i % w < bb[2]]
check("bouton A : la couleur 0 change pendant l'appui (%d pixels)" % len(black), black and all(b[i] != 0 for i in black))
check("bouton A relâché : retour à l'image d'origine", a == c)

print("Rotation, 1:1, états")
fresh()
check("menu sans plantage", run("press:DOWN press:OK wait:300 %s %s %s press:OK press:OK %s wait:300 snap:rot press:HASH wait:200 snap:one" % (S, D, D, S)))
w, h, r = shot("rot"); bb = bbox(r, w, h)
check("rotation 90° : image en portrait (%s)" % (bb,), bb and (bb[3] - bb[1]) > (bb[2] - bb[0]) * 1.4)
w, h, o = shot("one"); bb = bbox(o, w, h)
check("pixels 1:1 : 102 x 160 centrés (%s)" % (bb,), bb and bb[2] - bb[0] + 1 == 102 and bb[3] - bb[1] + 1 == 160)
fresh()
check("sauver / charger un état", run("press:DOWN press:OK wait:300 " + S + " " + " ".join([D] * 5) + " press:OK " + S + " wait:100 down:OK wait:200 up:OK " + S + " " + " ".join([D] * 6) + " press:OK wait:300 snap:loaded"))
check("fichier d'état créé : %s" % sorted(os.listdir(CARD + "/lynx")), os.path.exists(CARD + "/lynx/TEST.STA"))

print("ROM invalides")
fresh()
open(CARD + "/lynx/FAKE.LNX", "wb").write(os.urandom(3000))
check("ROM inconnue : message, pas de plantage", run("snap:x", rom="/lynx/FAKE.LNX") and run("snap:x", rom="/lynx/NOPE.LNX"))

print("Petits écrans")
for w, h in ((128, 160), (176, 220), (128, 128), (320, 480)):
    fresh(); check("%dx%d" % (w, h), run("press:DOWN press:OK wait:300 %s press:DOWN snap:m %s" % (S, S), w, h))
print("TOUT OK" if ok else "ÉCHECS"); sys.exit(0 if ok else 1)
