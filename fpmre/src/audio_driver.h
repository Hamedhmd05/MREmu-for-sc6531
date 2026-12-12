/* audio_driver.h - interface audio FPMRE, backend B310E/SC6530C. */
#ifndef AUDIO_DRIVER_H
#define AUDIO_DRIVER_H

#include <stdint.h>

typedef enum {
    AUDIO_PATH_NONE = -1,
    AUDIO_PATH_EARPIECE = 0,
    AUDIO_PATH_HEADPHONE = 1,
    AUDIO_PATH_SPEAKER = 2,
    AUDIO_PATH_BT = 3
} audio_path_t;

/* Initialisation codec/VBC B310E. FPMRE currently requests 16 kHz mono. */
int audio_codec_init(int sample_rate);
void audio_codec_set_path(audio_path_t path);
int audio_codec_set_volume(int volume); /* 0..100, attenuation logicielle */
int audio_codec_start_playback(const int16_t *buffer, int samples);
int audio_codec_busy(void);             /* poll DMA; advances 160-frame banks */
void audio_codec_finish(void);           /* queue a silent drain bank after EOF */
void audio_codec_stop_playback(void);
void audio_codec_power_down(void);

#endif
