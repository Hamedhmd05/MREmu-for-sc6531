/* ========================================================================
 * LEGACY SC6531DA Audio Driver - not built by the FPMRE Makefile
 * Firmware-verified register values from ps.bin/user.bin analysis
 * ======================================================================== */

#include "audio_driver_sc6531da_legacy.h"
#include "syscode.h"      /* for sys_wait_ms, adi_read/adi_write */
#include "common.h"       /* for MEM4 */

/* ========================================================================
 * Delay Functions
 * ======================================================================== */
static inline void udelay(unsigned int us) {
    for (volatile unsigned int i = 0; i < us * 100; i++);
}
static inline void mdelay(unsigned int ms) {
    sys_wait_ms(ms);
}

/* ADI functions (adi_read, adi_write, adi_write_or, adi_write_and)
 * are declared in audio_driver.h and implemented in syscode.c
 */

/* ========================================================================
 * PWM Buzzer Implementation
 * ======================================================================== */

static int pwm_initialized = 0;

int audio_pwm_buzzer_init(int channel, uint32_t gpio_pin)
{
    (void)gpio_pin;  /* Pinmux handled separately */

    if (channel < 0 || channel > 3) return -1;

    /* Enable PWM clock via ANA clock registers (firmware validated) */
    adi_write_or(ANA_EB_SET0, EB_PWM);
    adi_write_or(ANA_CLK_SET0, CLK_PWM);
    mdelay(1);

    /* Reset PWM channel */
    uint32_t ch_ctrl = PWM_CH0_CTRL + channel * 0x10;
    REG32(ch_ctrl) = 0;
    REG32(ch_ctrl + 4) = 0;  /* period */
    REG32(ch_ctrl + 8) = 0;  /* duty */

    pwm_initialized = 1;
    return 0;
}

void audio_pwm_play_tone(int channel, uint32_t freq_hz, uint32_t duration_ms)
{
    if (!pwm_initialized || channel < 0 || channel > 3 || freq_hz == 0) return;

    /* PWM clock is 26MHz */
    const uint32_t pwm_clk = 26000000;
    uint32_t period = pwm_clk / freq_hz;
    uint32_t duty = period / 2;  /* 50% duty cycle */

    uint32_t ch_ctrl = PWM_CH0_CTRL + channel * 0x10;
    uint32_t ch_period = PWM_CH0_PERIOD + channel * 0x10;
    uint32_t ch_duty = PWM_CH0_DUTY + channel * 0x10;

    REG32(ch_period) = period - 1;
    REG32(ch_duty) = duty - 1;

    /* Enable channel: continuous mode, 26MHz clock, active high */
    REG32(ch_ctrl) = PWM_CTRL_EN | PWM_CTRL_MODE | (2 << 2) | PWM_CTRL_POLARITY;

    if (duration_ms > 0) {
        mdelay(duration_ms);
        audio_pwm_stop(channel);
    }
}

void audio_pwm_stop(int channel)
{
    if (channel < 0 || channel > 3) return;
    uint32_t ch_ctrl = PWM_CH0_CTRL + channel * 0x10;
    REG32(ch_ctrl) = 0;
}

/* ========================================================================
 * Audio Codec Full Path Initialization (S0-S3)
 * ======================================================================== */

static int codec_initialized = 0;
static int current_sample_rate = 44100;
static audio_path_t current_path = AUDIO_PATH_SPEAKER;

/* DMA buffer for VBC ping-pong playback */
#define DMA_BUF_ADDR        0x04300000  /* Non-cached RAM region */
#define DMA_BUF_SIZE        (VB_DA_BUF_SIZE * 4)  /* Double ping-pong: 2 * 256 * 2 bytes */
static int16_t *dma_buf = (int16_t *)DMA_BUF_ADDR;
static int dma_initialized = 0;

/* ------------------------------------------------------------------------
 * S0: Global Clocks & Resets (D-die GLB registers)
 * ------------------------------------------------------------------------ */
