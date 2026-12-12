/* SPDX-License-Identifier: GPL-2.0-or-later
 * FPMRE audio backend: B310E / SC6530C ARM-owned VBC + stereo DMA path.
 *
 * Hardware sequence and register semantics are adapted from the supplied
 * SM-B310E-main/os/drivers/audio.c, pcm.c and docs/rockbox-audio.md.
 * The B310E PCM sink uses IRQ20. FPMRE instead services the same DMA
 * completion flags from mre_audio_pump() (called by mre_poll every ~4 ms),
 * so this backend does not install or replace the system IRQ handler.
 *
 * FPMRE's mixer supplies mono signed-16 PCM. Each frame is duplicated to
 * DA0/DA1. DMA transfers 160-frame banks to VBC left/right ports.
 *
 * This is a B310E-derived hardware backend, not proof that every SC6531
 * board has identical analog routing. Validate on the target phone.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "audio_driver.h"
#include "syscode.h"

#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))

#define CODEC_BASE       0x82001A00u
#define RAILS_REG        0x82001164u
#define VBC_BASE         0x82003000u
#define VBC_DA0          (VBC_BASE + 0x00u)
#define VBC_DA1          (VBC_BASE + 0x04u)
#define VBC_SIZE         (VBC_BASE + 0x10u)
#define VBC_CTRL         (VBC_BASE + 0x18u)
#define VBC_CPU_ACCESS   (1u << 10)
#define VBC_BANK         (1u << 9)
#define VBC_PLAY         ((1u << 15) | (1u << 14) | (1u << 13))
#define VBC_FRAMES       160u

#define DAC_DP_CTL       0x8A00200Cu
#define DMA_AHB_SET      0x20500060u
#define DMA_MAP_DA0      0x20102038u
#define DMA_MAP_DA1      0x2010203Cu
#define DMA_LEFT         3u              /* zero based: channel 4 */
#define DMA_RIGHT        2u              /* zero based: channel 3 */
#define DMA_REG(ch, off) (0x20101000u + (ch) * 0x40u + (off))
#define DMA_ACK          0x1F000000u
#define DMA_BLOCK_IRQ    (1u << 1)
#define DMA_ERROR_IRQ    (1u << 4)
#define DMA_BLOCK_DONE   (1u << 9)
#define DMA_ERROR        (1u << 12)
#define DMA_CHANNEL_ON   0x3001u
#define DMA_FRAG_CFG     0x50300140u
#define DMA_BLOCK_BYTES  (VBC_FRAMES * 2u)

#define PCM_MAX_SAMPLES  512u

static int codec_initialized;
static int playback_active;
static int chunk_complete;
static int drain_bank;
static int vbc_running;
static uint32_t completed_mask;
static uint32_t dma_last_progress_ms;
static int dma_fault;
static int current_rate = 16000;
static int volume_percent = 60;

static int16_t pcm_pending[PCM_MAX_SAMPLES];
static unsigned pcm_count, pcm_pos;
static int16_t plane_left[VBC_FRAMES] __attribute__((aligned(32)));
static int16_t plane_right[VBC_FRAMES] __attribute__((aligned(32)));

static void adi_update(uint32_t addr, uint16_t mask, uint16_t bits)
{
    uint16_t old = (uint16_t)adi_read(addr);
    adi_write(addr, (uint16_t)((old & (uint16_t)~mask) | bits));
}

static void audio_mute(int mute)
{
    uint32_t v = REG32(DAC_DP_CTL);
    v &= ~0xC000u;
    v |= mute ? 0xC000u : 0x8000u; /* bit15: ramp controller, bit14: mute request */
    REG32(DAC_DP_CTL) = v;
}

static int rate_mode(int rate)
{
    static const unsigned rates[] = {
        96000, 48000, 44100, 32000, 24000, 22050,
        16000, 12000, 11025, 9600, 8000
    };
    unsigned i;
    for (i = 0; i < sizeof(rates) / sizeof(rates[0]); ++i)
        if (rates[i] == (unsigned)rate) return (int)i;
    return -1;
}

static void set_rate(int rate)
{
    int mode = rate_mode(rate);
    if (mode < 0) mode = rate_mode(16000), rate = 16000;
    REG32(DAC_DP_CTL) = (REG32(DAC_DP_CTL) & ~15u) | (unsigned)mode;
    current_rate = rate;
}

static void headset_output(int enable)
{
    /* B310E GPIO ID34: active-high GPIO0 enables the headphone output.
     * The APB register is a write-one-to-set clock gate. */
    REG32(0x8B0000A0u) = 0x800080u;
    REG32(0x8A000018u) &= ~1u;
    REG32(0x8A000004u) |= 1u;
    REG32(0x8A000000u) = (REG32(0x8A000000u) & ~1u) | (enable ? 1u : 0u);
    REG32(0x8A000008u) |= 1u;
}

