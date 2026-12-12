/**
 * SC6531/SC6531DA Analog Die Register Definitions
 * Based on Spreadtrum SDK sc6531_reg_analog.h
 * Converted for bare-metal fpdoom use
 */

#ifndef SC6531_ANALOG_H
#define SC6531_ANALOG_H

#include <stdint.h>

/* Analog Die Register Bases */
#define ADIE_MCU_REG_BASE         0x82000000
#define ADIE_DSP_REG_BASE         0x83000000
#define ADIE_SHARE_REG_BASE       0x84000000

/* ========================================================================
 * MCU Side Registers
 * ======================================================================== */

/* Chip ID */
#define ANA_CHIP_ID_P0            (ADIE_MCU_REG_BASE + 0x0000)
#define ANA_CHIP_ID_P1            (ADIE_MCU_REG_BASE + 0x0004)

/* Crystal Oscillator Control */
#define ANA_XTL_CTL0              (ADIE_MCU_REG_BASE + 0x0010)
#define ANA_XTL_CTL1              (ADIE_MCU_REG_BASE + 0x0014)

/* ANA_XTL_CTL0 */
#define ANA_XTL_WAIT_SHIFT        0
#define ANA_XTL_WAIT_MASK         (0x3FF << ANA_XTL_WAIT_SHIFT)

/* ANA_XTL_CTL1 */
#define OSC32K_PD_SET             (1 << 15)
#define OSC32K_PD_CLR             (1 << 14)
#define OSC32_AMP_B1_CLR          (1 << 3)
#define OSC32_AMP_B0_CLR          (1 << 2)
#define OSC32_AMP_B1_SET          (1 << 1)
#define OSC32_AMP_B0_SET          (1 << 0)

/* Clock Enable */
#define ANA_CLK_SET0              (ADIE_MCU_REG_BASE + 0x0040)
#define ANA_CLK_CLR0              (ADIE_MCU_REG_BASE + 0x0060)
#define ANA_CLK_STS0              (ADIE_MCU_REG_BASE + 0x0080)

/* ANA_CLK_SET0 */
#define SLP_FM_ACTIVE_EN_SET      (1 << 5)
#define CLK_ANA_PWM2_EN_SET       (1 << 4)
#define CLK_ANA_PWM1_EN_SET       (1 << 3)
#define CLK_ANA_PWM0_EN_SET       (1 << 2)
#define CLK_ADC_EN_SET            (1 << 1)
#define CLK_AUXADC_EN_SET         (1 << 0)

/* ANA_CLK_CLR0 */
#define SLP_FM_ACTIVE_EN_CLR      (1 << 5)
#define CLK_ANA_PWM2_EN_CLR       (1 << 4)
#define CLK_ANA_PWM1_EN_CLR       (1 << 3)
#define CLK_ANA_PWM0_EN_CLR       (1 << 2)
#define CLK_ADC_EN_CLR            (1 << 1)
#define CLK_AUXADC_EN_CLR         (1 << 0)

/* Soft Reset */
#define ANA_SOFT_RST_SET0         (ADIE_MCU_REG_BASE + 0x00A0)
#define ANA_SOFT_RST_CLR0         (ADIE_MCU_REG_BASE + 0x00B0)
#define ANA_SOFT_RST_STS0         (ADIE_MCU_REG_BASE + 0x00C0)

/* Clock Enable Bus */
#define ANA_EB_SET0               (ADIE_MCU_REG_BASE + 0x00E0)
#define ANA_EB_SET1               (ADIE_MCU_REG_BASE + 0x00E4)
#define ANA_EB_CLR0               (ADIE_MCU_REG_BASE + 0x0100)
#define ANA_EB_CLR1               (ADIE_MCU_REG_BASE + 0x0104)
#define ANA_EB_STS0               (ADIE_MCU_REG_BASE + 0x0120)
#define ANA_EB_STS1               (ADIE_MCU_REG_BASE + 0x0124)

