# Code tiers

`core/` contient le cœur d'émulation **Handy** (Atari Lynx) de K. Wilkins, tel que repris par **libretro-handy**
(Copyright (c) 1996-2004 K. Wilkins et contributeurs), sous licence zlib (texte dans l'en-tête de chaque fichier).

Conformément à la licence zlib, voici les modifications apportées (toutes marquées « fplynx » dans le code) :

| Fichier | Modification |
|---|---|
| `core/blip/Blip_Buffer.cpp` | `floor()` retiré (valeur positive : la conversion en entier suffit), pour ne pas dépendre de libm |
| `core/cart.cpp` | `memcpy` de taille nulle protégé par une macro (comportement indéfini avec un pointeur nul, ROM `.o`) ; garde `if (bank0size)` |
| `core/ram.cpp` | le destructeur libère `mFileData` même après `ContextLoad()` (fuite mémoire) |
| `core/handy.h` | inclut `string/stdstring.h` de `compat/` au lieu de libretro-common |

`compat/` remplace les quelques fonctions de libretro-common utilisées (fichiers, chemins) par des versions minimales
au-dessus de stdio. Le reste de `core/` est inchangé. Aucun BIOS Atari n'est nécessaire ni fourni : Handy utilise une
ROM de démarrage de remplacement.

`src/font8x16.h`, `src/keytrn.c`, `src/lcd.c` viennent de fman.