static void select_speaker(void)
{
    /* Captured B310E speaker route. Keep the DAC muted while switching. */
    int was_muted = (REG32(DAC_DP_CTL) & 0xC000u) == 0xC000u;
    audio_mute(1);
    headset_output(0);
    adi_update(CODEC_BASE + 0x44, 0xA8, 0x00); /* PA off */
    adi_update(CODEC_BASE + 0x84, 0xFC, 0x00);
    adi_update(CODEC_BASE + 0x7C, 0xFF, 0x00);
    adi_update(CODEC_BASE + 0x94, 0xFF, 0x00);
    adi_update(CODEC_BASE + 0x9C, 0xFF, 0x00);
    sys_wait_ms(2);

    adi_update(CODEC_BASE + 0x7C, 0xFF, 0x33); /* DAC L/R -> SP+/SP- */
    adi_update(CODEC_BASE + 0x84, 0xFC, 0x10);
    adi_update(CODEC_BASE + 0x88, 0xF0, 0x30);
    adi_update(CODEC_BASE + 0x8C, 0x80, 0x80);
    adi_update(CODEC_BASE + 0x9C, 0xFF, 0x70); /* captured PA gain */
    adi_update(CODEC_BASE + 0x44, 0xA8, 0x88); /* PA enable last */

    if (!was_muted) audio_mute(0);
}

static void clear_vbc_banks(void)
{
    unsigned bank, i;
    REG32(VBC_SIZE) = (REG32(VBC_SIZE) & ~0xFF00u) | ((VBC_FRAMES - 1u) << 8);
    REG32(VBC_BASE + 0x3C) &= ~3u;
    REG32(VBC_BASE + 0x40) &= ~3u;
    REG32(VBC_BASE + 0x48) &= ~(1u << 10);
    REG32(VBC_BASE + 0x78) &= ~(1u << 11);
    REG32(VBC_BASE + 0x7C) &= ~(1u << 11);
    for (bank = 0; bank < 2; ++bank) {
        REG32(VBC_CTRL) = VBC_CPU_ACCESS | (bank ? VBC_BANK : 0);
        for (i = 0; i < VBC_FRAMES; ++i) {
            REG32(VBC_DA0) = 0;
            REG32(VBC_DA1) = 0;
        }
    }
    REG32(VBC_CTRL) = 0;
}

static int codec_init_b310e(void)
{
    if (codec_initialized) return 0;
    dma_fault = 0;

    /* Keep the DMA AHB clock on while FPMRE owns the PCM backend. */
    REG32(DMA_AHB_SET) = 1u;
    REG32(0x8B0000A0u) = 1u << 28;        /* audio APB clock */
    adi_write(0x82001440u, 4);             /* analog audio clock */

    /* Audio/VBC reset only; preserve unrelated reset lines. */
    REG32(0x8B000060u) = (1u << 21) | (1u << 18);
    adi_write(0x82001450u, 1);
    sys_wait_us(10);
    REG32(0x8B000064u) = (1u << 21) | (1u << 18);
    adi_write(0x82001454u, 1);

    REG32(0x8B0001C4u) |= 0x764u;          /* ARM VBC + codec ownership/clocks */
    audio_mute(1);
    REG32(VBC_CTRL) &= ~VBC_PLAY;

    /* B310E analog codec power ladder (ADI), preserving unrelated rail bits. */
    adi_update(CODEC_BASE + 0x40, 0x0002, 0x0002); /* bandgap */
    adi_update(CODEC_BASE + 0x40, 0x0008, 0x0008); /* bias */
    adi_update(RAILS_REG, 0x0100, 0x0000);
    adi_update(CODEC_BASE + 0x40, 0x0080, 0x0080); /* VCM */
    adi_update(RAILS_REG, 0x0010, 0x0000);
    adi_update(CODEC_BASE + 0x40, 0x0040, 0x0040); /* VCM buffer */
    adi_update(RAILS_REG, 0x0020, 0x0000);
    adi_update(CODEC_BASE + 0x40, 0x0020, 0x0020); /* VB */
    adi_update(RAILS_REG, 0x0040, 0x0000);
    adi_update(CODEC_BASE + 0x40, 0x0010, 0x0010); /* output bias */
    adi_update(RAILS_REG, 0x0080, 0x0000);
    adi_write(CODEC_BASE + 0x14, 0);
    adi_update(CODEC_BASE + 0x48, 0x00C0, 0x0040);
    adi_update(CODEC_BASE + 0x4C, 0x003F, 0x0028);
    sys_wait_ms(3);

    adi_update(CODEC_BASE + 0xAC, 0x0018, 0x0018); /* DAC cores */
    adi_write(0x82001440u, 1);
    adi_write(0x82001440u, 2);
    REG32(0x8A002010u) = 0x100;
    REG32(0x8A002014u) = 8;
    REG32(0x8A002000u) |= 5u;              /* DAC L/R gates */
    adi_update(CODEC_BASE + 0x00, 0x0005, 0x0005);
    adi_update(CODEC_BASE + 0x74, 0x00C0, 0x00C0);
    adi_update(CODEC_BASE + 0x78, 0x00FF, 0x0000);
    adi_update(CODEC_BASE + 0x80, 0x00C0, 0x0000);
    adi_update(CODEC_BASE + 0x98, 0x00F0, 0x0000);
    adi_update(0x82001290u, 0x0001, 0x0000); /* ARM analog ownership */

    codec_initialized = 1;
    select_speaker();
    clear_vbc_banks();
    set_rate(current_rate);
    return 0;
}

