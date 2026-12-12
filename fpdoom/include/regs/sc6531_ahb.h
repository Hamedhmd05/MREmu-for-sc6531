/**
 * SC6531/SC6531DA AHB Register Definitions
 * Based on Spreadtrum SDK sc6531_reg_ahb.h
 * Converted for bare-metal fpdoom use (no OS abstraction)
 */

#ifndef SC6531_AHB_H
#define SC6531_AHB_H

#include <stdint.h>

/* Base addresses */
#define AHB_REG_BASE              0x8B000000
#define ADIE_MCU_REG_BASE         0x82000000
#define ADIE_DSP_REG_BASE         0x83000000
#define ADIE_SHARE_REG_BASE       0x84000000

/* ========================================================================
 * AHB System Control Registers
 * ======================================================================== */

/* Soft Reset Registers */
#define AHB_RST0_SET              (AHB_REG_BASE + 0x0020)
#define AHB_RST0_CLR              (AHB_REG_BASE + 0x0030)
#define AHB_RST0                  (AHB_REG_BASE + 0x0040)

/* AHB_RST0 bit fields */
#define AHB_RST0_DMA              (1 << 0)
#define AHB_RST0_DCAM             (1 << 1)
#define AHB_RST0_CCIR             (1 << 2)
#define AHB_RST0_VSP              (1 << 3)
#define AHB_RST0_USBD             (1 << 4)
#define AHB_RST0_EMC              (1 << 5)
#define AHB_RST0_LCM              (1 << 6)
#define AHB_RST0_SFC              (1 << 7)
#define AHB_RST0_SDIO             (1 << 8)
#define AHB_RST0_LCDC             (1 << 9)
#define AHB_RST0_MIDI             (1 << 10)
#define AHB_RST0_SPI0             (1 << 11)
#define AHB_RST0_ROTA             (1 << 12)
#define AHB_RST0_ZIP0             (1 << 13)
#define AHB_RST0_ZIP1             (1 << 14)
#define AHB_RST0_SPI1             (1 << 15)

/* Clock Enable Registers */
#define AHB_EB0_SET               (AHB_REG_BASE + 0x0060)
#define AHB_EB0_CLR               (AHB_REG_BASE + 0x0070)
#define AHB_EB0                   (AHB_REG_BASE + 0x0080)

/* AHB_EB0 bit fields */
#define AHB_EB0_DMA               (1 << 0)
#define AHB_EB0_DCAM              (1 << 1)
#define AHB_EB0_CCIR              (1 << 2)
#define AHB_EB0_VSP               (1 << 3)
#define AHB_EB0_USBD              (1 << 4)
#define AHB_EB0_EMC               (1 << 5)
#define AHB_EB0_LCM               (1 << 6)
#define AHB_EB0_SFC               (1 << 7)
#define AHB_EB0_SDIO              (1 << 8)
#define AHB_EB0_LCDC              (1 << 9)
#define AHB_EB0_MIDI              (1 << 10)
#define AHB_EB0_SPI0              (1 << 11)
#define AHB_EB0_ROTA              (1 << 12)
#define AHB_EB0_ZIP0              (1 << 13)
#define AHB_EB0_ZIP1              (1 << 14)
#define AHB_EB0_SPI1              (1 << 15)

/* Architecture Enable */
#define AHB_ARCH_EB_REG           (AHB_REG_BASE + 0x0084)
#define AHB_ARM9_CORE_RST_FLAG    (AHB_REG_BASE + 0x0088)

/* Bus Control */
#define AHB_BUS_CTL0              (AHB_REG_BASE + 0x00A0)
#define AHB_BUS_CTL1              (AHB_REG_BASE + 0x00A4)
#define AHB_BUS_CTL2              (AHB_REG_BASE + 0x00A8)
#define AHB_BUS_CTL3              (AHB_REG_BASE + 0x00AC)

/* AHB_BUS_CTL0 bit fields */
#define AHB_BUS_CTL0_ARB_MODE_SHIFT       0
#define AHB_BUS_CTL0_ARB_MODE_MASK        (0x3 << AHB_BUS_CTL0_ARB_MODE_SHIFT)
#define AHB_BUS_CTL0_AHB_HCLK_DIV_SHIFT   8
#define AHB_BUS_CTL0_AHB_HCLK_DIV_MASK    (0x3 << AHB_BUS_CTL0_AHB_HCLK_DIV_SHIFT)

