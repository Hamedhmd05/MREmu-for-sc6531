/*
 * mrecall.c - appel de code ARM de l'appli depuis le code de l'hôte (fpdoom, compilé en Thumb).
 *
 *  mre_call(fn, sb, sp, a0..a3) : appelle fn(a0..a3) en changeant de mode (blx), avec
 *     r9 = sb  (base des données statiques des applis ADS ; 0 = ne pas toucher),
 *     sp = pile de l'appli (0 = rester sur la pile courante, pour les appels imbriqués).
 *  Les registres r4-r11 de l'hôte sont restaurés au retour. Le démarrage ADS empile une adresse « idle » : si l'appli
 *  y retourne (au lieu de revenir ici), mre_idle_arm restaure le contexte de l'hôte sauvegardé par le dernier mre_call.
 *  mre_sync_caches : nettoie le cache de données et invalide celui d'instructions (ARM926EJ-S), indispensable après
 *  avoir copié du code en mémoire si les caches sont actifs.
 *
 * ATTENTION : écrit pour ARM926, NON TESTÉ sur le matériel. Les instructions CP15 demandent un mode privilégié.
 */
#include <stdint.h>
#include "mre.h"

#if defined(__arm__) && !defined(MRE_HOST_TEST)

uint32_t mre_saved_sp, mre_saved_r9;
uint32_t mre_fault_spsr;		/* CPSR de l'appli au moment de l'exception (bit 5 = Thumb) */
uint32_t mre_base_sp, mre_base_r9, mre_base_cpsr;	/* contexte du mre_call le plus externe : cible de mre_abort */
void mre_abort_arm(void);
void mre_except_tramp(void);
void mre_undef_tramp(void);
uint32_t mre_call_arm(void *fn, uint32_t sb, uint32_t sp, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3);
void mre_idle_arm(void);
void mre_sync_arm(void);

