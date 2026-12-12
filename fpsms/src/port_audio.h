#ifndef PORT_AUDIO_H
#define PORT_AUDIO_H

#include <stdint.h>

/* ========================================================================
 * Audio Backend Interface (compatible with audiotest/port_audio_hw.h)
 * ======================================================================== */

typedef struct {
    int rate;                              /* Sample rate, 8000..48000 Hz */
    int (*open)(int rate);                 /* Returns 0 on success */
    void (*write)(const int16_t *samples, int count);  /* Mono, signed 16-bit */
    void (*close)(void);
} audio_backend_t;

/* Get the audio backend instance */
const audio_backend_t *audio_backend_get(void);

/* Direct API functions (also available via audio_backend_t function pointers) */
int port_audio_open(int rate);              /* Returns 0 on success */
void port_audio_write(const int16_t *samples, int count);  /* Mono, signed 16-bit */
void port_audio_close(void);
void port_audio_set_volume(int volume);     /* 0-100 */
int port_audio_get_volume(void);

#endif /* PORT_AUDIO_H */