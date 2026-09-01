/*
 * Copyright (C) 2024-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>

#include <lib/mmio.h>
#include <lib/mmio_poll.h>
#include <plat/common/platform.h>
#include <ti_clk_pll_16fft.h>

#include <lpm_pll_16fft_raw.h>

/*
 * Lock and calibration poll timeouts in 1 us increments.  Chosen to cover
 * worst-case PLL lock time at minimum VCO input frequency (5 MHz).
 */
#define PLL_16FFT_RAW_LOCK_TIMEOUT	(10000U)
#define PLL_16FFT_CAL_LOCK_TIMEOUT	(435000U)
#define PLL_16FFT_HSDIV_BYPASS_VALUE	(0x8001U)
#define PLL_16FFT_HSDIV_CTRL_HSDIV_MASK	GENMASK(6, 0)
#define PLL_CAL_COUNT_FAST_MODE		(2U)

/* Maximum number of HSDIV outputs per PLL instance */
#define PLL_16FFT_MAX_HSDIV		(16U)

/* Configure PLL calibration option 3 (fast calibration mode). */
static void pll_cal_option3(uintptr_t pll_base)
{
	uint32_t cal;

	cal = mmio_read_32(pll_base + PLL_16FFT_CAL_CTRL);

	/* Enable fast cal mode */
	cal |= PLL_16FFT_CAL_CTRL_FAST_CAL;

	/* Disable calibration bypass */
	cal &= ~PLL_16FFT_CAL_CTRL_CAL_BYP;

	/* Set CALCNT to 2 */
	cal &= ~PLL_16FFT_CAL_CTRL_CAL_CNT_MASK;
	cal |= PLL_CAL_COUNT_FAST_MODE << PLL_16FFT_CAL_CTRL_CAL_CNT_SHIFT;

	/* Set CAL_IN to 0 */
	cal &= ~PLL_16FFT_CAL_CTRL_CAL_IN_MASK;

	/* Note this register does not readback the written value. */
	mmio_write_32(pll_base + PLL_16FFT_CAL_CTRL, cal);

	/* Wait 1us before enabling the CAL_EN field */
	udelay(1);

	cal = mmio_read_32(pll_base + PLL_16FFT_CAL_CTRL);

	/* Enable calibration for FRACF */
	cal |= PLL_16FFT_CAL_CTRL_CAL_EN;

	/* Note this register does not readback the written value. */
	mmio_write_32(pll_base + PLL_16FFT_CAL_CTRL, cal);
}

/*
 * Enable or disable the PLL output.
 *
 * pll_base: base address of the PLL.
 * enable:   true to enable, false to disable.
 */
static void pll_enable(uintptr_t pll_base, bool enable)
{
	uint32_t ctrl;

	ctrl = mmio_read_32(pll_base + PLL_16FFT_CTRL);
	if (enable) {
		ctrl |= PLL_16FFT_CTRL_PLL_EN;
	} else {
		ctrl &= ~PLL_16FFT_CTRL_PLL_EN;
	}

	mmio_write_32(pll_base + PLL_16FFT_CTRL, ctrl);
}

/*
 * Enable or disable PLL bypass mode.
 *
 * pll:    pointer to PLL context.
 * enable: true to enable bypass, false to disable.
 */
static void pll_bypass(struct pll_raw_data *pll, bool enable)
{
	uint32_t ctrl;

	ctrl = mmio_read_32(pll->base + PLL_16FFT_CTRL);

	if (enable) {
		ctrl |= PLL_16FFT_CTRL_BYPASS_EN;
	} else {
		ctrl &= ~PLL_16FFT_CTRL_BYPASS_EN;
	}

	mmio_write_32(pll->base + PLL_16FFT_CTRL, ctrl);
}


static void pll_disable_hsdiv(struct pll_raw_data *pll,
			      uint8_t hsdiv)
{
	uint32_t ctrl;

	ctrl = mmio_read_32(pll->base + PLL_16FFT_HSDIV_CTRL +
			    (hsdiv * 0x4U));
	ctrl &= ~PLL_16FFT_HSDIV_CTRL_CLKOUT_EN;

	mmio_write_32(pll->base + PLL_16FFT_HSDIV_CTRL +
		      (hsdiv * 0x4U), ctrl);
}

static void pll_enable_hsdiv(struct pll_raw_data *pll, uint8_t hsdiv)
{
	uint32_t ctrl;

	ctrl = mmio_read_32(pll->base + PLL_16FFT_HSDIV_CTRL +
			    (hsdiv * 0x4U));
	ctrl |= PLL_16FFT_HSDIV_CTRL_CLKOUT_EN;

	mmio_write_32(pll->base + PLL_16FFT_HSDIV_CTRL +
		      (hsdiv * 0x4U), ctrl);
}

