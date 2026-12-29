/*
 * Copyright (c) 2026, Texas Instruments Inc. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>

#include <arch_helpers.h>
#include <lib/mmio.h>
#include <lib/spinlock.h>
#include <lib/utils_def.h>

#include <am62l_psc_minimal.h>
#include <platform_def.h>
#include <standby.h>

/* MAIN PLL controller */
#define MAIN_PLL_MMR_CFG_BASE		UL(0x04060000)
#define MAIN_PLL_MMR_STRIDE		UL(0x1000)

#define MAIN_PLL0_HSDIV_CTRL(n)		(MAIN_PLL_MMR_CFG_BASE + UL(0x80) + \
					 (UL(0x4) * (n)))
#define MAIN_PLL8_CTRL			(MAIN_PLL_MMR_CFG_BASE + \
					 (MAIN_PLL_MMR_STRIDE * 8U) + UL(0x20))

#define PLL_HSDIV_MASK			U(0xff)
#define PLL_HSDIV_CLK_EN_BIT		BIT_32(15)
#define PLL_BYPASS_EN_BIT		BIT_32(31)

/* PLL0 HSDIV0 clocks the CBASS interconnect, HSDIV9 the debug trace */
#define PLL0_HSDIV_CBASS		0U
#define PLL0_HSDIV_TRACE		9U
/* HSDIV0 divider giving the minimum functional CBASS rate (125 MHz) */
#define PLL0_HSDIV_CBASS_STBY_DIV	U(0xf)

/* DDR controller low power registers */
#define DDR_CTL_DENALI_CTL_167		UL(0x0F30829C)
#define DDR_CTL_DENALI_CTL_168		UL(0x0F3082A0)
#define DDR_CTL_DENALI_CTL_169		UL(0x0F3082A4)

/* Auto entry into and exit from self-refresh */
#define DDR_AUTO_SR_CTRL_EN		U(0x07070007)
/* Memory clock gating during low power states */
#define DDR_AUTO_CLKGATE_EN		U(0x7)
/* Idle time before entry into power-down */
#define DDR_PD_TIMEOUT			U(0xff00)
/* Idle time before entry into self-refresh */
#define DDR_SR_TIMEOUT			U(0x0f0f00ff)

/* WKUP_CTRL_MMR: clock gating control, 0 enables automatic gating */
#define WKUP_CTRL_MMR_CFG5_CLKGATE_CTRL0	UL(0x43054050)
#define CLKGATE_AUTO_EN			U(0)

#define LPSC_ADDR(lpsc_id)		(MAIN_PSC_MDSTAT_BASE + \
					 (UL(4) * (lpsc_id)))

struct lpsc_entry {
	uint8_t pd_id;
	uint8_t lpsc_id;
};

/* LPSCs disabled while in standby (test/debug IP not needed at runtime) */
static const struct lpsc_entry stby_lpsc[] = {
	{ .pd_id = 0, .lpsc_id = 1 },	/* LPSC_main_gp_test */
	{ .pd_id = 0, .lpsc_id = 2 },	/* LPSC_main_gp_pbist0 */
	{ .pd_id = 3, .lpsc_id = 33 },	/* LPSC_mainip_pbist */
	{ .pd_id = 4, .lpsc_id = 39 },	/* LPSC_main_mpu_clst0_pbist */
	{ .pd_id = 9, .lpsc_id = 55 },	/* LPSC_debugss */
};
#define STBY_LPSC_COUNT		ARRAY_SIZE(stby_lpsc)

struct ddr_ctl_reg {
	uintptr_t addr;
	uint32_t val;
};

/* Low power DDR controller configuration used in LOW_POWER mode */
static const struct ddr_ctl_reg stby_ddr_ctl[] = {
	{ DDR_CTL_DENALI_CTL_168, DDR_AUTO_CLKGATE_EN | DDR_PD_TIMEOUT },
	{ DDR_CTL_DENALI_CTL_169, DDR_SR_TIMEOUT },
	{ DDR_CTL_DENALI_CTL_167, DDR_AUTO_SR_CTRL_EN },
};
#define STBY_DDR_CTL_COUNT	ARRAY_SIZE(stby_ddr_ctl)