__asm__(
	".text\n"
	".arm\n"
	".align 2\n"
	".global mre_call_arm\n"
	".type mre_call_arm, %function\n"
	"mre_call_arm:\n"
	"	push {r4-r11, lr}\n"		/* 36 octets */
	"	mov r4, r0\n"			/* fn */
	"	mov r5, r3\n"			/* a0 */
	"	ldr r6, [sp, #36]\n"		/* a1 */
	"	ldr r7, [sp, #40]\n"		/* a2 */
	"	ldr r8, [sp, #44]\n"		/* a3 */
	"	mov r10, sp\n"			/* pile de l'hôte */
	"	mov r11, r9\n"			/* r9 de l'hôte */
	"	ldr r0, =mre_saved_sp\n"
	"	str r10, [r0]\n"
	"	ldr r0, =mre_saved_r9\n"
	"	str r11, [r0]\n"
	"	cmp r2, #0\n"
	"	mrsne r12, cpsr\n"			/* appel le plus externe (pile d'appli donnée) : contexte pour mre_abort */
	"	ldrne r0, =mre_base_cpsr\n"
	"	strne r12, [r0]\n"
	"	ldrne r0, =mre_base_sp\n"
	"	strne r10, [r0]\n"
	"	ldrne r0, =mre_base_r9\n"
	"	strne r11, [r0]\n"
	"	cmp r2, #0\n"
	"	movne sp, r2\n"
	"	cmp r1, #0\n"
	"	movne r9, r1\n"
	"	mov r0, r5\n"
	"	mov r1, r6\n"
	"	mov r2, r7\n"
	"	mov r3, r8\n"
	"	blx r4\n"
	"	mov r9, r11\n"
	"	mov sp, r10\n"
	"	pop {r4-r11, pc}\n"
	"	.ltorg\n"
	".global mre_except_tramp\n"
	".type mre_except_tramp, %function\n"
	"mre_except_tramp:\n"		/* vecteur de data/prefetch abort : le stub du framework a déjà empilé r0-r3, r12, lr */
	"	sub sp, sp, #48\n"
	"	str lr, [sp]\n"			/* retour vers le stub du framework */
	"\tmrs r12, spsr\n"
	"\tldr lr, =mre_fault_spsr\n"
	"\tstr r12, [lr]\n"
	"	add r3, sp, #4\n"
	"	stmia r3, {r4-r14}^\n"			/* registres de l'appli (mode SYS) : r4..r14, suivis des r0-r3, r12, pc empilés par le stub */
	"	ldr r12, =mre_except_c\n"
	"	blx r12\n"
	"\tadd r3, sp, #4\n"
	"\tldmia r3, {r4-r14}^\n"			/* r4..r14 de l'appli : le gestionnaire C a pu en corriger (mre_try_fixup) */
	"\tnop\n"
	"	ldr lr, [sp]\n"
	"	add sp, sp, #48\n"
	"	bx lr\n"
	"	.ltorg\n"
	".global mre_undef_tramp\n"
	".type mre_undef_tramp, %function\n"
	"mre_undef_tramp:\n"		/* vecteur d'instruction illégale : r0 = adresse de l'instruction */
	"	sub sp, sp, #48\n"
	"	str lr, [sp]\n"
	"\tmrs r12, spsr\n"
	"\tldr lr, =mre_fault_spsr\n"
	"\tstr r12, [lr]\n"
	"	add r3, sp, #4\n"
	"	stmia r3, {r4-r14}^\n"
	"	mov r2, r0\n"
	"	mov r0, #0xff0\n"
	"	orr r0, r0, #0xf\n"
	"	mov r1, #0\n"
	"	ldr r12, =mre_except_c\n"
	"	blx r12\n"
	"	ldr lr, [sp]\n"
	"	add sp, sp, #48\n"
	"	bx lr\n"
	"	.ltorg\n"
	".global mre_abort_arm\n"
	".type mre_abort_arm, %function\n"
	"mre_abort_arm:\n"			/* sortie d'urgence : revient du mre_call le plus externe comme si l'appli avait fini, depuis n'importe quel mode */
	"	ldr r0, =mre_base_cpsr\n"
	"	ldr r0, [r0]\n"
	"	msr cpsr_c, r0\n"			/* mode et masques d'interruptions d'origine (quitte le mode d'exception) */
	"	ldr r0, =mre_base_r9\n"
	"	ldr r9, [r0]\n"
	"	ldr r0, =mre_base_sp\n"
	"	ldr sp, [r0]\n"
	"	mov r0, #0\n"
	"	pop {r4-r11, pc}\n"
	"	.ltorg\n"
	".global mre_idle_arm\n"
	".type mre_idle_arm, %function\n"
	"mre_idle_arm:\n"			/* retour « idle » de l'appli : on reprend le contexte de l'hôte */
	"	ldr r0, =mre_saved_r9\n"
	"	ldr r9, [r0]\n"
	"	ldr r0, =mre_saved_sp\n"
	"	ldr sp, [r0]\n"
	"	pop {r4-r11, pc}\n"
	"	.ltorg\n"
	".global mre_sync_arm\n"
	".type mre_sync_arm, %function\n"
	"mre_sync_arm:\n"
	"1:	mrc p15, 0, apsr_nzcv, c7, c10, 3\n"	/* test et nettoyage du cache de données */
	"	bne 1b\n"
	"	mov r0, #0\n"
	"	mcr p15, 0, r0, c7, c10, 4\n"	/* vidage du tampon d'écriture */
	"	mcr p15, 0, r0, c7, c5, 0\n"	/* invalidation du cache d'instructions */
	"	bx lr\n"
);

uint32_t mre_call(void *fn, uint32_t sb, uint32_t sp, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
	return mre_call_arm(fn, sb, sp, a0, a1, a2, a3);
}
void mre_sync_caches(void) { mre_sync_arm(); }

/* Option « wt=1 » : la RAM passe en écriture immédiate (« write-through ») pendant que l'appli tourne, pour que du code écrit en mémoire par l'appli
 * (extensions natives .ext des .mrp chargées par iacMrp) soit toujours à jour dans la RAM quand le processeur le lit. ARM926EJ-S uniquement.
 * Les sections de 1 Mo de la table de pages de fpdoom (cachées + tampon d'écriture : bits C=1, B=1) passent en C=1, B=0, et inversement. */
