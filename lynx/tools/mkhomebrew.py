#!/usr/bin/env python3
"""Fabrique une ROM de test "homebrew" (.o, en-tête BS93) pour le Lynx, sans aucun jeu commercial :
affiche 16 bandes diagonales de couleur (160x102, 4 bits) avec un repère en haut à gauche, puis
copie en boucle l'état des boutons (SWITCHES, $FCB0) dans la couleur 0 : appuyer sur un bouton change
la couleur de la bande 0. Usage : mkhomebrew.py sortie.o"""
import sys, struct
out = sys.argv[1]
LOAD = 0x0200            # adresse du code ; l'en-tête de 10 octets est à LOAD-10
def ram(off): return LOAD - 10 + off

green = bytes(range(16))
brt = bytes((((15 - i) << 4) | ((i * 7) & 15)) for i in range(16))
# bitmap : bande (x//10 + y//17) % 16 ; repère clair dans le coin haut-gauche
bm = bytearray()
for y in range(102):
    row = bytearray()
    for x in range(0, 160, 2):
        px = []
        for xx in (x, x + 1):
            c = (xx // 10 + y // 17) & 15
            if y < 4 and xx < 40 or xx < 6 and y < 40: c = 15
            px.append(c)
        row.append((px[0] << 4) | px[1])
    bm += row
code_len = 0x2B
gtab = 10 + code_len
btab = gtab + 16
bmoff = (btab + 16 + 15) & ~15
c = bytearray()
c += bytes([0xD8])                                   # CLD
c += bytes([0xA2, 0x0F])                             # LDX #15
loop = len(c)
c += bytes([0xBD]) + struct.pack('<H', ram(gtab))    # LDA greentab,X
c += bytes([0x9D, 0xA0, 0xFD])                       # STA $FDA0,X
c += bytes([0xBD]) + struct.pack('<H', ram(btab))    # LDA brtab,X
c += bytes([0x9D, 0xB0, 0xFD])                       # STA $FDB0,X
c += bytes([0xCA])                                   # DEX
c += bytes([0x10, (loop - (len(c) + 2)) & 0xFF])     # BPL loop
c += bytes([0xA9, ram(bmoff) & 0xFF, 0x8D, 0x94, 0xFD])        # DISPADR low
c += bytes([0xA9, ram(bmoff) >> 8, 0x8D, 0x95, 0xFD])         # DISPADR high
main = len(c)
c += bytes([0xAD, 0xB0, 0xFC])                       # LDA $FCB0 (boutons)
c += bytes([0x8D, 0xB0, 0xFD])                       # STA $FDB0 (bleu/rouge de la couleur 0)
c += bytes([0x8D, 0xA0, 0xFD])                       # STA $FDA0 (vert de la couleur 0)
c += bytes([0x4C]) + struct.pack('<H', ram(10 + main))   # JMP main
assert len(c) <= code_len, (len(c), code_len)
c += bytes(code_len - len(c))
body = bytes(c) + green + brt
body += bytes(bmoff - 10 - len(body)) + bytes(bm)
size = 10 + len(body)
hdr = bytes([0x80, 0x08]) + struct.pack('>HH', LOAD, size) + b'BS93'
open(out, 'wb').write(hdr + body)
print('ROM de test :', out, size, 'octets')
