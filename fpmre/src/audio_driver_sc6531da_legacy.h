#ifndef AUDIO_DRIVER_H
#define AUDIO_DRIVER_H

#include <stdint.h>

/* ========================================================================
 * SC6531DA Audio Driver - Complete S0-S3 Implementation
 * Based on firmware-verified registers (ps.bin/user.bin) + SDK headers
 * ======================================================================== */

/* ------------------------------------------------------------------------
 * Memory Access Macros
 * ------------------------------------------------------------------------ */
#define REG32(addr)     (*(volatile uint32_t *)(addr))
#define REG16(addr)     (*(volatile uint16_t *)(addr))
#define REG8(addr)      (*(volatile uint8_t *)(addr))

/* ------------------------------------------------------------------------
 * ADI (Analog Die Interface) - Base 0x82000000
 * ------------------------------------------------------------------------ */
#define ADI_BASE                0x82000000
#define ADI_WR_CMD              (ADI_BASE + 0x00)
#define ADI_FIFO_STS            (ADI_BASE + 0x04)
#define ADI_RD_CMD              (ADI_BASE + 0x08)
#define ADI_BUSY_BIT            31

/* ADI Access Functions (implemented in audio_driver.c) */
uint32_t adi_read(uint32_t addr);
void adi_write(uint32_t addr, uint32_t val);
static inline void adi_write_or(uint32_t addr, uint32_t mask) {
    adi_write(addr, adi_read(addr) | mask);
}
static inline void adi_write_and(uint32_t addr, uint32_t mask) {
    adi_write(addr, adi_read(addr) & mask);
}

/* ------------------------------------------------------------------------
 * Global Clock/Reset/Enable (GLB_REG_BASE = 0x8B000000) - D-die
 * ------------------------------------------------------------------------ */
#define GLB_REG_BASE            0x8B000000
#define GLB_APB_PERI_CTL0       (GLB_REG_BASE + 0x00)
#define GLB_APB_RST0_SET        (GLB_REG_BASE + 0x08)
#define GLB_APB_RST0_CLR        (GLB_REG_BASE + 0x0C)
#define GLB_APB_EB0_SET         (GLB_REG_BASE + 0x10)
#define GLB_APB_EB0_CLR         (GLB_REG_BASE + 0x14)

#define GLB_VBC_EN              (1 << 10)
#define GLB_AUD_EN              (1 << 14)
#define GLB_AUDIFA_EN           (1 << 15)
#define GLB_I2S_EN              (1 << 16)

#define GLB_VBC_SOFT_RST        (1 << 18)
#define GLB_AUD_SOFT_RST        (1 << 21)
#define GLB_AUDIFA_SOFT_RST     (1 << 17)

#define GLB_VBC_EB              (1 << 27)
#define GLB_AUD_EB              (1 << 28)
#define GLB_AUDIFA_EB           (1 << 26)

/* ------------------------------------------------------------------------
 * ANA_REG_BASE = 0x82001000 (Firmware analog register space)
 * ------------------------------------------------------------------------ */
#define ANA_REG_BASE            0x82001000

/* Clock/Enable registers (validated by firmware table 0x0464535C) */
#define ANA_CLK_SET0            (ANA_REG_BASE + 0x040)
#define ANA_CLK_CLR0            (ANA_REG_BASE + 0x044)
#define ANA_EB_SET0             (ANA_REG_BASE + 0x0E0)
#define ANA_EB_CLR0             (ANA_REG_BASE + 0x0E4)
#define ANA_EB_SET1             (ANA_REG_BASE + 0x0E4)  /* Same as EB_CLR0 */
#define ANA_EB_CLR1             (ANA_REG_BASE + 0x0E8)

/* ANA_CLK_SET0 bits */
#define CLK_AUD_EN              (1 << 0)
#define CLK_AUD_DAC             (1 << 1)
#define CLK_PWM                 (1 << 8)

