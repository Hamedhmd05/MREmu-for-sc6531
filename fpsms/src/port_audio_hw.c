/*
 * port_audio_hw.c - SC6531DA Audio Hardware Driver for fpsms
 * Implements audio_backend_t interface for bare-metal PCM playback
 *
 * This is a self-contained adaptation of audiotest/port_audio_hw.c
 * for integration with the fpsms SMS Plus emulator.
 */

#include "port_audio.h"

/* ========================================================================
 * Register Definitions (from audiotest/audiolib.h)
 * ======================================================================== */

/* Global Register Base (GLB) - 0x8B000000 */
#define GLB_REG_BASE          0x8B000000
#define GLB_APB_PERI_CTL0     (GLB_REG_BASE + 0x00)
#define GLB_APB_RST0_SET      (GLB_REG_BASE + 0x14)
#define GLB_APB_RST0_CLR      (GLB_REG_BASE + 0x18)
#define GLB_APB_EB0_SET       (GLB_REG_BASE + 0x24)
#define GLB_APB_EB0_CLR       (GLB_REG_BASE + 0x28)

#define GLB_VBC_EN            (1 << 3)
#define GLB_AUD_EN            (1 << 4)
#define GLB_AUDIFA_EN         (1 << 5)
#define GLB_I2S_EN            (1 << 6)
#define GLB_VBC_SOFT_RST      (1 << 3)
#define GLB_AUD_SOFT_RST      (1 << 4)
#define GLB_AUDIFA_SOFT_RST   (1 << 5)
#define GLB_VBC_EB            (1 << 3)
#define GLB_AUD_EB            (1 << 4)
#define GLB_AUDIFA_EB         (1 << 5)

/* VBC (Voice Band Codec) - 0x82003000 */
#define VBC_BASE              0x82003000
#define VBC_VBDABUFFDTA       (VBC_BASE + 0x00)
#define VBC_VBDA0             (VBC_BASE + 0x04)
#define VBC_VBDA1             (VBC_BASE + 0x08)
#define VBC_VBBUFFERSIZE      (VBC_BASE + 0x0C)
#define VB_CLK_CTL            (VBC_BASE + 0x10)

#define VBC_VBENABLE          (1 << 0)
#define VBC_VBDA0DMA_EN       (1 << 1)
#define VBC_CLK_ANAON         (1 << 0)
#define VB_AD_BUF_SIZE        256
#define VB_DA_BUF_SIZE        256

/* Digital Codec (sprd_codec_dp) - 0x8A002000 */
#define AUDIO_BASE            0x8A002000
#define AUD_SDM_CTL0          (AUDIO_BASE + 0x00)
#define AUD_AUD_CLR           (AUDIO_BASE + 0x04)
#define AUD_TOP_CTL           (AUDIO_BASE + 0x08)
#define AUD_I2S_CTL           (AUDIO_BASE + 0x0C)
#define AUD_DAC_CTL           (AUDIO_BASE + 0x10)

#define SDM_EN                (1 << 0)
#define DAC_PATH_CLR_BIT      (1 << 0)
#define DAC_EN_L              (1 << 0)
#define I2S_CLK_DIV_2         (2 << 0)

/* AUDIFA - 0x82001440 */
#define AUDIFA_BASE           0x82001440
#define AUDIFA_CLK_EN         (AUDIFA_BASE + 0x00)
#define AUDIFA_EN             (AUDIFA_BASE + 0x04)
#define AUDIFA_SOFT_RST       (AUDIFA_BASE + 0x08)

/* DMA - 0x20100000 */
#define DMA_BASE              0x20100000
#define DMA_GEN_CTL           (DMA_BASE + 0x00)
#define DMA_CHN_CTL_BASE      (DMA_BASE + 0x100)
#define DMA_CHN_OFFSET        0x20
#define DMA_CHN_CFG           0x00
#define DMA_CHN_SRC_ADDR      0x04
#define DMA_CHN_DST_ADDR      0x08
#define DMA_CHN_LEN           0x0C
#define DMA_CHN_CTL           0x10
#define DMA_CHN_STS           0x14
#define DMA_VB_DA0_REG        (DMA_BASE + 0x2030)

