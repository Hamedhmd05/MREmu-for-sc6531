# Host (PC) tests of the SMS Plus port: plays scripted sessions and writes
# *.ppm screenshots. Needs only gcc and python3 (test ROMs are generated).
#  - direct:  a ROM given on the command line (USB mode), with SRAM autosave
#  - browser: the game list, started without arguments
SRC = ..
SMS = ../smsplus-src
CFLAGS = -std=gnu99 -O2 -funsigned-char -w -I../../fpdoom -I$(SMS) -I..
CFLAGS += -DLSB_FIRST -DALIGN_DWORD -DHOSTTEST
OBJS = stubs.c $(SRC)/keytrn.c $(SRC)/scr_update.c $(SRC)/port_loadrom.c \
	$(SRC)/port_sound.c $(SRC)/port_dir.c $(SMS)/z80.c $(SMS)/sms.c \
	$(SMS)/pio.c $(SMS)/memz80.c $(SMS)/render.c $(SMS)/vdp.c \
	$(SMS)/system.c $(SMS)/error.c
all: run
test.gg test.sms rom_tree: mkrom.py
	python3 mkrom.py
smsplus_host: $(OBJS) $(SRC)/port_main.c
	$(CC) $(CFLAGS) -c -Dmain=port_main $(SRC)/port_main.c -o port_main_host.o
	$(CC) $(CFLAGS) $(OBJS) port_main_host.o -o $@
run: smsplus_host test.gg test.sms
	./smsplus_host direct test.gg
	@python3 -c "d=open('test.srm','rb').read(); assert len(d)==0x8000 and d[0]>0, 'SRAM autosave failed'; print('SRAM autosave ok, byte0 =', d[0])"
	cd rom_tree && ../smsplus_host browser && mv browser*.ppm ..
clean:
	$(RM) -r test.srm smsplus_host port_main_host.o *.ppm test.gg test.sms rom_tree
