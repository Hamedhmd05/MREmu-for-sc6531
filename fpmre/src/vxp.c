#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "vxp.h"
#include "zinf.h"

#define ADS_HEAP_SIZE (2 * 1024)
#define ADS_STACK_SIZE (3 * 1024)

static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }

/* forward declaration */
static int vxp_parse_resources(vxp_t *v);

static int fail(vxp_t *v, const char *m) {
	snprintf(v->err, sizeof(v->err), "%s", m);
	return -1;
}

/* détecte si le fichier est un VRE (signature "VREAPPLOGO09BVRE" au début du fichier) */
/* On ne cherche que dans les premiers 2 Ko pour éviter les faux positifs dans les tags VXP */
static int is_vre(const uint8_t *file, size_t size) {
	if (size < 20) return 0;
	size_t limit = size < 2048 ? size : 2048;
	for (size_t i = 0; i + 16 <= limit; i++) {
		if (memcmp(file + i, "VREAPPLOGO09BVRE", 16) == 0) return 1;
	}
	return 0;
}

/* ancien format VRE (.axf) : les 36 derniers octets sont « VREEXEC\0 », la taille de la liste de tags (u32), 16 octets de signature, puis 0xaabbddee 0xcccccccc
 * (ou 0xcccccccc 0xcccccccc). La liste de tags (même format [id][taille][données]) se trouve juste AVANT « VREEXEC », avec d'autres numéros :
 * 6 = nom (GBK), 0x13 (ou 4 pour les plus anciens) = mémoire demandée en Ko. Le reste du fichier est un ELF d'ADS comme un .vxp moderne :
 * les téléphones récents refusent ces fichiers, ici on les lit directement (« Bad tag table » avant). */
static int parse_old_tags(vxp_t *v) {
	uint32_t vre = (uint32_t)v->size - 36, len = rd32(v->file + vre + 8), pos;
	uint32_t mem_a = 0, mem_b = 0;
	if (len > vre || len < 8) return fail(v, "Bad tag table");
	pos = vre - len;
	v->tags_offset = pos;
	while (pos + 8 <= vre) {
		uint32_t id = rd32(v->file + pos), sz = rd32(v->file + pos + 4);
		pos += 8;
		if (id == VXP_TAG_END || sz > vre || pos + sz > vre) break;
		if (id == 6) {
			uint32_t i, n = 0;
			for (i = 0; i < sz && n < sizeof(v->name) - 1; i++) { uint8_t c = v->file[pos + i]; if (c >= 0x20 && c < 0x7f) v->name[n++] = (char)c; }
			v->name[n] = 0;
		} else if (id == 0x13 && sz >= 4) mem_a = rd32(v->file + pos);
		else if (id == 4 && sz == 4) mem_b = rd32(v->file + pos);
		pos += sz;
	}
	v->mem_kb = mem_a ? mem_a : mem_b;
	v->compiler = 1; v->has_compiler = 1;		/* ELF d'ADS (ER_RO / ER_RW / ER_ZI) */
	v->is_ads = 1;
	return 0;
}