#define DMA_CHN_TYPE_HARD     1
#define DMA_CHN_PRIORITY_3    3
#define DMA_CHN_WORKMODE_NORMAL  0
#define DMA_DATAWIDTH_HALFWORD   1
#define DMA_CHN_REQMODE_NORMAL   0
#define DMA_BLOCKMODE_INCR4      1
#define DMA_BLOCKMODE_SINGLETRANS 0

/* ADI (Analog Die Interface) - 0x82001000 */
#define ANA_REG_BASE          0x82001000
#define ANA_APB_CTL           (ANA_REG_BASE + 0x00)  /* Direct register access */
#define ANA_APB_RST           0x04
#define ANA_APB_EB            0x08
#define ANA_CLK_SET0          0x20
#define ANA_CLK_CLR0          0x24
#define ANA_EB_SET0           0x30
#define ANA_EB_CLR0           0x34
#define ANA_EB_SET1           0x38
#define ANA_EB_CLR1           0x3C

#define CLK_AUD_EN            (1 << 0)
#define CLK_AUD_DAC           (1 << 1)
#define CLK_PWM               (1 << 5)
#define EB_AUD_APB            (1 << 0)
#define EB_AUD                (1 << 1)
#define EB_AUD_DAC            (1 << 2)
#define EB_AUD_EXTRA          (1 << 3)
#define EB_PWM                (1 << 5)
#define EB_AUD_32K            (1 << 0)
#define EB_AUXADC_32K         (1 << 1)

/* Analog Audio Registers (via ADI) */
#define AUD_ANA_PWR_CTRL      0x1A00
#define AUD_ANA_DAC_GAIN      0x1A04
#define AUD_ANA_ADC_GAIN      0x1A08
#define AUD_ANA_HP_GAIN       0x1A0C
#define AUD_ANA_EAR_GAIN      0x1A10
#define AUD_ANA_SPK_GAIN      0x1A14
#define AUD_ANA_MIC_BIAS      0x1A18

#define AUD_DIG_DAC_VOL       0x1A40
#define AUD_DIG_ADC_VOL       0x1A44

#define AUD_IF_SR             0x1A50
#define AUD_IF_FMT            0x1A54
#define AUD_IF_CTRL           0x1A58
#define AUD_IF_TX_FIFO        0x1A5C
#define AUD_IF_INT_STS        0x1A60

#define AUD_AUDIF_ENB         0x1A80
#define AUD_SHUTDOWN_CTL      0x1A84
#define AUD_PMUR2             0x1A88
#define AUD_PNRCR1            0x1A8C
#define AUD_DCR1              0x1A90

#define PWR_DAC               (1 << 0)
#define PWR_ADC               (1 << 1)
#define PWR_HP_AMP            (1 << 2)
#define PWR_EAR_AMP           (1 << 3)
#define PWR_SPK_AMP           (1 << 4)

#define AUD_SR_8K             0
#define AUD_SR_11K            1
#define AUD_SR_12K            2
#define AUD_SR_16K            3
#define AUD_SR_22K            4
#define AUD_SR_24K            5
#define AUD_SR_32K            6
#define AUD_SR_44K            7
#define AUD_SR_48K            8

#define AUD_FMT_I2S           0
#define AUD_IF_TX_EN          (1 << 0)

#define AUDIF_PA_EN           (1 << 3)
#define AUDIF_SPKR_EN         (1 << 2)
#define AUDIF_HP_L_EN         (1 << 1)
#define AUDIF_HP_R_EN         (1 << 0)

#define PA_SHUTDOWN_EN0       (1 << 3)
#define PA_SHUTDOWN_EN1       (1 << 4)
#define PA_SHUTDOWN_EN2       (1 << 5)

