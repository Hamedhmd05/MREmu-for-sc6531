#!/usr/bin/env python3
"""Fabrique une ROM de test Master System (programme Z80 écrit à la main, aucun jeu commercial) :
16 couleurs, bandes diagonales (tuiles 8x8), repère clair en haut à gauche ; la boucle principale copie l'état
de la manette 1 (port $DC) dans la couleur 0 de la palette. Usage : mksmsrom.py sortie.sms [--gg]"""
import sys
out = sys.argv[1]
GG = '--gg' in sys.argv
START = 0x80
regs = [0x04, 0x40, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0xFF]   # R0 mode 4, R1 écran actif, table des noms $3800, sprites $3F00...
if GG:		# Game Gear : 12 bits par couleur (2 octets : GGGGRRRR, ----BBBB)
    pal = bytearray()
    for i in range(16):
        pal += bytes([((i % 4) * 5) | ((((i // 4) % 4) * 5) << 4), ((i * 5) % 4) * 5])
    pal = bytes(pal)
else:
    pal = bytes((i % 4) | (((i // 4) % 4) << 2) | (((i * 5) % 4) << 4) for i in range(16))
tiles = bytearray()
for c in range(16):
    for row in range(8):
        for k in range(4):
            tiles.append(0xFF if (c >> k) & 1 else 0x00)
names = bytearray()
for y in range(28):
    for x in range(32):
        t = (x + y) & 15
        if (y == 0 and x < 5) or (x == 0 and y < 5) or (y == 1 and x < 3 ) :
            t = 15
        names += bytes([t, 0])

def build(a_pal, a_tiles, a_names):
    c = bytearray()
    c += bytes([0xF3, 0xED, 0x56, 0x31, 0xF0, 0xDF])            # DI ; IM 1 ; LD SP,$DFF0
    for r, v in enumerate(regs):                                 # registres VDP
        c += bytes([0x3E, v, 0xD3, 0xBF, 0x3E, 0x80 | r, 0xD3, 0xBF])
    c += bytes([0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x7F, 0xD3, 0xBF, 0x3E, 0xD0, 0xD3, 0xBE])   # sprites : fin de liste ($D0) à $3F00
    c += bytes([0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0xC0, 0xD3, 0xBF])                          # adresse CRAM 0
    c += bytes([0x21, a_pal & 255, a_pal >> 8, 0x06, len(pal), 0x0E, 0xBE, 0xED, 0xB3])         # LD HL,pal ; LD B,16 ; LD C,$BE ; OTIR
    c += bytes([0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x40, 0xD3, 0xBF])                          # adresse VRAM $0000 (écriture)
    c += bytes([0x21, a_tiles & 255, a_tiles >> 8, 0x0E, 0xBE])
    c += bytes([0x06, 0x00, 0xED, 0xB3]) * 2                                                # 512 octets de tuiles
    c += bytes([0x3E, 0x00, 0xD3, 0xBF, 0x3E, 0x78, 0xD3, 0xBF])                          # adresse VRAM $3800
    c += bytes([0x21, a_names & 255, a_names >> 8, 0x0E, 0xBE])
    c += bytes([0x06, 0x00, 0xED, 0xB3]) * 7                                                # 1792 octets de table des noms
    loop = START + len(c)
    c += bytes([0xDB, 0xDC, 0x2F, 0xE6, 0x3F, 0x47, 0xAF, 0xD3, 0xBF, 0x3E, 0xC0, 0xD3, 0xBF, 0x78, 0xD3, 0xBE])   # IN A,($DC) ; CPL ; AND $3F ; ... OUT ($BE),A
    if GG:		# Game Gear : 2e octet de la couleur (----BBBB) = 0
        c += bytes([0xAF, 0xD3, 0xBE])		# XOR A ; OUT ($BE),A
    c += bytes([0xC3, loop & 255, loop >> 8])                                               # JP loop
    return c
n = len(build(0, 0, 0))
a_pal = START + n
a_tiles = a_pal + len(pal)
a_names = a_tiles + len(tiles)
code = build(a_pal, a_tiles, a_names)
rom = bytearray(0x8000)
rom[0:3] = bytes([0xC3, START & 255, START >> 8])                 # JP start
rom[0x66:0x68] = bytes([0xED, 0x45])                              # RETN (NMI = bouton pause)
rom[START:START + len(code)] = code
rom[a_pal:a_pal + len(pal)] = pal
rom[a_tiles:a_tiles + len(tiles)] = tiles
rom[a_names:a_names + len(names)] = names
assert a_names + len(names) <= 0x8000
open(out, 'wb').write(rom)
print('ROM de test :', out, len(rom), 'octets')
