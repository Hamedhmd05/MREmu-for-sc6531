#!/usr/bin/env python3
"""Generates tiny test ROMs (test.gg / test.sms) by hand-assembling Z80 code.
The program programs the VDP (mode 4), draws a checkerboard of colored tiles
and scrolls horizontally while the d-pad RIGHT/LEFT is pressed, shifts the
vertical position with button 1."""
import sys

class A:
    def __init__(s, base=0x100): s.b = bytearray(); s.lab = {}; s.fix = []; s.base = base
    def emit(s, *v): s.b += bytes(v)
    def label(s, n): s.lab[n] = len(s.b)
    def jr(s, op, n): s.emit(op, 0); s.fix.append((len(s.b) - 1, n, 'r'))
    def jp(s, n): s.emit(0xC3, 0, 0); s.fix.append((len(s.b) - 2, n, 'a'))
    def call(s, n): s.emit(0xCD, 0, 0); s.fix.append((len(s.b) - 2, n, 'a'))
    def done(s):
        for pos, n, k in s.fix:
            t = s.lab[n]
            if k == 'r':
                d = t - (pos + 1)
                assert -128 <= d < 128
                s.b[pos] = d & 0xff
            else:
                t += s.base; s.b[pos] = t & 0xff; s.b[pos + 1] = t >> 8
        return bytes(s.b)