static void audio_init_global_clocks(void)
{
    /* Enable clocks for VBC, AUD, AUDIFA, I2S */
    REG32(GLB_APB_PERI_CTL0) |= (GLB_VBC_EN | GLB_AUD_EN | GLB_AUDIFA_EN | GLB_I2S_EN);
    mdelay(1);

    /* Assert soft resets */
    REG32(GLB_APB_RST0_SET) |= (GLB_VBC_SOFT_RST | GLB_AUD_SOFT_RST | GLB_AUDIFA_SOFT_RST);
    mdelay(2);

    /* Release soft resets */
    REG32(GLB_APB_RST0_CLR) |= (GLB_VBC_SOFT_RST | GLB_AUD_SOFT_RST | GLB_AUDIFA_SOFT_RST);
    mdelay(2);

    /* Enable bus clocks */
    REG32(GLB_APB_EB0_SET) |= (GLB_VBC_EB | GLB_AUD_EB | GLB_AUDIFA_EB);
    mdelay(1);
}

/* ------------------------------------------------------------------------
 * S1: AUDIFA (Analog Share Interface)
 * ------------------------------------------------------------------------ */
static void audio_init_audifa(void)
{
    REG32(AUDIFA_CLK_EN) = 1;
    REG32(AUDIFA_EN) = 1;
    REG32(AUDIFA_SOFT_RST) = 1; mdelay(1); REG32(AUDIFA_SOFT_RST) = 0;
    mdelay(1);
}

/* ------------------------------------------------------------------------
 * S2: Analog Clocks & Enables (via ADI) - FIRMWARE VALIDATED VALUES
 * ------------------------------------------------------------------------ */
static void audio_init_analog_clocks(void)
{
    /* VBC analog clock */
    REG32(VBC_VBMCCTL) |= VBC_CLK_ANAON;
    mdelay(1);

    /* Firmware clock sequence (from table 0x0464535C) */
    adi_write_or(ANA_CLK_SET0, CLK_AUD_EN | CLK_AUD_DAC | CLK_PWM);
    adi_write_or(ANA_EB_SET0, EB_AUD_APB | EB_AUD | EB_AUD_DAC | EB_AUD_EXTRA | EB_PWM);
    adi_write_or(ANA_EB_SET1, EB_AUD_32K | EB_AUXADC_32K);
    mdelay(10);

    /* Firmware ANA_EB_SET0 sequence (5 writes from table 0x0464535C) */
    adi_write(ANA_EB_SET0, 0x00E4247D);
    mdelay(1);
    adi_write(ANA_EB_SET0, 0x00203CC0);
    mdelay(1);
    adi_write(ANA_EB_SET0, 0x00202101);
    mdelay(1);
    adi_write(ANA_EB_SET0, 0x00203CA0);
    mdelay(1);
    adi_write(ANA_EB_SET0, 0x00202101);
    mdelay(1);
}

/* ------------------------------------------------------------------------
 * S3: Codec Digital + Analog + Anti-pop + DMA
 * ------------------------------------------------------------------------ */