/* Hardware Reset */
#define ANA_HW_RST0               (ADIE_MCU_REG_BASE + 0x0140)
#define ANA_HW_RST1               (ADIE_MCU_REG_BASE + 0x0144)
#define ANA_HW_RST2               (ADIE_MCU_REG_BASE + 0x0148)

/* Protection Control */
#define ANA_PROT_CTL0             (ADIE_MCU_REG_BASE + 0x0150)
#define ANA_PROT_CTL1             (ADIE_MCU_REG_BASE + 0x0154)
#define ANA_PROT_CTL2             (ADIE_MCU_REG_BASE + 0x0158)
#define ANA_PROT_PTEST            (ADIE_MCU_REG_BASE + 0x015C)

/* Sleep LDO Control */
#define ANA_SLP_LDO_CTL0          (ADIE_MCU_REG_BASE + 0x0160)
#define ANA_SLP_LDO_CTL1          (ADIE_MCU_REG_BASE + 0x0164)
#define ANA_SLP_LDO_CTL2          (ADIE_MCU_REG_BASE + 0x0168)
#define ANA_SLP_LDO_CTL3          (ADIE_MCU_REG_BASE + 0x016C)

/* LDO Power Down */
#define ANA_LDO_PD_SET0           (ADIE_MCU_REG_BASE + 0x0180)
#define ANA_LDO_PD_SET1           (ADIE_MCU_REG_BASE + 0x0184)
#define ANA_LDO_PD_RST0           (ADIE_MCU_REG_BASE + 0x01A0)
#define ANA_LDO_PD_RST1           (ADIE_MCU_REG_BASE + 0x01A4)

/* LDO Voltage Control */
#define ANA_LDO_VCTL0             (ADIE_MCU_REG_BASE + 0x01C0)
#define ANA_LDO_VCTL1             (ADIE_MCU_REG_BASE + 0x01C4)
#define ANA_LDO_VCTL2             (ADIE_MCU_REG_BASE + 0x01C8)
#define ANA_LDO_VCTL3             (ADIE_MCU_REG_BASE + 0x01CC)
#define ANA_LDO_VCTL4             (ADIE_MCU_REG_BASE + 0x01D0)

/* DCDC Control */
#define ANA_DCDC_CTL0             (ADIE_MCU_REG_BASE + 0x01E0)
#define ANA_DCDC_CTL1             (ADIE_MCU_REG_BASE + 0x01E4)
#define ANA_DCDC_CTL2             (ADIE_MCU_REG_BASE + 0x01E8)
#define ANA_DCDC_CTL3             (ADIE_MCU_REG_BASE + 0x01EC)

/* Power Calibration */
#define ANA_PWR_CAL_CTL0          (ADIE_MCU_REG_BASE + 0x01F0)
#define ANA_PWR_CAL_CTL1          (ADIE_MCU_REG_BASE + 0x01F4)

/* Charger Control */
#define ANA_CHGR_CTL0             (ADIE_MCU_REG_BASE + 0x0200)
#define ANA_CHGR_CTL1             (ADIE_MCU_REG_BASE + 0x0204)

/* LED Control */
#define ANA_LED_CTL0              (ADIE_MCU_REG_BASE + 0x0220)
#define ANA_LED_CTL1              (ADIE_MCU_REG_BASE + 0x0224)

/* Vibrator Control */
#define ANA_VIBR_CTL0             (ADIE_MCU_REG_BASE + 0x0240)
#define ANA_VIBR_CTL1             (ADIE_MCU_REG_BASE + 0x0244)
#define ANA_VIBR_CTL2             (ADIE_MCU_REG_BASE + 0x0248)

/* Analog Control */
#define ANA_ANA_CTL0              (ADIE_MCU_REG_BASE + 0x0260)

