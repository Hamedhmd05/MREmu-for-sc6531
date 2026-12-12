# Code tiers et licence

`core/` contient **SMS Plus** (Sega Master System / Game Gear / SG-1000) de Charles MacDonald, avec les ajouts de
Eke-Eke (SMS Plus GX), tel que repris dans **retro-go** (ducalex). Licence **GNU GPL version 2 ou ultérieure**
(texte dans `core/COPYING`, crédits dans `core/CREDITS`). Le reste de cette archive (`src/`, `compat/`, `test/`, `tools/`)
est dérivé de ce programme et suit la même licence : si tu distribues le binaire, tu dois fournir les sources.

`src/font8x16.h`, `src/keytrn.c`, `src/lcd.c` viennent de fman.

## Modifications du cœur (toutes marquées « fpsms » dans le code)
| Fichier | Modification |
|---|---|
| `core/cpu/z80.c` | **`ARG16()` corrigé** : l'original lisait deux octets dans une seule expression (`ARG() \| ARG() << 8`), or chaque `ARG()` avance le compteur ordinal et l'ordre d'évaluation n'est pas défini en C. Un autre compilateur peut lire l'octet haut en premier (cela a fait échouer la ROM de test sous UBSan). Correction : deux lectures séquencées. **Ce défaut existe aussi dans retro-go.** |
| `core/render.c` | `8 << 28` et `4 << 28` en `unsigned` (décalage signé qui débordait) |
| `core/shared.h` | types de taille fixe (`stdint.h`), plus de `assert.h`, `malloc.h`, `math.h`, plus de `printf` (journal désactivé), `crc32_le` branché sur un vrai CRC32 (`fp_crc32`, dans `smswrap.c`) pour que la base de jeux du cœur fonctionne |
| `core/loadrom.c` | **BIOS ColecoVision embarqué retiré** (`coleco_bios.h` supprimé : ROM protégée) : la ColecoVision n'est pas gérée |
| `core/pio.c`, `core/sound/emu2413.c` | `#include <math.h>` retiré (aucune fonction de libm n'est utilisée) |

`compat/fpcompat.h` est inclus de force devant chaque fichier du cœur : remplace `calloc`, `abort`, `assert`, `abs`, `memcmp`
(pour ne pas dépendre de la libc de fpdoom).
