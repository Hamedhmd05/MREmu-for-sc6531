# fplynx - à déposer à côté de fman/ dans l'arbre de fpdoom (utilise ../buildinc.make comme fman).
# ATTENTION : NON TESTÉ sur la vraie chaîne de compilation. Deux hypothèses à vérifier :
#   1. compile_cc accepte -x c++ (sinon, adapter la règle .cpp avec le compilateur C++ du NDK) ;
#   2. la libc de fpdoom fournit les fonctions standard listées dans README.md ("Ce que le cœur demande à la libc").
NAME = fplynx

APP_SRCS = keytrn lcd
GAME_SRCS = main
GAME_CXX_SRCS = lxwrap cxxrt \
	core/cart core/eeprom core/lynxdec core/memmap core/mikie core/ram core/rom core/susie core/system \
	core/blip/Blip_Buffer core/blip/Stereo_Buffer

APP_OBJS1 = $(APP_SRCS:%=$(OBJDIR)/app/%.o)
APP_OBJS2 = $(GAME_SRCS:%=$(OBJDIR)/game/%.o) $(GAME_CXX_SRCS:%=$(OBJDIR)/game/%.o)

include ../buildinc.make

APP_CFLAGS += -I$(SYSDIR)

$(OBJDIR)/app/%.o: src/%.c | objdir
	$(call compile_cc,$(APP_CFLAGS))

GAME_CFLAGS := $(APP_CFLAGS) -std=c99 -pedantic -Isrc

# cœur Handy : C++98 sans exceptions ni RTTI, pas de libstdc++, pas de protections de la libc de l'hôte
GAME_CXXFLAGS := $(APP_CFLAGS) -x c++ -std=gnu++98 -O2 -fno-exceptions -fno-rtti -fno-stack-protector \
	-U_FORTIFY_SOURCE -DNDEBUG -fno-builtin-malloc -fno-builtin-calloc -DWANT_CRC32 \
	-include compat/fpcompat.h -Icore -Icompat -Isrc

$(OBJDIR)/game/%.o: src/%.c | objdir
	$(call compile_cc,$(GAME_CFLAGS))

$(OBJDIR)/game/%.o: src/%.cpp | objdir
	$(call compile_cc,$(GAME_CXXFLAGS))

$(OBJDIR)/game/core/%.o: core/%.cpp | objdir
	@mkdir -p $(dir $@)
	$(call compile_cc,$(GAME_CXXFLAGS))
