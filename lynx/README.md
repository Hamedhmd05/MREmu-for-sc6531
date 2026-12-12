# fplynx - émulateur Atari Lynx pour fpdoom

Cœur d'émulation : **Handy** (via libretro-handy, licence zlib, voir `THIRD_PARTY.md`). Cette archive contient le cœur,
la couche plateforme (écran, touches, sélecteur de ROM, menu, états) et un banc de test PC.

> **État : testé sur PC uniquement, avec une maquette de la couche fpdoom. Jamais compilé pour ARM ni lancé sur un
> téléphone.** Voir « Ce qui n'est pas vérifié ».

## Utilisation
`fplynx.bin [rom]` : sans argument, un sélecteur liste les `.lnx`, `.lyx` et `.o` du dossier `/lynx` de la carte SD
(sinon la racine) et permet de changer de dossier. Aucune BIOS à fournir : Handy a une ROM de démarrage intégrée.
Les ROM commerciales sont à fournir par toi-même.

| Touche | Action |
|---|---|
| Directions (ou 2/4/6/8) | croix du Lynx (suit la rotation de l'écran) |
| Centre ou 5 | A |
| Soft gauche, 1 ou 0 | B |
| 7 / 9 | Option 1 / Option 2 |
| `*` | Pause |
| `#` | écran ajusté / pixels 1:1 |
| Soft droite | menu : reprendre, écran, rotation (auto selon la ROM, aucune, 90°, 180°, 90°), frameskip, compteur de vitesse, **sauver / charger un état**, reset, retour à la liste |
| Power + soft droite | quitter |

Les sauvegardes EEPROM (jeux qui en ont) et les états sont écrits à côté de la ROM sous un nom 8.3 : `NOM.EEP`, `NOM.STA`
(si le nom dépasse 8 caractères : 5 caractères + 3 chiffres de somme de contrôle). L'écriture dépend donc de la bibliothèque FAT de fpdoom
(`LIBC_SDIO=3`, `FAT_WRITE=1`, comme fman) ; elle est expérimentale.

## Pas de son
Aucune API audio de fpdoom n'étant connue, le son est désactivé (`gAudioEnabled = FALSE`), ce qui économise aussi du CPU.

## Vitesse
Le Lynx a un 65C02 à 16 MHz plus des circuits graphiques : c'est exigeant. Le programme cale l'émulation sur le temps réel et
saute des images si le téléphone est trop lent (frameskip auto). Le menu a un **compteur de vitesse** (« 100% -n » = vitesse
du jeu, n images sautées par seconde) : c'est la première chose à regarder sur ton téléphone. Handy tourne sur des machines
de classe ARM926 (consoles Dingux), mais **je n'ai pas pu mesurer la vitesse sur ta puce**.

## Compilation
Dépose le dossier à côté de `fman/` dans l'arbre de fpdoom et lance `make` (le `Makefile` suit celui de fman). Le cœur est en C++98
compilé avec `-fno-exceptions -fno-rtti` et lié **sans libstdc++** (`cxxrt.cpp` fournit `new`/`delete`) ; ce point est vérifié sur PC
(`-nostdlib++`). Le `Makefile` n'est pas testé.

### Ce que le cœur demande à la libc
Vérifié par `nm` sur les objets : `fopen fclose fread fwrite fseek ftell malloc free realloc memcpy memmove memset strcmp strcpy
strncpy strlen strrchr sprintf` (+ `snprintf qsort strdup strcasecmp` pour `main.c`, déjà utilisés par fman). `calloc`, `strlcpy`,
`strlcat`, `floor` et `assert` ont été remplacés ou retirés. Si `sprintf` manque, il n'est utilisé que dans des messages d'erreur rares.

## Ce qui n'est pas vérifié
- compilation avec la vraie chaîne fpdoom (C++ accepté ? `compile_cc -x c++` ?), et sur la vraie bibliothèque FAT ;
- vitesse réelle, mémoire disponible, comportement de l'affichage (`sys_wait_refresh`/`sys_start_refresh` copiés de fman) ;
- ergonomie des touches et appuis simultanés sur le clavier (matrice du téléphone) ;
- jeux réels : seul un programme de test maison (`tools/mkhomebrew.py`, 16 bandes de couleur, réagit aux boutons) a été lancé ;
  les `.lnx` commerciaux n'ont pas pu être essayés ici.

## Tests (PC)
```
sh test/build_host.sh          # construit ./test_lynx_asan (cœur + glue, ASan/UBSan, maquette FAT)
python3 tools/test_lynx.py     # 14 vérifications : affichage, bouton A, rotation, 1:1, états, ROM invalides, 4 tailles d'écran
python3 tools/fuzz_lynx.py     # 8 sessions aléatoires de 500 actions (aucun plantage, aucune fuite)
```
`tools/mkhomebrew.py sortie.o` fabrique la ROM de test (programme 6502 de 40 octets + bitmap), utile aussi pour tester une
nouvelle plateforme sans jeu commercial.

## Fichiers
`src/main.c` plateforme, `src/lxwrap.cpp` pilote Handy, `src/cxxrt.cpp` support C++, `compat/` remplace libretro-common,
`core/` Handy, `test/` banc de test + maquette FAT/syscode, `tools/` scripts.