/* ANA_EB_SET0 bits (5 writes in firmware via 0x04620162) */
#define EB_AUD_APB              (1 << 1)
#define EB_AUD                  (1 << 2)
#define EB_AUD_DAC              (1 << 3)
#define EB_AUD_EXTRA            (1 << 4)
#define EB_PWM                  (1 << 8)

/* ANA_EB_SET1 bits (table 0x046095F4) */
#define EB_AUD_32K              (1 << 4)
#define EB_AUXADC_32K           (1 << 5)

/* Audio Interface (AUD_IF) - validated by table 0x046A20B8 */
#define AUD_IF_BASE             (ANA_REG_BASE + 0x0C0)
#define AUD_IF_CTRL             (AUD_IF_BASE + 0x00)
#define AUD_IF_SR               (AUD_IF_BASE + 0x04)
#define AUD_IF_FMT              (AUD_IF_BASE + 0x08)
#define AUD_IF_TX_FIFO          (AUD_IF_BASE + 0x10)
#define AUD_IF_RX_FIFO          (AUD_IF_BASE + 0x14)
#define AUD_IF_DMA_CTRL         (AUD_IF_BASE + 0x20)
#define AUD_IF_INT_EN           (AUD_IF_BASE + 0x24)
#define AUD_IF_INT_STS          (AUD_IF_BASE + 0x28)

#define AUD_IF_TX_EN            (1 << 1)
#define AUD_IF_RX_EN            (1 << 2)

/* Sample Rate values (firmware validated) */
typedef enum {
    AUD_SR_8K    = 0,
    AUD_SR_11K   = 1,
    AUD_SR_12K   = 2,
    AUD_SR_16K   = 3,
    AUD_SR_22K   = 4,
    AUD_SR_24K   = 5,
    AUD_SR_32K   = 6,
    AUD_SR_44K   = 7,
    AUD_SR_48K   = 8,
} audio_sr_t;

/* Audio Data Format */
typedef enum {
    AUD_FMT_I2S      = 0,
    AUD_FMT_LEFT_J   = 1,
    AUD_FMT_RIGHT_J  = 2,
    AUD_FMT_PCM      = 3,
} audio_fmt_t;

/* Audio Digital (AUD_DIG) - validated by func 0x046A1DC8 */
#define AUD_DIG_BASE            (ANA_REG_BASE + 0x280)
#define AUD_DIG_DAC_VOL         (AUD_DIG_BASE + 0x00)
#define AUD_DIG_ADC_VOL         (AUD_DIG_BASE + 0x04)
#define AUD_DIG_SIDETONE        (AUD_DIG_BASE + 0x08)
#define AUD_DIG_MIXER           (AUD_DIG_BASE + 0x10)
#define AUD_DIG_EQ_CTRL         (AUD_DIG_BASE + 0x20)
#define AUD_DIG_DRC_CTRL        (AUD_DIG_BASE + 0x30)

/* Audio Analog (AUD_ANA) - validated by func 0x046A1DC8 */
#define AUD_ANA_BASE            (ANA_REG_BASE + 0x380)
#define AUD_ANA_DAC_GAIN        (AUD_ANA_BASE + 0x00)
#define AUD_ANA_ADC_GAIN        (AUD_ANA_BASE + 0x04)
#define AUD_ANA_HP_GAIN         (AUD_ANA_BASE + 0x08)
#define AUD_ANA_EAR_GAIN        (AUD_ANA_BASE + 0x0C)
#define AUD_ANA_SPK_GAIN        (AUD_ANA_BASE + 0x10)
#define AUD_ANA_MIC_BIAS        (AUD_ANA_BASE + 0x14)
#define AUD_ANA_PWR_CTRL        (AUD_ANA_BASE + 0x20)

#define PWR_DAC                 (1 << 0)
#define PWR_ADC                 (1 << 1)
#define PWR_HP_AMP              (1 << 2)
#define PWR_EAR_AMP             (1 << 3)
#define PWR_SPK_AMP             (1 << 4)