def build(gg):
    a = A()
    ld_a = lambda n: a.emit(0x3E, n)
    out = lambda p: a.emit(0xD3, p)
    inn = lambda p: a.emit(0xDB, p)
    def vdpreg(r, v): ld_a(v); out(0xBF); ld_a(0x80 | r); out(0xBF)
    def vdpaddr(addr, code):
        ld_a(addr & 0xff); out(0xBF); ld_a((addr >> 8) | code); out(0xBF)

    a.emit(0xF3)                    # di
    a.emit(0xED, 0x56)              # im 1
    a.emit(0x31, 0xF0, 0xDF)        # ld sp,$dff0
    ld_a(0x08); a.emit(0x32, 0xFC, 0xFF)   # enable cartridge SRAM at $8000
    vdpreg(0, 0x04)                 # mode 4
    vdpreg(1, 0x40)                 # display on, no vblank IRQ (we poll the status)
    vdpreg(2, 0xFF)                 # name table $3800
    vdpreg(5, 0xFF)                 # sprite table $3f00
    vdpreg(6, 0xFF)
    vdpreg(7, 0x00)                 # backdrop
    vdpreg(8, 0x00)                 # hscroll
    vdpreg(9, 0x00)                 # vscroll
    vdpreg(10, 0xFF)
    # palette (CRAM)
    vdpaddr(0, 0xC0)
    cols = [(0,0,0),(3,0,0),(0,3,0),(0,0,3),(3,3,0),(3,0,3),(0,3,3),(3,3,3)]
    for (r, g, b) in cols:
        if gg:   # 12-bit ----BBBB GGGGRRRR
            ld_a(((g * 5) << 4) | (r * 5)); out(0xBE)
            ld_a(b * 5); out(0xBE)
        else:    # --BBGGRR
            ld_a((b << 4) | (g << 2) | r); out(0xBE)
    # tiles: tile n (1..7) = solid color n, tile 8 = frame pattern
    vdpaddr(0x20, 0x40)             # tile 1 at 0x20
    for t in range(1, 8):
        for row in range(8):
            for plane in range(4):
                ld_a(0xFF if (t >> plane) & 1 else 0x00); out(0xBE)
    for row in range(8):            # tile 8: border box in colors 1/7
        full = row in (0, 7)
        p0 = 0xFF if full else 0x81
        for plane, v in enumerate((p0, p0 if full else 0x81, p0, 0x00)):
            ld_a(v); out(0xBE)
    # name table: 32 columns x 28 rows
    vdpaddr(0x3800, 0x40)
    a.emit(0x16, 28)                # ld d,28 rows
    a.label('row')
    a.emit(0x1E, 32)                # ld e,32 cols
    a.label('col')
    # tile = 1 + ((e + d) & 7) -> use e,d: a = e; add a,d; and 7; ; inc a? (0..7) → map 0 -> 8
    a.emit(0x7B)                    # ld a,e
    a.emit(0x82)                    # add a,d
    a.emit(0xE6, 0x07)              # and 7
    a.emit(0x20, 0x02)              # jr nz,+2
    a.emit(0x3E, 0x08)              # ld a,8
    out(0xBE)
    ld_a(0x00); out(0xBE)           # attributes
    a.emit(0x1D)                    # dec e
    a.jr(0x20, 'col')               # jr nz,col
    a.emit(0x15)                    # dec d
    a.jr(0x20, 'row')               # jr nz,row
    a.emit(0x26, 0x00)              # ld h,0 (scroll)
    a.emit(0x2E, 0x00)              # ld l,0 (backdrop)
    a.label('frame')
    inn(0xBF)                       # wait vblank flag
    a.emit(0xE6, 0x80)
    a.jr(0x28, 'frame')             # jr z,frame
    inn(0xDC)                       # port A/B: active low
    a.emit(0x47)                    # ld b,a
    a.emit(0xCB, 0x58)              # bit 3,b  (RIGHT, 0 = pressed)
    a.jr(0x20, 'noright')           # jr nz,noright
    a.emit(0x24)                    # inc h
    a.label('noright')
    a.emit(0xCB, 0x50)              # bit 2,b  (LEFT)
    a.jr(0x20, 'noleft')
    a.emit(0x25)                    # dec h
    a.label('noleft')
    a.emit(0xCB, 0x60)              # bit 4,b (button 1)
    a.jr(0x20, 'nob1')
    a.emit(0x2C)                    # inc l
    a.label('nob1')
    a.emit(0x7C); out(0xBF); ld_a(0x88); out(0xBF)   # hscroll = h
    a.emit(0x7D); a.emit(0x32, 0x00, 0x80)           # SRAM[0] = l
    a.emit(0x7D); out(0xBF); ld_a(0x89); out(0xBF)   # vscroll = l
    a.jp('frame')
    code = a.done()
    rom = bytearray(0x8000)
    # reset vector at 0, IRQ handler (im 1 at $38) = ei; reti-less: just ret via 'ei; reti'
    # place main at 0x100, jump from 0
    rom[0:3] = bytes([0xC3, 0x00, 0x01])
    rom[0x38:0x3B] = bytes([0xFB, 0xED, 0x4D])      # ei; reti
    rom[0x66:0x68] = bytes([0xED, 0x45])            # retn
    rom[0x100:0x100 + len(code)] = code
    rom[0x7FF0:0x7FF8] = b"TMR SEGA"
    rom[0x7FFF] = 0x70 if gg else 0x40
    return bytes(rom)

import os
gg_rom, sms_rom = build(True), build(False)
open("test.gg", "wb").write(gg_rom)
open("test.sms", "wb").write(sms_rom)
print("wrote test.gg, test.sms")

# a tree with games, for the game list: rom_tree/games/{sms,gamegear}
sms_dir, gg_dir = "rom_tree/games/sms", "rom_tree/games/gamegear"
os.makedirs(sms_dir, exist_ok=True)
os.makedirs(gg_dir, exist_ok=True)
os.makedirs(sms_dir + "/old games", exist_ok=True)    # folders are not listed
for n in ("Alpha Test.sms", "A very long game name for the scroll test.sms",
          "zeta.SMS"):
    open(os.path.join(sms_dir, n), "wb").write(sms_rom)
for n in ("Test GG.gg", "Second.gg"):
    open(os.path.join(gg_dir, n), "wb").write(gg_rom)
open(sms_dir + "/readme.txt", "w").write("not a ROM\n")    # ignored
print("wrote rom_tree")
