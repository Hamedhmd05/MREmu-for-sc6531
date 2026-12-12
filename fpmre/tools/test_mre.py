#!/usr/bin/env python3
"""Tests de fpmre sur PC. Prérequis : sh test/build_host.sh. Usage : python3 tools/test_mre.py
1) chargeur sur des .vxp synthétiques (ADS, ADS compressé, GCC + relocations)  2) interface et runtime avec une fausse appli en C."""
import os, random, shutil, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, "..")
CARD = "/tmp/mrecard_t"; SH = "/tmp/mre_t"; VX = "/tmp/vxps_t"
ok = True
def check(label, cond):
    global ok; ok &= bool(cond); print("  [%s] %s" % ("OK" if cond else "ÉCHEC", label))
def fresh():
    shutil.rmtree(CARD, ignore_errors=True); os.makedirs(CARD + "/mre"); shutil.rmtree(SH, ignore_errors=True); os.makedirs(SH)
    shutil.copy(VX + "/ads_plain.vxp", CARD + "/mre/APP.VXP")
    os.makedirs(CARD + "/fpdoom/fpmre/APP"); open(CARD + "/fpdoom/fpmre/APP/cookie.mrp", "wb").write(b"MRPG" + bytes(60))
def run(script, w=240, h=320, hostapp=True):
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1")
    if hostapp: env["MRE_HOSTAPP"] = "1"
    r = subprocess.run(["./test_mre_asan", CARD, script, SH, str(w), str(h)], capture_output=True, text=True, timeout=300, env=env, cwd=ROOT)
    if r.returncode: print((r.stdout + r.stderr)[-1200:])
    return r.returncode == 0
def shot(n):
    d = open("%s/%s.raw" % (SH, n), "rb").read(); w, h = struct.unpack_from("<ii", d, 0)
    return w, h, struct.unpack_from("<%dH" % (w * h), d, 8)