#define PMUR2_PA_EN           (1 << 3)
#define PMUR2_SPKR_EN         (1 << 2)
#define PMUR2_EAR_EN          (1 << 1)
#define PMUR2_HP_EN           (1 << 0)

#define HP_POP_CTL_MASK       (0xC0)
#define HP_POP_CTL_RAMP_UP    (0x40)
#define HP_POP_CTL_RAMP_DOWN  (0x80)
#define HP_POP_STEP_SHIFT     3
#define HP_POP_SPEED_SHIFT    0

#define DCR1_CLASS_D_EN       (1 << 0)

/* ========================================================================
 * Low-Level Register Access
 * ======================================================================== */

#define REG32(addr) (*(volatile uint32_t *)(addr))

static inline void mdelay(int ms) {
    for (int i = 0; i < ms * 1000; i++) {
        __asm__ volatile("nop");
    }
}

static inline void udelay(int us) {
    for (int i = 0; i < us * 10; i++) {
        __asm__ volatile("nop");
    }
}

/* Cache maintenance - ARM mode functions for Thumb compatibility */
/* Use noinline to prevent LTO from inlining and losing the target attribute */
static void __attribute__((target("arm"), noinline)) clean_dcache_line(uint32_t addr) {
    __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(addr) : "memory");
}

static void __attribute__((target("arm"), noinline)) clean_invalidate_dcache_line(uint32_t addr) {
    __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(addr) : "memory");
}

static inline void clean_dcache_range(uint32_t addr, uint32_t size) {
    uint32_t start = addr & ~31;
    uint32_t end = (addr + size + 31) & ~31;
    for (uint32_t a = start; a < end; a += 32) {
        clean_dcache_line(a);
    }
}

static inline void clean_invalidate_dcache_range(uint32_t addr, uint32_t size) {
    uint32_t start = addr & ~31;
    uint32_t end = (addr + size + 31) & ~31;
    for (uint32_t a = start; a < end; a += 32) {
        clean_invalidate_dcache_line(a);
    }
}

/* ADI read/write with timeout to prevent infinite hang */
#define ADI_TIMEOUT 100000

static uint32_t adi_read(uint16_t reg) {
    REG32(ANA_APB_CTL) = 0x80000000 | (reg << 16);
    int timeout = ADI_TIMEOUT;
    while ((REG32(ANA_APB_CTL) & 0x80000000) && timeout-- > 0);
    if (timeout <= 0) return 0xFFFF;  // Timeout - return error value
    return REG32(ANA_APB_CTL) & 0xFFFF;
}

static void adi_write(uint16_t reg, uint16_t val) {
    REG32(ANA_APB_CTL) = 0x40000000 | (reg << 16) | val;
    int timeout = ADI_TIMEOUT;
    while ((REG32(ANA_APB_CTL) & 0x80000000) && timeout-- > 0);
    /* Ignore timeout - best effort */
}

static void adi_write_or(uint16_t reg, uint16_t mask) {
    uint16_t val = adi_read(reg);
    if (val != 0xFFFF) {
        adi_write(reg, val | mask);
    }
}

static void adi_write_and(uint16_t reg, uint16_t mask) {
    uint16_t val = adi_read(reg);
    if (val != 0xFFFF) {
        adi_write(reg, val & mask);
    }
}

/* ========================================================================
 * Configuration
 * ======================================================================== */

#define DEFAULT_SAMPLE_RATE   44100
#define DEFAULT_VOLUME        50

/* DMA buffer - must be in cacheable but DMA-coherent memory */
#define DMA_BUF_ADDR          0x04300000
#define DMA_BUF_SAMPLES       (VB_DA_BUF_SIZE * 2)  // 512 samples (256 * 2 ping-pong)
#define DMA_BUF_BYTES         (DMA_BUF_SAMPLES * 2)

/* ========================================================================
 * Internal State
 * ======================================================================== */