int32_t k3low_pll_restore(struct pll_raw_data *pll)
{
	uint8_t i;
	uint32_t ctrl;
	uint32_t cfg;
	uint32_t cal;
	uint32_t lock_status;
	bool lock = true;
	int32_t ret;

	/* Unlock write access */
	mmio_write_32(pll->base + PLL_16FFT_LOCKKEY0,
		      PLL_16FFT_LOCKKEY0_VALUE);
	mmio_write_32(pll->base + PLL_16FFT_LOCKKEY1,
		      PLL_16FFT_LOCKKEY1_VALUE);

	/* Make sure that PLL is in bypass mode */
	pll_bypass(pll, true);

	/* Make sure that PLL is disabled */
	pll_enable(pll->base, false);

	/* Restore the divider values */
	mmio_write_32(pll->base + PLL_16FFT_FREQ_CTRL0, pll->freq_ctrl0);
	mmio_write_32(pll->base + PLL_16FFT_FREQ_CTRL1, pll->freq_ctrl1);
	mmio_write_32(pll->base + PLL_16FFT_DIV_CTRL, pll->div_ctrl);

	ctrl = mmio_read_32(pll->base + PLL_16FFT_CTRL);

	/* Always bypass if we lose lock */
	ctrl |= PLL_16FFT_CTRL_BYP_ON_LOCKLOSS;

	/* Prefer glitchless bypass */
	ctrl &= ~PLL_16FFT_CTRL_INTL_BYP_EN;

	/* Always enable output if PLL */
	ctrl |= PLL_16FFT_CTRL_CLK_POSTDIV_EN;

	/* Currently unused by all PLLs */
	ctrl &= ~PLL_16FFT_CTRL_CLK_4PH_EN;

	/* Make sure we have fractional support if required */
	if (pll->freq_ctrl1 != 0U) {
		ctrl |= PLL_16FFT_CTRL_DSM_EN;
		ctrl |= PLL_16FFT_CTRL_DAC_EN;
	} else {
		ctrl &= ~PLL_16FFT_CTRL_DSM_EN;
		ctrl &= ~PLL_16FFT_CTRL_DAC_EN;
	}

	mmio_write_32(pll->base + PLL_16FFT_CTRL, ctrl);

	/* Program all HSDIV outputs */
	cfg = mmio_read_32(pll->base + PLL_16FFT_CFG);
	for (i = 0U; i < PLL_16FFT_MAX_HSDIV; i++) {
		/* Program HSDIV output if present */
		if ((BIT(i + 16) & cfg) != 0U) {
			mmio_write_32(pll->base +
				      PLL_16FFT_HSDIV_CTRL +
				      (i * 0x4U), pll->hsdiv[i]);
		}
	}

	if (pll->freq_ctrl1 == 0U) {
		/* Enable Calibration in Integer mode */
		pll_cal_option3(pll->base);
	} else {
		/* Disable Calibration in Fractional mode */
		cal = mmio_read_32(pll->base + PLL_16FFT_CAL_CTRL);
		cal &= ~PLL_16FFT_CAL_CTRL_CAL_EN;
		mmio_write_32(pll->base + PLL_16FFT_CAL_CTRL, cal);
		ret = mmio_read_32_poll_timeout(pll->base + PLL_16FFT_CAL_STAT,
						lock_status,
						(lock_status & PLL_16FFT_CAL_STAT_CAL_LOCK) == 0,
						PLL_16FFT_CAL_LOCK_TIMEOUT);
		if (ret != 0U) {
			lock = false;
		}
	}

	if (lock == true) {
		/*
		 * Wait at least 1 ref cycle before enabling PLL.
		 * Minimum VCO input frequency is 5MHz, therefore maximum
		 * wait time for 1 ref clock is 0.2us.
		 */
		udelay(1);

		/* Make sure PLL is enabled */
		pll_enable(pll->base, true);

		/* Wait for the PLL lock */
		ret = mmio_read_32_poll_timeout(pll->base + PLL_16FFT_STAT,
						lock_status,
						(lock_status & PLL_16FFT_STAT_LOCK) != 0,
						PLL_16FFT_RAW_LOCK_TIMEOUT);
		if (ret != 0U) {
			lock = false;
		}
	}

	/*
	 * In case of cal lock failure, disable calibration and retry
	 * the PLL lock without it.
	 */
	if (lock == false) {
		/* Disable PLL */
		pll_enable(pll->base, false);

		/* Disable Calibration */
		cal = mmio_read_32(pll->base + PLL_16FFT_CAL_CTRL);
		cal &= ~PLL_16FFT_CAL_CTRL_CAL_EN;
		mmio_write_32(pll->base + PLL_16FFT_CAL_CTRL, cal);
		ret = mmio_read_32_poll_timeout(pll->base + PLL_16FFT_CAL_STAT,
						lock_status,
						(lock_status & PLL_16FFT_CAL_STAT_CAL_LOCK) == 0,
						PLL_16FFT_CAL_LOCK_TIMEOUT);
		if (ret != 0U) {
			return ret;
		}

		/* Enable PLL */
		pll_enable(pll->base, true);

		/* Wait for PLL Lock */
		ret = mmio_read_32_poll_timeout(pll->base + PLL_16FFT_STAT,
						lock_status,
						(lock_status & PLL_16FFT_STAT_LOCK) != 0,
						PLL_16FFT_RAW_LOCK_TIMEOUT);
		if (ret != 0U) {
			return ret;
		}
	}

	/*
	 * Clear BYPASS_EN to switch clocks to the locked PLL
	 * frequency.
	 */
	pll_bypass(pll, false);

	return 0;
}

