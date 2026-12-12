/*
 * port_sound.c - SMS Plus sound implementation for FPDoom with SC6531DA audio
 * Based on the original SMS Plus sound.c, adapted for SC6531DA hardware
 */

#include "shared.h"
#include "port_audio.h"
#include "sn76489.h"

/* Global sound state */
snd_t snd;

/* PSG/FM buffers - pointers to stream data */
static int16 **psg_buffer;
static int16 **fm_buffer;

/* Audio state */
static int16_t *mono_mix_buffer = NULL;
static int mono_mix_buffer_size = 0;
static int audio_initialized = 0;

/* Lines per frame and samples per line */
static int lines_per_frame;
static int samples_per_line;

/* ========================================================================
 * Custom Mixer Callback: Stereo -> Mono -> Audio Backend
 * ======================================================================== */

static void sms_mixer_callback(int16 **stream, int16 **output, int length)
{
    /* Ensure mono mix buffer is large enough */
    if (mono_mix_buffer_size < length) {
        if (mono_mix_buffer) free(mono_mix_buffer);
        mono_mix_buffer = (int16_t *)malloc(length * sizeof(int16_t));
        mono_mix_buffer_size = length;
        if (!mono_mix_buffer) return;
    }

    /* Mix stereo to mono: (L + R) / 2 */
    for (int i = 0; i < length; i++) {
        int32_t mixed = (int32_t)output[0][i] + (int32_t)output[1][i];
        mono_mix_buffer[i] = (int16_t)(mixed >> 1);
    }

    /* Write to audio backend */
    port_audio_write(mono_mix_buffer, length);
}

/* ========================================================================
 * Default Stereo Mixer (kept for reference/fallback)
 * ======================================================================== */

void sound_mixer_callback(int16 **stream, int16 **output, int length)
{
    int i;
    for(i = 0; i < length; i++)
    {
        output[0][i] = (int16_t)(psg_buffer[0][i] * 2.75f);
        output[1][i] = (int16_t)(psg_buffer[1][i] * 2.75f);
    }
}

/* ========================================================================
 * Sound Chip Access Handlers
 * ======================================================================== */

void psg_write(int data)
{
    if(!snd.enabled) return;
    SN76489_Write(0, data);
}

void psg_stereo_w(int data)
{
    if(!snd.enabled) return;
    SN76489_GGStereoWrite(0, data);
}

/* Mark III FM Unit / Master System (J) built-in FM handlers */
int fmunit_detect_r(void)
{
    return sms.fm_detect;
}

void fmunit_detect_w(int data)
{
    sms.fm_detect = data;
}

void fmunit_write(int offset, int data)
{
    /* FM emulation not enabled in this port */
    (void)offset;
    (void)data;
}

void stream_update(int which, int position)
{
    (void)which;
    (void)position;
}

/* ========================================================================
 * Sound Initialization / Shutdown
 * ======================================================================== */