/* tags : [id u32][taille u32][données], terminés par l'id 0 ; le décalage de la liste est le 1er mot des 12 derniers octets */
static int parse_tags(vxp_t *v) {
	uint32_t pos;
	if (v->size < 16) return fail(v, "File too small");
	if (v->size >= 64 && rd32(v->file + v->size - 4) == 0xccccccccu && !memcmp(v->file + v->size - 36, "VREEXEC", 8)) return parse_old_tags(v);
	pos = rd32(v->file + v->size - 12);
	if (pos >= v->size - 12) return fail(v, "Bad tag table");
	v->tags_offset = pos;
	for (;;) {
		uint32_t id, sz;
		if (pos + 8 > v->size) return fail(v, "Tags overrun");
		id = rd32(v->file + pos);
		sz = rd32(v->file + pos + 4);
		pos += 8;
		if (id == VXP_TAG_END) break;
		if (sz > v->size || pos + sz > v->size) return fail(v, "Tag overrun");
		switch (id) {
		case VXP_TAG_NAME: {
			/* nom en ASCII ou en UCS-2 : on ne garde que les octets lisibles */
			uint32_t i, n = 0;
			for (i = 0; i < sz && n < sizeof(v->name) - 1; i++) {
				uint8_t c = v->file[pos + i];
				if (c >= 0x20 && c < 0x7f) v->name[n++] = (char)c;
			}
			v->name[n] = 0;
			break;
		}
		case VXP_TAG_MEM_REQ: if (sz >= 4) v->mem_kb = rd32(v->file + pos); break;
		case VXP_TAG_COMPILER: if (sz >= 4) { v->compiler = rd32(v->file + pos); v->has_compiler = 1; } break;
		case VXP_TAG_FILE_TYPE: if (sz >= 4) { v->file_type = rd32(v->file + pos); v->has_file_type = 1; } break;
		case VXP_TAG_RO_RW_ZIP: if (sz >= 4) v->zipped = rd32(v->file + pos) != 0; break;
		default: break;
		}
		pos += sz;
	}
	v->is_ads = (v->has_file_type && (v->file_type == 0 || v->file_type == 1 || v->file_type == 5)) ||
		(v->has_compiler && v->compiler == 1);
	return 0;
}

/* sections ELF : nom -> (offset fichier, adresse, taille) */
static int find_section(const vxp_t *v, const char *name, uint32_t *off, uint32_t *addr, uint32_t *size) {
	const uint8_t *f = v->file;
	uint32_t shoff = rd32(f + 0x20), shnum = rd16(f + 0x30), shent = rd16(f + 0x2e), shstr = rd16(f + 0x32), i;
	uint32_t stroff;
	if (!shoff || shent < 40 || shoff + (size_t)shnum * shent > v->size || shstr >= shnum) return 0;
	stroff = rd32(f + shoff + (size_t)shstr * shent + 0x10);
	if (stroff >= v->size) return 0;
	for (i = 0; i < shnum; i++) {
		const uint8_t *sh = f + shoff + (size_t)i * shent;
		uint32_t n = rd32(sh);
		const char *s;
		if (stroff + n >= v->size) continue;
		s = (const char *)f + stroff + n;
		if (!strcmp(s, name)) {
			if (off) *off = rd32(sh + 0x10);
			if (addr) *addr = rd32(sh + 0x0c);
			if (size) *size = rd32(sh + 0x14);
			return 1;
		}
	}
	return 0;
}