void k3low_pll_save(struct pll_raw_data *pll)
{
	uint8_t i;
	uint32_t cfg;

	pll->freq_ctrl0 = mmio_read_32(pll->base + PLL_16FFT_FREQ_CTRL0);
	pll->freq_ctrl1 = mmio_read_32(pll->base + PLL_16FFT_FREQ_CTRL1);
	pll->div_ctrl = mmio_read_32(pll->base + PLL_16FFT_DIV_CTRL);

	/* Read all present HSDIV outputs */
	cfg = mmio_read_32(pll->base + PLL_16FFT_CFG);
	for (i = 0U; i < PLL_16FFT_MAX_HSDIV; i++) {
		if ((BIT(i + 16) & cfg) != 0U) {
			pll->hsdiv[i] = mmio_read_32(pll->base +
						     PLL_16FFT_HSDIV_CTRL +
						     (i * 0x4U));
		}
	}
}

void k3low_pll_disable(struct pll_raw_data *pll)
{
	/* Select reference clk for PLL and HSDIV clk outputs */
	pll_bypass(pll, true);
	k3low_pll_bypass_hsdivs(pll);

	/* Disable the PLL */
	pll_enable(pll->base, false);
}

void k3low_pll_bypass_hsdivs(struct pll_raw_data *pll)
{
	uint8_t i;
	uint32_t cfg;

	cfg = mmio_read_32(pll->base + PLL_16FFT_CFG);
	for (i = 0U; i < PLL_16FFT_MAX_HSDIV; i++) {
		if ((BIT(i + 16) & cfg) != 0U) {
			mmio_write_32(pll->base +
				      PLL_16FFT_HSDIV_CTRL +
				      (i * 0x4U),
				      PLL_16FFT_HSDIV_BYPASS_VALUE);
		}
	}
}

void k3low_pll_program_hsdiv(struct pll_raw_data *pll,
			     uint8_t hsdiv, uint8_t value)
{
	uint32_t cfg;
	uint32_t ctrl;

	cfg = mmio_read_32(pll->base + PLL_16FFT_CFG);
	/* Program HSDIV output if present */
	if ((BIT(hsdiv + 16) & cfg) != 0U) {
		ctrl = mmio_read_32(pll->base +
				    PLL_16FFT_HSDIV_CTRL +
				    (hsdiv * 0x4U));
		/* Clear divider value and set new value */
		ctrl = (ctrl & ~PLL_16FFT_HSDIV_CTRL_HSDIV_MASK) |
		       (value & PLL_16FFT_HSDIV_CTRL_HSDIV_MASK);
		mmio_write_32(pll->base +
			      PLL_16FFT_HSDIV_CTRL +
			      (hsdiv * 0x4U), ctrl);
	}
}

void k3low_pll_disable_hsdivs(struct pll_raw_data *pll,
			      const uint8_t *hsdiv_indices,
			      uint8_t count)
{
	uint8_t i;

	for (i = 0U; i < count; i++) {
		pll_disable_hsdiv(pll, hsdiv_indices[i]);
	}
}

void k3low_pll_enable_hsdivs(struct pll_raw_data *pll,
			     const uint8_t *hsdiv_indices,
			     uint8_t count)
{
	uint8_t i;

	for (i = 0U; i < count; i++) {
		pll_enable_hsdiv(pll, hsdiv_indices[i]);
	}
}
