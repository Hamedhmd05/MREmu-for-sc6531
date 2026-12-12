#!/usr/bin/env python3
"""Fuzz de fplynx avec la maquette FAT (binaire test_lynx_asan, sous ASan/UBSan). Usage : python3 tools/fuzz_lynx.py"""
import os, random, subprocess, sys, shutil
CARD = "/tmp/lxcard_fuzz"
KEYS = ["UP","DOWN","LEFT","RIGHT","OK","LSOFT","RSOFT","STAR","HASH","0","1","2","3","4","5","6","7","8","9"]
def run(seed, w, h, n):
    shutil.rmtree(CARD, ignore_errors=True); os.makedirs(CARD + "/lynx")
    subprocess.run([sys.executable, os.path.join(os.path.dirname(__file__), "mkhomebrew.py"), CARD + "/lynx/TEST.O"], check=True, capture_output=True)
    shutil.copy(CARD + "/lynx/TEST.O", CARD + "/lynx/COPY.LYX")
    open(CARD + "/lynx/BAD.LNX", "wb").write(os.urandom(2000))
    rnd = random.Random(seed)
    t = []
    for _ in range(n):
        r = rnd.random()
        if r < 0.15: t.append("wait:%d" % rnd.randint(10, 400))
        elif r < 0.25: t += ["down:" + rnd.choice(KEYS), "wait:%d" % rnd.randint(10, 200)]
        elif r < 0.35: t.append("up:" + rnd.choice(KEYS))
        else: t.append("press:%s:%d" % (rnd.choice(KEYS), rnd.randint(20, 150)))
    env = dict(os.environ)
    env["ASAN_OPTIONS"] = "detect_leaks=1"
    if rnd.random() < 0.5: env["LX_ROM"] = "/lynx/TEST.O"
    r = subprocess.run(["./test_lynx_asan", CARD, " ".join(t), "/tmp/lxs_fuzz", str(w), str(h)], capture_output=True, text=True, timeout=600, env=env)
    print("seed %d %dx%d : %s" % (seed, w, h, "OK" if r.returncode == 0 else "ÉCHEC code %d\n%s" % (r.returncode, (r.stdout + r.stderr)[-1500:])))
    return r.returncode == 0
if __name__ == '__main__':
    os.makedirs("/tmp/lxs_fuzz", exist_ok=True)
    ok = True
    for seed, (w, h) in enumerate([(240,320),(128,160),(320,240),(176,220),(240,400),(128,128),(320,480),(240,320)], 61):
        ok &= run(seed, w, h, 500)
    print("TOUT OK" if ok else "ÉCHECS")