/* AUXADC - validated by user.bin 0x04172301 */
#define AUXADC_BASE             (ANA_REG_BASE + 0x300)
#define AUXADC_CTRL             (AUXADC_BASE + 0x00)
#define AUXADC_DATA             (AUXADC_BASE + 0x04)
#define AUXADC_CHSEL            (AUXADC_BASE + 0x08)

/* ------------------------------------------------------------------------
 * ANA_AUDIO_BASE = 0x82001A00 (SDK analog codec space - anti-pop/amp control)
 * ------------------------------------------------------------------------ */
#define ANA_AUDIO_BASE          0x82001A00
#define AUD_AUDIF_ENB           (ANA_AUDIO_BASE + 0x00)
#define AUD_AUDIF_CLR           (ANA_AUDIO_BASE + 0x04)
#define AUD_PMUR1               (ANA_AUDIO_BASE + 0x08)
#define AUD_PMUR2               (ANA_AUDIO_BASE + 0x0C)
#define AUD_PMUR3               (ANA_AUDIO_BASE + 0x10)
#define AUD_PMUR4               (ANA_AUDIO_BASE + 0x14)
#define AUD_PMUR5               (ANA_AUDIO_BASE + 0x18)
#define AUD_PMUR6               (ANA_AUDIO_BASE + 0x1C)
#define AUD_PNRCR1              (ANA_AUDIO_BASE + 0x64)  /* Anti-pop control */
#define AUD_SHUTDOWN_CTL        (ANA_AUDIO_BASE + 0x80)  /* Amp shutdown control */
#define AUD_DCR1                (ANA_AUDIO_BASE + 0x48)  /* Class-D control */

/* audif_enb bits */
#define AUDIF_PA_EN             (1 << 3)
#define AUDIF_SPKR_EN           (1 << 2)
#define AUDIF_HP_L_EN           (1 << 1)
#define AUDIF_HP_R_EN           (1 << 0)
#define AUDIF_DAC_EN            (1 << 4)
#define AUDIF_ADC_EN            (1 << 5)

/* pmur2 bits */
#define PMUR2_PA_EN             (1 << 3)
#define PMUR2_SPKR_EN           (1 << 2)
#define PMUR2_EAR_EN            (1 << 1)
#define PMUR2_HP_EN             (1 << 0)

/* audif_shutdown_ctl bits */
#define PA_SHUTDOWN_EN0         (1 << 3)
#define PA_SHUTDOWN_EN1         (1 << 4)
#define PA_SHUTDOWN_EN2         (1 << 5)

/* dcr1 bits */
#define DCR1_CLASS_D_EN         (1 << 0)

/* pnrcr1 bits (anti-pop control) */
#define HP_POP_CTL_MASK         (0x3 << 6)
#define HP_POP_CTL_DISABLE      (0 << 6)
#define HP_POP_CTL_RAMP_UP      (1 << 6)
#define HP_POP_CTL_RAMP_DOWN    (2 << 6)
#define HP_POP_CTL_HOLD         (3 << 6)
#define HP_POP_STEP_MASK        (0x7 << 3)
#define HP_POP_SPEED_MASK       (0x7 << 0)

/* ------------------------------------------------------------------------
 * VBC (Voice Band Codec) - Digital Audio Engine
 * ARM_VBC_BASE = 0x82003000
 * ------------------------------------------------------------------------ */
#define VBC_BASE                0x82003000
#define VBC_VBDA0               (VBC_BASE + 0x0000)  /* DA ch0 data port (write) */
#define VBC_VBDA1               (VBC_BASE + 0x0004)  /* DA ch1 data port (write) */
#define VBC_VBAD0               (VBC_BASE + 0x0008)  /* AD ch0 data port (read) */
#define VBC_VBAD1               (VBC_BASE + 0x000C)  /* AD ch1 data port (read) */
#define VBC_VBBUFFERSIZE        (VBC_BASE + 0x0010)  /* Buffer size: DA[15:0], AD[31:16] */
#define VBC_VBDABUFFDTA         (VBC_BASE + 0x0014)  /* DA buffer control */
#define VBC_VBADBUFFDTA         (VBC_BASE + 0x0018)  /* AD buffer control */
#define VBC_VBMCCTL             (VBC_BASE + 0x0030)  /* Main control (also VB_CLK_CTL) */