int vxp_parse(vxp_t *v, const uint8_t *file, size_t size) {
	uint32_t dummy;
	memset(v, 0, sizeof(*v));
	v->file = file;
	v->size = size;
	v->orig_file = file;
	v->orig_size = size;

	/* d'abord, parse les tags normalement (format VXP standard) */
	if (parse_tags(v)) return -1;

	/* VRE detection: compiler tag == 1 indique VRE ADS (selon MREmu) */
	int vre = (v->has_compiler && v->compiler == 1);

	/* confirmation optionnelle: chercher la signature VRE dans les premiers 2 Ko */
	if (vre && !is_vre(file, size)) {
		/* pas de signature VRE, mais compiler=1 -> traiter comme ADS normal */
		vre = 0;
	}

	if (vre) {
		v->is_ads = 1;
		v->is_vre = 1;

		/* pour VRE, on cherche l'ELF après la signature VREAPPLOGO09BVRE */
		const uint8_t *elf_start = NULL;
		for (size_t i = 0; i + 16 <= size; i++) {
			if (memcmp(file + i, "VREAPPLOGO09BVRE", 16) == 0) {
				/* l'ELF commence après la signature + éventuellement un logo PNG */
				elf_start = file + i + 16;
				/* saute le header PNG si présent */
				if (elf_start + 8 <= file + size && memcmp(elf_start, "PNG", 3) == 0) {
					/* PNG header: 8 octets signature + chunk length + type + data + CRC */
					elf_start += 8;		/* signature PNG */
					if (elf_start + 4 <= file + size) {
						uint32_t chunk_len = rd32(elf_start);
						elf_start += 4 + chunk_len + 4;	/* length + type + data + crc */
					}
				}
				break;
			}
		}
		if (elf_start && elf_start + 0x34 <= file + size && memcmp(elf_start, "\177ELF", 4) == 0) {
			v->file = elf_start;		/* on parse l'ELF à partir de là */
			v->size = (size_t)(file + size - elf_start);
		} else {
			/* pas d'ELF trouvé après signature VRE -> fallback parsing VXP normal */
			v->is_vre = 0;
			v->file = file;
			v->size = size;
		}
	}

	if (v->zipped) {
		/* ADS compressé : table de 9 mots juste avant les tags */
		/* pour VRE, les données compressées sont dans le fichier original */
		const uint8_t *data_file = v->is_vre ? v->orig_file : v->file;
		size_t data_size = v->is_vre ? v->orig_size : v->size;
		uint32_t isz, base;
		if (v->tags_offset < 40) return fail(v, "Bad compressed header");
		isz = rd32(data_file + v->tags_offset - 4);
		if (isz != 36) return fail(v, "Bad compressed header size");
		base = v->tags_offset - 4 - isz;
		v->z_ro_off = rd32(data_file + base);      v->z_ro_size = rd32(data_file + base + 4);  v->z_org_ro = rd32(data_file + base + 8);
		v->z_rw_off = rd32(data_file + base + 12); v->z_rw_size = rd32(data_file + base + 16); v->z_org_rw = rd32(data_file + base + 20);
		v->zi_size = rd32(data_file + base + 24);  v->res_off = rd32(data_file + base + 28);   v->res_size = rd32(data_file + base + 32);
		if (!v->is_ads) return fail(v, "Compressed non-ADS not supported");
		if ((size_t)v->z_ro_off + v->z_ro_size > data_size || (size_t)v->z_rw_off + v->z_rw_size > data_size) return fail(v, "Compressed data overrun");
		v->e_entry = 0;
		return 0;
	}
	if (v->size < 0x34 || memcmp(v->file, "\177ELF", 4)) return fail(v, "Not an ELF file");
	if (v->file[4] != 1 || v->file[5] != 1) return fail(v, "Not 32-bit little-endian");
	if (rd16(v->file + 0x12) != 40 && rd16(v->file + 0x12) != 0) return fail(v, "Not an ARM program");	/* les .vxp GCC du SDK libre ont e_machine = 0 */
	v->e_entry = rd32(v->file + 0x18);
	if (v->is_ads) {
		uint32_t ro_addr;
		if (!find_section(v, "ER_RO", &v->ro_off, &ro_addr, &v->ro_size)) return fail(v, "No ER_RO section");
		if (!find_section(v, "ER_RW", &v->rw_off, &dummy, &v->rw_size)) { v->rw_off = 0; v->rw_size = 0; }
		if (!find_section(v, "ER_ZI", &dummy, &dummy, &v->zi_size)) v->zi_size = 0;
		if ((size_t)v->ro_off + v->ro_size > v->size || (size_t)v->rw_off + v->rw_size > v->size) return fail(v, "Section overrun");
		v->e_entry -= ro_addr;		/* point d'entrée relatif au début de ER_RO */
	}
	return 0;
}