/* System Control */
#define AHB_SYS_CTL0              (AHB_REG_BASE + 0x00B0)
#define AHB_SYS_CTL1              (AHB_REG_BASE + 0x00B4)
#define AHB_SYS_CTL2              (AHB_REG_BASE + 0x00B8)
#define AHB_SYS_CTL3              (AHB_REG_BASE + 0x00BC)
#define AHB_SYS_CTL4              (AHB_REG_BASE + 0x00C0)
#define AHB_SYS_CTL5              (AHB_REG_BASE + 0x00C4)
#define AHB_SYS_CTL6              (AHB_REG_BASE + 0x00E0)
#define AHB_SYS_CTL7              (AHB_REG_BASE + 0x00E4)
#define AHB_SYS_CTL8              (AHB_REG_BASE + 0x00E8)
#define AHB_SYS_CTL9              (AHB_REG_BASE + 0x00EC)
#define AHB_SYS_CTL10             (AHB_REG_BASE + 0x00F0)
#define AHB_SYS_CTL11             (AHB_REG_BASE + 0x00F4)

/* AHB_SYS_CTL0 bit fields */
#define AHB_SYS_CTL0_BOOT_SEL_SHIFT       0
#define AHB_SYS_CTL0_BOOT_SEL_MASK        (0x3 << AHB_SYS_CTL0_BOOT_SEL_SHIFT)
#define AHB_SYS_CTL0_JTAG_SEL             (1 << 4)
#define AHB_SYS_CTL0_ENDIAN               (1 << 5)
#define AHB_SYS_CTL0_INT_VECTOR           (1 << 6)

/* Sleep Control */
#define AHB_SLP_CTL0              (AHB_REG_BASE + 0x00D0)
#define AHB_SLP_CTL1              (AHB_REG_BASE + 0x00D4)
#define AHB_SLP_CTL2              (AHB_REG_BASE + 0x00D8)

/* AHB_SLP_CTL0 bit fields */
#define AHB_SLP_CTL0_DEEP_SLEEP_EN        (1 << 0)
#define AHB_SLP_CTL0_SLEEP_EN             (1 << 1)
#define AHB_SLP_CTL0_WAKEUP_SRC_SHIFT     2
#define AHB_SLP_CTL0_WAKEUP_SRC_MASK      (0xF << AHB_SLP_CTL0_WAKEUP_SRC_SHIFT)

/* Sleep Status */
#define AHB_SLP_STS0              (AHB_REG_BASE + 0x0100)

/* Architecture Port */
#define AHB_ARCH_PORT             (AHB_REG_BASE + 0x0120)

/* Chip ID */
#define AHB_CHIP_ID               (AHB_REG_BASE + 0x03FC)

/* ========================================================================
 * APB MISC Control (for LCD reset, etc.)
 * ======================================================================== */
#define APB_MISC_CTL1             0x8B0000A0

#define APB_MISC_CTL1_LCM_RSTN    (1 << 19)  /* LCD reset control */
#define APB_MISC_CTL1_ADI_EN      (1 << 24)  /* ADI enable */

/* ========================================================================
 * CPU Frequency Control
 * ======================================================================== */
#define CPU_FREQ_CTRL             0x8B000044
#define CPU_FREQ_CTRL2            0x8B00004C

/* CPU_FREQ_CTRL bit fields */
#define CPU_FREQ_CTRL_PLL_DIV_SHIFT       19
#define CPU_FREQ_CTRL_PLL_DIV_MASK        (0x3 << CPU_FREQ_CTRL_PLL_DIV_SHIFT)
#define CPU_FREQ_CTRL_PLL_DIV_156M        (0 << CPU_FREQ_CTRL_PLL_DIV_SHIFT)
#define CPU_FREQ_CTRL_PLL_DIV_208M        (1 << CPU_FREQ_CTRL_PLL_DIV_SHIFT)
#define CPU_FREQ_CTRL_PLL_DIV_312M        (2 << CPU_FREQ_CTRL_PLL_DIV_SHIFT)
#define CPU_FREQ_CTRL_PLL_DIV_104M        (3 << CPU_FREQ_CTRL_PLL_DIV_SHIFT)

/* CPU_FREQ_CTRL2 bit fields */
#define CPU_FREQ_CTRL2_CPU_SEL            (1 << 2)  /* 312MHz when set */