static void audio_init_codec_digital(int sample_rate)
{
    /* Map sample rate to register value */
    audio_sr_t sr_reg;
    switch (sample_rate) {
        case 8000:   sr_reg = AUD_SR_8K;   break;
        case 11025:  sr_reg = AUD_SR_11K;  break;
        case 12000:  sr_reg = AUD_SR_12K;  break;
        case 16000:  sr_reg = AUD_SR_16K;  break;
        case 22050:  sr_reg = AUD_SR_22K;  break;
        case 24000:  sr_reg = AUD_SR_24K;  break;
        case 32000:  sr_reg = AUD_SR_32K;  break;
        case 44100:  sr_reg = AUD_SR_44K;  break;
        case 48000:  sr_reg = AUD_SR_48K;  break;
        default:     sr_reg = AUD_SR_44K;  break;
    }

    /* VBC init */
    REG32(VBC_VBDABUFFDTA) |= VBC_VBENABLE;
    REG32(VBC_VBDA0) = 0;
    REG32(VBC_VBDA1) = 0;
    REG32(VBC_VBBUFFERSIZE) = (VB_AD_BUF_SIZE << 16) | VB_DA_BUF_SIZE;
    mdelay(1);

    /* Digital Codec (SDM + I2S + DAC) */
    REG32(AUD_SDM_CTL0) = SDM_EN | (2 << 1) | (4 << 3);  /* Order=2, OSR=64 */
    REG32(AUD_AUD_CLR) = DAC_PATH_CLR_BIT;
    REG32(AUD_TOP_CTL) |= DAC_EN_L;
    REG32(AUD_I2S_CTL) = I2S_CLK_DIV_2 | (0 << 2) | (1 << 4);  /* I2S mode, 16-bit */
    REG32(AUD_DAC_CTL) = 0xFF00 | 0xFF;  /* Mute ramp start */
    mdelay(1);

    /* Audio Interface (AUD_IF) - FIRMWARE VALIDATED */
    adi_write(AUD_IF_CTRL, AUD_IF_TX_EN);  /* Enable TX */
    adi_write(AUD_IF_SR, sr_reg);
    adi_write(AUD_IF_FMT, AUD_FMT_I2S);
    adi_write(AUD_IF_CTRL, 0x0000C686);  /* FIRMWARE VALIDATED: 0xC686 */

    /* Digital Codec registers - FIRMWARE VALIDATED */
    adi_write(AUD_DIG_DAC_VOL, 0x80);      /* 0dB digital */
    adi_write(AUD_DIG_SIDETONE, 0xFBFF);   /* FIRMWARE VALIDATED: 0xFBFF (-129) */
    adi_write(AUD_DIG_MIXER, 0x0000A1B2);  /* FIRMWARE VALIDATED: 0xA1B2 */

    /* REG_2000 sequence - FIRMWARE VALIDATED (0x82002000) */
    adi_write(0x82002000, 0x00008810);
    mdelay(1);
    adi_write(0x82002000, 0xFFF8FFF8);
    mdelay(1);
}

/* ------------------------------------------------------------------------
 * S3: Analog Codec Power/Gain + Anti-pop - FIRMWARE VALIDATED
 * ------------------------------------------------------------------------ */
static void audio_init_codec_analog(void)
{
    /* Power up analog blocks - FIRMWARE VALIDATED: 0xFFFF */
    adi_write(AUD_ANA_PWR_CTRL, PWR_DAC | PWR_ADC | PWR_HP_AMP | PWR_EAR_AMP | PWR_SPK_AMP);
    mdelay(20);

    /* Default gains */
    adi_write(AUD_ANA_DAC_GAIN, 0x10);
    adi_write(AUD_ANA_ADC_GAIN, 0x10);
    adi_write(AUD_ANA_HP_GAIN, 0x08);
    adi_write(AUD_ANA_EAR_GAIN, 0x08);
    adi_write(AUD_ANA_SPK_GAIN, 0x0C);  /* Speaker gain */

    /* Anti-pop sequence (abbreviated from barebox S3) */

    /* 1. Enable PA and headphone in audif_enb */
    adi_write_or(AUD_AUDIF_ENB, AUDIF_PA_EN | AUDIF_HP_L_EN);
    mdelay(1);

    /* 2. Enable shutdown control (keep amps off initially) */
    adi_write_or(AUD_SHUTDOWN_CTL, PA_SHUTDOWN_EN0 | PA_SHUTDOWN_EN1 | PA_SHUTDOWN_EN2);
    mdelay(1);

    /* 3. Disable amp enables in PMUR2 */
    adi_write_and(AUD_PMUR2, ~(PMUR2_PA_EN | PMUR2_SPKR_EN | PMUR2_EAR_EN | PMUR2_HP_EN));
    mdelay(10);

    /* 4. Anti-pop ramp-up */
    adi_write(AUD_PNRCR1, HP_POP_CTL_RAMP_UP | (4 << 3) | 4);  /* Step=4, Speed=4 */
    mdelay(50);
    adi_write_and(AUD_PNRCR1, ~HP_POP_CTL_MASK);
    mdelay(10);

    /* 5. Enable speaker amp */
    adi_write_or(AUD_PMUR2, PMUR2_PA_EN | PMUR2_SPKR_EN);
    adi_write_and(AUD_SHUTDOWN_CTL, ~(PA_SHUTDOWN_EN0 | PA_SHUTDOWN_EN1 | PA_SHUTDOWN_EN2));
    adi_write_or(AUD_AUDIF_ENB, AUDIF_PA_EN | AUDIF_SPKR_EN);
    adi_write_or(AUD_DCR1, DCR1_CLASS_D_EN);
    mdelay(5);

    /* 6. DAC unmute ramp */
    for (int div = 0xFF; div >= 0; div -= 8) {
        REG32(AUD_DAC_CTL) = (div << 8) | div;
        mdelay(2);
    }
    REG32(AUD_DAC_CTL) = 0;
    mdelay(10);
}

