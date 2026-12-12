# Code tiers, licence et précautions

**Licence : GNU GPL version 2** (voir `COPYING`). Ce programme s'appuie sur **MREmu** (XimikBoda et contributeurs, GPL-2.0) :
le format des `.vxp` (ELF ARM + tags, variantes ADS et GCC, compression zlib des sections ADS), la disposition de démarrage des applis ADS
(cinq mots sous r9 : pile, `vm_get_sym_entry`, tas, fin du tas, taille de pile), les messages CREATE puis PAINT, les timers périodiques,
et la disposition des tampons de couche (en-tête « canvas » de 32 octets devant les pixels) viennent de la lecture de son code.
La différence : MREmu émule le processeur ARM (Unicorn) ; fpmre exécute l'appli directement, car la puce est elle-même ARM.

`src/zinf.c` suit l'algorithme de `puff.c` de zlib (Mark Adler, licence zlib).
`src/font8x16.h`, `src/keytrn.c`, `src/lcd.c` viennent de fman.

## Le SDK de MediaTek que tu m'as fourni
Les fichiers de `mre-official-source` portent une mention de confidentialité de MediaTek (copie, utilisation et divulgation interdites sans
autorisation écrite). **Je n'en ai recopié aucun code.** J'y ai seulement relevé quelques valeurs numériques nécessaires pour lire le format
(identifiants de tags, numéros de messages système, valeurs d'énumérations, taille de l'en-tête des tampons graphiques). Le comportement vient
de MREmu. Ne publie pas ce SDK avec le projet ; vérifie que tu as le droit de l'utiliser.
Les `.vxp` du commerce appartiennent à leurs auteurs : ils ne sont pas inclus ici ; les tests utilisent des fichiers synthétiques (`tools/mkvxp.py`).