/* ========================================================================
 * SMC (Static Memory Controller) - NAND/Flash
 * Base: 0x20000000
 * ======================================================================== */
#define SMC_BASE                  0x20000000

#define SMC_CFG0                  (SMC_BASE + 0x00)
#define SMC_CFG1                  (SMC_BASE + 0x04)
#define SMC_CFG2                  (SMC_BASE + 0x08)
#define SMC_TIMING0               (SMC_BASE + 0x20)
#define SMC_TIMING1               (SMC_BASE + 0x24)
#define SMC_TIMING2               (SMC_BASE + 0x28)
#define SMC_TIMING3               (SMC_BASE + 0x2C)
#define SMC_TIMING4               (SMC_BASE + 0x30)
#define SMC_TIMING5               (SMC_BASE + 0x34)
#define SMC_TIMING6               (SMC_BASE + 0x38)
#define SMC_EXT_CFG0              (SMC_BASE + 0x50)
#define SMC_EXT_CFG1              (SMC_BASE + 0x54)
#define SMC_EXT_CFG2              (SMC_BASE + 0x58)
#define SMC_EXT_CFG3              (SMC_BASE + 0x5C)

/* ========================================================================
 * Helper macros for bare-metal register access
 * ======================================================================== */
#define MEM4(addr)                (*(volatile uint32_t*)(addr))
#define MEM2(addr)                (*(volatile uint16_t*)(addr))
#define MEM1(addr)                (*(volatile uint8_t*)(addr))

#define REG_SET(addr, mask)       (MEM4(addr) |= (mask))
#define REG_CLR(addr, mask)       (MEM4(addr) &= ~(mask))
#define REG_GET(addr, mask)       (MEM4(addr) & (mask))
#define REG_WRITE(addr, val)      (MEM4(addr) = (val))
#define REG_READ(addr)            (MEM4(addr))

/* ========================================================================
 * Inline functions for common operations
 * ======================================================================== */

static inline void ahb_reset_set(uint32_t mask) {
    REG_WRITE(AHB_RST0_SET, mask);
}

static inline void ahb_reset_clr(uint32_t mask) {
    REG_WRITE(AHB_RST0_CLR, mask);
}

static inline void ahb_clk_enable(uint32_t mask) {
    REG_WRITE(AHB_EB0_SET, mask);
}

static inline void ahb_clk_disable(uint32_t mask) {
    REG_WRITE(AHB_EB0_CLR, mask);
}

static inline uint32_t ahb_clk_status(uint32_t mask) {
    return REG_READ(AHB_EB0) & mask;
}

static inline void cpu_set_freq_312mhz(void) {
    /* Enable 312MHz mode */
    REG_SET(CPU_FREQ_CTRL2, CPU_FREQ_CTRL2_CPU_SEL);
    /* Set PLL divider for 312MHz */
    REG_WRITE(CPU_FREQ_CTRL,
        (REG_READ(CPU_FREQ_CTRL) & ~CPU_FREQ_CTRL_PLL_DIV_MASK) |
        CPU_FREQ_CTRL_PLL_DIV_312M);
}

static inline void lcm_reset_pulse(uint32_t delay_ms) {
    /* Reset sequence: 1-0-delay-1 (active low) */
    REG_CLR(APB_MISC_CTL1, APB_MISC_CTL1_LCM_RSTN);
    for (volatile uint32_t i = 0; i < delay_ms * 1000; i++);
    REG_SET(APB_MISC_CTL1, APB_MISC_CTL1_LCM_RSTN);
    for (volatile uint32_t i = 0; i < delay_ms * 1000; i++);
    REG_CLR(APB_MISC_CTL1, APB_MISC_CTL1_LCM_RSTN);
    for (volatile uint32_t i = 0; i < delay_ms * 1000; i++);
}

static inline void adi_enable(void) {
    REG_SET(APB_MISC_CTL1, APB_MISC_CTL1_ADI_EN);
}

static inline void adi_reset(void) {
    /* ADI soft reset via AHB */
    REG_WRITE(0x8B000060, 1 << 19);  /* ADI_RST_SET */
    for (volatile uint32_t i = 0; i < 100000; i++);
    REG_WRITE(0x8B000064, 1 << 19);  /* ADI_RST_CLR */
}

#endif /* SC6531_AHB_H */