static void stop_dma_channels(void)
{
    REG32(DMA_REG(DMA_LEFT, 8)) = 0;
    REG32(DMA_REG(DMA_RIGHT, 8)) = 0;
    REG32(DMA_REG(DMA_LEFT, 12)) = DMA_ACK;
    REG32(DMA_REG(DMA_RIGHT, 12)) = DMA_ACK;
}

static void stop_hardware(int mute)
{
    stop_dma_channels();
    REG32(VBC_CTRL) &= ~VBC_PLAY;
    if (mute) audio_mute(1);
    playback_active = 0;
    chunk_complete = 0;
    drain_bank = 0;
    vbc_running = 0;
    completed_mask = 0;
    pcm_count = pcm_pos = 0;
}

static void fill_next_bank(void)
{
    unsigned i, n = pcm_count - pcm_pos;
    if (n > VBC_FRAMES) n = VBC_FRAMES;
    for (i = 0; i < n; ++i) {
        int32_t v = (int32_t)pcm_pending[pcm_pos + i] * volume_percent / 100;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        plane_left[i] = (int16_t)v;
        plane_right[i] = (int16_t)v;       /* FPMRE mixer is mono */
    }
    for (; i < VBC_FRAMES; ++i)
        plane_left[i] = plane_right[i] = 0;
    pcm_pos += n;

    clean_invalidate_dcache_range(plane_left, (char *)plane_left + sizeof(plane_left));
    clean_invalidate_dcache_range(plane_right, (char *)plane_right + sizeof(plane_right));
}

static void arm_channel(unsigned ch, const int16_t *samples, uint32_t port)
{
    REG32(DMA_REG(ch, 8)) = 0;
    /* FPMRE polls the raw channel status from mre_poll; do not enable DMA
     * interrupts without owning IRQ20's handler. */
    REG32(DMA_REG(ch, 12)) = DMA_ACK;
    REG32(DMA_REG(ch, 16)) = (uint32_t)(uintptr_t)samples;
    REG32(DMA_REG(ch, 20)) = port;
    REG32(DMA_REG(ch, 24)) = DMA_FRAG_CFG;
    REG32(DMA_REG(ch, 28)) = DMA_BLOCK_BYTES;
    REG32(DMA_REG(ch, 8)) = DMA_CHANNEL_ON;
}

static void arm_stereo_bank(void)
{
    completed_mask = 0;
    dma_last_progress_ms = sys_timer_ms();
    arm_channel(DMA_LEFT, plane_left, VBC_DA0);
    arm_channel(DMA_RIGHT, plane_right, VBC_DA1);
}

int audio_codec_init(int sample_rate)
{
    int mode = rate_mode(sample_rate);
    if (mode < 0) return -1;
    if (codec_init_b310e() != 0) return -1;
    if (current_rate != sample_rate) set_rate(sample_rate);
    return 0;
}

void audio_codec_set_path(audio_path_t path)
{
    if (!codec_initialized) return;
    /* FPMRE initially exposes the proven B310E speaker route only. */
    if (path == AUDIO_PATH_SPEAKER || path == AUDIO_PATH_NONE)
        select_speaker();
}

int audio_codec_set_volume(int volume)
{
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    volume_percent = volume;
    return 0;
}