static void apply_gcc_relocs(vxp_t *v, uint32_t base_addr) {
	/* relocations DT_REL (SHT_REL = 9), comme un éditeur de liens dynamique : valeur = S + A (A = valeur déjà dans le fichier), où S = base + valeur du symbole
	 * s'il est défini (st_shndx != 0), sinon 0 (symbole faible non défini : _ITM_registerTMCloneTable, __register_frame_info...). RELATIVE (0x17) : base + A.
	 * Avant, ABS32 ajoutait toujours la base : un symbole faible absent devenait non nul et le code de démarrage GCC « appelait » le début de la région. */
	const uint8_t *f = v->file, *dynsym = NULL;
	uint32_t shoff = rd32(f + 0x20), shnum = rd16(f + 0x30), shent = rd16(f + 0x2e), i, nsym = 0, base = (uint32_t)(uintptr_t)v->region;
	(void)base_addr;
	for (i = 0; i < shnum && shoff + (size_t)(i + 1) * shent <= v->size; i++) {		/* table des symboles dynamiques (SHT_DYNSYM = 11) */
		const uint8_t *sh = f + shoff + (size_t)i * shent;
		uint32_t off = rd32(sh + 0x10), size = rd32(sh + 0x14);
		if (rd32(sh + 4) == 11 && (size_t)off + size <= v->size) { dynsym = f + off; nsym = size / 16; break; }
	}
	for (i = 0; i < shnum && shoff + (size_t)(i + 1) * shent <= v->size; i++) {
		const uint8_t *sh = f + shoff + (size_t)i * shent;
		uint32_t type = rd32(sh + 4), off, size, k;
		if (type != 9) continue;
		off = rd32(sh + 0x10);
		size = rd32(sh + 0x14);
		if ((size_t)off + size > v->size) continue;
		for (k = 0; k + 8 <= size; k += 8) {
			uint32_t where = rd32(f + off + k), r_info = rd32(f + off + k + 4), info = r_info & 0xff, symi = r_info >> 8, S = 0, *p;
			if (where + 4 > v->region_size) continue;
			p = (uint32_t *)(void *)(v->region + where);
			if (info == 0x17) { *p += base; continue; }
			if (info != 0x02 && info != 0x15 && info != 0x16) continue;		/* ABS32, GLOB_DAT, JUMP_SLOT */
			if (symi && symi < nsym && rd16(dynsym + (size_t)symi * 16 + 14) != 0) S = base + rd32(dynsym + (size_t)symi * 16 + 4);
			*p = info == 0x02 ? S + *p : S;
		}
	}
}

/* mémoire occupée par l'image de l'appli (code + données + zéros + tas ADS) : le tas de l'appli est AJOUTÉ à cela. Avant, la mémoire demandée (« Memory asked »)
 * incluait le code : une appli demandant 2048 Ko et réclamant un bloc de 1,7 Mo (malloc FAIL 001B3000) n'avait que ~1,3 Mo de tas. */
static size_t reserved_estimate(const vxp_t *v) {
	if (v->is_ads) {
		size_t ro = v->zipped ? v->z_org_ro : v->ro_size, rw = v->zipped ? v->z_org_rw : v->rw_size;
		return ro + rw + 0x80 + v->zi_size + ADS_HEAP_SIZE + 64;
	} else {
		const uint8_t *f = v->file;
		uint32_t phoff = rd32(f + 0x1c), phnum = rd16(f + 0x2c), phent = rd16(f + 0x2a), i, top = 0;
		if (!phoff || phent < 32 || phoff + (size_t)phnum * phent > v->size) return 0;
		for (i = 0; i < phnum; i++) {
			const uint8_t *ph = f + phoff + (size_t)i * phent;
			if (rd32(ph) == 1 && rd32(ph + 8) + rd32(ph + 0x14) > top) top = rd32(ph + 8) + rd32(ph + 0x14);
		}
		return top + 64;
	}
}