#define VBC_VBENABLE            (1 << 0)
#define VBC_VBDA0DMA_EN         (1 << 4)
#define VBC_VBDA1DMA_EN         (1 << 5)

#define VBC_CLK_ANAON           (1 << 0)
#define VBC_CLK_DA0ON           (1 << 1)
#define VBC_CLK_DA1ON           (1 << 2)
#define VBC_CLK_AD0ON           (1 << 3)
#define VBC_CLK_AD1ON           (1 << 4)

#define VB_CLK_CTL              VBC_VBMCCTL
#define VB_DA_BUF_SIZE          256
#define VB_AD_BUF_SIZE          256

/* ------------------------------------------------------------------------
 * Digital Codec (sprd_codec_dp) - AUDIO_BASE = 0x8A002000
 * ------------------------------------------------------------------------ */
#define AUDIO_BASE              0x8A002000
#define AUD_TOP_CTL             (AUDIO_BASE + 0x00)
#define AUD_AUD_CLR             (AUDIO_BASE + 0x04)
#define AUD_I2S_CTL             (AUDIO_BASE + 0x08)
#define AUD_DAC_CTL             (AUDIO_BASE + 0x0C)
#define AUD_SDM_CTL0            (AUDIO_BASE + 0x10)
#define AUD_SDM_CTL1            (AUDIO_BASE + 0x14)
#define AUD_ADC_CTL             (AUDIO_BASE + 0x18)
#define AUD_LOOP_CTL            (AUDIO_BASE + 0x1C)

#define DAC_EN_L                (1 << 0)
#define DAC_EN_R                (1 << 1)
#define DAC_PATH_CLR_BIT        (1 << 0)  /* in AUD_AUD_CLR */

#define SDM_EN                  (1 << 0)
#define SDM_ORDER_MASK          (0x3 << 1)
#define SDM_OSR_MASK            (0x7 << 3)

#define I2S_CLK_DIV_2           (1 << 0)
#define I2S_IO_MODE_MASK        (0x3 << 2)

/* ------------------------------------------------------------------------
 * AUDIFA (Analog Share) - ANA_SHARE_REG_BASE = 0x82001400
 * ------------------------------------------------------------------------ */
#define ANA_SHARE_REG_BASE      0x82001400
#define AUDIFA_BASE             (ANA_SHARE_REG_BASE + 0x40)
#define AUDIFA_CLK_EN           (AUDIFA_BASE + 0x00)
#define AUDIFA_EN               (AUDIFA_BASE + 0x04)
#define AUDIFA_SOFT_RST         (AUDIFA_BASE + 0x08)

/* ------------------------------------------------------------------------
 * DMA Controller - DMA_REG_BASE = 0x20100000
 * ------------------------------------------------------------------------ */
#define DMA_REG_BASE            0x20100000
#define DMA_GEN_CTL             (DMA_REG_BASE + 0x00)
#define DMA_CHN_CTL_BASE        (DMA_REG_BASE + 0x1000)
#define DMA_REQ_CID_BASE        (DMA_REG_BASE + 0x2000)

#define DMA_VB_DA0_REG          (DMA_REQ_CID_BASE + 0x2038)  /* VBC DA0 request ID = 2 */

#define DMA_CHN_OFFSET          0x40
#define DMA_CHN_CFG             0x00
#define DMA_CHN_SRC_ADDR        0x04
#define DMA_CHN_DST_ADDR        0x08
#define DMA_CHN_LEN             0x0C
#define DMA_CHN_CTL             0x10
#define DMA_CHN_STS             0x14