def count(px, c): return sum(1 for v in px if v == c)
def bbox(px, w, c):
    xs = [i % w for i, v in enumerate(px) if v == c]; ys = [i // w for i, v in enumerate(px) if v == c]
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None

print("Chargeur")
subprocess.run([sys.executable, HERE + "/mkvxp.py", VX], check=True, capture_output=True)
out = subprocess.run(["./selftest", VX + "/ads_plain.vxp", VX + "/ads_zip.vxp", VX + "/gcc_reloc.vxp"], capture_output=True, text=True, cwd=ROOT).stdout
check("ADS non compressé : code copié au début de la région", "ads_plain.vxp: entry_off=0 " in out and "w0=e28f80c8" in out)
check("ADS compressé (zlib) : même code après décompression", "ads_zip.vxp: entry_off=0 " in out and out.count("w0=e28f80c8") == 2 and "ads_zip.vxp: rw_copy=octet 5 = 5" in out)
check("ADS : données RW recopiées, disposition [code][0x80][données][tas]", "ads_plain.vxp: rw_copy=octet 5 = 5" in out and "data_base=0x1c0 heap=0x200..0xa00" in out)
check("GCC : relocations R_ARM_RELATIVE / ABS32 / GLOB_DAT", "reloc: rel=ok abs=ok glob=00000000 weak=00000000 gd=00000000" in out and "gcc_reloc.vxp: name=GccReloc ads=0" in out)
bad = subprocess.run(["./selftest", "/etc/passwd"], capture_output=True, text=True, cwd=ROOT).stdout
check("ressources (format MREmu : nom, offset relatif, taille) : 2 trouvées, l'entrée hors fichier ignorée",
      "ads_zip.vxp: res=2 Logo.PNG:14:89 data.bin:40:00" in out.replace(VX + "/", ""))
check("fichier qui n'est pas un .vxp : refusé proprement", "parse:" in bad)

print("Correction de pointeurs d'extension .mrp")
try:
    subprocess.check_call(["gcc", "-O1", "-w", "-fsanitize=address,undefined", "-Isrc", "-o", "/tmp/fixtest_t", "test/fixtest.c", "src/mrefix.c"], cwd=ROOT)
    out = subprocess.run(["/tmp/fixtest_t"], capture_output=True, text=True).stdout
    check("pointeurs 0x8xxxx relocalisés (r0 et table r9), le reste intact : %s" % out.strip().splitlines()[-1], out.strip().endswith("OK"))
except Exception as ex:
    check("fixtest : %s" % ex, False)

print("Icônes des applis")
fresh()
for g in ("Snake_2017_3MB.vxp", "Tetris_1.0.7_2018_TnB_Nok_225_PR3_Trial-1.vxp"):
    src = os.path.join(os.environ.get("FPMRE_AXF", "/home/claude/w/axf"), g)
    if os.path.exists(src): shutil.copy(src, CARD + "/mre/" + g.split("_")[0] + ".vxp")
if os.path.exists(CARD + "/mre/Snake.vxp"):
    run("wait:100 snap:ic0 press:LSOFT wait:50 press:DOWN press:DOWN press:DOWN press:DOWN press:OK wait:4000 press:OK wait:100 snap:ic1 press:LSOFT wait:50 press:DOWN press:DOWN press:DOWN press:DOWN press:OK wait:500 snap:ic2", hostapp=False)
    w, h, i0 = shot("ic0"); _, _, i1 = shot("ic1")
    def colors(px, x0, x1, y0, y1): return len(set(px[y * w + x] for y in range(y0, y1) for x in range(x0, x1)))
    c0 = colors(i0, 0, 44, 20, 160); c1 = colors(i1, 0, 44, 20, 160)
    check("« Scan icons » : les icônes des .vxp apparaissent dans la liste (%d -> %d couleurs dans la colonne des icônes)" % (c0, c1), c1 > c0 + 20)
    check("cache d'icônes écrit sur la carte (%s)" % sorted(os.listdir(CARD + "/mre/icons")) if os.path.isdir(CARD + "/mre/icons") else "cache d'icônes écrit sur la carte", os.path.isdir(CARD + "/mre/icons") and len([x for x in os.listdir(CARD + "/mre/icons") if x.endswith(".ico")]) >= 2)
else:
    print("  (applis de test absentes : test des icônes ignoré)")

print("Interface et runtime (fausse appli)")
fresh()
check("sélecteur, info, lancement, touches, menu, sortie sans plantage ni fuite",
      run("snap:picker press:DOWN press:OK wait:200 snap:info press:OK wait:300 snap:run0 wait:700 snap:run1 press:RIGHT wait:100 press:RIGHT wait:100 press:DOWN wait:100 press:OK wait:100 snap:run2 press:DIAL snap:menu press:RSOFT wait:100 press:RSOFT wait:200 snap:closed press:OK"))
w, h, r0 = shot("run0"); _, _, r1 = shot("run1"); _, _, r2 = shot("run2")
check("fond bleu de l'appli affiché (%d px)" % count(r0, 0x001F), count(r0, 0x001F) > 20000)
check("mémoire de l'appli (malloc/free/realloc/NULL) : « MEM OK » en vert, pas « MEM FAIL » en rouge", count(r0[:w * 60], 0x07E0) > 40 and bbox(r0[:w * 60], w, 0xF800) is None)
sq = "".join("V" if r0[130 * w + 8 + i * 8 + 3] == 0x07E0 else "R" if r0[130 * w + 8 + i * 8 + 3] == 0xF800 else "?" for i in range(27))
check("sélecteurs de fichiers (vm_selector_run, dossier, annulation, parcours) : callback différé", subprocess.run(["./exttest"], capture_output=True, text=True, cwd=ROOT).stdout.strip() == "exttest: ok")
check("API fichiers/dossiers/parcours/UCS-2/UTF-8/lecteurs/SIM/blt (27 tests de la fausse appli, dont les signatures du SDK officiel) : %s" % sq, sq == "V" * 27)
import glob
al = [os.path.basename(x) for x in glob.glob(CARD + "/data/*")]
if os.environ.get("FPMRE_LFN"):		# construit avec -DFAT_LFN_CREATE=1 (microfat patché) : le nom long est créé tel quel
    check("nom long créé tel quel (microfat patché) : %s" % al, "ds7c136d1e_0.sav" in al)
else:
    check("nom long créé sous un alias 8.3 (« DS7C~xxx.SAV ») : %s" % al, any(len(a) <= 12 and a.upper().startswith("DS7C~") and a.upper().endswith(".SAV") for a in al) and "ds7c136d1e_0.sav" not in al)
b0 = bbox(r0[:w * 200], w, 0xFFE0)      # au-dessus du journal affiché en bas (le texte du journal est jaune aussi)
check("carré jaune au départ (intérieur du carré de 24 px) : %s" % (b0,), b0 and b0[0] == 21 and b0[1] == 61)
check("le timer anime la barre (%d -> %d px verts)" % (count(r0[w * 100:w * 112], 0x07E0), count(r1[w * 100:w * 112], 0x07E0)), count(r1[w * 100:w * 112], 0x07E0) != count(r0[w * 100:w * 112], 0x07E0))
b2 = bbox(r2[:w * 200], w, 0xF800)
check("flèches : le carré se déplace de 16 px à droite et 8 px en bas, OK le passe au rouge : %s" % (b2,), b2 and b2[0] == 37 and b2[1] == 69)
_, _, cl = shot("closed")
check("soft droite -> vm_exit_app -> écran « App closed » (le journal liste les API manquantes)", count(cl, 0x001F) == 0 and sum(1 for v in cl if v) > 500)

print("Cas limites")
fresh(); open(CARD + "/mre/BAD.VXP", "wb").write(os.urandom(3000))
check("fichier .vxp invalide : message, pas de plantage", run("press:DOWN press:DOWN press:OK wait:100 snap:x press:OK"))
for w, h in ((128, 160), (176, 220), (320, 480), (128, 128)):
    fresh(); check("écran %dx%d" % (w, h), run("press:DOWN press:OK press:OK wait:400 press:DIAL press:RSOFT press:DOWN press:OK wait:100 press:RSOFT wait:100 press:OK", w, h))

print("Fuzz")
KEYS = ["UP", "DOWN", "LEFT", "RIGHT", "OK", "LSOFT", "RSOFT", "STAR", "HASH", "DIAL", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9"]
allok = True
for seed in range(8):
    fresh(); rnd = random.Random(seed)
    t = ["press:DOWN", "press:OK", "press:OK"]
    for _ in range(300):
        r = rnd.random()
        if r < 0.15: t.append("wait:%d" % rnd.randint(10, 300))
        elif r < 0.25: t += ["down:" + rnd.choice(KEYS), "wait:%d" % rnd.randint(10, 600)]
        elif r < 0.35: t.append("up:" + rnd.choice(KEYS))
        else: t.append("press:%s:%d" % (rnd.choice(KEYS), rnd.randint(20, 150)))
    allok &= run(" ".join(t), *rnd.choice([(240, 320), (128, 160), (320, 240)]))
check("8 sessions aléatoires (sous ASan/UBSan) sans plantage ni fuite", allok)
print("TOUT OK" if ok else "ÉCHECS"); sys.exit(0 if ok else 1)