int vxp_load(vxp_t *v) {
	size_t base = (size_t)v->mem_kb * 1024, want;
	uint32_t cur = 0;
	if (base < 512 * 1024) base = 512 * 1024;
	want = base + reserved_estimate(v);
	for (;;) {		/* tas complet, sinon on rogne par moitiés jusqu'à l'ancienne taille */
		v->region_raw = (uint8_t *)malloc(want + 64);
		if (v->region_raw || want <= base) break;
		want -= (want - base) / 2;
		if (want < base + 4096) want = base;
	}
	v->region_size = want;
	if (!v->region_raw) return fail(v, "Not enough memory for this app");
	v->region = (uint8_t *)(((uintptr_t)v->region_raw + 31) & ~(uintptr_t)31);
	memset(v->region, 0, want);
	if (v->is_ads) {
		uint32_t rw_size, zi_size;
		/* pour VRE, les données compressées sont dans le fichier original */
		const uint8_t *data_file = v->is_vre ? v->orig_file : v->file;
		if (v->zipped) {
			size_t n = 0;
			if ((size_t)v->z_org_ro + v->z_org_rw + 0x80 > want) return fail(v, "App does not fit in memory");
			if (zinf(data_file + v->z_ro_off, v->z_ro_size, v->region, v->z_org_ro, &n) || n != v->z_org_ro) return fail(v, "Cannot unpack code");
			if (zinf(data_file + v->z_rw_off, v->z_rw_size, v->region + v->z_org_ro, v->z_org_rw, &n) || n != v->z_org_rw) return fail(v, "Cannot unpack data");
			cur = v->z_org_ro + v->z_org_rw;
			rw_size = v->z_org_rw; zi_size = v->zi_size;
			v->entry_off = 0;
		} else {
			if ((size_t)v->ro_size + v->rw_size + 0x80 > want) return fail(v, "App does not fit in memory");
			memcpy(v->region, v->file + v->ro_off, v->ro_size);
			if (v->rw_size) memcpy(v->region + v->ro_size, v->file + v->rw_off, v->rw_size);
			cur = v->ro_size + v->rw_size;
			rw_size = v->rw_size; zi_size = v->zi_size;
			v->entry_off = v->e_entry;
		}
		v->seg_size = cur;
		/* même disposition que MREmu : [code][données initiales][0x80 octets de paramètres][données RW + ZI][tas ADS] */
		v->data_base_off = (cur + 0x80 + 7) & ~7u;
		v->heap_base_off = v->data_base_off + rw_size + zi_size;
		v->heap_limit_off = v->heap_base_off + ADS_HEAP_SIZE;
		v->stack_size = ADS_STACK_SIZE;
		v->reserved = (v->heap_limit_off + 31) & ~31u;
		if (v->reserved > want) return fail(v, "App does not fit in memory");
	} else {
		/* GCC : segments PT_LOAD à base + adresse virtuelle */
		const uint8_t *f = v->file;
		uint32_t phoff = rd32(f + 0x1c), phnum = rd16(f + 0x2c), phent = rd16(f + 0x2a), i, top = 0;
		if (!phoff || phent < 32 || phoff + (size_t)phnum * phent > v->size) return fail(v, "Bad program headers");
		for (i = 0; i < phnum; i++) {
			const uint8_t *ph = f + phoff + (size_t)i * phent;
			uint32_t off, va, fsz, msz;
			if (rd32(ph) != 1) continue;
			off = rd32(ph + 4); va = rd32(ph + 8); fsz = rd32(ph + 0x10); msz = rd32(ph + 0x14);
			if ((size_t)off + fsz > v->size || (size_t)va + msz > want || fsz > msz) return fail(v, "Segment does not fit");
			memcpy(v->region + va, f + off, fsz);
			if (va + msz > top) top = va + msz;
		}
		if (!top) return fail(v, "No loadable segment");
		apply_gcc_relocs(v, 0);
		v->entry_off = v->e_entry;
		v->seg_size = top;
		v->reserved = (top + 31) & ~31u;
	}
	vxp_parse_resources(v);
	return 0;
}

/* Section ressources, comme MREmu (Resources::scan) : suite d'entrées [nom ASCII terminé par 0][offset u32][taille u32], terminée par un nom vide.
 *  - ADS compressé : position et taille dans l'en-tête de 9 mots ; les offsets sont RELATIFS au début de la section ;
 *  - ELF non compressé (ADS ou GCC) : section « .vm_res » ; les offsets sont des positions dans le fichier.
 * (L'ancienne version supposait un format inventé « nombre + id + offset + taille » : elle ne trouvait jamais rien de juste.) */
