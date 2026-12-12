# fpmre - MRE (.vxp) Application Launcher for feature phone

MRE (MediaTek Runtime Environment) applications are **native ARM programs** that request their system functions (`vm_*`) by name. MREmu runs them by emulating the processor; here the chip is itself ARM, so **fpmre loads the application and runs it directly at native speed**, providing the `vm_*` functions (`src/mrert.c`).

## Compilation

```bash
# From the fpdoom root directory (parent of fpmre)
make -C fpmre TOOLCHAIN=arm-none-eabi CHIP=0 LIBC_SDIO=3
```

- `TOOLCHAIN=arm-none-eabi`: ARM bare-metal toolchain
- `CHIP=0`: target all (# 0 - detect, 1 - SC6531E, 2 - SC6531, 3 - SC6530)
- `LIBC_SDIO=3`: SDIO library for SD card

The generated binary is located at `fpbin/fpmre.bin`.

## Installation on Phone

1. Copy fpmre.bin to the SD card ( `fbin/fpmre.bin`)
2. Add the following entry to `config.txt`:
   ```
   |MREmu| fpbin/fpmre.bin $@0
   ```
3. Restart the phone and launch fpmre from the fpmenu

## What's New in v0.5.25: RXManager Fixed (Trial), Speed, Residual Magenta

- **`.mrp` Extensions (RXManager's `game.ext`)**: v2 dump analysis: `game.ext` (loaded at 040CAB38) checks IMEI/IMSI with a 2-string-pointer table ("aux", "m625") stored in its data (r9+4, r9+8). These values, `0x9CAB8` and `0x9CABC`, are link addresses (RO bound to 0x80000, plus 8-byte "MRPGCMAP" header) that the MTK loader relocates but iacMrp does not. Fixed at runtime (`src/mrefix.c`): on first read of an address in 0x80000..0xBFFFF in an extension, the exception handler finds the "MRPGCMAP" header, recalculates `value + base + 8 - 0x80000` for registers and the first 256 bytes of the r9 area, then re-executes the faulting instruction (fpdoom's exception stub resumes at `lr-8`). `mre_except_tramp` reloads r4..r14 after the handler. Log: `fixup: N ptrs @0009CAB8`. PC test: `test/fixtest.c`. NOT tested on phone; limited to 8 fixups per launch.
- **Speed**: `mrert.c` (blt, layers), `mreimg.c`, `zinf.c` and `mreaudio.c` are compiled in ARM `-O2` (instead of Thumb `-Os`, fpdoom default, slow for pixel loops: see Makefile's `HOT_CFLAGS`). Overlay (Log overlay: Always): 2nd line `blt.. cmp.. io.. dec..` = milliseconds per second spent in image copies, layer composition, file reads, and image decoding: a photo of this line while playing Subway Surfers / Danger Dash shows where time goes.
- **Residual Magenta**: `pink=1` option (default): pure magenta pixels 0xF81F remaining in the final image are displayed as black ("transparent" color the app didn't declare: pink frame). `pink=0` in `/mre/fpmre.cfg` to disable.

## What's New in v0.5.24: App Icons

- The selector (list, grid) and info screen display each app's **real icon**: logo image (`.vxp` `AppLogo.img` resource, otherwise `icon*.gif/png`), scaled to 32x32 (`src/mreicon.c`). JPEG logos are not decoded (no icon: colored letter as before).
- **Cache**: `/mre/icons/Ixxxxxxxx.ico` (2 KB per app, or `/mre/` if folder can't be created). Icon created when opening an app (info screen) or via **Menu > Scan icons** (reads each `.vxp`/`.vre` in folder without cached icon; any key = stop). Cache invalidated if file size changes.
- `vxp_scan_resources()`: reads resource table without loading the app. PC test: `test/icontest.c` (extraction on 8 real `.vxp`) and a `tools/test_mre.py` scenario.

## What's New in v0.5.23

- **First `fpmre_crash.bin` Analysis** (iacMrp 1.5Mb + RXManager): code at `pc` is an ARM `strcmp` (RVCT, 4-byte words) from the extension, executing correctly (valid bytes: NOT a cache issue); crashes reading `r0 = 0009CAB8`, an address not in app memory. `r9` = 040E274C (extension RWPI data base). First `strcmp` argument is therefore an invalid pointer (likely unrelocated value read from extension table).
- **v2 Dump**: adds 512 bytes of stack (return address = `strcmp` caller) and 3×64-byte blocks at `r9`, `*r9`, `**r9` (extension data table).

## What's New in v0.5.22

- Compilation fix: `cp15` instructions for `wt=1` option are in an ARM assembly block (error "does not support mrc ... in Thumb mode").

## What's New in v0.5.21: Native Extension Diagnostics (RXManager under iacMrp)

- **Finding** (photos of iacMrp 1.5Mb + RXManager4.5.mrp): three crashes (`far=0009CAB8` with `lr=01010101`, `UNDEF` mid-function, `far=0` with `lr=000011D8`) at different addresses each run, all in app heap (beyond `reserved`), so in native code iacMrp loads in memory. RXManager's `cfunction.ext` is mixed ARM/Thumb code ("MRPGCMAP" + code, r9 = data base); entry point at byte 8.
- **More Complete Crash Log**: `cpsr=` (bit 5 = Thumb), `r8`..`r12`, `[pc-8]` and `[pc]` (bytes of crashing code, if in app memory).
- **Binary Crash Dump** `/mre/fpmre_crash.bin` ("FPCR" header, registers, 256 bytes before and 512 after pc, 256 bytes stack) written on every crash: send this instead of photos.
- **Trial Option `wt=1`** in `/mre/fpmre.cfg` (ARM926 only): RAM goes write-through while app runs, then restores. If RXManager crashes disappear with `wt=1`, cause is cache (code written to memory then executed without sync). Slower; NOT tested on phone; `wt=0` or remove line to disable.

## What's New in v0.5.20: FAT32 Long Names (Creation) with Patched `microfat`

`microfat` (fpdoom) already read FAT32 with long names (LFN), deleted them correctly, but only CREATED 8.3; fpmre worked around this with `DS7C~A5F.SAV` aliases. Now:

- **`fpdoom_patch/microfat.c` + `microfat.h`** (patched copy of fpdoom/fpdoom/, diff in `lfn_create.diff`): `fat_create_name()` creates real long names (LFN entries + unique short name `LONG_N~1.TXT`, checksum, case preserved) when name isn't 8.3: ASCII, no `" * / : < > ? \ |`, 195 chars max. Directories (`fat_make_dir`) benefit too. 8.3 names created as before. `-DFAT_LFN_CREATE=0` to disable.
  **Installation**: copy both files to your fpdoom tree's `fpdoom/fpdoom/microfat.c` and `microfat.h`, then recompile fpmre (and other fpdoom apps to benefit). Without this copy, fpmre keeps aliases as before.
- **`src/mrefs.c`**: if `FAT_LFN_CREATE` defined (patched microfat), non-existent long name created as-is; old alias kept only if it already exists (files written by previous versions) or name not representable (non-ASCII chars).
- **Limits**: reading/searching non-ASCII names: still `?` (microfat reads LFN as ASCII); FAT32 only (no FAT16/exFAT); MBR card.
- **Tests** (`tools/test_fat.py`, `test/fat_host.c`): real patched `microfat.c` runs on PC (ASan/UBSan) on FAT32 image created by script; independent re-read (FAT analyzer in script) verifies 29 points: LFN checksum, order, distinct short names (~1, ~2), content, FAT1 = FAT2, delete/reuse, root dir multi-cluster, rejected names. `tools/test_mre.py` with `FPMRE_LFN=1` for `-DFAT_LFN_CREATE=1` build. NOT verified: on real phone and by Linux/Windows kernel (no vfat driver here): test on spare card first.
- Bug found by these tests: directory end (0x00 byte) left before entries created in next sector hid files; skipped free entries now marked "deleted" (0xE5).

## What's New in v0.5.19

- `vm_get_path` implemented (directory of full path, up to last `\\`): 1_5Mb_iacMrp240320 stopped on it (`? vm_get_path`).
- `open name!8.3 m1 /mythroad/24...` log lines are missing config file existence tests (non-8.3 name not found with current FAT lib); they don't crash the app.
- RXManager4.5.mrp crashes under iacMrp240320 (`UNDEF`, `lr=01010101`): crashing code in app heap (extension native `cfunction.ext` from `.mrp`), not in app; cause unidentified.

## What's New in v0.5.18: Gameloft Crash (Snake, Tetris, Gangstar) Found, "Quit App", Code Loaded from .mrp

- **Snake / Tetris / Gangstar (`strlen(NULL)`)**: cause found reading ARM code of games (function at `app+16FC8`). Game calls `vm_get_vm_tag(file, 5, NULL, &size)` to get ONLY tag 5 size (SDK version), then re-reads with 16-byte buffer and builds "a.b.c.d" string. Our version refused NULL buffer (-2) without writing size: string stayed NULL and game did `strlen(NULL)`. Now: NULL buffer = returns 1 and tag size in `*buf_size`. If path from `vm_get_exec_filename` unreadable but same name as launched app, tag read from app itself. Log shows first 6 calls: `tag N buf=B -> R sz=S`.
- **Menu "Quit App"** (DIAL key in game): did nothing (menu returned 1 but app not stopped). Now app stops and returns to selector (`mre_request_exit`).
- **iacMrp2023 After Loading `cookie.mrp`**: crash in app heap (`app+5A138`, beyond code): iacMrp reads native code (`.mrp` extension) into buffer then executes. Data cache not cleaned: `vm_file_close` now cleans data cache and invalidates instruction cache when bytes read from file. NOT verified on phone.
- **Rambo**: works (photo); a few parasitic lines/rectangles remain on logo screen, to investigate.

## What's New in v0.5.17: iacMrp2023 Loads `cookie.mrp`, Gameloft Crashes, `vm_dd_*`

- **`.mrp` Packages (iacMrp2023...)**: iacMrp looks for `E:\\mythroad\\name.mrp`. If not found, fpmre searches SAME name in order: launched app folder, `/mythroad`, `/fpdoom/fpmre/APP`, `/fpdoom/fpmre`, `/APP`, `/mre/c/mythroad`, `/mre/fs/e/mythroad`, `/mre`, root. First found used (log: `mrp -> path`). Applies to `vm_file_open` (read), `vm_file_get_attributes`, and resource read by name. Other file types unchanged. `e:` remains SD card root (v0.5.16 announced `e:` = `/mre/fs/e` but didn't have it in code: nothing moved).
- **Crash Screen**: `api=` lines (last `vm_*` function called) and `<` `<` (two previous). For `strlen(NULL)` (r2=01010101, r5=80808080): faulty function likely one of these three.
- **`vm_midi_play_by_bytes`**: unknown format (MP3, AMR, Gameloft formats) not played but returns "success" (log: `audio fmt? XXXXXXXX len=N` once). Snake/Gangstar/Tetris crash followed this call directly (log `> vm_midi_play_by_bytes` then ABORT).
- **Unreadable Images** (`vm_graphic_load_image` / `_cf`): instead of error code (-8) leading to `NULL+6` (Tetris, Gangstar), empty 16x16 transparent image returned (log: `img fail XXXXXXXX n=..`). Format `34 01 ...` still not decoded.
- **`vm_dd_*`** (Rambo): `initialize_clip_rect`, `set_clip`, `reset_clip`, `clean`, `copy` (no mirror/rotate), `load_image`, `get_img_property`, `get_frame_number`, `active_layer`, `img_flood`, `flood_4_regional`, `blt_all_cutting_frames`.
- **Memory**: after `vxp_load`, entire `.vxp` file no longer kept in RAM; only resources recopied (`vxp_detach`).
- **PC Tests**: 27 fake app tests (new: `.mrp` fallback); v0.5.16 MIDI test expected failure for invalid data and already failed; JPEG test now expects empty image.
- **Binary**: NOT recompiled in this environment (no ARM compiler). Compile with `make` (your GCC toolchain); previous archive's `fpmre.bin` removed.

## What's New in v0.5.16: B310E Backend Stabilized and MIDI by Resource

- **Built-in Speaker Test**: Settings → Test speaker plays 440 Hz tone independent of games; any key stops. Initialization or DMA start failure logged. Poller also abandons transfer not progressing after 100 ms.
- **B310E Audio**: speaker selection also reproducing B310E headphone GPIO disable; DMA poller accumulates DA0/DA1 end flags separately (both channels don't necessarily end same cycle). Block DMA interrupts no longer enabled: FPMRE polls hardware flags and must not enable IRQ20 without installing handler. Buffers use `clean_invalidate_dcache_range`, present in FPDoom.
- **MIDI by Resource ID**: added `vm_reg_res_provider` and registered provider call in `vm_midi_play` / `vm_midi_play_ex`. Before, these APIs returned fake handle without reading resource: multiple apps could believe music playing while no MIDI stream created.
- **Compilation Compatibility**: `mrecall.c` uses `apsr_nzcv` state name instead of `r15` in CP15 MRC; Makefile rule keeps `-fno-toplevel-reorder` with GCC, omits with Clang.
- **PC Validation**: SDK prototype verification (1177 prototypes read, 0 error/warning), software WAV/MIDI tests, extension tests, MIDI-by-resource regression test.
- **ARM Validation**: `CHIP=2`, `TWO_STAGE=0`, `LIBC_SDIO=3`, ARMv5TE/Thumb binary built with Clang 17 (LTO disabled). Not yet phone validation; analog audio output still to test on target hardware.

## What's New in v0.5.15: New UI, Old VRE Apps, Heap, Crash Diagnostics, CPU Speed

- **New UI** (from `ui_mockups.zip`): 8 themes (Cyan, Amber, Green, Blue, Mono, Contrast, Retro, Purple), **list** selector (icon, name, type, size) or **grid** (key **#** to switch view, **\*** to go up folder), context menu (left soft: Open / Run now / Settings / view), **App Details** screen (ADS/GCC type, memory, image), **Settings** screen (theme, view, frame cap, watchdog, log, cache sync, magenta, image properties, **CPU speed**) saved in `/mre/fpmre.cfg`, message boxes, **crash screen** (address, registers, stack) and boot screen. **Old UI**: copy `alt/main_old_ui.c` over `src/main.c`.
- **Old VRE Apps (`.axf`, "Bad tag table" / "Not a usable .vxp")**: file footer `VREEXEC` + signature `aabbddee cccccccc` now read (tag list before `VREEXEC`, requested memory = tag 0x13 or 4, name = tag 6). 5 `.axf` from `axf.zip` load. Whether game runs then depends on APIs used.
- **Heap = Requested Memory + Image**: before, requested memory ("Memory asked") included code, so `iacMrp2023_full_2048k` (2048 KB) had only ~1.3 MB heap and its `malloc(0x1B3000)` failed. Fallback to old size if memory low.
- **Crash**: log now contains r0-r7, lr (with app offset) and start of stack, to find faulty caller.
- **CPU Speed** (Settings): framework already sets CPU to chip max at boot (208 MHz on SC6530); option only allows LOWERING (battery saving), not increasing. Uses same registers as `get_cpu_freq` from syscode.c; default = boot frequency.
- Fixed: exception handlers overwriting vector return register.

## What's New in v0.5.14: File Selectors, Text Formatting, More APIs, Frame Limiter

- **SDK File Selectors**: `vm_selector_run`, `vm_folder_selector_run`, `vm_folder_browser_run`. fpmre UI (same as app picker) opens over app, modal; filter by type (all / images / text); folder: left soft "Select" chooses current folder; cancel = `callback(NULL, 0)`. Callback called just after app returns to loop (async behavior like real MRE) with UCS-2 path `e:\folder\file`, then app gets repaint message.
- **`vm_sprintf`, `vm_wsprintf`, `vm_vwsprintf`, `vm_sscanf`** (`src/mreext.c`): didn't exist, so all `sprintf`-formatted text from GCC/RVCT apps stayed empty or garbage (probably the "step:!f" puzzle). Also: `vm_wstarts_with`, `vm_wends_with`, `vm_ends_with`, `vm_string_equals_ignore_case`, `vm_wstrcmp_ignore_case`, `vm_lower_case`, `vm_upper_case`, `vm_safe_wstrcpy`, `strtoi`, `vm_get_filename`, `vm_tmp_filename`.
- **Images**: `vm_graphic_draw_image_from_file` (before: "no decoder" although decoder exists), `vm_graphic_draw_resized_image_from_memory` / `_from_file` (scaling).
- **System**: `vm_get_disk_info`, `vm_file_get_modify_time`, `vm_global_get_max_alloc_size`, `vm_malloc_topmost` / `vm_realloc_topmost`, dynamic arrays `vm_create_dyn_array`... (same layout as SDK struct), `vm_is_support_pen_touch` (0: no touch), `vm_is_support_keyborad`, `vm_sim_card_count`, `vm_get_sys_time_zone`, `vm_app_log`... (honest stubs instead of silent 0).
- **Font**: `vm_graphic_set_font`, `vm_font_set_font_style` (no more "?" in log), accented letters (é, à, ç...) displayed as base letter instead of "?". Faster text drawing (clip once, skip empty lines, ignore off-screen chars).
- **Frame Limiter ("Frame cap", info screen key 8: Off / 20 / 30 / 50 ms, default 30 ms)**: multiple `flush` per game frame blocked CPU each time until screen refresh end. If last display < N ms ago, next deferred (displayed at next opportunity). Compare with `fps` counter (Log overlay = On).
- PC Tests: 26 fake app tests (formatting and dynamic arrays) + `test/exttest.c` (selector flows).

## v0.5.13: Link Fix (`undefined reference to sys_wdg_feed`): watchdog functions now in fpmre_v05/src/main.c; fpdoom/ (syscode.c...) no longer modified, only fpmre_v05 folder changes.

## What's New in v0.5.12: No More Battery Pull When App Freezes

Three protections (NOT TESTED on hardware; ARM assembly couldn't be assembled on PC):

1. **App Crash** (invalid memory access, illegal instruction, prefetch abort). Before, framework looped indefinitely in exception vector: total freeze. Now fpmre installs own handlers (`install_handlers`, main.c): app stopped (`mre_abort`, mrecall.c: return from outermost `mre_call` from any mode) and log shows `ABORT fsr=.. far=..` then `pc=XXXXXXXX app+YYYY` (YYYY = offset in app: find in ELF/.vxp with disassembler). Crash outside app: phone reboots after 0.5s instead of freeze.
2. **App Looping on API Calls** (the `busy: ...` log case): key that quits fpmre (Power + right soft) stops it, even if event loop not running (check every 1024 API calls, only if main loop hasn't run for 1.5s; healthy app unaffected).
3. **App Frozen Without API Calls** (pure loop, e.g. busy wait): hardware watchdog, **"Watchdog 30s" option** (info screen key 7, default Off). Armed at app launch, reloaded every second by main loop / API calls / each frame, stopped at close. If app doesn't yield for 30s, phone reboots automatically. `main.c`: `mre_wdg_start/feed/stop` (same sequence as `sys_wdg_reset` from syscode.c, HIGH then LOW load like Linux sprd_wdt driver; defined in fpmre to not touch shared fpdoom files). **Verify first with healthy app**: if phone reboots after ~30s while app works, reload not working -> leave option Off and tell me.
Fixed in passing: misplaced line in v0.5.12 prep caused app to launch twice in PC tests (caught by test).

## What's New in v0.5.11: Subway Surfers Lag, "Canvas Table Full", Hang Diagnostics

- **Canvas Table**: 768 → 4096 slots with hash index (handles are addresses; linear search costly each call). Message becomes `canvas table full (4096)`. Game keeping thousands of live canvases likely leaking (canvases never freed).
- **Speed**: `rotate` / `mirror` (used by Subway Surfers) clip first then walk source and dest by strides, no per-pixel `put_px`; `blt` with transparency key: unrolled loop; image-to-screen copy in single `memcpy` when width matches.
- **Display Stats** (Log overlay = **On**, top-left): `NNfps lcdNNNms` = frames per second and ms per second waiting for screen. If `lcd` near 1000, game screen-limited; if small, CPU (game + emulation) limited.
- **Busy-Loop Detector**: after 300000 API calls without frame displayed or event loop return, log writes `busy: <function>` (function around which app spins). Game frozen in own code (no API call) writes nothing.

## What's New in v0.5.10: GCC Apps Stuck on "Entry at … / GCC Start…" (HexView, FileMgr)

Cause: ELF relocations. `R_ARM_ABS32` always added base address, even for **undefined weak symbol** (`_ITM_registerTMCloneTable`, `__register_frame_info`, `__libc_fini`...). GCC startup code (`frame_dummy`, init_array) tests "if non-null, call": value became `base`, so it called start of region (ELF header executed as code) -> hang before any API call. Now: value = S + A like dynamic linker (S = base + symbol value if defined, 0 otherwise) for ABS32 (2), GLOB_DAT (0x15), JUMP_SLOT (0x16); RELATIVE (0x17) = base + A. Verified on hexview_ok.vxp and filemgr_ok.vxp: 9 affected words = 0 after load. PC test added (`tools/mkvxp.py`, `gcc_reloc.vxp`: defined symbol, weak undefined in ABS32 / JUMP_SLOT / GLOB_DAT).

## What's New in v0.5.9: Gameloft Frozen After `create_canvas_cf`, Pink Frames in Shooter

- **`vm_graphic_create_canvas_cf` / `load_image_cf` Respect Format**: 24-bit (B,G,R) and 32-bit (B,G,R,A; premultiplied PARGB) allocate w*h*3 or w*h*4 bytes. Before, every canvas was 16-bit buffer (w*h*2): game creating 32-bit canvas wrote beyond -> heap corrupted (`malloc FAIL`, freeze). `blt`/`blt_ex` know how to copy 24/32-bit source to 16-bit dest (alpha blended); drawing INTO 24/32-bit canvas still no-op (TODO).
- **"Magenta Transp" Option** (DIAL menu, default On): 0xF81F always transparent in `blt` / `rotate` / `mirror` sources. Shooter's pink sprites likely from magenta pixels copied without transparency key; set Off if legitimate magenta image disappears.
- **Diagnostic Log** (first 8 calls): `cc cf=N WxH -> handle` (create_canvas_cf), `trc h=... XXXX` (value passed to canvas_set_trans_color), `img_cf cf=N WxH`. Useful to see what transparency key games actually use.

## What's New in v0.5.8: Pink Textures, Slowness, Memory (Subway Surfers, Puzzle, Shooter, Gameloft)

- **Pink Frames Around Sprites**: PNG with alpha gets key 0xF81F (magenta); when game then called `canvas_set_trans_color`, its key REPLACED PNG's and transparent pixels became pink. Two keys now separated (app key + image alpha key, `trans_color_index` byte of header); `set_trans_color(-1)` (VM_NO_TRANS_COLOR) disables app key.
- **Speed**: `blt`/`blt_ex` clip rectangle once then copy by lines (`memmove` when no transparency) instead of testing each pixel; `fill_rect` fills by lines; `flush_layer` copies opaque layer lines and clears background only if first layer doesn't cover screen.
- **Overlay Log "Auto" (Default)**: visible only 8s after new line (redrawing 6 text lines each frame costly). DIAL menu -> "Log overlay": Off / Auto / On (On = as before, useful to find where game hangs).
- **Memory**: canvases (images, sprites) allocated in host memory not app heap (`malloc FAIL 00002978` from Gameloft); fallback to heap if host out of memory; `canvas no mem` line if both fail.
- Reverted/Unchanged: MREmu image properties default, `get_canvas_buffer` = handle, frame index ignored.

## What's New in v0.5.7: Cause Found for "LOADING..." Hang (Gameloft)

Log showed `prop h=0410B098 240x109 f1`: game asks `vm_graphic_get_img_property(canvas, 1)` (frame 1, SDK indexes start at 1). fpmre only answered for frame 0 and returned NULL, which game dereferenced. Now frame index ignored (one image per canvas, like MREmu), for `get_img_property` and `get_img_buffer`.

## What's New in v0.5.5: Hangs After `vm_graphic_get_img_property` (4 Game Photos)

Four games (Gameloft racing "LOADING...", Gameloft blue screen, Subway Surfers, "Open music??" menu) all stopped after same sequence `load_image(_cf)` → `canvas_set_trans_color` → `get_img_property` → `get_canvas_buffer`. Fixes (not phone-verified, PC tests OK):

- **REVERTED in v0.5.6 (key 6 unchanged)**: defaults restored as MREmu ("packed" properties, `get_canvas_buffer` = handle): v0.5.5 caused "malloc FAIL" at Gameloft logo. Key 6 remains to test SDK layout on phone.
- **Image Property Layout** (v0.5.5, old default): `vm_graphic_get_img_property` returns SDK `frame_prop` struct (natural alignment: width@6, height@8, trans565@14, size@16). Until v0.5.4 was MREmu "packed" layout (width@5, height@7), so app reading `->width` / `->height` got absurd sizes (e.g. 240x320 read as 16384x1). **Info screen key 6**: toggles SDK / MREmu to compare on phone; `-DMRE_PROP_MREMU` changes default.
- (Reverted) `vm_graphic_get_canvas_buffer` returned **pixel buffer** (SDK: "display buffer") instead of handle; `get_canvas_buffer_size` = w*h*2. blt/get_pixel/fill_rect... still accept both.
- `VMUINT8` args (`frame`, `cf`) masked: ADS app may leave high bits non-zero (before: `frame == 0` false -> NULL -> deref).
- `vm_graphic_load_image_cf`: 24/32/PARGB format no longer fails (-8): decoded to 16-bit, reported once (`load_image_cf cf=N -> 16 bits`).
- **Layers**: `vm_graphic_delete_layer` accepts any order (before: only last -> leak then "no more layer" after few load levels); `MAX_LAYERS` 16; `layers full` line if exhausted.
- Canvas Registry: 192 → 768 (Gameloft games load hundreds of sprites).
- **Diagnostic Log**: first 6 `load_image` write `img WxH n=<bytes> h=<handle>` and first 6 `get_img_property` write `prop h=<handle> WxH f<frame>`. If game still hangs, photograph these lines (DIAL -> "view log"): we'll see actual size served to app.

## What's New in v0.5: APIs Aligned with Official SDK (Compatibility Regression Fix)

**Cause of Compatibility Drop.** In v0.4, some functions added "from MREmu" had **invented** signatures, different from official SDK (`MRE-sdk/sdkinc`). Missing function = stub returning 0 (app handles); present function with wrong signature is worse:

- `vm_get_imei()`: SDK **returns** `char *`; v0.4 took `(buf, len)` and wrote to `r0` (= garbage) -> memory corruption;
- `vm_get_language_ssc(char *ssc)`: single arg; v0.4 took two and wrote via uninitialized `r1` -> memory corruption;
- `vm_load_resource(char *name, int *size)`: SDK returns `vm_malloc` buffer (NULL if absent); v0.4 took `(id, buf, size)` and returned `-1` that app took as pointer -> crash. Resource section format also invented (see below);
- `vm_file_copy(dst, src, cb)`: SDK puts **destination first**; v0.4 copied backwards (risk overwriting source);
- `vm_tcp_connect(host, port, apn, cb)`, `vm_udp_create/sendto/recvfrom`, `vm_vibrator_on()`, `vm_audio_play_file(name, cb)`, `vm_set_volume` (void), `vm_midi_play(resid, ...)`: args or returns different from SDK;
- `vm_graphic_draw_image_from_file(layer, x, y, name)`: arg order wrong; `vm_graphic_flush_layer_ex(..., x1, y1, x2, y2)`: corners, not width/height;
- `vm_wstrcpy/cat/ncpy`: SDK returns int (like MREmu: -1 if null pointer, else char count), not pointer;
- `vm_graphic_textout_to_layer` returns `VM_GDI_RESULT`.
Removed (absent from official SDK, invented): `vm_graphic_draw_image(_ex)`, `vm_graphic_get_layer_width/height`, `vm_save_log`, `vm_pen_get_state`, `vm_get_signal_strength`, `vm_get_screen_contrast`, `vm_*_backlight_level`, `vm_get_current_language`, `vm_get_local_time_offset`, `vm_get_sdk_version`, `vm_dns_get_ip_by_host`, `vm_tcp_is_readable/writable`, `vm_udp_bind`, `vm_audio_get/set_volume`. App asking for them falls back to stub (log "? name").

**v0.5.1 Additions** (from Gameloft game log: `? vm_get_vm_tag`, `? vm_graphic_create_canvas`, `? vm_graphic_get_canvas_buffer`): `vm_get_vm_tag`, `vm_graphic_create_canvas(_cf)`, `vm_graphic_release_canvas`, `vm_graphic_get_canvas_buffer(_size)`, `vm_graphic_get_img_buffer`, `vm_graphic_canvas_set_trans_color`. Canvas allocated in app heap (32-byte "MTKCANVAS" header + 16-bit pixels); like MREmu, `get_canvas_buffer` returns handle itself and `blt`/`get_pixel`/`fill_rect`... accept both canvas and its pixel buffer.

**v0.5.2 Additions** (Gameloft game: textless menu, `? vm_graphic_roundrect / blt_ex / mirror / rotate / fill_roundrect / fill_polygon`): `vm_graphic_roundrect`, `fill_roundrect`, `ellipse`, `fill_ellipse` (+ `_ex` variants with layer handle), `polygon`, `fill_polygon`, `blt_ex` (alpha 0-255), `rotate` (90/180/270 clockwise), `mirror` (X = left-right, Y = up-down), `flush_layer_non_block(_ex)`, `get_layer_count`, `get_layer_buffer_size`, `textout_by_baseline`, `textout_to_layer_by_baseline`, `get_string_baseline`, `measure_character`, `layer_set_trans_color`. **Not Yet Done** (log will signal): image decoding (`vm_graphic_load_image*`, `draw_image_from_memory`, GIF), `*_cf` (ARGB colors), `set_font`.

**Sound (v0.5.2)** — `src/mreaudio.c/.h` + driver `src/audio_driver.c/.h` (provided by you, unmodified):
- WAV PCM 8/16-bit, mono/stereo, any frequency (resampled to 16 kHz): `vm_audio_play_file(_ex)`, `vm_audio_play_bytes(_no_block)` (content recognized by RIFF/MThd header, not extension);
- MIDI (SMF): small square-wave synth, 8 voices, drums = noise, volume/expression per channel, tempo; `vm_midi_play_by_bytes(_ex)`, `pause/resume/stop/stop_all/get_time`;
- MP3 / AMR / AAC: no decoder -> `vm_audio_play_file` returns -1 (app informed), unreadable MIDI plays silent as before;
- `vm_set_volume(0-6)` sets codec volume; end callbacks (`END_OF_FILE` = 5 for audio, handle 1 + `STOP` = 2 for MIDI) returned to app from `mre_poll`;
- `mre_audio_pump()` (called by `mre_poll`) returns 512-sample block to DMA when free: if app takes > 32 ms/frame, audio cracks.
- **To Verify on Phone**: `audio_driver.c` couldn't run here. Needs `syscode.h` with `adi_read/adi_write`, `sys_wait_ms` and `clean_invalidate_dcache_range`, and `common.h` (`MEM4`) — provided by fpdoom tree like `sms/`. On PC, sound tested with simulated output (`test/audiotest.c`).

**v0.5.3 Additions** (Subway Surfers, Gameloft racing, 2 GCC app logs):
- Images: `vm_graphic_load_image(_cf)` (PNG all types except interlaced, GIF 1st frame including interlaced, BMP 1/4/8/24/32-bit; **no JPEG**: returns -8), `get_img_property`, `get_frame_number`, `get_img_property_ex`, `draw_image_from_memory` (`src/mreimg.c`, tested pixel-perfect against Pillow: `python3 tools/test_img.py`). Transparent pixels = 0xF81F (canvas transparency color).
- Old Graphics API: `vm_graphic_get_buffer`, `flush_buffer`, `vm_initialize_screen_buffer`, `lock/unlock` (full-screen layer created on demand).
- System: `vm_get_sys_scene`, `vm_get_language` (English), `vm_sim_get_active_sim_card`, `vm_get_imsi`, `vm_query_operator_code`, `vm_appmgr_*` (no apps installed), `vm_font_set_font_size`, `vm_kbd_set_mode`, `vm_res_init/deinit` (return 0: no `.res` string resource management), `vm_vsprintf`, `vm_global_malloc/free`, `vm_malloc_nc`, `vm_find_first/next/close`.

**Hang Diagnostics (v0.5.4)** — if app freezes without "? name" on screen:
- *Trace*: first time app calls a `vm_*` function, `> name` line added to log shown at bottom of screen. Last `> ...` on photo is last new function called before freeze. Disable with `-DMRE_TRACE_CALLS=0`.
- Warning Lines: `malloc FAIL <size>` (app heap exhausted), `img fail <4 bytes> n=<size>` (image not decoded: JPEG or interlaced PNG...), `img no heap`, `canvas table full`, `snd: codec init...` / `snd: codec ok` (if phone freezes right after "init...", it's `audio_codec_init` blocking; try `-DMRE_NO_AUDIO`).
- Canvas handles now validated by registry: error value (-8 if image couldn't decode) never read as address (`vm_graphic_get_canvas_buffer(-8)` read 0xFFFFFFF8: very likely cause of hangs after `vm_graphic_load_image` failure).

**Linker Rule (Chip)**: no `double`/`float` or 64-bit division, and no division by a *variable* (no `__aeabi_*`: libgcc not linked; constant divisions pass). Use `mre_udiv()` / `mre_sdiv()` (mreaudio.c). v0.5.2 had `double` in `init_notes`: fixed (int table).

**Resources.** Real format (MREmu's): `[name\0][offset u32][size u32]`… terminated by empty name; offsets relative to section start for compressed ADS, file positions for ELF `.vm_res` (uncompressed ADS or GCC). Names compared case-insensitive. Old assumed format ("count + id + offset + size") removed. `MAX_LAYERS` 4 → 8.

**Validation Tool: `python3 tools/check_sdk_api.py`** compares each `mrert.c` / `mrefs.c` function to SDK prototypes (arg count, pointer vs int, return). Run **at every API addition**: error (exit code 1) = signature not following SDK; golden rule: copy SDK prototype, not MREmu's (MREmu is C++ with its own types) or memory. PC tests also verify several (24 fake app tests + resources).

## What's New in v0.4

- **Long Names**: FAT lib only creates 8.3, so app writing `ds7c136d1e_0.sav` (Doom save) failed. Any non-8.3 path component not already existing replaced by stable alias: `DS7C~A5F.SAV` (4 chars + `~` + 3 hex digits of full name hash + extension). Same name always gives same alias (app re-reads what it wrote); files already present under long name (created on PC) still read under that name.
- **Append Mode** (`MODE_APPEND`): `r+b` then end-of-file, because FAT lib doesn't know `a` (old code fell back to `w+b` and erased file).
- **Open Failure Log**: `open <cause> m<mode> <path>` with cause: `isdir`, `name!8.3`, `nodir`, `readonly`, `nomem`, `exists-fail`, `absent`, `create-fail`. `create-fail` on 8.3 name in existing folder = FAT lib couldn't create entry (write-protected card? folder full?): photograph line.
- **MIDI/Audio**: `vm_midi_play*` return 1 (no sound, no error), `vm_midi_pause/stop`, `vm_audio_pause/resume/suspend_bg_play/resume_bg_play`, `vm_switch_power_saving_mode` return 0.
- Tests: 18 fake app tests (long name, append, MIDI), alias verification on fake disk.

## Usage

`fpmre.bin [app.vxp]`: `.vxp` selector from `/mre` folder (else root) → **Info Screen** (name, ADS or GCC, compression, requested memory, sections) → OK to launch, right soft to go back. On info screen, `5` toggles **Cache Sync** (ARM926 data cache clean + instruction cache invalidate after code copy). If app freezes immediately, try other setting.
In app: keys passed through (arrows, center = OK, left/right soft, 0-9, `*`, `#`, with repeat). **DIAL Key**: fpmre menu (resume, log, view log, quit). Power + right soft: quit immediately.

**Live Log**: last 6 lines displayed in yellow at bottom. Each `vm_*` function requested by app and not yet implemented appears with "?" (replaced by stub returning 0, or -1 for `vm_file_*`). If app freezes, **photograph screen**: last lines show how far we got ("Syncing caches", "Entry at …", "ADS start...", "Entry returned", then `?`).

## Implemented Functions (Over a Hundred)

Memory, callbacks (system, keys, pen), timers, time, `srand/rand`, UCS-2 strings, 16-bit graphic layers, drawing (pixel, line, rect, filled rect, `vm_graphic_blt` with transparency), ASCII text (8x16 font), `vm_exit_app` (v0.1); **v0.2:**
- **Files** (`vm_file_open/close/read/write/seek/tell/commit/is_eof/getfilesize/delete/rename/copy/mkdir/rmdir/get_attributes`) and **Directory Iteration** (`vm_find_first_ext/next_ext/close_ext`, `*` and `?` patterns);
- **Paths**: `e:\x\y` = `/x/y` on SD card ("removable drive" = card root); `c:\x\y` = `/mre/c/x\y`; no drive = `c:`. Missing directories created on write. fpdoom FAT lib only writes **8.3 names**: open failure logged with path;
- Drives and System: `vm_get_removeable_driver` (e), `vm_get_system_driver` (c), `vm_get_disk_free_space`, `vm_get_exec_filename`, `vm_has_sim_card` (0), `vm_get_imei` (zeros), `vm_get_volume/set_volume`;
- Charsets: `vm_ascii_to_ucs2`, `vm_ucs2_to_ascii`, `vm_chset_convert` (ASCII, UTF-8, UCS-2, UTF-16LE; GB2312 limited to ASCII, no Chinese table).
**Not Yet**: resources (`vm_load_resource`), images (BMP/GIF/JPEG/PNG), sound and MIDI, network (`vm_tcp_*`), polygons, rotation, `vm_graphic_blt_ex`, SMS…
To Add: write function in `mrert.c` (or `mrefs.c`) **with exact SDK prototype** (`MRE-sdk/sdkinc/*.h`), register in table, then run `python3 tools/check_sdk_api.py`; MREmu (`MREngine/*.cpp`) gives expected behavior.

## Supported Formats

ADS (type 0/1/5 or compiler 1): `ER_RO`, `ER_RW`, `ER_ZI` sections, position-independent code, `r9` = data base; **Compressed (zlib)** too;
GCC: `PT_LOAD` segments + relocations `R_ARM_RELATIVE`/`ABS32`/`GLOB_DAT`/`JUMP_SLOT`. Not Supported: GCC Compressed, VRE, other arch apps.

## Tested Files (Analysis)

- `aero-java-mre.vxp`: GCC, 2304 KB requested, 32 different MRE APIs, 28 done in v0.2 (remaining network `vm_tcp_*`).
- `filemgr_ok.vxp`: GCC, e_machine = 0 in ELF header (accepted since v0.2), 32 APIs requested, 31 done.
- `Asphalt_6…vxp`: ADS **Compressed**, 1500 KB; compressed format confirmed on this file (RO 273472 bytes, RW 13296 bytes); 82 APIs requested, 24 TODO (extended blt, audio, MIDI, resources, polygons…).

## Tests (PC)

```
sh test/build_host.sh          # builds ./test_mre_asan and ./selftest (ASan/UBSan, FAT mock)
python3 tools/test_mre.py      # loader (ADS, ADS compressed, GCC + relocations, invalid file); UI and runtime with fake app written in C (test/hostapp.c: layers, timers, keys, memory, 15 file/dir/iteration/UCS-2/UTF-8/blt tests, missing API stub, exit); 4 screen sizes; fuzz
```
`tools/mkvxp.py` creates synthetic `.vxp`. Fake app resolves functions by name like a real one.

## References

- **MREmu**: https://github.com/XimikBoda/MREmu — reference MRE emulator (C++, used to validate API behavior)
- **fpdoom**: https://github.com/ilyakurdyukov/fpdoom — bare-metal framework for Spreadtrum SC6530/SC6531/SC6531DA feature phones (base for fpmre)
