## SMS Plus port

Port of [SMS Plus](https://github.com/cdfmr/smsplus-ezx) (Sega Master System /
Game Gear emulator by Charles MacDonald, GPL v2), based on the SMS Plus / EZX
sources. The emulator sources are in [smsplus-src](smsplus-src).

### Build

No downloads or patches needed. Use the same instructions as for `fpdoom`.
For SC6531 phones (chip 2) don't forget `CHIP=2`.

* Run from the **SD card** (needs the SD boot installed, see
  [sdboot](../sdboot/README.md)): build with `LIBC_SDIO=3`

  `$ make -C smsplus CHIP=2 LIBC_SDIO=3`

  Copy the resulting `smsplus.bin` to the `fpbin` directory of the SD card and
  add the menu item, see below.

* Run over **USB** (default, `LIBC_SDIO=0`; there are no directories to list,
  so the ROM is given on the command line):

  `$ make -C smsplus CHIP=2`

  `$ libc_server -- --bright 50 --rotate 3 smsplus game.gg`

The ROM type is taken from the extension (`.gg` / `.sms`), or from the ROM
header for other extensions. ROMs up to 2 MB are loaded (zip is not supported).

Options for `make`: `SMS_OPT` (default `-O2`) is the optimization level of the
emulator code.

### Running from the SD card

The SD card must be FAT32, and prepared as described in
[sdboot](../sdboot/README.md). Directory layout:

```
fpbin/config.txt     menu, with the "SMS / Game Gear" item (already in
                     fpmenu/config.txt of this repository)
fpbin/fpmain.bin     the menu (installed with sdboot)
fpbin/smsplus.bin    this port, built with LIBC_SDIO=3
games/sms/           Master System ROMs (*.sms)
games/gamegear/      Game Gear ROMs (*.gg)
```

Create the two `games` directories and copy the ROMs there. The menu item is
simply `|SMS / Game Gear| fpbin/smsplus.bin $@ smsplus`: when started without
a ROM name, the program shows a **list of the games** found in these two
folders, nothing else has to be configured and `config.txt` doesn't need to
be edited when you add games.

The list has one page per folder, titled with the system name, games are
sorted by name (file extension hidden, other files and sub-folders are
ignored). Names longer than the screen scroll.

| Key(s)                | In the list                        |
|-----------------------|------------------------------------|
| Up / Down (2 / 5)     | select a game (hold to repeat)     |
| 1 / 3                 | previous / next page               |
| Left / Right (4 / 6)  | Master System / Game Gear folder   |
| D-pad Center, Dial, Right Soft Key, *, 0, # | start the game |
| Left Soft Key, 7, 8, 9, Power + Down | quit the program    |

When you leave a game (Power + Down, held for 1 second) you come back to the
list, with the same game selected, so you can start another one. Quitting from
the list returns to the phone's own menu/restarts it.

* Battery saves (`.srm`) are written next to the ROM, so the SD card must not
  be write protected. If the phone is just powered off, nothing is lost: the
  SRAM is saved automatically 3 seconds after the last change (or at most 30
  seconds after the first one, for games that change it all the time).
* Errors are shown on the screen (for example "Can't load" if a ROM file is
  bad). If the list says "No games in games/sms", check that the folder exists
  at the root of the SD card and that the files end with `.sms` or `.gg`.
* The folder names and titles are in the `tabs` table at the top of the game list
  code in `port_main.c`. At most 1024 games per folder are listed.
* On very small or monochrome LCDs the 8x16 text of the list is scaled down
  with the picture and may be hard to read.
* A ROM can still be given on the command line, in which case it starts directly
  without the list (this is what the USB mode needs).

### Game controls

