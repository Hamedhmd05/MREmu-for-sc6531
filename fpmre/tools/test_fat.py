#!/usr/bin/env python3
"""Test de microfat.c patché (noms longs) : crée une image FAT32 (MBR + partition), laisse test/fat_host
écrire des fichiers/dossiers, puis RELIT l'image avec un analyseur FAT indépendant écrit ici (somme de
contrôle LFN, ordre des entrées, noms courts uniques, chaînes de clusters, contenu).
usage : python3 tools/test_fat.py [chemin de microfat.c/.h] [dossier fpdoom]"""
import os, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PATCH = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "fpdoom_patch")
FPD = sys.argv[2] if len(sys.argv) > 2 else None
SPC, RES, NFAT, SIZE_MB = 8, 32, 2, 64

def mkfat32(path, spc=SPC):
    total = SIZE_MB * 2048
    part_start = 2048
    psec = total - part_start
    fat_sec = (psec // spc + 2 + 127) // 128 + 1
    img = bytearray(total * 512)
    mbr = bytearray(512)
    mbr[0x1be + 4] = 0x0c
    struct.pack_into("<II", mbr, 0x1be + 8, part_start, psec)
    mbr[0x1fe:0x200] = b"\x55\xaa"
    img[0:512] = mbr
    b = bytearray(512)
    b[0:3] = b"\xeb\x58\x90"; b[3:11] = b"MSWIN4.1"
    struct.pack_into("<HBHBHHBHHHII", b, 11, 512, spc, RES, NFAT, 0, 0, 0xf8, 0, 63, 255, part_start, psec)
    struct.pack_into("<IHHIHH", b, 36, fat_sec, 0, 0, 2, 1, 6)
    b[64] = 0x80; b[66] = 0x29; struct.pack_into("<I", b, 67, 0x1234abcd)
    b[71:82] = b"NO NAME    "; b[82:90] = b"FAT32   "
    b[510:512] = b"\x55\xaa"
    o = part_start * 512
    img[o:o + 512] = b
    for f in range(NFAT):
        fo = o + (RES + f * fat_sec) * 512
        struct.pack_into("<III", img, fo, 0x0ffffff8, 0x0fffffff, 0x0fffffff)  # media, EOC, root (cluster 2)
    open(path, "wb").write(img)

class Fat:
    def __init__(self, path):
        self.d = open(path, "rb").read()
        mbr = self.d
        self.ps = struct.unpack_from("<I", mbr, 0x1be + 8)[0]
        o = self.ps * 512
        (self.bps, self.spc, self.res, self.nfat) = struct.unpack_from("<HBHB", self.d, o + 11)
        self.fsz = struct.unpack_from("<I", self.d, o + 36)[0]
        self.root = struct.unpack_from("<I", self.d, o + 44)[0]
        self.fat0 = (self.ps + self.res) * 512
        self.data = (self.ps + self.res + self.nfat * self.fsz) * 512
    def nxt(self, c, copy=0):
        return struct.unpack_from("<I", self.d, self.fat0 + copy * self.fsz * 512 + c * 4)[0] & 0x0fffffff
    def chain(self, c):
        out = []
        while 2 <= c < 0x0ffffff8:
            assert c not in out, "boucle dans la chaîne"
            out.append(c); c = self.nxt(c)
        return out
    def clus(self, c):
        o = self.data + (c - 2) * self.spc * 512
        return self.d[o:o + self.spc * 512]
    def entries(self, c):
        raw = b"".join(self.clus(x) for x in self.chain(c))
        res, lfn, chk, expect = [], [], None, 0
        for i in range(0, len(raw), 32):
            e = raw[i:i + 32]
            if e[0] == 0: break
            if e[0] == 0xe5: lfn = []; continue
            if e[11] == 0x0f:
                seq = e[0]
                if seq & 0x40: lfn = []; expect = seq & 0x3f; chk = e[13]
                assert (seq & 0x3f) == expect and e[13] == chk, "ordre/somme LFN incohérents"
                expect -= 1
                ch = e[1:11] + e[14:26] + e[28:32]
                lfn.append(ch); continue
            sn = e[0:11]
            long = None
            if lfn:
                assert expect == 0, "LFN incomplet"
                s = 0
                for ch in sn: s = (((s & 1) << 7) + (s >> 1) + ch) & 0xff
                assert s == chk, "somme de contrôle LFN fausse (%02x != %02x)" % (s, chk)
                u = b"".join(reversed(lfn))
                chars = [u[j:j + 2] for j in range(0, len(u), 2)]
                name = ""
                for c2 in chars:
                    if c2 == b"\x00\x00": break
                    name += c2.decode("utf-16-le")
                long = name
            base = sn[:8].decode("ascii").rstrip(); ext = sn[8:].decode("ascii").rstrip()
            short = base + ("." + ext if ext else "")
            hi, lo = struct.unpack_from("<HH", e, 20)[0], struct.unpack_from("<H", e, 26)[0]
            res.append(dict(short=short, long=long, attr=e[11], clust=hi << 16 | lo, size=struct.unpack_from("<I", e, 28)[0]))
            lfn = []
        return res
    def find(self, path):
        c = self.root; ent = None
        for part in [p for p in path.split("/") if p]:
            ent = None
            for e in self.entries(c):
                if (e["long"] or e["short"]).lower() == part.lower() or e["short"].lower() == part.lower():
                    ent = e; break
            if not ent: return None
            c = ent["clust"] or self.root
        return ent
    def read(self, ent):
        raw = b"".join(self.clus(x) for x in self.chain(ent["clust"]))
        return raw[:ent["size"]]
    def check_fats(self):
        for c in range(2, 2 + 4000):
            assert self.nxt(c, 0) == self.nxt(c, 1), "FAT1 != FAT2 au cluster %d" % c

def pattern(n):
    return bytes(((i * 7 + i // 251) & 0xff) for i in range(n))

def main():
    exe = os.path.join(tempfile.gettempdir(), "fat_host_t")
    cmd = ["gcc", "-O1", "-w", "-fsanitize=address,undefined", "-DFAT_WRITE=1", "-I" + PATCH]
    if FPD: cmd.append("-I" + FPD)
    cmd += ["-o", exe, os.path.join(ROOT, "test", "fat_host.c"), os.path.join(PATCH, "microfat.c")]
    subprocess.check_call(cmd)
    img = os.path.join(tempfile.gettempdir(), "fat_t.img")
    mkfat32(img)
    def run(*a):
        r = subprocess.run([exe, img] + list(a), capture_output=True, text=True)
        assert r.returncode == 0 and "ERR" not in r.stdout, (a, r.stdout, r.stderr)
        return r.stdout.strip()
    ok = fail = 0
    def check(name, cond):
        nonlocal ok, fail
        if cond: ok += 1; print("  [OK]", name)
        else: fail += 1; print("  [ÉCHEC]", name)
    names = [
        ("/SAVE.DAT", 100),                                  # 8.3 : inchangé
        ("/240x320_config_file.dat", 700),                   # nom long
        ("/My Document.v2.final.txt", 5000),                 # espaces et points multiples
        ("/.hidden_config", 10),                             # point initial
        ("/a.b.c.d", 3),
        ("/Mixed Case Name.JPeG", 1234),
        ("/" + "x" * 195, 20),                               # longueur maximale
        ("/long_name_one.txt", 40000), ("/long_name_two.txt", 40000),  # même début : ~1 ~2
        ("/long_name_three.txt", 1), ("/long_name_four.txt", 1),
    ]
    for n, sz in names: run("put", n, str(sz))
    run("mkdir", "/Long Folder Name")
    run("put", "/Long Folder Name/inner file with spaces.bin", "9000")
    run("mkdir", "/Long Folder Name/second level directory")
    run("put", "/Long Folder Name/second level directory/deep_file_name_here.dat", "300")
    f = Fat(img)
    for n, sz in names:
        e = f.find(n)
        check("%s : présent (%d octets)" % (n[:40], sz), e is not None and e["size"] == sz and f.read(e) == pattern(sz))
    sh = [e["short"] for e in f.entries(f.root)]
    check("noms courts tous distincts", len(sh) == len(set(sh)))
    check("nom long conservé tel quel (casse)", any(e["long"] == "Mixed Case Name.JPeG" for e in f.entries(f.root)))
    check("alias de « long_name_one.txt » = LONG_N~1.TXT", any(e["long"] == "long_name_one.txt" and e["short"] == "LONG_N~1.TXT" for e in f.entries(f.root)))
    check("alias de « long_name_two.txt » = LONG_N~2.TXT", any(e["long"] == "long_name_two.txt" and e["short"] == "LONG_N~2.TXT" for e in f.entries(f.root)))
    check("SAVE.DAT sans entrée LFN", any(e["short"] == "SAVE.DAT" and e["long"] is None for e in f.entries(f.root)))
    check("sous-dossier à nom long", f.find("/Long Folder Name") is not None and f.find("/Long Folder Name")["attr"] & 0x10)
    check("fichier dans le dossier long", f.find("/Long Folder Name/second level directory/deep_file_name_here.dat") is not None)
    f.check_fats(); check("FAT1 == FAT2", True)
    # relecture par microfat (nom long, casse différente)
    check("get par nom long, casse différente", run("get", "/MY DOCUMENT.V2.FINAL.TXT").split()[0] == "5000")
    check("get via alias court", run("get", "/LONG_N~1.TXT").split()[0] == "40000")
    # suppression : les entrées LFN disparaissent, la place est réutilisée
    run("rm", "/long_name_one.txt")
    f = Fat(img)
    check("après rm : fichier absent", f.find("/long_name_one.txt") is None)
    run("put", "/another_long_name_reuse.txt", "77")
    f = Fat(img)
    e = f.find("/another_long_name_reuse.txt")
    check("réutilisation de la place", e is not None and f.read(e) == pattern(77))
    # beaucoup de fichiers : le dossier racine grandit (nouveau cluster)
    for i in range(40): run("put", "/numbered_long_file_name_%03d.dat" % i, "3")
    f = Fat(img)
    check("40 fichiers longs : tous lisibles", all(f.find("/numbered_long_file_name_%03d.dat" % i) is not None for i in range(40)))
    check("dossier racine sur plusieurs clusters", len(f.chain(f.root)) >= 2)
    sh = [e["short"] for e in f.entries(f.root)]
    check("noms courts toujours distincts", len(sh) == len(set(sh)))
    f.check_fats()
    # noms refusés
    for bad in ["/bad:name.txt", "/trailing.", "/" + "y" * 196]:
        r = subprocess.run([exe, img, "put", bad, "1"], capture_output=True, text=True)
        check("refusé : %s" % bad[:20], "ERR" in r.stdout or r.returncode != 0)
    print("\n%d OK, %d échec(s)" % (ok, fail))
    # contrôle par le noyau Linux si possible
    try:
        mp = tempfile.mkdtemp()
        lo = subprocess.run(["losetup", "-f", "--show", "-o", str(2048 * 512), img], capture_output=True, text=True)
        if lo.returncode == 0:
            dev = lo.stdout.strip()
            m = subprocess.run(["mount", "-t", "vfat", "-o", "ro", dev, mp], capture_output=True, text=True)
            if m.returncode == 0:
                lst = sorted(os.listdir(mp)); print("noyau vfat :", len(lst), "entrées, ex.", lst[:3])
                check("noyau Linux : « My Document.v2.final.txt » visible", "My Document.v2.final.txt" in lst)
                subprocess.run(["umount", mp])
            else: print("(mount indisponible :", m.stderr.strip()[:60], ")")
            subprocess.run(["losetup", "-d", dev])
        else: print("(losetup indisponible)")
    except Exception as ex:
        print("(contrôle noyau ignoré :", ex, ")")
    sys.exit(1 if fail else 0)

main()