static struct {
    int initialized;
    int sample_rate;
    int volume;
    int16_t *dma_buffer;
    volatile int write_idx;
    volatile int read_idx;
    uint32_t dma_ch_base;
} audio_state = {
    .initialized = 0,
    .sample_rate = DEFAULT_SAMPLE_RATE,
    .volume = DEFAULT_VOLUME,
    .dma_buffer = (int16_t *)DMA_BUF_ADDR,
    .write_idx = 0,
    .read_idx = 0,
    .dma_ch_base = 0,
};

/* ========================================================================
 * Sample Rate to Register Value Mapping
 * ======================================================================== */

static int sample_rate_to_reg(int rate)
{
    switch (rate) {
        case 8000:   return AUD_SR_8K;
        case 11025:  return AUD_SR_11K;
        case 12000:  return AUD_SR_12K;
        case 16000:  return AUD_SR_16K;
        case 22050:  return AUD_SR_22K;
        case 24000:  return AUD_SR_24K;
        case 32000:  return AUD_SR_32K;
        case 44100:  return AUD_SR_44K;
        case 48000:  return AUD_SR_48K;
        default:     return AUD_SR_44K;
    }
}

/* ========================================================================
 * Volume Mapping (0-100 -> register values)
 * ======================================================================== */

static void apply_volume(int volume)
{
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;

    /* Analog gain: 0-31 (5 bits), Digital gain: 0-255 (8 bits) */
    uint32_t ana_gain = (volume * 31) / 100;
    uint32_t dig_gain = (volume * 255) / 100;

    adi_write(AUD_ANA_DAC_GAIN, ana_gain);
    adi_write(AUD_DIG_DAC_VOL, dig_gain);
}

/* ========================================================================
 * Hardware Initialization
 * ======================================================================== */

