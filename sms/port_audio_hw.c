/*
 * port_audio_hw.c - SC6531DA Audio Hardware Driver for SMS Plus
 * Firmware-verified register values from ps.bin/user.bin analysis
 * Two phone firmwares cross-validated (4MB and 16MB flash dumps)
 */

#include "port_audio.h"
#include <stdint.h>

/* ========================================================================
 * SC6531DA Register Definitions (Firmware Verified)
 * ======================================================================== */

/* ADI Bus (A-die analog registers @ 0x82000000) */
#define ADI_WR_CMD        0x82000010
#define ADI_FIFO_STS      0x82000020
#define ADI_BUSY_FULL     (1 << 9)   /* 0x200 */
#define ADI_BUSY_EMPTY    (1 << 8)   /* 0x100 */

/* Analog Audio Registers (ANA_REG_BASE = 0x82001000) */
#define ANA_CLK_SET0      0x82001040
#define ANA_EB_SET0       0x820010E0
#define ANA_EB_SET1       0x820010E4
#define AUD_IF_CTRL       0x82001140
#define AUD_DIG_CFG       0x82001224
#define AUD_SIDETONE      0x82001288
#define AUD_ANA_PWR       0x82001320
#define REG_2000          0x82002000
#define AUD_AUDIF_ENB     0x82001A00
#define AUD_SHUTDOWN_CTL  0x82001ABC  /* firmware uses 0x1ABC, not SDK's 0x1A80 */

/* PWM Registers */
#define PWM_CH0_CTRL      0x8A000000
#define PWM_CH0_PERIOD    0x8A000004
#define PWM_CH0_DUTY      0x8A000008
#define AUD_DAC_CTL       0x8A002000

/* Global Clock/Reset (GLB @ 0x8B000000) */
#define GLB_APB_PERI_CTL0 0x8B000000
#define GLB_APB_RST0_SET  0x8B000008
#define GLB_APB_RST0_CLR  0x8B00000C
#define GLB_APB_EB0_SET   0x8B000010

/* VBC Base */
#define VBC_BASE          0x89000100

/* ========================================================================
 * Firmware-Verified Register Values
 * ======================================================================== */

static const struct {
    uint32_t addr;
    uint32_t val;
} audio_init_regs[] = {
    /* S0: Global Clocks */
    { GLB_APB_PERI_CTL0, 0x00074000 },  /* VBC|AUD|AUDIFA|I2S clocks */
    { GLB_APB_RST0_SET,  0x002C0000 },  /* VBC|AUD|AUDIFA soft reset */
    { GLB_APB_RST0_CLR,  0x002C0000 },  /* Clear reset */
    { GLB_APB_EB0_SET,   0x07400000 },  /* Bus clocks */

    /* S1: AUDIFA */
    { 0x82001440, 1 },  /* AUDIFA_CLK_EN */
    { 0x82001444, 1 },  /* AUDIFA_EN */
    { 0x82001448, 1 },  /* AUDIFA_SOFT_RST */
    { 0x82001448, 0 },  /* Clear soft reset */

    /* S2: Analog Clocks (via ADI) */
    { ANA_CLK_SET0,  0x00000103 },  /* AUD_EN|AUD_DAC|PWM */
    { ANA_EB_SET0,   0x00000100 },  /* PWM */
    { ANA_EB_SET1,   0x0000BBFF },

    /* 5-write ANA_EB_SET0 sequence from firmware */
    { ANA_EB_SET0,   0x00E4247D },
    { ANA_EB_SET0,   0x00203CC0 },
    { ANA_EB_SET0,   0x00202101 },
    { ANA_EB_SET0,   0x00203CA0 },
    { ANA_EB_SET0,   0x00202101 },

    /* S3: Codec Digital (via ADI) */
    { AUD_IF_CTRL,   0x0000C686 },
    { AUD_DIG_CFG,   0x0000A1B2 },
    { AUD_SIDETONE,  0x0000FBFF },  /* -129 */
    { REG_2000,      0x00008810 },
    { REG_2000,      0xFFF8FFF8 },

    /* S4: Codec Analog + Anti-Pop (via ADI) */
    { AUD_ANA_PWR,      0x0000FFFF },  /* All domains powered */
    { AUD_AUDIF_ENB,    0x0000000C },  /* PA|SPKR|HP enable */
    { AUD_SHUTDOWN_CTL, 0x00000038 },  /* Disable shutdown */

    /* DAC unmute ramp handled separately in port_audio_open() */
};

