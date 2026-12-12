NAME = smsplus
SMSDIR = smsplus-src
USE_ASM = 1
NO_FLOAT = 1
# optimization level for the emulator code, can be overridden
SMS_OPT ?= -O2

# stage 1 (needs LCD init and key translation) and stage 2 (the emulator)
APP_SRCS1 = keytrn scr_update
ifneq ($(USE_ASM), 0)
APP_SRCS1 += gbasm
endif
APP_SRCS2 = port_main port_loadrom port_sound port_audio_hw port_dir

SMS_SRCS = z80 sms pio memz80 render vdp system error sn76489

APP_OBJS1 = $(APP_SRCS1:%=$(OBJDIR)/app/%.o)
APP_OBJS2 = $(APP_SRCS2:%=$(OBJDIR)/app/%.o) $(SMS_SRCS:%=$(OBJDIR)/sms/%.o)

include ../buildinc.make

CFLAGS := $(filter-out -funsigned-char, $(CFLAGS)) -fsigned-char

APP_CFLAGS += -std=gnu99
ifneq ($(USE_ASM), 0)
APP_CFLAGS += -DUSE_ASM
endif
APP_CFLAGS += -Wno-unused -Wno-sign-compare -Wno-unused-parameter
APP_CFLAGS += -I$(SYSDIR) -I$(SMSDIR) -I../fpsms/core/sound

SMS_CFLAGS = $(APP_CFLAGS) -DLSB_FIRST -DALIGN_DWORD
SMS_CFLAGS += -Wno-implicit-function-declaration -Wno-missing-field-initializers

$(OBJDIR)/sms/%.o: $(SMSDIR)/%.c | objdir
	$(call compile_cc,$(SMS_CFLAGS))

$(OBJDIR)/app/port_main.o $(OBJDIR)/app/port_loadrom.o \
$(SMS_SRCS:%=$(OBJDIR)/sms/%.o): CFLAGS += $(SMS_OPT)