int audio_codec_start_playback(const int16_t *buffer, int samples)
{
    unsigned i;
    if (!codec_initialized || dma_fault || !buffer || samples <= 0 ||
        (unsigned)samples > PCM_MAX_SAMPLES || playback_active)
        return -1;

    for (i = 0; i < (unsigned)samples; ++i)
        pcm_pending[i] = buffer[i];
    pcm_count = (unsigned)samples;
    pcm_pos = 0;

    /* Stock request routing: DA0 -> DMA channel 4, DA1 -> channel 3. */
    REG32(DMA_MAP_DA0) = DMA_LEFT + 1u;
    REG32(DMA_MAP_DA1) = DMA_RIGHT + 1u;
    fill_next_bank();
    arm_stereo_bank();
    playback_active = 1;
    chunk_complete = 0;
    drain_bank = 0;
    audio_mute(0);
    if (!vbc_running) {
        REG32(VBC_CTRL) = (REG32(VBC_CTRL) & ~VBC_CPU_ACCESS) | VBC_PLAY;
        vbc_running = 1;
    }
    return 0;
}

int audio_codec_busy(void)
{
    uint32_t sl, sr;
    const uint32_t both = (1u << DMA_LEFT) | (1u << DMA_RIGHT);
    if (!playback_active) return 0;

    sl = REG32(DMA_REG(DMA_LEFT, 12));
    sr = REG32(DMA_REG(DMA_RIGHT, 12));
    if ((sl & DMA_ERROR) || (sr & DMA_ERROR)) {
        dma_fault = 1;
        stop_hardware(1);
        return 0;
    }

    /* Accumulate the two sticky raw completion flags separately. The B310E
     * IRQ driver does the same because DA0 and DA1 do not always finish in
     * the same bus cycle. No interrupt handler is required for this poller. */
    if (sl & DMA_BLOCK_DONE) completed_mask |= 1u << DMA_LEFT;
    if (sr & DMA_BLOCK_DONE) completed_mask |= 1u << DMA_RIGHT;
    if ((completed_mask & both) == both) {
        REG32(DMA_REG(DMA_LEFT, 12)) = DMA_ACK;
        REG32(DMA_REG(DMA_RIGHT, 12)) = DMA_ACK;
        completed_mask = 0;
        if (drain_bank) {
            stop_hardware(1);
            return 0;
        }
        if (pcm_pos < pcm_count) {
            fill_next_bank();
            arm_stereo_bank();
        } else {
            /* DMA has delivered the last data bank to VBC. Leave the VBC
             * running until mre_audio_finish() queues one silent drain bank. */
            playback_active = 0;
            chunk_complete = 1;
            return 0;
        }
    }
    if (playback_active && (uint32_t)(sys_timer_ms() - dma_last_progress_ms) > 100u) {
        /* A missing completion flag must not leave FPMRE believing that the
         * DMA is busy forever. The next write reports a backend failure. */
        dma_fault = 1;
        stop_hardware(1);
        return 0;
    }
    return playback_active;
}

void audio_codec_finish(void)
{
    unsigned i;
    if (!codec_initialized || !chunk_complete || playback_active || !vbc_running)
        return;
    for (i = 0; i < VBC_FRAMES; ++i)
        plane_left[i] = plane_right[i] = 0;
    clean_invalidate_dcache_range(plane_left, (char *)plane_left + sizeof(plane_left));
    clean_invalidate_dcache_range(plane_right, (char *)plane_right + sizeof(plane_right));
    drain_bank = 1;
    playback_active = 1;
    arm_stereo_bank();
}

void audio_codec_stop_playback(void)
{
    if (playback_active || codec_initialized)
        stop_hardware(1);
}

void audio_codec_power_down(void)
{
    if (!codec_initialized) return;
    stop_hardware(1);

    /* B310E codec close sequence; only audio outputs and rails are changed. */
    adi_update(CODEC_BASE + 0x44, 0xA8, 0x00);
    adi_update(CODEC_BASE + 0x84, 0xFC, 0x00);
    adi_update(CODEC_BASE + 0x7C, 0xFF, 0x00);
    adi_update(CODEC_BASE + 0x88, 0xF0, 0x00);
    adi_update(CODEC_BASE + 0x8C, 0x80, 0x00);
    adi_update(CODEC_BASE + 0x74, 0xC0, 0x00);
    adi_update(CODEC_BASE + 0x00, 0x05, 0x00);
    REG32(0x8A002000u) &= ~5u;
    adi_update(CODEC_BASE + 0xAC, 0x18, 0x00);
    adi_update(CODEC_BASE + 0x40, 0xFA, 0x00);
    adi_update(RAILS_REG, 0x03F0, 0x03F0);
    REG32(0x8B0001C4u) &= ~0x160u;
    adi_write(0x82001444u, 7);
    REG32(0x8B0000A4u) = 1u << 28;
    codec_initialized = 0;
    dma_fault = 0;
}
