# fpsms - à déposer à côté de fman/ et lynx/ dans l'arbre de fpdoom (utilise ../buildinc.make comme eux).
# Non testé sur la vraie chaîne de compilation (celle de fplynx l'est : même structure, mais ici tout est en C).
NAME = fpsms

APP_SRCS = keytrn lcd
GAME_SRCS = main smswrap port_audio_hw \
	core/loadrom core/memz80 core/pio core/render core/sms core/state core/system core/tms core/vdp \
	core/cpu/z80 \
	core/sound/emu2413 core/sound/fmintf core/sound/sn76489 core/sound/sound core/sound/ym2413

APP_OBJS1 = $(APP_SRCS:%=$(OBJDIR)/app/%.o)
APP_OBJS2 = $(GAME_SRCS:%=$(OBJDIR)/game/%.o)

include ../buildinc.make

# les sources de l'appli sont dans src/ (keytrn.c, lcd.c, main.c, smswrap.c)
vpath %.c src

APP_CFLAGS += -I$(SYSDIR)

GAME_CFLAGS := $(APP_CFLAGS) -std=c99 -pedantic -Isrc

# cœur SMS Plus : C avec extensions GNU (expressions-instructions dans le Z80), sans protections de la libc de l'hôte
GAME_CORE_CFLAGS := $(APP_CFLAGS) -std=gnu99 -fno-stack-protector -U_FORTIFY_SOURCE -DNDEBUG \
	-fno-builtin-malloc -fno-builtin-calloc -include compat/fpcompat.h -Icore -Icore/cpu -Icore/sound -Isrc

$(OBJDIR)/game/main.o: src/main.c | objdir
	$(call compile_cc,$(GAME_CFLAGS))

$(OBJDIR)/game/%.o: src/%.c | objdir
	$(call compile_cc,$(GAME_CORE_CFLAGS))

$(OBJDIR)/game/core/%.o: core/%.c | objdir
	@mkdir -p $(dir $@)
	$(call compile_cc,$(GAME_CORE_CFLAGS))
