/*
 * Copyright (C) 2025-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * TI 16FFT PLL API Header
 *
 * This header defines the 16FFT (16-bit Fractional Feedback) PLL specific
 * data structures and driver interface. It provides the register layouts,
 * HSDIV configuration, and driver operations for TI's fractional-N PLL
 * variant supporting VCO frequencies from 800 MHz to 3.2 GHz.
 */

#ifndef TI_CLK_PLL_16FFT_H
#define TI_CLK_PLL_16FFT_H

#include <ti_clk_pll.h>

/* PLL instance offset - each PLL instance is 0x1000 bytes apart */
#define PLL_16FFT_INSTANCE_OFFSET		0x1000UL

/* Register offsets */
#define PLL_16FFT_CFG				0x08UL
#define PLL_16FFT_CFG_PLL_TYPE_SHIFT		0UL
#define PLL_16FFT_CFG_PLL_TYPE_MASK		(0x3UL << 0UL)
#define PLL_16FFT_CFG_PLL_TYPE_FRAC2		0UL
#define PLL_16FFT_CFG_PLL_TYPE_FRACF		1UL

#define PLL_16FFT_LOCKKEY0			0x10UL
#define PLL_16FFT_LOCKKEY0_VALUE		0x68EF3490UL

#define PLL_16FFT_LOCKKEY1			0x14UL
#define PLL_16FFT_LOCKKEY1_VALUE		0xD172BC5AUL

#define PLL_16FFT_CTRL				0x20UL
#define PLL_16FFT_CTRL_BYPASS_EN		BIT(31)
#define PLL_16FFT_CTRL_BYP_ON_LOCKLOSS		BIT(16)
#define PLL_16FFT_CTRL_PLL_EN			BIT(15)
#define PLL_16FFT_CTRL_INTL_BYP_EN		BIT(8)
#define PLL_16FFT_CTRL_CLK_4PH_EN		BIT(5)
#define PLL_16FFT_CTRL_CLK_POSTDIV_EN		BIT(4)
#define PLL_16FFT_CTRL_DSM_EN			BIT(1)
#define PLL_16FFT_CTRL_DAC_EN			BIT(0)

#define PLL_16FFT_STAT				0x24UL
#define PLL_16FFT_STAT_LOCK			BIT(0)

#define PLL_16FFT_FREQ_CTRL0			0x30UL
#define PLL_16FFT_FREQ_CTRL0_FB_DIV_INT_SHIFT	0UL
#define PLL_16FFT_FREQ_CTRL0_FB_DIV_INT_MSK	(0xfffUL << 0UL)

#define PLL_16FFT_FREQ_CTRL1			0x34UL
#define PLL_16FFT_FREQ_CTRL1_FB_DIV_FRAC_SHIFT	0UL
#define PLL_16FFT_FREQ_CTRL1_FB_DIV_FRAC_MSK	(0xffffffUL << 0UL)
#define PLL_16FFT_FREQ_CTRL1_FB_DIV_FRAC_BIT_CNT	24UL

#define PLL_16FFT_DIV_CTRL			0x38UL
#define PLL_16FFT_DIV_CTRL_POST_DIV2_SHIFT	24UL
#define PLL_16FFT_DIV_CTRL_POST_DIV2_MASK	(0x7UL << 24UL)
#define PLL_16FFT_DIV_CTRL_POST_DIV1_SHIFT	16UL
#define PLL_16FFT_DIV_CTRL_POST_DIV1_MASK	(0x7UL << 16UL)
#define PLL_16FFT_DIV_CTRL_REF_DIV_SHIFT	0UL
#define PLL_16FFT_DIV_CTRL_REF_DIV_MASK		(0x3fUL << 0UL)

#define PLL_16FFT_CAL_CTRL			0x60UL
#define PLL_16FFT_CAL_CTRL_CAL_EN		BIT(31)
#define PLL_16FFT_CAL_CTRL_FAST_CAL		BIT(20)
#define PLL_16FFT_CAL_CTRL_CAL_CNT_SHIFT	16UL
#define PLL_16FFT_CAL_CTRL_CAL_CNT_MASK		(0x7UL << 16UL)
#define PLL_16FFT_CAL_CTRL_CAL_BYP		BIT(15)
#define PLL_16FFT_CAL_CTRL_CAL_IN_SHIFT		0U
#define PLL_16FFT_CAL_CTRL_CAL_IN_MASK		(0xFFFU << 0U)

#define PLL_16FFT_CAL_STAT			0x64UL
#define PLL_16FFT_CAL_STAT_CAL_LOCK		BIT(31)

#define PLL_16FFT_HSDIV_CTRL			0x80UL
#define PLL_16FFT_HSDIV_CTRL_CLKOUT_EN		BIT(15)

/*
 * 16FFT PLL clock driver data
 *
 * Extends the base PLL data structure with 16FFT-specific register base
 * address and HSDIV output index. Used by the 16FFT PLL driver to manage
 * fractional-N PLL instances and their high-speed divider outputs.
 */
struct ti_clk_data_pll_16fft {
	/* Base PLL driver data (frequency, dividers, etc.) */
	struct ti_clk_data_pll data_pll;
	/* Physical base address of the PLL register block */
	uint32_t base;
	/* HSDIV output index (0-15) for this clock instance */
	uint8_t idx;
};

/*
 * Main 16FFT PLL clock driver
 *
 * Provides clock operations for the 16FFT PLL core including initialization,
 * frequency query, VCO configuration, and lock management.
 */
extern const struct ti_clk_drv ti_clk_drv_pll_16fft;

/*
 * 16FFT PLL post-divider driver
 *
 * Manages the programmable post-divider stage that divides the VCO output
 * before distribution. Supports divide ratios from 1 to 16.
 */
extern const struct ti_clk_drv_div ti_clk_drv_div_pll_16fft_postdiv;

/*
 * 16FFT PLL HSDIV output driver
 *
 * Controls individual high-speed divider outputs (HSDIV0-HSDIV15) that
 * divide the post-divided PLL output. Each HSDIV supports independent
 * divide ratios from 1 to 128.
 */
extern const struct ti_clk_drv_div ti_clk_drv_div_pll_16fft_hsdiv;

/*
 * 16FFT PLL combined post-divider and HSDIV driver
 *
 * Composite driver managing both the post-divider and HSDIV stages as a
 * single clock node. Used for clocks that control the complete divider chain
 * from VCO to final output.
 */
extern const struct ti_clk_drv_div ti_clk_drv_div_pll_16fft_postdiv_hsdiv;

#endif /* TI_CLK_PLL_16FFT_H */