/* ------------------------------------------------------------------------
 * S3: DMA Setup for VBC DA0
 * ------------------------------------------------------------------------ */
static void audio_init_dma(void)
{
    if (dma_initialized) return;

    /* Enable DMA controller */
    REG32(DMA_GEN_CTL) = 1;
    mdelay(1);

    /* Map VBC DA0 request (ID=2) to DMA channel */
    REG32(DMA_VB_DA0_REG) = DMA_CH_VBC_DA0;
    mdelay(1);

    /* Configure DMA channel */
    uint32_t ch_base = DMA_CHN_CTL_BASE + DMA_CH_VBC_DA0 * DMA_CHN_OFFSET;

    REG32(ch_base + DMA_CHN_CFG) = (DMA_CHN_TYPE_HARD << 0) |
                                    (DMA_CHN_PRIORITY_3 << 4) |
                                    (DMA_CHN_WORKMODE_NORMAL << 8) |
                                    (DMA_DATAWIDTH_HALFWORD << 12) |
                                    (DMA_DATAWIDTH_HALFWORD << 16) |
                                    (DMA_CHN_REQMODE_NORMAL << 20);

    REG32(ch_base + DMA_CHN_SRC_ADDR) = DMA_BUF_ADDR;
    REG32(ch_base + DMA_CHN_DST_ADDR) = VBC_VBDA0;
    REG32(ch_base + DMA_CHN_LEN) = DMA_BUF_SIZE;

    REG32(ch_base + DMA_CHN_CTL) = (1 << 0) |           /* Enable */
                                    (1 << 1) |           /* Src increment */
                                    (0 << 2) |           /* Dest fixed */
                                    (DMA_BLOCKMODE_INCR4 << 4) |
                                    (DMA_BLOCKMODE_SINGLETRANS << 8);

    /* Enable VBC DA0 DMA */
    REG32(VBC_VBDABUFFDTA) |= VBC_VBDA0DMA_EN;

    /* Pre-fill buffer with silence */
    for (int i = 0; i < DMA_BUF_SIZE / 2; i++) {
        dma_buf[i] = 0;
    }
    clean_invalidate_dcache_range(DMA_BUF_ADDR, DMA_BUF_SIZE);

    dma_initialized = 1;
}

/* ========================================================================
 * Public API
 * ======================================================================== */

int audio_codec_init(int sample_rate)
{
    if (codec_initialized && sample_rate == current_sample_rate) return 0;

    /* S0: Global clocks */
    audio_init_global_clocks();

    /* S1: AUDIFA */
    audio_init_audifa();

    /* S2: Analog clocks */
    audio_init_analog_clocks();

    /* S3: Codec digital + analog + anti-pop */
    audio_init_codec_digital(sample_rate);
    audio_init_codec_analog();

    /* S3: DMA */
    audio_init_dma();

    current_sample_rate = sample_rate;
    codec_initialized = 1;

    return 0;
}