#define DMA_CHN_TYPE_HARD       0
#define DMA_CHN_PRIORITY_3      3
#define DMA_CHN_WORKMODE_NORMAL 0
#define DMA_DATAWIDTH_HALFWORD  1
#define DMA_CHN_REQMODE_NORMAL  0
#define DMA_BLOCKMODE_INCR4     1
#define DMA_BLOCKMODE_SINGLETRANS 0

/* DMA Channel for VBC DA0 (request ID 2) */
#define DMA_CH_VBC_DA0          2

/* ------------------------------------------------------------------------
 * PWM (Digital Die) - PWM_BASE = 0x8A000000
 * ------------------------------------------------------------------------ */
#define PWM_BASE                0x8A000000
#define PWM_CH0_CTRL            (PWM_BASE + 0x00)
#define PWM_CH0_PERIOD          (PWM_BASE + 0x04)
#define PWM_CH0_DUTY            (PWM_BASE + 0x08)
#define PWM_CH1_CTRL            (PWM_BASE + 0x10)
#define PWM_CH1_PERIOD          (PWM_BASE + 0x14)
#define PWM_CH1_DUTY            (PWM_BASE + 0x18)
#define PWM_GLOBAL_CTRL         (PWM_BASE + 0x40)

#define PWM_CTRL_EN             (1 << 0)
#define PWM_CTRL_POLARITY       (1 << 1)
#define PWM_CTRL_CLK_SEL_MASK   (3 << 2)
#define PWM_CTRL_CLK_SEL_32K    (0 << 2)
#define PWM_CTRL_CLK_SEL_13M    (1 << 2)
#define PWM_CTRL_CLK_SEL_26M    (2 << 2)
#define PWM_CTRL_CLK_SEL_EXT    (3 << 2)
#define PWM_CTRL_MODE           (1 << 4)  /* 0=oneshot, 1=continuous */

/* ------------------------------------------------------------------------
 * Audio Path Enum
 * ------------------------------------------------------------------------ */
typedef enum {
    AUDIO_PATH_NONE = -1,
    AUDIO_PATH_EARPIECE = 0,
    AUDIO_PATH_HEADPHONE = 1,
    AUDIO_PATH_SPEAKER = 2,
    AUDIO_PATH_BT = 3,
} audio_path_t;

/* ------------------------------------------------------------------------
 * Audio Backend Interface (for SMS Plus integration)
 * ------------------------------------------------------------------------ */
typedef struct {
    int (*open)(int sample_rate);
    int (*write)(const int16_t *buffer, int samples);
    void (*close)(void);
    int (*set_volume)(int volume_percent);  /* 0-100 */
    int (*get_buffered)(void);              /* Samples currently buffered */
} audio_backend_t;

/* Get audio backend for SMS Plus */
const audio_backend_t *audio_backend_get(void);

/* ------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------ */

/* PWM Buzzer */
int audio_pwm_buzzer_init(int channel, uint32_t gpio_pin);
void audio_pwm_play_tone(int channel, uint32_t freq_hz, uint32_t duration_ms);
void audio_pwm_stop(int channel);

/* Audio Codec Full Path (DMA) */
int audio_codec_init(int sample_rate);          /* S0-S3 full init */
void audio_codec_set_path(audio_path_t path);
int audio_codec_set_volume(int volume);         /* 0-100 */
int audio_codec_start_playback(const int16_t *buffer, int samples);  /* DMA */
void audio_codec_stop_playback(void);
void audio_codec_power_down(void);

/* PCM Playback (high-level) */
int audio_play_pcm(const int16_t *buffer, int samples, int sample_rate);
void audio_stop(void);

/* AUXADC */
uint16_t audio_auxadc_read(int channel);

/* Test functions */
void audio_test_tone(int sample_rate, int freq_hz, int duration_ms);
void audio_test_sweep(int sample_rate);

#endif /* AUDIO_DRIVER_H */