int mre_wt_arm(int on);
int mre_ram_writethrough(int on) { return mre_wt_arm(on); }

/* partie en assembleur ARM (les instructions cp15 sont interdites en Thumb) : r0 = 1 écriture immédiate, 0 retour à l'écriture différée ;
 * renvoie 1 si appliqué, 0 si le processeur n'est pas un ARM926EJ-S */
__asm__(
	".text\n"
	".arm\n"
	".align 2\n"
	".global mre_wt_arm\n"
	".type mre_wt_arm, %function\n"
	"mre_wt_arm:\n"
	"\tpush {r4-r6, lr}\n"
	"\tmov r6, r0\n"
	"\tmrc p15, 0, r1, c0, c0, 0\n"
	"\tldr r2, =0xff00fff0\n"
	"\tand r1, r1, r2\n"
	"\tldr r2, =0x41009260\n"
	"\tcmp r1, r2\n"
	"\tmovne r0, #0\n"
	"\tpopne {r4-r6, pc}\n"
	"\tmrc p15, 0, r4, c2, c0, 0\n"
	"\tbic r4, r4, #0x3f00\n"
	"\tbic r4, r4, #0xff\n"
	"10:\tmrc p15, 0, apsr_nzcv, c7, c14, 3\n"	/* nettoie et invalide le cache de données */
	"\tbne 10b\n"
	"\tcmp r6, #0\n"
	"\tmovne r2, #0xc\n"		/* ancien motif C=1,B=1 */
	"\tmovne r3, #0x8\n"		/* nouveau C=1,B=0 */
	"\tmoveq r2, #0x8\n"
	"\tmoveq r3, #0xc\n"
	"\tmov r5, #0\n"
	"11:\tldr r0, [r4, r5, lsl #2]\n"
	"\tand r1, r0, #3\n"
	"\tcmp r1, #2\n"
	"\tbne 12f\n"
	"\tand r1, r0, #0xc\n"
	"\tcmp r1, r2\n"
	"\tbne 12f\n"
	"\tbic r0, r0, #0xc\n"
	"\torr r0, r0, r3\n"
	"\tstr r0, [r4, r5, lsl #2]\n"
	"12:\tadd r5, r5, #1\n"
	"\tcmp r5, #4096\n"
	"\tblt 11b\n"
	"13:\tmrc p15, 0, apsr_nzcv, c7, c10, 3\n"	/* la table doit être dans la RAM : le MMU la lit sans passer par le cache */
	"\tbne 13b\n"
	"\tmov r0, #0\n"
	"\tmcr p15, 0, r0, c7, c10, 4\n"		/* tampon d'écriture */
	"\tmcr p15, 0, r0, c8, c7, 0\n"		/* TLB */
	"\tmcr p15, 0, r0, c7, c5, 0\n"		/* cache d'instructions */
	"\tmov r0, #1\n"
	"\tpop {r4-r6, pc}\n"
	"\t.ltorg\n"
);
void mre_abort(void) { mre_abort_arm(); }
void *mre_idle_addr(void) { return (void *)mre_idle_arm; }

#else	/* PC (tests) : appel direct, les « applis » de test sont du code x86 */

uint32_t mre_call(void *fn, uint32_t sb, uint32_t sp, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
	(void)sb; (void)sp;
	return (uint32_t)((long (*)(long, long, long, long))fn)((long)a0, (long)a1, (long)a2, (long)a3);
}
uint32_t mre_fault_spsr;
int mre_ram_writethrough(int on) { (void)on; return 0; }
void mre_sync_caches(void) {}
void mre_abort(void) {}		/* PC : rien (les tests n'en ont pas besoin) */
static void idle_stub(void) {}
void *mre_idle_addr(void) { return (void *)idle_stub; }

#endif
