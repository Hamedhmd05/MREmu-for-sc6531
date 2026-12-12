/* mreicon.h - icône d'une appli MRE : image du logo (ressource « AppLogo.img », « icon*.gif »...) réduite à 32x32, RGB565 */
#ifndef MREICON_H
#define MREICON_H
#include <stdint.h>
#include "vxp.h"
#define MRE_ICON_PX 32
/* out : 32*32 pixels RGB565 ; les pixels transparents valent MRE_IMG_TRANS (0xF81F). Renvoie 1 si une icône a été trouvée et décodée, 0 sinon.
 * Les ressources de v doivent avoir été lues (vxp_load ou vxp_scan_resources). */
int mre_icon_from_vxp(const vxp_t *v, uint16_t *out);
#endif
