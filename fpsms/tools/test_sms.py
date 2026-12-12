#!/usr/bin/env python3
"""Tests de fpsms avec la maquette FAT. Prérequis : sh test/build_host.sh. Usage : python3 tools/test_sms.py"""
import os, shutil, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
CARD = "/tmp/smscard_t"; SH = "/tmp/sms_t"
def fresh():
    shutil.rmtree(CARD, ignore_errors=True); os.makedirs(CARD + "/sms"); shutil.rmtree(SH, ignore_errors=True); os.makedirs(SH)
    subprocess.run([sys.executable, HERE + "/mksmsrom.py", CARD + "/sms/TEST.SMS"], check=True, capture_output=True)
    subprocess.run([sys.executable, HERE + "/mksmsrom.py", CARD + "/sms/TESTGG.GG", "--gg"], check=True, capture_output=True)
def run(script, w=240, h=320, rom=None):
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1")
    if rom: env["SM_ROM"] = rom
    r = subprocess.run(["./test_sms_asan", CARD, script, SH, str(w), str(h)], capture_output=True, text=True, timeout=300, env=env, cwd=os.path.join(HERE, ".."))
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

print("Master System")
fresh()
check("sélecteur + lancement sans plantage", run("press:DOWN press:OK wait:600 snap:a down:OK wait:300 snap:b up:OK wait:300 snap:c"))
w, h, a = shot("a"); _, _, b = shot("b"); _, _, c = shot("c")
bb = bbox(a, w, h)
check("256x192 ajusté à la largeur : %s" % (bb,), bb and bb[2] - bb[0] >= 238 and abs((bb[3] - bb[1] + 1) - 180) <= 1)
c0 = [i for i, v in enumerate(a) if v == 0 and bb[1] < i // w < bb[3]]
check("bouton 1 : la couleur 0 change pendant l'appui (%d pixels)" % len(c0), c0 and all(b[i] != 0 for i in c0))
check("bouton 1 relâché : retour à l'image d'origine", a == c)

print("Game Gear")
check("lancement", run("press:DOWN press:DOWN press:OK wait:600 snap:g_fit press:HASH wait:200 snap:g_1 down:OK wait:200 snap:g_a"))
w, h, g = shot("g_fit"); bb = bbox(g, w, h)
check("160x144 zoom 1,5 : %s" % (bb,), bb and bb[2] - bb[0] + 1 == 240 and bb[3] - bb[1] + 1 == 216)
w, h, g = shot("g_1"); bb = bbox(g, w, h)
check("pixels 1:1 : 160x144 centrés : %s" % (bb,), bb and bb[2] - bb[0] + 1 == 160 and bb[3] - bb[1] + 1 == 144)

print("Menu et états")
fresh()
script = "press:DOWN press:OK wait:300 down:OK wait:100 %s %s %s %s %s press:OK %s wait:300 snap:s1 %s %s %s %s %s %s press:OK wait:300 snap:s2" % (S, D, D, D, D, S, S, D, D, D, D, D)
check("sauver puis charger un état sans plantage", run(script))
files = sorted(os.listdir(CARD + "/sms"))
check("fichier d'état créé et non vide : %s" % files, os.path.exists(CARD + "/sms/TEST.STA") and os.path.getsize(CARD + "/sms/TEST.STA") > 1000)

print("ROM invalides")
fresh()
open(CARD + "/sms/RANDOM.SMS", "wb").write(os.urandom(5000)); open(CARD + "/sms/TINY.SMS", "wb").write(b"x" * 300)
check("ROM aléatoire : pas de plantage", run("wait:600 snap:x", rom="/sms/RANDOM.SMS"))
check("ROM trop petite : message, pas de plantage", run("snap:x", rom="/sms/TINY.SMS") and run("snap:x", rom="/sms/NOPE.SMS"))

print("Petits écrans")
for w, h in ((128, 160), (176, 220), (128, 128), (320, 480)):
    fresh(); check("%dx%d" % (w, h), run("press:DOWN press:OK wait:300 %s press:DOWN snap:m %s" % (S, S), w, h))
print("TOUT OK" if ok else "ÉCHECS"); sys.exit(0 if ok else 1)