static int hw_init(int rate)
{
    uint32_t val;

    /* ------------------------------------------------------------
     * 1. Global Clock/Reset/Enable
     * ------------------------------------------------------------ */
    REG32(GLB_APB_PERI_CTL0) |= GLB_VBC_EN | GLB_AUD_EN | GLB_AUDIFA_EN | GLB_I2S_EN;
    mdelay(1);

    REG32(GLB_APB_RST0_SET) |= GLB_VBC_SOFT_RST | GLB_AUD_SOFT_RST | GLB_AUDIFA_SOFT_RST;
    mdelay(2);

    REG32(GLB_APB_RST0_CLR) |= GLB_VBC_SOFT_RST | GLB_AUD_SOFT_RST | GLB_AUDIFA_SOFT_RST;
    mdelay(2);

    REG32(GLB_APB_EB0_SET) |= GLB_VBC_EB | GLB_AUD_EB | GLB_AUDIFA_EB;
    mdelay(1);

    /* ------------------------------------------------------------
     * CRITICAL: Enable ADI APB clock DIRECTLY before any ADI access
     * The ADI interface at 0x82001000 needs its APB clock enabled
     * before we can use adi_read/adi_write functions.
     * ------------------------------------------------------------ */
    REG32(ANA_REG_BASE + 0x08) |= (1 << 0);  // ANA_APB_EB |= EB_AUD_APB
    mdelay(2);

    /* ------------------------------------------------------------
     * 2. AUDIFA (Analog Share Base + 0x40)
     * ------------------------------------------------------------ */
    REG32(AUDIFA_CLK_EN) = 1;
    REG32(AUDIFA_EN) = 1;
    REG32(AUDIFA_SOFT_RST) = 1; mdelay(1); REG32(AUDIFA_SOFT_RST) = 0;
    mdelay(1);

    /* ------------------------------------------------------------
     * 3. VBC Analog Clock
     * ------------------------------------------------------------ */
    REG32(VB_CLK_CTL) |= VBC_CLK_ANAON;
    mdelay(1);

    /* ------------------------------------------------------------
     * 4. Firmware-Validated Clock/Enable (ANA_REG_BASE = 0x82001000)
     * ------------------------------------------------------------ */
    adi_write_or(ANA_CLK_SET0, CLK_AUD_EN | CLK_AUD_DAC | CLK_PWM);
    adi_write_or(ANA_EB_SET0, EB_AUD_APB | EB_AUD | EB_AUD_DAC | EB_AUD_EXTRA | EB_PWM);
    adi_write_or(ANA_EB_SET1, EB_AUD_32K | EB_AUXADC_32K);
    mdelay(10);

    /* ------------------------------------------------------------
     * 5. VBC Ping-Pong Buffer Setup
     * ------------------------------------------------------------ */
    REG32(VBC_VBDABUFFDTA) |= VBC_VBENABLE;
    REG32(VBC_VBDA0) = 0;
    REG32(VBC_VBDA1) = 0;
    REG32(VBC_VBBUFFERSIZE) = (VB_AD_BUF_SIZE << 16) | VB_DA_BUF_SIZE;
    mdelay(1);

    /* ------------------------------------------------------------
     * 6. Digital Codec (sprd_codec_dp)
     * ------------------------------------------------------------ */
    REG32(AUD_SDM_CTL0) = SDM_EN | (2 << 1) | (4 << 3);  // Order 2, OSR 64
    REG32(AUD_AUD_CLR) = DAC_PATH_CLR_BIT;
    REG32(AUD_TOP_CTL) |= DAC_EN_L;
    REG32(AUD_I2S_CTL) = I2S_CLK_DIV_2 | (0 << 2) | (1 << 4);  // I2S, 16-bit
    REG32(AUD_DAC_CTL) = 0xFF00 | 0xFF;  // Muted initially
    mdelay(1);

    /* ------------------------------------------------------------
     * 7. Audio Interface (AUD_IF) - Sample Rate/Format
     * ------------------------------------------------------------ */
    adi_write(AUD_IF_SR, sample_rate_to_reg(rate));
    adi_write(AUD_IF_FMT, AUD_FMT_I2S);
    adi_write(AUD_IF_CTRL, AUD_IF_TX_EN);
    mdelay(1);

    /* ------------------------------------------------------------
     * 8. Analog Codec Power Up
     * ------------------------------------------------------------ */
    adi_write_or(AUD_ANA_PWR_CTRL,
                 PWR_DAC | PWR_ADC | PWR_HP_AMP | PWR_EAR_AMP | PWR_SPK_AMP);
    mdelay(20);

    /* Default gains */
    adi_write(AUD_ANA_DAC_GAIN, 0x10);
    adi_write(AUD_ANA_SPK_GAIN, 0x0C);
    adi_write(AUD_DIG_DAC_VOL, 0x80);
    mdelay(1);

    /* ------------------------------------------------------------
     * 9. Anti-Pop Initial Mute
     * ------------------------------------------------------------ */
    adi_write_or(AUD_AUDIF_ENB, AUDIF_PA_EN | AUDIF_HP_L_EN);
    adi_write_or(AUD_SHUTDOWN_CTL, PA_SHUTDOWN_EN0 | PA_SHUTDOWN_EN1 | PA_SHUTDOWN_EN2);
    adi_write_and(AUD_PMUR2, ~(PMUR2_PA_EN | PMUR2_SPKR_EN));
    mdelay(10);

    /* Anti-pop ramp-up */
    adi_write(AUD_PNRCR1, HP_POP_CTL_RAMP_UP | (4 << 3) | 4);
    mdelay(50);
    adi_write_and(AUD_PNRCR1, ~HP_POP_CTL_MASK);
    mdelay(10);

    /* ------------------------------------------------------------
     * 10. Enable Speaker Amplifier
     * ------------------------------------------------------------ */
    adi_write_or(AUD_PMUR2, PMUR2_PA_EN | PMUR2_SPKR_EN);
    adi_write_and(AUD_SHUTDOWN_CTL, ~(PA_SHUTDOWN_EN0 | PA_SHUTDOWN_EN1 | PA_SHUTDOWN_EN2));
    adi_write_or(AUD_AUDIF_ENB, AUDIF_PA_EN | AUDIF_SPKR_EN);
    adi_write_or(AUD_DCR1, DCR1_CLASS_D_EN);
    mdelay(5);

    /* ------------------------------------------------------------
     * 11. Digital DAC Unmute (Smooth Ramp)
     * ------------------------------------------------------------ */
    for (int div = 0xFF; div >= 0; div -= 8) {
        REG32(AUD_DAC_CTL) = (div << 8) | div;
        mdelay(2);
    }
    REG32(AUD_DAC_CTL) = 0;
    mdelay(10);

    /* ------------------------------------------------------------
     * 12. DMA Configuration
     * ------------------------------------------------------------ */
    REG32(DMA_GEN_CTL) = 1;
    mdelay(1);

    REG32(DMA_VB_DA0_REG) = 2;  // DMA channel 2 for VBC DA0
    mdelay(1);

    audio_state.dma_ch_base = DMA_CHN_CTL_BASE + 2 * DMA_CHN_OFFSET;

    REG32(audio_state.dma_ch_base + DMA_CHN_CFG) =
        (DMA_CHN_TYPE_HARD << 0) |
        (DMA_CHN_PRIORITY_3 << 4) |
        (DMA_CHN_WORKMODE_NORMAL << 8) |
        (DMA_DATAWIDTH_HALFWORD << 12) |
        (DMA_DATAWIDTH_HALFWORD << 16) |
        (DMA_CHN_REQMODE_NORMAL << 20);

    REG32(audio_state.dma_ch_base + DMA_CHN_SRC_ADDR) = DMA_BUF_ADDR;
    REG32(audio_state.dma_ch_base + DMA_CHN_DST_ADDR) = VBC_VBDA0;
    REG32(audio_state.dma_ch_base + DMA_CHN_LEN) = DMA_BUF_BYTES;
    REG32(audio_state.dma_ch_base + DMA_CHN_CTL) =
        (1 << 0) | (1 << 1) | (0 << 2) |
        (DMA_BLOCKMODE_INCR4 << 4) |
        (DMA_BLOCKMODE_SINGLETRANS << 8);

    /* Enable VBC DA0 DMA */
    val = REG32(VBC_VBDABUFFDTA);
    REG32(VBC_VBDABUFFDTA) = val | VBC_VBDA0DMA_EN;

    /* ------------------------------------------------------------
     * 13. Pre-fill DMA Buffer with Silence
     * ------------------------------------------------------------ */
    for (int i = 0; i < DMA_BUF_SAMPLES; i++) {
        audio_state.dma_buffer[i] = 0;
    }
    clean_invalidate_dcache_range(DMA_BUF_ADDR, DMA_BUF_BYTES);

    /* Start DMA */
    REG32(audio_state.dma_ch_base + DMA_CHN_CTL) |= (1 << 0);

    audio_state.write_idx = 0;
    audio_state.read_idx = 0;

    return 0;
}