/* Miscellaneous Control */
#define ANA_MISC_CTL0             (ADIE_MCU_REG_BASE + 0x0280)
#define ANA_MISC_CTL1             (ADIE_MCU_REG_BASE + 0x0284)
#define ANA_MISC_CTL2             (ADIE_MCU_REG_BASE + 0x0288)
#define ANA_MISC_CTL3             (ADIE_MCU_REG_BASE + 0x028C)
#define ANA_MISC_CTL4             (ADIE_MCU_REG_BASE + 0x0290)
#define ANA_MISC_CTL5             (ADIE_MCU_REG_BASE + 0x0294)
#define ANA_MISC_CTL6             (ADIE_MCU_REG_BASE + 0x0298)
#define ANA_MISC_CTL7             (ADIE_MCU_REG_BASE + 0x029C)
#define ANA_MISC_CTL8             (ADIE_MCU_REG_BASE + 0x02A0)
#define ANA_MISC_CTL9             (ADIE_MCU_REG_BASE + 0x02A4)

/* Miscellaneous Status */
#define ANA_MISC_STS0             (ADIE_MCU_REG_BASE + 0x0320)

/* Power-On Reset Flag */
#define ANA_POR_FLAG              (ADIE_MCU_REG_BASE + 0x0330)
#define ANA_POR_FLAG_CLR          (ADIE_MCU_REG_BASE + 0x0334)

/* Production Test */
#define ANA_PTEST_CTL0            (ADIE_MCU_REG_BASE + 0x0360)
#define ANA_PTEST_CTL1            (ADIE_MCU_REG_BASE + 0x0364)
#define ANA_PTEST_CTL2            (ADIE_MCU_REG_BASE + 0x0368)

/* ========================================================================
 * DSP Side Registers
 * ======================================================================== */
#define ANA_GSM_BURST_ON          (ADIE_DSP_REG_BASE + 0x0000)
#define ANA_GSM_TX_PD             (ADIE_DSP_REG_BASE + 0x0004)
#define ANA_GSM_RX_PD             (ADIE_DSP_REG_BASE + 0x0008)
#define ANA_GSM_FRAME_INT         (ADIE_DSP_REG_BASE + 0x000C)
#define ANA_APCDAC_CTL            (ADIE_DSP_REG_BASE + 0x0020)
#define ANA_DSP_MISC_CTL0         (ADIE_DSP_REG_BASE + 0x0060)
#define ANA_DSP_MISC_CTL1         (ADIE_DSP_REG_BASE + 0x0064)
#define ANA_DSP_CLK_EN_SET0       (ADIE_DSP_REG_BASE + 0x0080)
#define ANA_DSP_CLK_EN_CLR0       (ADIE_DSP_REG_BASE + 0x0090)
#define ANA_DSP_CLK_EN_STS0       (ADIE_DSP_REG_BASE + 0x00A0)
#define ANA_DSP_SOFT_RST_SET0     (ADIE_DSP_REG_BASE + 0x00B0)
#define ANA_DSP_SOFT_RST_CLR0     (ADIE_DSP_REG_BASE + 0x00C0)
#define ANA_DSP_SOFT_RST_STS0     (ADIE_DSP_REG_BASE + 0x00D0)
#define ANA_DSP_MISC_STS0         (ADIE_DSP_REG_BASE + 0x00D4)

/* ========================================================================
 * Shared Registers (ARM & DSP)
 * ======================================================================== */
#define ANA_ANAIF_CLK_EN_SET0     (ADIE_SHARE_REG_BASE + 0x0000)
#define ANA_ANAIF_CLK_EN_CLR0     (ADIE_SHARE_REG_BASE + 0x0004)
#define ANA_ANAIF_CLK_EN_STS0     (ADIE_SHARE_REG_BASE + 0x0008)
#define ANA_ANAIF_SOFT_RST_SET0   (ADIE_SHARE_REG_BASE + 0x0010)
#define ANA_ANAIF_SOFT_RST_CLR0   (ADIE_SHARE_REG_BASE + 0x0014)
#define ANA_ANAIF_SOFT_RST_STS0   (ADIE_SHARE_REG_BASE + 0x0018)
#define ANA_ANAIF_CLK_INV_EN      (ADIE_SHARE_REG_BASE + 0x0020)
#define ANA_ANAIF_FIFO_CTL0       (ADIE_SHARE_REG_BASE + 0x0024)
#define ANA_ANAIF_FIFO_CTL1       (ADIE_SHARE_REG_BASE + 0x0028)
#define ANA_ANAIF_FIFO_STS0       (ADIE_SHARE_REG_BASE + 0x0030)
#define ANA_SPARE_REG_W0          (ADIE_SHARE_REG_BASE + 0x0034)