void audio_codec_set_path(audio_path_t path)
{
    if (!codec_initialized) return;
    if (path == current_path) return;

    /* Disable all amps first */
    adi_write_and(AUD_ANA_PWR_CTRL, ~(PWR_HP_AMP | PWR_EAR_AMP | PWR_SPK_AMP));

    uint32_t pwr = adi_read(AUD_ANA_PWR_CTRL);
    uint32_t audif_enb = adi_read(AUD_AUDIF_ENB);
    uint32_t pmur2 = adi_read(AUD_PMUR2);

    /* Clear path bits */
    audif_enb &= ~(AUDIF_SPKR_EN | AUDIF_HP_L_EN | AUDIF_HP_R_EN);
    pmur2 &= ~(PMUR2_SPKR_EN | PMUR2_EAR_EN | PMUR2_HP_EN);

    switch (path) {
        case AUDIO_PATH_EARPIECE:
            pwr |= PWR_EAR_AMP;
            pmur2 |= PMUR2_EAR_EN;
            break;
        case AUDIO_PATH_HEADPHONE:
            pwr |= PWR_HP_AMP;
            audif_enb |= AUDIF_HP_L_EN | AUDIF_HP_R_EN;
            pmur2 |= PMUR2_HP_EN;
            break;
        case AUDIO_PATH_SPEAKER:
            pwr |= PWR_SPK_AMP;
            audif_enb |= AUDIF_SPKR_EN | AUDIF_PA_EN;
            pmur2 |= PMUR2_SPKR_EN | PMUR2_PA_EN;
            break;
        case AUDIO_PATH_BT:
            /* BT uses separate path */
            break;
        default:
            return;
    }

    adi_write(AUD_ANA_PWR_CTRL, pwr);
    adi_write(AUD_AUDIF_ENB, audif_enb);
    adi_write(AUD_PMUR2, pmur2);
    mdelay(10);

    current_path = path;
}

int audio_codec_set_volume(int volume)
{
    if (!codec_initialized) return -1;
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;

    /* Map 0-100 to analog + digital gain */
    uint32_t ana_gain = (volume * 31) / 100;
    uint32_t dig_gain = (volume * 255) / 100;

    adi_write(AUD_ANA_DAC_GAIN, ana_gain);
    adi_write(AUD_DIG_DAC_VOL, dig_gain);

    return 0;
}

int audio_codec_start_playback(const int16_t *buffer, int samples)
{
    if (!codec_initialized || !buffer || samples <= 0) return -1;

    uint32_t ch_base = DMA_CHN_CTL_BASE + DMA_CH_VBC_DA0 * DMA_CHN_OFFSET;

    /* Wait for any previous transfer to complete */
    while (REG32(ch_base + DMA_CHN_CTL) & (1 << 0));

    /* Copy data to DMA buffer */
    int to_copy = samples;
    if (to_copy > DMA_BUF_SIZE / 2) to_copy = DMA_BUF_SIZE / 2;

    for (int i = 0; i < to_copy; i++) {
        dma_buf[i] = buffer[i];
    }
    clean_invalidate_dcache_range(DMA_BUF_ADDR, to_copy * 2);

    /* Update DMA length */
    REG32(ch_base + DMA_CHN_LEN) = to_copy * 2;
    REG32(ch_base + DMA_CHN_SRC_ADDR) = DMA_BUF_ADDR;

    /* Start DMA channel */
    REG32(ch_base + DMA_CHN_CTL) |= (1 << 0);

    return 0;
}

void audio_codec_stop_playback(void)
{
    if (!dma_initialized) return;

    uint32_t ch_base = DMA_CHN_CTL_BASE + DMA_CH_VBC_DA0 * DMA_CHN_OFFSET;
    REG32(ch_base + DMA_CHN_CTL) &= ~(1 << 0);  /* Stop DMA */

    /* Mute DAC */
    REG32(AUD_DAC_CTL) = 0xFFFF;
    mdelay(10);
}

void audio_codec_power_down(void)
{
    if (!codec_initialized) return;

    /* Stop playback */
    audio_codec_stop_playback();

    /* Anti-pop ramp-down */
    adi_write(AUD_PNRCR1, HP_POP_CTL_RAMP_DOWN | (4 << 3) | 4);
    mdelay(50);
    adi_write_and(AUD_PNRCR1, ~HP_POP_CTL_MASK);
    mdelay(10);

    /* Disable amps */
    adi_write_and(AUD_AUDIF_ENB, ~(AUDIF_PA_EN | AUDIF_SPKR_EN | AUDIF_HP_L_EN | AUDIF_HP_R_EN));
    adi_write_and(AUD_PMUR2, ~(PMUR2_PA_EN | PMUR2_SPKR_EN | PMUR2_EAR_EN | PMUR2_HP_EN));
    adi_write_or(AUD_SHUTDOWN_CTL, PA_SHUTDOWN_EN0 | PA_SHUTDOWN_EN1 | PA_SHUTDOWN_EN2);

    /* Disable DAC */
    REG32(AUD_TOP_CTL) &= ~DAC_EN_L;

    /* Power down analog */
    adi_write_and(AUD_ANA_PWR_CTRL,
                  ~(PWR_HP_AMP | PWR_EAR_AMP | PWR_SPK_AMP | PWR_DAC | PWR_ADC));

    /* Disable clocks */
    adi_write_and(ANA_CLK_SET0, ~(CLK_AUD_EN | CLK_AUD_DAC | CLK_PWM));
    adi_write_and(ANA_EB_SET0, ~(EB_AUD_APB | EB_AUD | EB_AUD_DAC | EB_AUD_EXTRA | EB_PWM));

    /* Disable DMA */
    REG32(VBC_VBDABUFFDTA) &= ~VBC_VBDA0DMA_EN;

    codec_initialized = 0;
    dma_initialized = 0;
}