/* ========================================================================
 * Hardware Shutdown
 * ======================================================================== */

static void hw_shutdown(void)
{
    if (!audio_state.initialized) return;

    uint32_t ch_base = audio_state.dma_ch_base;

    /* Wait for DMA to drain */
    mdelay(50);

    /* Stop DMA */
    REG32(ch_base + DMA_CHN_CTL) &= ~(1 << 0);
    REG32(VBC_VBDABUFFDTA) &= ~VBC_VBDA0DMA_EN;

    /* DAC mute ramp */
    for (int div = 0; div <= 0xFF; div += 8) {
        REG32(AUD_DAC_CTL) = (div << 8) | div;
        mdelay(2);
    }

    /* Anti-pop ramp-down */
    adi_write(AUD_PNRCR1, HP_POP_CTL_RAMP_DOWN | (4 << 3) | 4);
    mdelay(50);
    adi_write_and(AUD_PNRCR1, ~HP_POP_CTL_MASK);

    /* Disable amps */
    adi_write_and(AUD_AUDIF_ENB, ~(AUDIF_PA_EN | AUDIF_SPKR_EN | AUDIF_HP_L_EN | AUDIF_HP_R_EN));
    adi_write_and(AUD_PMUR2, ~(PMUR2_PA_EN | PMUR2_SPKR_EN | PMUR2_EAR_EN | PMUR2_HP_EN));
    adi_write_or(AUD_SHUTDOWN_CTL, PA_SHUTDOWN_EN0 | PA_SHUTDOWN_EN1 | PA_SHUTDOWN_EN2);

    /* Disable DAC */
    REG32(AUD_TOP_CTL) &= ~DAC_EN_L;

    /* Power down analog */
    adi_write_and(AUD_ANA_PWR_CTRL,
                  ~(PWR_HP_AMP | PWR_EAR_AMP | PWR_SPK_AMP | PWR_DAC | PWR_ADC));

    /* Disable AUD_IF */
    adi_write_and(AUD_IF_CTRL, ~AUD_IF_TX_EN);

    audio_state.initialized = 0;
}

