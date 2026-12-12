/*
 * vxp.h - lecture et chargement des applications MRE (.vxp) : fichier ELF ARM + tags en fin de fichier.
 * Deux variantes (comme dans MREmu, GPL-2.0, dont la logique de chargement est reprise) :
 *   ADS : produite par ARM Developer Suite / RVCT (sections ER_RO, ER_RW, ER_ZI, code indépendant de la position,
 *         registre r9 = base des données), éventuellement compressée en zlib ;
 *   GCC : segments ELF placés à base + adresse virtuelle, relogés par des entrées R_ARM_RELATIVE.
 */
#ifndef VXP_H
#define VXP_H
#include <stddef.h>
#include <stdint.h>

/* identifiants de tags (suite de valeurs de l'en-tête du SDK MRE) */
#define VXP_TAG_END 0
#define VXP_TAG_NAME 4
#define VXP_TAG_MEM_REQ 15
#define VXP_TAG_COMPILER 21
#define VXP_TAG_FILE_TYPE 33
#define VXP_TAG_RO_RW_ZIP 34

/* ressource nommée : le nom pointe dans le fichier, les données aussi (pas de copie) */
typedef struct {
	const char *name;
	const uint8_t *data;
	uint32_t size;
} vxp_res_entry_t;

typedef struct vxp {
	const uint8_t *file;
	size_t size;
	const uint8_t *orig_file;	/* pour VRE : pointeur vers le fichier original */
	size_t orig_size;
	char err[80];
	/* tags */
	char name[48];
	uint32_t tags_offset, mem_kb, file_type, compiler, zipped;
	int has_file_type, has_compiler;
	int is_ads;
	int is_vre;			/* 1 si format VRE */
	/* ELF */
	uint32_t e_entry;
	uint32_t ro_off, ro_size, rw_off, rw_size, zi_size;		/* ADS, non compressé : positions dans le fichier */
	uint32_t z_ro_off, z_ro_size, z_org_ro, z_rw_off, z_rw_size, z_org_rw;	/* ADS compressé */
	uint32_t res_off, res_size;
	/* après vxp_load */
	uint8_t *region_raw, *region;
	size_t region_size;
	uint32_t reserved;		/* octets de la région occupés par l'appli (code, données, tas ADS) */
	uint32_t entry_off;		/* point d'entrée, en octets depuis region (bit 0 : Thumb) */
	uint32_t data_base_off, heap_base_off, heap_limit_off, stack_size;	/* ADS */
	uint32_t seg_size;
	/* ressources */
	const uint8_t *res_data;	/* début de la section ressources */
	uint32_t res_data_size;
	vxp_res_entry_t *res_index;
	uint32_t res_count;
	uint8_t *res_copy;		/* copie privée des ressources après vxp_detach */
} vxp_t;

/* analyse seulement (tags, ELF) : 0 = ok. Ne réserve aucune mémoire. */
int vxp_parse(vxp_t *v, const uint8_t *file, size_t size);
/* réserve la région mémoire de l'appli et y copie le code : 0 = ok */
int vxp_load(vxp_t *v);
/* lit seulement la table des ressources (sans charger l'appli) : pour afficher l'icône d'une appli sans la lancer */
int vxp_scan_resources(vxp_t *v);
/* après vxp_load : recopie seulement les ressources et rend inutile le tampon du fichier (à libérer ensuite) : 0 = ok, -1 = mémoire insuffisante (garder le tampon) */
int vxp_detach(vxp_t *v);
void vxp_free(vxp_t *v);

#endif