/* ========================================================================
 * ADI Bus Helpers
 * ======================================================================== */

static inline void adi_write(uint32_t addr, uint32_t val)
{
    /* Wait FIFO not full */
    while (*(volatile uint32_t *)ADI_FIFO_STS & ADI_BUSY_FULL)
        __asm__ volatile ("" ::: "memory");

    /* Write command: (val << 16) | (addr & 0xFFFF) */
    *(volatile uint32_t *)ADI_WR_CMD = (val << 16) | (addr & 0xFFFF);

    /* Wait FIFO empty */
    while (!(*(volatile uint32_t *)ADI_FIFO_STS & ADI_BUSY_EMPTY))
        __asm__ volatile ("" ::: "memory");
}

static inline void glb_write(uint32_t addr, uint32_t val)
{
    *(volatile uint32_t *)addr = val;
}

/* ========================================================================
 * Audio State
 * ======================================================================== */

static int audio_initialized = 0;
static int current_sample_rate = 22050;

/* ========================================================================
 * Audio Backend API
 * ======================================================================== */

int port_audio_open(int rate)
{
    int i;

    if (audio_initialized)
        return 0;

    if (rate < 8000 || rate > 48000)
        rate = 22050;

    current_sample_rate = rate;

    /* Execute firmware-verified initialization sequence */
    for (i = 0; i < (int)(sizeof(audio_init_regs) / sizeof(audio_init_regs[0])); i++) {
        uint32_t addr = audio_init_regs[i].addr;
        uint32_t val  = audio_init_regs[i].val;

        if (addr >= 0x82000000 && addr < 0x83000000) {
            /* ADI bus register */
            adi_write(addr & 0xFFFF, val);
        } else {
            /* Direct memory-mapped register (GLB, PWM, etc.) */
            glb_write(addr, val);
        }

        /* Small delay for ADI writes */
        if (addr >= 0x82000000 && addr < 0x83000000) {
            for (volatile int d = 0; d < 1000; d++);
        }
    }

    /* DAC unmute ramp: div from 255 to 0 step -8 */
    for (int div = 255; div >= 0; div -= 8) {
        glb_write(AUD_DAC_CTL, ((div << 8) | div) & 0xFFFF);
        for (volatile int d = 0; d < 20000; d++);  /* ~2ms delay */
    }

    /* Configure PWM for audio output (speaker) */
    /* PWM_CH0_CTRL: EN|CONT|26M|POL = 0x15 */
    glb_write(PWM_CH0_CTRL, 0x00000015);

    audio_initialized = 1;
    return 0;
}

void port_audio_write(const int16_t *samples, int count)
{
    if (!audio_initialized || !samples || count <= 0)
        return;

    /* Write mono PCM samples to VBC FIFO for playback */
    /* VBC_BASE + FIFO offset (firmware references VBC_BASE @ 0x89000100) */
    volatile uint32_t *vbc_fifo = (volatile uint32_t *)(VBC_BASE + 0x100);

    for (int i = 0; i < count; i++) {
        /* Convert signed 16-bit to unsigned for PWM/DAC */
        uint32_t sample = (uint32_t)(samples[i] + 32768);

        /* Wait for VBC FIFO space (simple polling) */
        while (*(volatile uint32_t *)(VBC_BASE + 0x104) & 0x80000000)
            __asm__ volatile ("" ::: "memory");

        *vbc_fifo = sample;
    }
}

void port_audio_close(void)
{
    if (!audio_initialized)
        return;

    /* Stop PWM */
    glb_write(PWM_CH0_CTRL, 0);

    /* Mute DAC */
    glb_write(AUD_DAC_CTL, 0);

    /* Power down analog */
    adi_write(AUD_ANA_PWR & 0xFFFF, 0x00000000);

    audio_initialized = 0;
}

void port_audio_set_volume(int volume)
{
    (void)volume;
    /* Volume control via AUD_DAC_CTL or PGA registers - implement if needed */
}

int port_audio_get_volume(void)
{
    return 50;
}

const audio_backend_t *audio_backend_get(void)
{
    static audio_backend_t backend = {
        .rate = 22050,
        .open = port_audio_open,
        .write = port_audio_write,
        .close = port_audio_close,
    };
    return &backend;
}