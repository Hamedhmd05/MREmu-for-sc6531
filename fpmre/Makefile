# fpmre - à déposer à côté de fman/, lynx/ et sms/ dans l'arbre de fpdoom (utilise ../buildinc.make comme eux).
# NON TESTÉ sur la vraie chaîne de compilation.
NAME = fpmre

APP_SRCS = keytrn lcd
GAME_SRCS = main mrert mrefs mreext mrecall vxp zinf mreaudio audio_driver_b310e mreimg mreicon mrefix

APP_OBJS1 = $(APP_SRCS:%=$(OBJDIR)/app/%.o)
APP_OBJS2 = $(GAME_SRCS:%=$(OBJDIR)/game/%.o)

include ../buildinc.make

# les sources sont dans src/
vpath %.c src

APP_CFLAGS += -I$(SYSDIR)

GAME_CFLAGS := $(APP_CFLAGS) -std=c99 -pedantic -Isrc

$(OBJDIR)/game/%.o: src/%.c | objdir
	$(call compile_cc,$(GAME_CFLAGS))

# fichiers « chauds » (blt, décodage d'images, décompression, mixage audio) : en mode ARM et -O2. Le défaut de fpdoom (-Os -mthumb) est lent pour
# les boucles de pixels sur ARM926 ; même méthode que fpdoom/Makefile pour jfbuild.
HOT_CFLAGS = $(filter-out -mthumb -Os -O2 -O1,$(GAME_CFLAGS)) -O2 -marm -fno-lto
$(OBJDIR)/game/mrert.o: src/mrert.c | objdir
	$(call compile_cc,$(HOT_CFLAGS))
$(OBJDIR)/game/mreimg.o: src/mreimg.c | objdir
	$(call compile_cc,$(HOT_CFLAGS))
$(OBJDIR)/game/zinf.o: src/zinf.c | objdir
	$(call compile_cc,$(HOT_CFLAGS))
$(OBJDIR)/game/mreaudio.o: src/mreaudio.c | objdir
	$(call compile_cc,$(HOT_CFLAGS))

# mrecall.c contient du code assembleur ARM (appel de l'appli, nettoyage des caches) : pas d'optimisation entre fichiers,
# et l'ordre des définitions doit être conservé.
ifeq ($(COMPILER), clang)
$(OBJDIR)/game/mrecall.o: src/mrecall.c | objdir
	$(call compile_cc,$(GAME_CFLAGS) -fno-lto)
else
$(OBJDIR)/game/mrecall.o: src/mrecall.c | objdir
	$(call compile_cc,$(GAME_CFLAGS) -fno-lto -fno-toplevel-reorder)
endif