/* ========================================================================
 * High-Level PCM Playback (for SMS Plus / applications)
 * ======================================================================== */

int audio_play_pcm(const int16_t *buffer, int samples, int sample_rate)
{
    if (audio_codec_init(sample_rate) != 0) return -1;
    audio_codec_set_path(AUDIO_PATH_SPEAKER);
    audio_codec_set_volume(50);
    return audio_codec_start_playback(buffer, samples);
}

void audio_stop(void)
{
    audio_codec_stop_playback();
}

/* ========================================================================
 * AUXADC
 * ======================================================================== */

uint16_t audio_auxadc_read(int channel)
{
    if (channel < 0 || channel > 7) return 0;

    /* Select channel */
    adi_write(AUXADC_CHSEL, channel);

    /* Start conversion */
    adi_write_or(AUXADC_CTRL, 1);

    /* Wait for completion */
    while (adi_read(AUXADC_CTRL) & 1);

    return adi_read(AUXADC_DATA) & 0xFFFF;
}

/* ========================================================================
 * Audio Backend for SMS Plus Integration
 * ======================================================================== */

static int backend_open(int sample_rate)
{
    return audio_codec_init(sample_rate);
}

static int backend_write(const int16_t *buffer, int samples)
{
    return audio_codec_start_playback(buffer, samples);
}

static void backend_close(void)
{
    audio_codec_stop_playback();
}

static int backend_set_volume(int volume_percent)
{
    return audio_codec_set_volume(volume_percent);
}

static int backend_get_buffered(void)
{
    /* Return approximate buffered samples */
    return 0;  /* Not implemented */
}

static const audio_backend_t audio_backend = {
    .open = backend_open,
    .write = backend_write,
    .close = backend_close,
    .set_volume = backend_set_volume,
    .get_buffered = backend_get_buffered,
};

const audio_backend_t *audio_backend_get(void)
{
    return &audio_backend;
}

/* ========================================================================
 * Test Functions
 * ======================================================================== */

void audio_test_tone(int sample_rate, int freq_hz, int duration_ms)
{
    if (audio_codec_init(sample_rate) != 0) return;
    audio_codec_set_path(AUDIO_PATH_SPEAKER);
    audio_codec_set_volume(50);

    /* Generate square wave tone */
    int period = sample_rate / freq_hz;
    int half_period = period / 2;
    int total_samples = (sample_rate * duration_ms) / 1000;

    for (int i = 0; i < total_samples; i += 256) {
        int chunk = (total_samples - i > 256) ? 256 : (total_samples - i);
        for (int j = 0; j < chunk; j++) {
            int phase = (i + j) % period;
            dma_buf[j] = (phase < half_period) ? 1000 : -1000;
        }
        clean_invalidate_dcache_range(DMA_BUF_ADDR, chunk * 2);
        audio_codec_start_playback(dma_buf, chunk);
        mdelay((chunk * 1000) / sample_rate);
    }

    audio_codec_stop_playback();
}

void audio_test_sweep(int sample_rate)
{
    int freqs[] = {200, 440, 880, 1760, 3520, 440, 220};
    int count = sizeof(freqs) / sizeof(freqs[0]);

    for (int i = 0; i < count; i++) {
        audio_test_tone(sample_rate, freqs[i], 300);
        mdelay(100);
    }
}