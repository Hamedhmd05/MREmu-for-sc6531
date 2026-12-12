#ifndef _SHARED_H_
#define _SHARED_H_

/* FPDoom port: trimmed down. No zlib/zip, save states, FM/PSG emulation
 * (sound is a stub, see port_sound.c). */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <signal.h>

#ifndef PATH_MAX
#define PATH_MAX    256
#endif

#include "types.h"
#include "macros.h"
#include "z80.h"
#include "sms.h"
#include "pio.h"
#include "memz80.h"
#include "vdp.h"
#include "render.h"
#include "sound.h"
#include "system.h"
#include "error.h"
#include "loadrom.h"

#endif /* _SHARED_H_ */
