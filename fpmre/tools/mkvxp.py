#!/usr/bin/env python3
"""Fabrique de petits .vxp SYNTHÉTIQUES (pas de vraie appli : le code est une suite d'octets reconnaissable) pour tester
le chargeur sans fichier du commerce : ads_plain.vxp, ads_zip.vxp (sections compressées en zlib), gcc_reloc.vxp
(segment PT_LOAD + relocations R_ARM_RELATIVE). Usage : mkvxp.py dossier"""
import os, struct, sys, zlib
out = sys.argv[1]; os.makedirs(out, exist_ok=True)

def tags(name, mem_kb, file_type, zipped):
    t = b''
    def add(i, p): return struct.pack('<II', i, len(p)) + p
    t += add(4, name.encode() + b'\0')
    t += add(15, struct.pack('<I', mem_kb))
    t += add(33, struct.pack('<I', file_type))
    t += add(34, struct.pack('<I', zipped))
    t += struct.pack('<II', 0, 0)
    return t

def elf(sections, entry, phdr=None, shstr_extra=b''):
    """sections : liste (nom, type, addr, données) ; renvoie les octets du fichier ELF (sans tags)."""
    ehsize = 52
    body = b''; hdrs = []
    pos = ehsize + (32 if phdr else 0)
    names = b'\0'; nameoff = {}
    for n, *_ in sections:
        nameoff[n] = len(names); names += n.encode() + b'\0'
    names += b'.shstrtab\0'; shoff_name = len(names) - len(b'.shstrtab\0')
    blobs = []
    for n, typ, addr, data in sections:
        pad = (-pos) % 4; body += b'\0' * pad; pos += pad
        blobs.append((n, typ, addr, pos, len(data)))
        body += data; pos += len(data)
    pad = (-pos) % 4; body += b'\0' * pad; pos += pad
    stroff = pos; body += names; pos += len(names)
    pad = (-pos) % 4; body += b'\0' * pad; pos += pad
    shoff = pos
    sh = struct.pack('<10I', *([0] * 10))
    for n, typ, addr, off, size in blobs:
        sh += struct.pack('<10I', nameoff[n], typ, 7, addr, off, size, 0, 0, 4, 8 if typ == 9 else 0)
    sh += struct.pack('<10I', shoff_name, 3, 0, 0, stroff, len(names), 0, 0, 1, 0)
    shnum = len(blobs) + 2
    hdr = b'\x7fELF\1\1\1\0' + b'\0' * 8 + struct.pack('<HHIIIIIHHHHHH', 2, 40, 1, entry, 52 if phdr else 0, shoff, 0x02000016, 52, 32, 1 if phdr else 0, 40, shnum, shnum - 1)
    return hdr + (phdr or b'') + body + sh

def finish(path, elfbytes, name, mem_kb, ftype, zipped, extra=b''):
    t = tags(name, mem_kb, ftype, zipped)
    data = elfbytes + extra
    tags_off = len(data)
    open(os.path.join(out, path), 'wb').write(data + t + struct.pack('<III', tags_off, 0, 0))

# --- ADS non compressé : ER_RO à 0x8000 (code ARM factice reconnaissable), ER_RW, ER_ZI
ro = struct.pack('<8I', 0xE28F80C8, 0xE8980003, 0xE0800008, 0xE1A0F000, 0x11111111, 0x22222222, 0x33333333, 0x44444444) * 8
rw = bytes(range(64))
e = elf([('ER_RO', 1, 0x8000, ro), ('ER_RW', 1, 0x10000, rw), ('ER_ZI', 8, 0x10040, b'')], 0x8000)
# ER_ZI de type NOBITS : la taille 0x100 est donnée par l'en-tête ; on la patche après coup
finish('ads_plain.vxp', e, 'AdsPlain', 64, 0, 0)

# --- ADS compressé
zro = zlib.compress(ro, 9); zrw = zlib.compress(rw, 9)
payload = zro + zrw
info = struct.pack('<9I', 0, len(zro), len(ro), len(zro), len(zrw), len(rw), 256, 0, 0) + struct.pack('<I', 36)
# les décalages sont absolus (début du fichier) : ro à 0, rw juste après
# ressources (format MREmu) : [nom\0][offset u32 relatif au début de la section][taille u32] ..., nom vide = fin, puis les données
res_items = [('Logo.PNG', b'\x89PNG-fake-logo'), ('data.bin', bytes(range(40))), ('trop.loin', None)]
table_len = sum(len(n) + 1 + 8 for n, _ in res_items) + 1
res = b''; blobs = b''
for n, d in res_items:
    if d is None:       # entrée dont l'offset sort du fichier : doit être ignorée sans erreur
        res += n.encode() + b'\0' + struct.pack('<II', 0x7FFFFFF0, 64)
    else:
        res += n.encode() + b'\0' + struct.pack('<II', table_len + len(blobs), len(d)); blobs += d
res += b'\0' + blobs
res_off = len(payload)
info = struct.pack('<9I', 0, len(zro), len(ro), len(zro), len(zrw), len(rw), 256, res_off, len(res))
finish('ads_zip.vxp', payload + res, 'AdsZip', 64, 0, 1, info + struct.pack('<I', 36))

# --- GCC : un segment PT_LOAD à l'adresse virtuelle 0, un mot (offset 0x40) à reloger, entrée Thumb (bit 0)
code = bytearray(0x100)
for i in range(0, 0x40, 4): code[i:i + 4] = struct.pack('<I', 0xE1A00000)   # nop ARM
code[0x40:0x44] = struct.pack('<I', 0x100)       # RELATIVE : pointeur vers l'offset 0x100 (relogé : base + 0x100)
code[0x44:0x48] = struct.pack('<I', 0x10)        # ABS32 vers un symbole défini (valeur 0x70) : S + A = base + 0x80
code[0x48:0x4c] = struct.pack('<I', 0xDEADBEEF)  # JUMP_SLOT vers un symbole faible non défini -> 0
code[0x4c:0x50] = struct.pack('<I', 0)           # ABS32 vers un symbole faible non défini (_ITM_registerTMCloneTable...) -> doit rester 0
code[0x50:0x54] = struct.pack('<I', 0xDEADBEEF)  # GLOB_DAT (0x15) vers un symbole faible non défini -> 0
dynsym = struct.pack('<IIIBBH', 0, 0, 0, 0, 0, 0) + struct.pack('<IIIBBH', 0, 0x70, 0, 0x11, 0, 1) + struct.pack('<IIIBBH', 0, 0, 0, 0x20, 0, 0)
rel = (struct.pack('<II', 0x40, 0x17) + struct.pack('<II', 0x44, (1 << 8) | 0x02) + struct.pack('<II', 0x48, (2 << 8) | 0x16)
       + struct.pack('<II', 0x4c, (2 << 8) | 0x02) + struct.pack('<II', 0x50, (2 << 8) | 0x15))
phdr = struct.pack('<8I', 1, 52 + 32, 0, 0, len(code), len(code) + 0x20, 7, 4)
e = elf([('.text', 1, 0, bytes(code)), ('.dynsym', 11, 0, dynsym), ('.rel.dyn', 9, 0, rel)], 0x11, phdr=phdr)
# p_offset du segment = position du .text dans le fichier : on la relit
off = struct.unpack_from('<I', e, struct.unpack_from('<I', e, 0x20)[0] + 40 + 0x10)[0]
e = e[:52 + 4] + struct.pack('<I', off) + e[52 + 8:]
finish('gcc_reloc.vxp', e, 'GccReloc', 64, 4, 0)
print('vxp de test créés dans', out)
