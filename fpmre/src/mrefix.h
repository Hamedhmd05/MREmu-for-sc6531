/* mrefix.h - réparation des extensions natives de .mrp (« MRPGCMAP ») : pointeurs de données non relocalisés */
#ifndef MREFIX_H
#define MREFIX_H
#include <stdint.h>
/* Les extensions (cfunction.ext, game.ext...) sont liées à l'adresse 0x80000 (en-tête « MRPGCMAP » de 8 octets non compté) et leurs tables de données
 * (RW, pointées par r9) contiennent des adresses de chaînes en 0x80000+décalage ; sur MTK le chargeur les relocalise, pas iacMrp : la 1re lecture
 * d'une telle adresse provoque un abort. mre_fix_ext_ptrs() recalcule ces valeurs à partir de l'adresse où l'extension est réellement chargée.
 *
 * region/region_va/region_size : mémoire de l'appli (adresse hôte, adresse vue par l'appli, taille) ;
 * pc, far : adresse de l'instruction fautive et adresse lue ; regs : r4..r11 (8 mots), r12 d'exception, puis r0..r3 pile du stub : voir mrert.c ;
 * r9 : base des données de l'extension. Renvoie le nombre de mots corrigés (0 = pas une faute de ce type). */
int mre_fix_ext_ptrs(uint8_t *region, uint32_t region_va, uint32_t region_size, uint32_t pc, uint32_t far,
		uint32_t *r0_3, uint32_t *r4_12, uint32_t r9);
#endif
