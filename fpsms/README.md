# fpsms - Master System / Game Gear / SG-1000 pour fpdoom

Cœur d'émulation : **SMS Plus** (via retro-go, GPL-2.0, voir `THIRD_PARTY.md`). Même couche plateforme que fplynx (sélecteur
de ROM, menu, états, compteur de vitesse), adaptée à ce cœur.

> **État : testé sur PC uniquement, avec une maquette de la couche fpdoom. Jamais compilé pour ARM ni lancé sur un téléphone.**

## Utilisation
`fpsms.bin [rom]` : sans argument, un sélecteur liste les `.sms`, `.gg` et `.sg` du dossier `/sms` de la carte SD (sinon la
racine) et permet de changer de dossier. Aucune BIOS requise. Les ROM sont à fournir par toi-même.
Un `.gg` est toujours lancé en Game Gear, même sans en-tête ; un `.sg` en SG-1000 ; un `.sms` est détecté automatiquement.

| Touche | Action |
|---|---|
| Directions (ou 2/4/6/8) | croix |
| Centre ou 5 | bouton 1 |
| Soft gauche, 1 ou 0 | bouton 2 |
| `*` | Start (Game Gear) / Pause (Master System) |
| 7 | Select : Pause (Game Gear) / Start (Master System) |
| `#` | écran ajusté / pixels 1:1 |
| Soft droite | menu : reprendre, écran, frameskip, compteur de vitesse, sauver / charger un état, reset, retour à la liste |
| Power + soft droite | quitter |

Écran : Master System 256x192 (ou 224/240 lignes selon le jeu), Game Gear 160x144, réduit ou agrandi au plus proche voisin
pour tenir dans l'écran (240 px de large : SMS x0,94 ; GG x1,5).
États : `NOM.STA` ; sauvegarde de cartouche (batterie) : `NOM.SAV` (relue au lancement). Noms 8.3 à côté de la ROM (si le nom
dépasse 8 caractères : 5 caractères + 3 chiffres de somme de contrôle). L'écriture dépend de la bibliothèque FAT de fpdoom (expérimental).

## Pas de son, pas de ColecoVision
Aucune API audio de fpdoom n'étant connue, le son n'est pas sorti (le cœur tourne au minimum, 8 kHz, et les échantillons sont ignorés).
Le cœur gère aussi la ColecoVision, mais son BIOS embarqué dans retro-go est une ROM protégée : je l'ai retiré (`THIRD_PARTY.md`).

## Vitesse
Z80 à 3,58 MHz + VDP : bien plus léger que le Lynx. Le menu a un compteur de vitesse (« 100% -n » = vitesse du jeu, n images
sautées par seconde). **Je n'ai pas pu mesurer la vitesse sur ta puce.** Le cœur alloue environ 600 Ko de tables (rendu, Z80)
+ la ROM (jusqu'à 4 Mo).

## Compilation
Dépose le dossier à côté de `fman/` et `lynx/` dans l'arbre de fpdoom et lance `make` (même structure que fplynx). Tout est en C.
Fonctions de la libc demandées (vérifié par `nm`, en `-Os -ffreestanding`) : `fopen fclose fread fwrite fseek ftell malloc free
memcpy memset strcmp strcpy strlen strrchr strcasecmp exit` (+ `snprintf qsort strdup` pour `main.c`, déjà utilisés par fman).

## Ce qui n'est pas vérifié
- compilation avec la vraie chaîne fpdoom et vitesse sur ta puce ;
- jeux réels : seules deux ROM de test maison ont été lancées (`tools/mksmsrom.py` : 16 couleurs, bandes diagonales, réagit
  au bouton 1) ; aucun jeu commercial n'a pu être essayé ici ;
- sauvegarde de cartouche (`.SAV`) : écrite mais pas testée avec un vrai jeu à batterie ;
- ergonomie des touches.

## Tests (PC)
```
sh test/build_host.sh          # construit ./test_sms_asan (cœur + glue, ASan/UBSan, maquette FAT)
python3 tools/test_sms.py      # 15 vérifications : SMS, Game Gear (zoom, 1:1), bouton, menu, états, ROM invalides, 4 tailles d'écran
python3 tools/fuzz_sms.py      # 8 sessions aléatoires de 500 actions (dont une ROM de 40 Ko aléatoire) : ni plantage ni fuite
```
Ce banc a trouvé un vrai défaut du cœur (ordre d'évaluation dans `ARG16`, voir `THIRD_PARTY.md`).
