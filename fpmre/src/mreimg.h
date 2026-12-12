/* mreimg.h - décodeurs d'images pour vm_graphic_load_image : PNG, GIF (1re image), BMP. Pas de JPEG. Sortie RGB565.
 * Pas de flottants ni de division par une variable (voir README : pas de libgcc dans l'édition de liens de la puce). */
#ifndef MREIMG_H
#define MREIMG_H
#include <stdint.h>
#define MRE_IMG_TRANS 0xF81Fu	/* couleur de transparence utilisée pour les pixels transparents */
/* dimensions seulement : 0 = ok, <0 = format inconnu ou non géré */
int mre_img_info(const uint8_t *d, int len, int *w, int *h);
/* décode : *px reçoit un tampon w*h*2 alloué par malloc (à libérer par l'appelant), *has_trans = 1 si des pixels valent MRE_IMG_TRANS. 0 = ok */
int mre_img_decode(const uint8_t *d, int len, int *w, int *h, uint16_t **px, int *has_trans);
#endif