/* Hardware state captured before the first core enters standby */
struct stby_saved_state {
	uint32_t pll0_hsdiv_cbass;
	uint32_t pll0_hsdiv_trace;
	uint32_t pll8_ctrl;
	uint32_t lpsc[STBY_LPSC_COUNT];
	uint32_t ddr_ctl[STBY_DDR_CTL_COUNT];
	uint32_t clkgate;
};

static struct stby_saved_state saved;

/*
 * Standby mode requested by each core (AM62L_STANDBY_MODE_NONE if running)
 * and the SCR_EL3 value to restore on exit. Both are protected by
 * stby_lock since the PSCI framework only serialises CPU level suspend per
 * core, while the SoC configuration is shared.
 */
static uint32_t core_mode[PLATFORM_CORE_COUNT];
static u_register_t core_scr[PLATFORM_CORE_COUNT];
static spinlock_t stby_lock;

static inline uint32_t other_core(uint32_t core)
{
	/* The platform has exactly two A53 cores */
	return 1U - core;
}

static void stby_save_state(void)
{
	unsigned int i;

	saved.pll0_hsdiv_cbass =
		mmio_read_32(MAIN_PLL0_HSDIV_CTRL(PLL0_HSDIV_CBASS));
	saved.pll0_hsdiv_trace =
		mmio_read_32(MAIN_PLL0_HSDIV_CTRL(PLL0_HSDIV_TRACE));
	saved.pll8_ctrl = mmio_read_32(MAIN_PLL8_CTRL);

	for (i = 0U; i < STBY_LPSC_COUNT; i++) {
		saved.lpsc[i] = mmio_read_32(LPSC_ADDR(stby_lpsc[i].lpsc_id)) &
				MDSTAT_STATE_MASK;
	}

	for (i = 0U; i < STBY_DDR_CTL_COUNT; i++) {
		saved.ddr_ctl[i] = mmio_read_32(stby_ddr_ctl[i].addr);
	}

	saved.clkgate = mmio_read_32(WKUP_CTRL_MMR_CFG5_CLKGATE_CTRL0);
}

/* Disable the standby LPSCs that are currently enabled */
static void stby_disable_lpsc(void)
{
	unsigned int i;

	for (i = 0U; i < STBY_LPSC_COUNT; i++) {
		if (saved.lpsc[i] == PSC_MD_ENABLE) {
			(void)set_main_psc_state(stby_lpsc[i].pd_id,
						stby_lpsc[i].lpsc_id,
						PSC_PD_ON,
						PSC_MD_SWRESETDISABLE);
		}
	}
}

/*
 * Common power savings for both modes:
 *  - LPSC: test and debug modules are disabled.
 *  - PLL0 HSDIV9 (debug trace clock): output disabled, trace is not needed
 *    in standby.
 *  - PLL8 (A53 clock): bypassed. Both cores are in WFI, so the PLL power
 *    is saved while a clock is still supplied, avoiding a relock on wakeup.
 *  - Automatic clock gating is enabled.
 */
static void stby_apply_low_latency(void)
{
	stby_disable_lpsc();

	mmio_write_32(MAIN_PLL0_HSDIV_CTRL(PLL0_HSDIV_TRACE),
		      saved.pll0_hsdiv_trace & ~PLL_HSDIV_CLK_EN_BIT);
	mmio_write_32(MAIN_PLL8_CTRL, saved.pll8_ctrl | PLL_BYPASS_EN_BIT);
	mmio_write_32(WKUP_CTRL_MMR_CFG5_CLKGATE_CTRL0, CLKGATE_AUTO_EN);
}

/*
 * LOW_POWER adds to LOW_LATENCY:
 *  - PLL0 HSDIV0 (CBASS clock): reduced to the minimum functional rate
 *    (125 MHz). CBASS must stay clocked to service wakeup interrupts and DDR
 *    traffic, but not at full rate when there is no display or ethernet
 *    load.
 *  - DDR: automatic self-refresh.
 */