| Key(s)         | Action                          |
|----------------|---------------------------------|
| Direction Pad  | movement                        |
| 2, 4, 5, 6     | up/left/down/right              |
| D-pad Center   | button 1 (the main button)      |
| Dial Key       | button 1                        |
| *, 0, #        | button 1                        |
| Left Soft Key  | button 2                        |
| 1, 3, 7, 8, 9  | button 2                        |
| Right Soft Key | start (Game Gear) / pause (SMS) |
| Power + LSoft  | start / pause                   |
| Power + Right  | start / pause                   |
| Power + Left   | button 2                        |
| Power + Center | button 2                        |
| Power + Up     | reset (hold 1 second)           |
| Power + Down   | exit (hold 1 second)            |
| Power + Dial   | exit (hold 1 second)            |
| Power + 0      | save SRAM now                   |

* The reset/exit keys must be held for 1 second, to prevent accidental pressing.
* For phones without D-pad Center key, D-pad up/down act as button 1 (use 2/5).
* Change the layout in [keytrn.c](keytrn.c).
* Cartridge SRAM (battery saves) is written to `<rom name>.srm`: automatically
  after changes (see above), on exit, or when forced with Power + 0.

### How it works

* The emulator renders to a 256x240 8-bit bitmap. For each shown frame, the
  visible area is converted to a 160x144 8-bit image: for the Game Gear it is
  the exact 160x144 screen, for the Master System the 256x192 picture is
  scaled down (nearest neighbour). Then `scr_update.c` and `gbasm.s`, copies
  of the gnuboy port scalers, send it to the LCD, so all LCD sizes supported
  by gnuboy (including monochrome) work here.
* SMS Plus calls the pad buttons the other way round than the console does
  (its `INPUT_BUTTON2` is the console's button 1); the port maps "button 1" to
  the console's button 1.
* Runs at 60 fps (50 for PAL games). If the phone is too slow, up to 3 frames
  in a row are not drawn (this can break sprite collision flags in some games).
* The game list is drawn by the program itself (the 8x16 font of `fpmenu`) into
  the same 160x144 image, and uses the directory listing of the FAT driver
  (`port_dir.c`).
* Stage 1 contains only `keytrn.c` and the scalers; the emulator is in stage 2.
* No sound: FPDoom has no audio output.

### Changes to the SMS Plus sources

* `types.h`: `stdint.h` types (the original `uint32` was `unsigned long`).
* `shared.h`: trimmed (no zlib/unzip, save states, FM/PSG, streams); new `loadrom.h`.
* `loadrom.c` + `fileio.c` replaced by `port_loadrom.c` (no zip, own CRC32,
  ROM padded to full 16K pages so mapper reads can't go out of bounds).
* `sound.c`, `sn76489.c`, `emu2413.c`, `ym2413.c`, `fmintf.c`, `stream.c`
  replaced by the stubs in `port_sound.c` (the original uses floating point,
  which the FPDoom libc doesn't have).
* `z80.h`/`z80.c`: `cpu_writemem16`, `cpu_writeport16`, `cpu_readport16` are
  `extern` in the header and defined in `z80.c` (fixes link errors with
  `-fno-common`); `raise(SIGABRT)` replaced by `exit(1)`.
* `render.c`: `(uint32)8 << n` instead of `(uint32)(8 << n)` (signed overflow).

### Testing without a phone

`make -C smsplus/hosttest` builds the port against stubs of the system layer
and plays two scripted sessions with generated test ROMs (one Game Gear, one
Master System, made by `mkrom.py`): a ROM given on the command line (also
checks the SRAM autosave), and the game list with a generated `games/sms` and
`games/gamegear` tree (selection, folder switch, starting a game, going back to
the list, quitting). It writes `direct*.ppm` / `browser*.ppm` screenshots.
It needs only a host `gcc` and `python3`.

### Status

Verified only on the PC stub harness with the generated test ROMs (Z80, VDP,
background rendering and scrolling, palette, input, the game list and
switching between games, scaling to all supported LCD sizes, clean under
AddressSanitizer/UBSan). The directory listing of the FAT driver (SD mode) is
written from reading its source and has not been run. **Not tested with real games,
with the ARM toolchain or on a real phone**, so speed on hardware is unknown.
The Master System image is scaled with a simple nearest-neighbour filter, so
fine details (small text) can look rough.