/* ========================================================================
 * Write Samples to DMA Ring Buffer
 * ======================================================================== */

static void hw_write_samples(const int16_t *samples, int count)
{
    uint32_t ch_base = audio_state.dma_ch_base;

    for (int i = 0; i < count; i++) {
        /* Read DMA position */
        uint32_t curr_src = REG32(ch_base + DMA_CHN_SRC_ADDR);
        uint32_t dma_pos = (curr_src - DMA_BUF_ADDR) / 2;

        /* Update read index from DMA */
        audio_state.read_idx = dma_pos % DMA_BUF_SAMPLES;

        /* Calculate free space */
        int used = (audio_state.write_idx - audio_state.read_idx + DMA_BUF_SAMPLES) % DMA_BUF_SAMPLES;
        int free = DMA_BUF_SAMPLES - used - 1;  // Keep 1 sample margin

        /* Wait for space (with timeout) */
        int timeout = 10000;
        while (free == 0 && timeout-- > 0) {
            curr_src = REG32(ch_base + DMA_CHN_SRC_ADDR);
            dma_pos = (curr_src - DMA_BUF_ADDR) / 2;
            audio_state.read_idx = dma_pos % DMA_BUF_SAMPLES;
            used = (audio_state.write_idx - audio_state.read_idx + DMA_BUF_SAMPLES) % DMA_BUF_SAMPLES;
            free = DMA_BUF_SAMPLES - used - 1;
            udelay(10);
        }

        if (free == 0) {
            /* Underrun - insert silence */
            audio_state.dma_buffer[audio_state.write_idx] = 0;
        } else {
            audio_state.dma_buffer[audio_state.write_idx] = samples[i];
        }

        audio_state.write_idx = (audio_state.write_idx + 1) % DMA_BUF_SAMPLES;

        /* Clean cache for written sample */
        clean_dcache_range(DMA_BUF_ADDR + audio_state.write_idx * 2, 2);
    }
}

/* ========================================================================
 * Public Audio Backend Interface
 * ======================================================================== */

int port_audio_open(int rate)
{
    if (audio_state.initialized) {
        hw_shutdown();
    }

    audio_state.sample_rate = rate;
    int ret = hw_init(rate);
    if (ret == 0) {
        apply_volume(audio_state.volume);
        audio_state.initialized = 1;
    }
    return ret;
}

void port_audio_write(const int16_t *samples, int count)
{
    if (!audio_state.initialized || !samples || count <= 0) {
        return;
    }

    hw_write_samples(samples, count);
}

void port_audio_close(void)
{
    if (audio_state.initialized) {
        hw_shutdown();
    }
}

void port_audio_set_volume(int volume)
{
    audio_state.volume = volume;
    if (audio_state.initialized) {
        apply_volume(volume);
    }
}

int port_audio_get_volume(void)
{
    return audio_state.volume;
}

/* Backend getter for SMS Plus compatibility */
const audio_backend_t *audio_backend_get(void)
{
    static audio_backend_t backend = {
        .rate = DEFAULT_SAMPLE_RATE,
        .open = port_audio_open,
        .write = port_audio_write,
        .close = port_audio_close,
    };
    return &backend;
}