static void stby_apply_low_power(void)
{
	unsigned int i;

	stby_apply_low_latency();

	mmio_write_32(MAIN_PLL0_HSDIV_CTRL(PLL0_HSDIV_CBASS),
		      (saved.pll0_hsdiv_cbass & ~PLL_HSDIV_MASK) |
		      PLL0_HSDIV_CBASS_STBY_DIV);

	for (i = 0U; i < STBY_DDR_CTL_COUNT; i++) {
		mmio_write_32(stby_ddr_ctl[i].addr, stby_ddr_ctl[i].val);
	}
}

/* Restore everything changed by stby_apply_*() for @mode */
static void stby_restore_state(uint32_t mode)
{
	unsigned int i;

	mmio_write_32(WKUP_CTRL_MMR_CFG5_CLKGATE_CTRL0, saved.clkgate);

	if (mode == AM62L_STANDBY_MODE_LOW_POWER) {
		for (i = 0U; i < STBY_DDR_CTL_COUNT; i++) {
			mmio_write_32(stby_ddr_ctl[i].addr, saved.ddr_ctl[i]);
		}
		mmio_write_32(MAIN_PLL0_HSDIV_CTRL(PLL0_HSDIV_CBASS),
			      saved.pll0_hsdiv_cbass);
	}

	mmio_write_32(MAIN_PLL0_HSDIV_CTRL(PLL0_HSDIV_TRACE),
		      saved.pll0_hsdiv_trace);
	mmio_write_32(MAIN_PLL8_CTRL, saved.pll8_ctrl);

	for (i = 0U; i < STBY_LPSC_COUNT; i++) {
		if (saved.lpsc[i] == PSC_MD_ENABLE) {
			(void)set_main_psc_state(stby_lpsc[i].pd_id,
						 stby_lpsc[i].lpsc_id,
						 PSC_PD_ON, PSC_MD_ENABLE);
		}
	}
}

void am62l_enter_standby(uint32_t core, uint32_t standby_mode)
{
	uint32_t other_mode;

	assert(core < PLATFORM_CORE_COUNT);
	assert((standby_mode == AM62L_STANDBY_MODE_LOW_LATENCY) ||
	       (standby_mode == AM62L_STANDBY_MODE_LOW_POWER));

	spin_lock(&stby_lock);

	other_mode = core_mode[other_core(core)];

	/* First core in: capture the state to be restored on exit */
	if (other_mode == AM62L_STANDBY_MODE_NONE) {
		stby_save_state();
	}

	core_mode[core] = standby_mode;

	/* Only reprogram the SoC if this core asks for more than is active */
	if (standby_mode > other_mode) {
		if (standby_mode == AM62L_STANDBY_MODE_LOW_POWER) {
			stby_apply_low_power();
		} else {
			stby_apply_low_latency();
		}
	}

	spin_unlock(&stby_lock);

	/* Let a pending IRQ/FIQ wake the core from the caller's WFI */
	core_scr[core] = read_scr_el3();
	write_scr_el3(core_scr[core] | SCR_IRQ_BIT | SCR_FIQ_BIT);
	isb();
	dsb();
}

void am62l_exit_standby(uint32_t core)
{
	uint32_t mode;

	assert(core < PLATFORM_CORE_COUNT);

	write_scr_el3(core_scr[core]);
	isb();

	spin_lock(&stby_lock);

	mode = core_mode[core];

	/*
	 * Restore only when this core holds the deepest active mode. Cores
	 * in a shallower or equal mode leave the SoC configuration to the
	 * other core, which is still idle in the same or a deeper mode.
	 */
	if (mode > core_mode[other_core(core)]) {
		stby_restore_state(mode);
		core_mode[other_core(core)] = AM62L_STANDBY_MODE_NONE;
	}

	core_mode[core] = AM62L_STANDBY_MODE_NONE;

	spin_unlock(&stby_lock);
}