int sound_init(void)
{
    SN76489_Context psgbuf;
    int restore_sound = 0;
    int i;

    snd.fm_which = 0;  /* FM emulation not enabled in this port */
    snd.fps = (sms.display == DISPLAY_NTSC) ? FPS_NTSC : FPS_PAL;
    snd.fm_clock = (sms.display == DISPLAY_NTSC) ? CLOCK_NTSC : CLOCK_PAL;
    snd.psg_clock = (sms.display == DISPLAY_NTSC) ? CLOCK_NTSC : CLOCK_PAL;
    /* snd.sample_rate is set in port_main.c before calling system_init() */
    if (snd.sample_rate == 0) snd.sample_rate = 22050;
    snd.mixer_callback = NULL;

    /* Save register settings */
    if(snd.enabled)
    {
        restore_sound = 1;
        memcpy(&psgbuf, SN76489_GetContextPtr(0), SN76489_GetContextSize());
    }

    /* If we are reinitializing, shut down sound emulation */
    if(snd.enabled)
    {
        sound_shutdown();
    }

    /* Disable sound until initialization is complete */
    snd.enabled = 0;

    /* Check if sample rate is invalid */
    if(snd.sample_rate < 8000 || snd.sample_rate > 48000)
    {
        return 0;
    }

    /* Assign stream mixing callback */
    if(!snd.mixer_callback)
        snd.mixer_callback = sound_mixer_callback;

    /* Calculate number of samples generated per frame */
    snd.sample_count = (snd.sample_rate / snd.fps) + 1;
    snd.buffer_size = snd.sample_count * 2;

    /* Prepare incremental info */
    snd.done_so_far = 0;
    lines_per_frame = (sms.display == DISPLAY_NTSC) ? 262 : 313;
    samples_per_line = snd.sample_count / lines_per_frame;

    /* Allocate emulated sound streams */
    for(i = 0; i < STREAM_MAX; i++)
    {
        snd.stream[i] = calloc(snd.buffer_size, 1);
        if(!snd.stream[i]) return 0;
    }

    /* Allocate sound output buffers for the generic mixer */
    if (snd.mixer_callback == sound_mixer_callback)
    {
        snd.output[0] = calloc(snd.buffer_size, 1);
        snd.output[1] = calloc(snd.buffer_size, 1);
        if(!snd.output[0] || !snd.output[1]) return 0;
    }

    /* Set up buffer pointers */
    psg_buffer = (int16 **)&snd.stream[STREAM_PSG_L];
    fm_buffer = (int16 **)&snd.stream[STREAM_FM_MO];

    /* Set up SN76489 emulation */
    SN76489_Init(0, snd.psg_clock, snd.sample_rate);
    SN76489_Config(0, MUTE_ALLON, BOOST_OFF, VOL_FULL,
                   (sms.console < CONSOLE_SMS) ? FB_SC3000 : FB_SEGAVDP);

    /* Restore SN76489 register settings */
    if(restore_sound)
    {
        memcpy(SN76489_GetContextPtr(0), &psgbuf, SN76489_GetContextSize());
    }

    /* Initialize audio hardware backend */
    if (port_audio_open(snd.sample_rate) == 0) {
        /* Install custom mixer callback: stereo -> mono -> audio backend */
        snd.mixer_callback = sms_mixer_callback;
        audio_initialized = 1;
    }

    /* Inform other functions that we can use sound */
    snd.enabled = 1;

    return 1;
}

void sound_shutdown(void)
{
    int i;

    if(!snd.enabled)
        return;

    /* Shutdown audio hardware backend */
    if (audio_initialized) {
        port_audio_close();
        audio_initialized = 0;
        if (mono_mix_buffer) {
            free(mono_mix_buffer);
            mono_mix_buffer = NULL;
            mono_mix_buffer_size = 0;
        }
    }

    /* Free emulated sound streams */
    for(i = 0; i < STREAM_MAX; i++)
    {
        if(snd.stream[i])
        {
            free(snd.stream[i]);
            snd.stream[i] = NULL;
        }
    }

    /* Free sound output buffers */
    for(i = 0; i < 2; i++)
    {
        if(snd.output[i])
        {
            free(snd.output[i]);
            snd.output[i] = NULL;
        }
    }

    /* Shut down SN76489 emulation */
    SN76489_Shutdown();

    snd.enabled = 0;
}

void sound_reset(void)
{
    if(!snd.enabled)
        return;

    SN76489_Reset(0);
}

/* ========================================================================
 * Sound Update - called once per scanline
 * ======================================================================== */

void sound_update(int line)
{
    int16 *psg[2];
    int16 *fm[2];

    if(!snd.enabled)
        return;

    /* Finish buffers at end of frame */
    if(line == lines_per_frame - 1)
    {
        psg[0] = psg_buffer[0] + snd.done_so_far;
        psg[1] = psg_buffer[1] + snd.done_so_far;
        fm[0]  = fm_buffer[0] + snd.done_so_far;
        fm[1]  = fm_buffer[1] + snd.done_so_far;

        /* Generate SN76489 sample data */
        SN76489_Update(0, psg, snd.sample_count - snd.done_so_far);

        /* Generate YM2413 sample data (if enabled) */
        if(snd.fm_which)
        {
            /* FM_Update would go here if enabled */
        }

        /* Mix streams into output buffer */
        if (snd.mixer_callback)
            snd.mixer_callback(snd.stream, snd.output, snd.sample_count);

        /* Reset */
        snd.done_so_far = 0;
    }
    else
    {
        /* Do a tiny bit per scanline */
        psg[0] = psg_buffer[0] + snd.done_so_far;
        psg[1] = psg_buffer[1] + snd.done_so_far;
        fm[0]  = fm_buffer[0] + snd.done_so_far;
        fm[1]  = fm_buffer[1] + snd.done_so_far;

        /* Generate SN76489 sample data */
        SN76489_Update(0, psg, samples_per_line);

        /* Generate YM2413 sample data (if enabled) */
        if(snd.fm_which)
        {
            /* FM_Update would go here if enabled */
        }

        /* Sum total */
        snd.done_so_far += samples_per_line;
    }
}