/* Audio Interface (AUDIFA) */
#define ANA_AUDIFA_CLK_EN_SET0    (ADIE_SHARE_REG_BASE + 0x0040)
#define ANA_AUDIFA_CLK_EN_CLR0    (ADIE_SHARE_REG_BASE + 0x0044)
#define ANA_AUDIFA_CLK_EN_STS0    (ADIE_SHARE_REG_BASE + 0x0048)
#define ANA_AUDIFA_SOFT_RST_SET0  (ADIE_SHARE_REG_BASE + 0x0050)
#define ANA_AUDIFA_SOFT_RST_CLR0  (ADIE_SHARE_REG_BASE + 0x0054)
#define ANA_AUDIFA_SOFT_RST_STS0  (ADIE_SHARE_REG_BASE + 0x0058)
#define ANA_AUDIFA_CLK_INV_EN     (ADIE_SHARE_REG_BASE + 0x0060)

/* ========================================================================
 * Inline functions for common analog operations
 * ======================================================================== */

static inline void ana_clk_enable(uint32_t mask) {
    REG_WRITE(ANA_CLK_SET0, mask);
}

static inline void ana_clk_disable(uint32_t mask) {
    REG_WRITE(ANA_CLK_CLR0, mask);
}

static inline uint32_t ana_clk_status(void) {
    return REG_READ(ANA_CLK_STS0);
}

static inline void ana_xtal_wait_set(uint16_t cycles) {
    REG_WRITE(ANA_XTL_CTL0, cycles & ANA_XTL_WAIT_MASK);
}

static inline void ana_32k_osc_enable(void) {
    REG_WRITE(ANA_XTL_CTL1, OSC32K_PD_CLR | OSC32_AMP_B0_SET);
}

static inline void ana_32k_osc_disable(void) {
    REG_WRITE(ANA_XTL_CTL1, OSC32K_PD_SET);
}

/* LDO voltage control helpers */
static inline void ana_ldo_vctl_set(uint8_t idx, uint32_t val) {
    REG_WRITE(ANA_LDO_VCTL0 + idx * 4, val);
}

static inline uint32_t ana_ldo_vctl_get(uint8_t idx) {
    return REG_READ(ANA_LDO_VCTL0 + idx * 4);
}

/* DCDC control helpers */
static inline void ana_dcdc_ctl_set(uint8_t idx, uint32_t val) {
    REG_WRITE(ANA_DCDC_CTL0 + idx * 4, val);
}

/* Charger status */
static inline uint32_t ana_chgr_status(void) {
    return REG_READ(ANA_CHGR_CTL0);
}

/* Power-On Reset flag */
static inline uint32_t ana_por_flag(void) {
    return REG_READ(ANA_POR_FLAG);
}

static inline void ana_por_flag_clear(void) {
    REG_WRITE(ANA_POR_FLAG_CLR, 0xFFFFFFFF);
}

/* Audio interface clock enable */
static inline void ana_audifa_clk_enable(void) {
    REG_WRITE(ANA_AUDIFA_CLK_EN_SET0, 1);
}

static inline void ana_audifa_clk_disable(void) {
    REG_WRITE(ANA_AUDIFA_CLK_EN_CLR0, 1);
}

static inline void ana_audifa_reset(void) {
    REG_WRITE(ANA_AUDIFA_SOFT_RST_SET0, 1);
    for (volatile uint32_t i = 0; i < 1000; i++);
    REG_WRITE(ANA_AUDIFA_SOFT_RST_CLR0, 1);
}

#endif /* SC6531_ANALOG_H */