int vxp_scan_resources(vxp_t *v) { return vxp_parse_resources(v); }

static int vxp_parse_resources(vxp_t *v) {
	const uint8_t *data_file = v->is_vre ? v->orig_file : v->file;
	size_t data_size = v->is_vre ? v->orig_size : v->size;
	uint32_t start = 0, len = 0, pos, n = 0, i, dummy;
	int local = 0;

	v->res_data = NULL;
	v->res_data_size = 0;
	free(v->res_index);		/* appelée une 2e fois (vxp_scan_resources avant vxp_load) : pas de fuite */
	v->res_index = NULL;
	v->res_count = 0;

	if (v->zipped) {
		start = v->res_off; len = v->res_size; local = 1;
	} else if (find_section(v, ".vm_res", &start, &dummy, &len)) {
		local = 0;
	}
	if (!len || (size_t)start + len > data_size) return 0;
	v->res_data = data_file + start;
	v->res_data_size = len;

	/* passe 1 : compter les entrées valides ; passe 2 : les ranger */
	for (i = 0; i < 2; i++) {
		pos = 0;
		n = 0;
		while (pos < len && v->res_data[pos] && n < 4096) {
			const char *name = (const char *)(v->res_data + pos);
			uint32_t nl = 0, off, size;
			while (pos + nl < len && v->res_data[pos + nl]) nl++;
			if (pos + nl >= len || pos + nl + 1 + 8 > len) break;
			off = rd32(v->res_data + pos + nl + 1);
			size = rd32(v->res_data + pos + nl + 5);
			pos += nl + 1 + 8;
			if (local) off += start;
			if ((size_t)off > data_size || (size_t)size > data_size - off) continue;		/* hors du fichier : ignorée */
			if (i == 1) {
				v->res_index[n].name = name;
				v->res_index[n].data = data_file + off;
				v->res_index[n].size = size;
			}
			n++;
		}
		if (i == 0) {
			if (!n) return 0;
			v->res_index = (vxp_res_entry_t *)malloc(n * sizeof(vxp_res_entry_t));
			if (!v->res_index) return 0;
		}
	}
	v->res_count = n;
	return 0;
}

int vxp_detach(vxp_t *v) {
	const uint8_t *lo, *hi;
	uint32_t i;
	uint8_t *c;
	if (v->res_copy) return 0;
	if (!v->res_data || !v->res_index || !v->res_count) { v->res_data = NULL; v->res_data_size = 0; free(v->res_index); v->res_index = NULL; v->res_count = 0; return 0; }
	lo = v->res_data; hi = v->res_data + v->res_data_size;
	for (i = 0; i < v->res_count; i++) {
		const uint8_t *d = v->res_index[i].data, *e = d + v->res_index[i].size, *n = (const uint8_t *)v->res_index[i].name;
		if (d < lo) lo = d;
		if (e > hi) hi = e;
		if (n < lo) lo = n;
	}
	c = (uint8_t *)malloc((size_t)(hi - lo));
	if (!c) return -1;
	memcpy(c, lo, (size_t)(hi - lo));
	for (i = 0; i < v->res_count; i++) {
		v->res_index[i].data = c + (v->res_index[i].data - lo);
		v->res_index[i].name = (const char *)(c + ((const uint8_t *)v->res_index[i].name - lo));
	}
	v->res_data = c + (v->res_data - lo);
	v->res_copy = c;
	v->file = NULL; v->orig_file = NULL;
	return 0;
}

void vxp_free(vxp_t *v) {
	free(v->res_copy);
	v->res_copy = NULL;
	free(v->region_raw);
	free(v->res_index);
	v->region_raw = NULL;
	v->region = NULL;
	v->res_index = NULL;
	v->res_count = 0;
}
