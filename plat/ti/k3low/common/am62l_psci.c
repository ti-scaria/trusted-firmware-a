/*
 * Copyright (C) 2025-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <assert.h>
#include <stdbool.h>

#include <arch_helpers.h>
#include <common/debug.h>
#include <drivers/arm/gicv3.h>
#include <drivers/delay_timer.h>
#include <lib/cassert.h>
#include <lib/el3_runtime/cpu_data.h>
#include <lib/mmio.h>
#include <lib/mmio_poll.h>
#include <lib/psci/psci.h>
#include <lib/spinlock.h>
#include <plat/common/platform.h>
#include <ti_clk.h>
#include <ti_device_pm.h>
#include <ti_sci.h>
#include <ti_sci_protocol.h>

#include <firewall.h>
#include <k3_console.h>
#include <k3_gicv3.h>
#include <k3_lpm_ctrl.h>
#include <platform_def.h>
#include <standby.h>
#include <ti_devices.h>
#include <ti_plat_scmi_def.h>
#include <ti_psc.h>

/* Standby state identifiers passed from kernel via PSCI cpu_suspend */
#define STANDBY_LOW_LATENCY	0x1000021U  /* Low latency standby */
#define STANDBY_LOW_POWER	0x1000031U  /* Low power standby */

/* LPM state identifiers passed from kernel via PSCI cpu_suspend */
#define LPM_PSTATE_DSS_DEEPSLEEP		0x2012236U  /* DeepSleep with DSS system ON */
#define LPM_PSTATE_DEEPSLEEP			0x2012235U  /* Shallow, more wakeup sources */
#define LPM_PSTATE_RTC_DDR			0x2012234U  /* Deep, RTC wakeup only */
#define LPM_PSTATE_SECONDARY_CPU_SUSPEND	0x0012233U  /* Non-primary CPU suspend marker */

/* s2idle parks and resumes exactly one secondary core (core 1) */
CASSERT(PLATFORM_CORE_COUNT == 2U, am62l_s2idle_requires_two_cores);

#define SECONDARY_CORE		1U
#define PSC_CORE_1_MDSTAT	(0x8A4U)
#define CORE_OFF_POLL_TIMEOUT	100000U
#define RTC_WAKEUP_IRQN		60U

uintptr_t am62l_sec_entrypoint;
uintptr_t am62l_sec_entrypoint_glob;
void  __aligned(16) jump_to_atf_func(void *unused);

/*
 * s2idle state shared between the cores.
 *
 * The first core suspends through CPU_SUSPEND and only sets its in_s2idle
 * entry. The LPM mode is selected by the core that makes the system level
 * suspend call, which sets am62l_lpm_state. Until that happens the suspend
 * of the other core is denied in pwr_domain_validate_suspend(), and both
 * cores can proceed once am62l_lpm_state is valid.
 *
 * in_s2idle[] and am62l_lpm_state are protected by am62l_lpm_lock.
 */
static bool in_s2idle[PLATFORM_CORE_COUNT];
static uint32_t am62l_lpm_state = TI_K3_SLEEP_MODE_INVALID;
static spinlock_t am62l_lpm_lock;

/* Standby mode requested by each core, set only by the core itself */
static uint32_t am62l_standby_state[PLATFORM_CORE_COUNT];

static void am62l_cpu_standby(plat_local_state_t cpu_state)
{
	u_register_t scr;

	/* cpu_state is provided by the PSCI framework but this
	 * implementation only needs WFI regardless of the requested state. */
	(void)cpu_state;

	scr = read_scr_el3();
	/* Enable the Non secure interrupt to wake the CPU */
	write_scr_el3(scr | SCR_IRQ_BIT | SCR_FIQ_BIT);
	isb();
	/* dsb is good practice before using wfi to enter low power states */
	dsb();
	/* Enter standby state */
	wfi();
	/* Restore SCR */
	write_scr_el3(scr);
}

static int am62l_pwr_domain_on(u_register_t mpidr)
{
	int32_t core, ret;
	uint8_t proc_id;

	core = plat_core_pos_by_mpidr(mpidr);
	if (core < 0) {
		ERROR("Could not get target core id: %d\n", core);
		return PSCI_E_INTERN_FAIL;
	}

	proc_id = (uint8_t)(PLAT_PROC_START_ID + (uint32_t)core);

	ret = ti_sci_proc_request(proc_id);
	if (ret != 0) {
		ERROR("Request for processor ID 0x%x failed: %d\n",
				proc_id, ret);
		return PSCI_E_INTERN_FAIL;
	}

	ret = ti_sci_proc_set_boot_cfg(proc_id, am62l_sec_entrypoint, 0, 0);
	if (ret != 0) {
		ERROR("Request to set core boot address failed: %d\n", ret);
		return PSCI_E_INTERN_FAIL;
	}

	/* sanity check these are off before starting a core */
	ret = ti_sci_proc_set_boot_ctrl(proc_id,
			0, PROC_BOOT_CTRL_FLAG_ARMV8_L2FLUSHREQ |
			PROC_BOOT_CTRL_FLAG_ARMV8_AINACTS |
			PROC_BOOT_CTRL_FLAG_ARMV8_ACINACTM);
	if (ret != 0) {
		ERROR("Request to clear boot config failed: %d\n", ret);
		return PSCI_E_INTERN_FAIL;
	}

	/* Power up device and enable clocks */
	ti_device_id_enable_clocks(AM62LX_DEV_A53_0 + core);
	ti_device_id_power_up(AM62LX_DEV_A53_0 + core);

	return PSCI_E_SUCCESS;
}

static int am62l_pwr_domain_off_early(const psci_power_state_t *target_state)
{
	int32_t core;

	/* At very least the local core should be powering down */
	assert(((target_state)->pwr_domain_state[MPIDR_AFFLVL0]) == PLAT_MAX_OFF_STATE);

	core = plat_my_core_pos();

	/*
	 * Disable clocks while cache coherency is still active.
	 * This allows atomic clock reference counting to work correctly.
	 *
	 * Clock operations use atomic instructions to safely handle concurrent
	 * access from multiple cores. These atomic instructions require cache
	 * coherency to function properly. The PSCI flow disables cache coherency
	 * between pwr_domain_off() and pwr_domain_pwr_down(), so we must complete all
	 * clock operations here in the early hook where atomic instructions still work.
	 */
	ti_device_id_disable_clocks(AM62LX_DEV_A53_0 + core);

	return PSCI_E_SUCCESS;
}

static void am62l_pwr_domain_off(const psci_power_state_t *target_state)
{
	/* At very least the local core should be powering down */
	assert(((target_state)->pwr_domain_state[MPIDR_AFFLVL0]) == PLAT_MAX_OFF_STATE);

	/* Prevent interrupts from spuriously waking up this cpu */
	k3_gic_cpuif_disable();
}

static void am62l_pwr_down_domain(const psci_power_state_t *target_state)
{
	int32_t core;

	core = plat_my_core_pos();

	/* System Suspend */
	if ((core == 0) && (am62l_lpm_state != TI_K3_SLEEP_MODE_INVALID)) {
		k3low_suspend_to_ram(am62l_lpm_state);
	} else {
		VERBOSE("%s: A53 CORE %d: OFF\n", __func__, core);
		/*
		 * Clocks already disabled in pwr_domain_off_early().
		 * Only perform power domain operations here.
		 */
		ti_device_id_power_down(AM62LX_DEV_A53_0 + core);
	}
}

void am62l_pwr_domain_on_finish(const psci_power_state_t *target_state)
{
	k3_gic_pcpu_init();
	k3_gic_cpuif_enable();
}

static void __dead2 am62l_system_off(void)
{
	VERBOSE("%s: Initiating system poweroff sequence\n", __func__);

	/* Notify TIFS to prepare for poweroff */
	ti_sci_prepare_sleep(TI_K3_SLEEP_MODE_RTC_ONLY, 0U, 0U);

	/* Enter poweroff by configuring PMIC control register */
	mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE + PMCTRL_SYS, PMCTRL_SYS_PMIC_DISABLED);
	dsb();
	isb();

	VERBOSE("%s: PMIC control configured, waiting for poweroff\n", __func__);

	wfi();

	/* Cannot safely recover */
	panic();
}

static void am62l_system_reset(void)
{
	mmio_write_32(WKUP_CTRL_MMR0_BASE + WKUP_CTRL_MMR0_DEVICE_RESET_OFFSET,
		      0x6);

	/* Wait for reset to complete for 500ms before printing error */
	mdelay(500);

	/* Ideally we should not reach here */
	ERROR("%s: Failed to reset device\n", __func__);
}

static int am62l_validate_power_state(unsigned int power_state,
				   psci_power_state_t *req_state)
{
	unsigned int pwr_lvl = psci_get_pstate_pwrlvl(power_state);
	unsigned int pstate = psci_get_pstate_type(power_state);
	unsigned int core = plat_my_core_pos();
	uint32_t lpm_state = TI_K3_SLEEP_MODE_INVALID;
	uint32_t standby_state = AM62L_STANDBY_MODE_NONE;
	plat_local_state_t local_state;
	unsigned int i;

	if (pwr_lvl > PLAT_MAX_PWR_LVL) {
		return PSCI_E_INVALID_PARAMS;
	}

	/* Decode and validate the request before any state is modified */
	if (pstate == PSTATE_TYPE_STANDBY) {
		switch (power_state) {
		case STANDBY_LOW_LATENCY:
			INFO("%s: (core %u): Low Latency standby: 0x%x\n", __func__, core, power_state);
			standby_state = AM62L_STANDBY_MODE_LOW_LATENCY;
			break;
		case STANDBY_LOW_POWER:
			INFO("%s: (core %u): Low Power standby: 0x%x\n", __func__, core, power_state);
			standby_state = AM62L_STANDBY_MODE_LOW_POWER;
			break;
		default:
			ERROR("%s: (core %u): invalid standby state 0x%x\n", __func__, core, power_state);
			return PSCI_E_INVALID_PARAMS;
		}
		local_state = PLAT_MAX_RET_STATE;
	} else {
		switch (power_state) {
		case LPM_PSTATE_DSS_DEEPSLEEP:
			INFO("%s: (core %u): DSS Deep Sleep: 0x%x\n", __func__, core, power_state);
			lpm_state = TI_K3_SLEEP_MODE_DSS_PLUS_DEEP_SLEEP;
			break;
		case LPM_PSTATE_DEEPSLEEP:
			INFO("%s: (core %u): Deep Sleep: 0x%x\n", __func__, core, power_state);
			lpm_state = TI_K3_SLEEP_MODE_DEEP_SLEEP;
			break;
		case LPM_PSTATE_RTC_DDR:
			INFO("%s: (core %u): RTC+DDR: 0x%x\n", __func__, core, power_state);
			lpm_state = TI_K3_SLEEP_MODE_RTC_PLUS_DDR;
			break;
		case LPM_PSTATE_SECONDARY_CPU_SUSPEND:
			INFO("%s: (core %u): Secondary CPU validate: 0x%x\n", __func__, core, power_state);
			break;
		default:
			ERROR("%s: (core %u): invalid power state 0x%x\n", __func__, core, power_state);
			return PSCI_E_INVALID_PARAMS;
		}
		local_state = PLAT_MAX_OFF_STATE;
	}

	for (i = MPIDR_AFFLVL0; i <= pwr_lvl; i++) {
		req_state->pwr_domain_state[i] = local_state;
	}

	if (pstate == PSTATE_TYPE_STANDBY) {
		am62l_standby_state[core] = standby_state;
	} else {
		spin_lock(&am62l_lpm_lock);
		in_s2idle[core] = true;
		if (lpm_state != TI_K3_SLEEP_MODE_INVALID) {
			am62l_lpm_state = lpm_state;
		}
		spin_unlock(&am62l_lpm_lock);
	}
#if PSCI_OS_INIT_MODE
	req_state->last_at_pwrlvl = pwr_lvl;
#endif
	return PSCI_E_SUCCESS;
}

static int am62l_pwr_domain_validate_suspend(const psci_power_state_t *target_state)
{
	uint32_t core = plat_my_core_pos();
	int ret = PSCI_E_SUCCESS;

	spin_lock(&am62l_lpm_lock);
	if (in_s2idle[core] && (am62l_lpm_state == TI_K3_SLEEP_MODE_INVALID)) {
		/* LPM mode not selected yet: deny, the OS will retry */
		in_s2idle[core] = false;
		ret = PSCI_E_DENIED;
	}
	spin_unlock(&am62l_lpm_lock);

	return ret;
}

static void am62l_pwr_domain_suspend(const psci_power_state_t *target_state)
{
	const uint64_t context_save_addr = TIFS_LPM_SAVE_CTX;
	uint32_t core;
	uint32_t proc_id;
	uint32_t core_1_mdstat;
	int ret = 0;

	core = plat_my_core_pos();

	assert(core < PLATFORM_CORE_COUNT);

	proc_id = PLAT_PROC_START_ID + core;

	if (target_state->pwr_domain_state[MPIDR_AFFLVL0] == PLAT_MAX_RET_STATE) {
		am62l_enter_standby(core, am62l_standby_state[core]);
		return;
	}

	if (core != 0U) {
		INFO("\n%s: A53 CORE: %u suspend\n", __func__, core);
		ti_device_id_disable_clocks(AM62LX_DEV_A53_0 + core);
		k3_gic_cpuif_disable();
		return;
	}

	ret = mmio_read_32_poll_timeout(K3_MAIN_PSC_BASE + PSC_CORE_1_MDSTAT,
					core_1_mdstat,
					(core_1_mdstat & MDSTAT_STATE_MASK) == MDSTAT_STATE_SWRSTDISABLE,
					CORE_OFF_POLL_TIMEOUT);
	if (ret != 0) {
		/* Suspending with core 1 still running is not recoverable */
		ERROR("%s: timeout waiting for core 1\n", __func__);
		panic();
	}

	spin_lock(&am62l_lpm_lock);
	if (in_s2idle[core]) {
		k3_gic_its_save();
		INFO("%s: mode = %u\n", __func__, am62l_lpm_state);
	} else {
		am62l_lpm_state = TI_K3_SLEEP_MODE_DEEP_SLEEP;
	}
	spin_unlock(&am62l_lpm_lock);

	/* Prevent interrupts from spuriously waking up this cpu */
	k3_gic_cpuif_disable();
	k3_gic_save_context();
	ti_clks_suspend();
	VERBOSE("Started Suspend Sequence in TF-A\n");
	/* Isolate the I/Os to allow I/O Daisy chain wakeup */
	k3low_lpm_set_io_isolation();
	k3low_lpm_config_magic_words(am62l_lpm_state);
	ti_sci_prepare_sleep(am62l_lpm_state, context_save_addr, 0U);
	VERBOSE("Sent prepare message\n");
	k3low_enable_wake_sources();
	ti_sci_enter_sleep(proc_id, am62l_lpm_state, am62l_sec_entrypoint);
	VERBOSE("Sent enter sleep message\n");
}

static void am62l_pwr_domain_suspend_finish(const psci_power_state_t *target_state)
{
	bool s2idle, core1_s2idle;
	uint32_t core;
	core = plat_my_core_pos();

	assert(core < PLATFORM_CORE_COUNT);

	if (target_state->pwr_domain_state[MPIDR_AFFLVL0] == PLAT_MAX_RET_STATE) {
		am62l_exit_standby(core);
		return;
	}

	if (core == SECONDARY_CORE) {
		/*
		 * Secondary core (core 1) resume synchronization:
		 *
		 * During s2idle resume, if core 1 returns
		 * to the kernel before core 0 has fully completed
		 * its resume sequence, the kernel may incorrectly
		 * put core 1 back to sleep, causing a deadlock.
		 *
		 * Core 1 waits here in EL3 via WFI until
		 * an IPI (SGI) arrives from the kernel, signaling
		 * that core 0's resume is complete.
		 */
		u_register_t scr;

		/* Restore per-CPU GIC redistributor and CPU interface */
		gicv3_cpuif_enable(core);

		/* Enable Group 1 NS interrupts at the CPU interface */
		write_icc_igrpen1_el3(read_icc_igrpen1_el3() |
				IGRPEN1_EL3_ENABLE_G1NS_BIT);
		isb();

		/*
		 * Route IRQ and FIQ to EL3 so the pending NS SGI
		 * generates a physical WFI wake-up event.
		 */
		scr = read_scr_el3();
		write_scr_el3(scr | SCR_IRQ_BIT | SCR_FIQ_BIT);
		isb();
		dsb();

		/* Wait for IPI from kernel */
		wfi();

		/* Restore SCR_EL3 to original value */
		write_scr_el3(scr);
		isb();

		spin_lock(&am62l_lpm_lock);
		in_s2idle[core] = false;
		spin_unlock(&am62l_lpm_lock);

		INFO("Core 1 resumed\n");
		return;
	}

	/* Update firewall configurations before releasing IO isolation */
	update_fwl_configs();
	/* Remove the I/O isolation */
	k3low_lpm_unset_io_isolation();
	/* Initialize the console to provide early debug support */
	k3_console_setup();
	k3low_disable_wake_sources();
	k3_gic_restore_context();
	k3_gic_cpuif_enable();
	ti_init_scmi_server();
	/* Re-copy LPM stub so the next suspend has a valid entry point */
	k3low_lpm_stub_copy_to_sram();
	ti_clks_resume();

	spin_lock(&am62l_lpm_lock);
	s2idle = in_s2idle[core];
	core1_s2idle = in_s2idle[SECONDARY_CORE];
	spin_unlock(&am62l_lpm_lock);

	if (s2idle) {
		gicv3_set_spi_routing(RTC_WAKEUP_IRQN, GICV3_IRM_ANY, 0U);
		gicv3_enable_interrupt(RTC_WAKEUP_IRQN, 0U);
		write_icc_igrpen1_el3(read_icc_igrpen1_el3() |
				IGRPEN1_EL3_ENABLE_G1NS_BIT);
		gicv3_set_interrupt_pending(RTC_WAKEUP_IRQN, 0U);
		k3_gic_its_restore();
		/* Resume core-1 if it was in s2idle */
		if (core1_s2idle) {
			am62l_pwr_domain_on(SECONDARY_CORE);
		}
	}

	/*
	 * Reset synchronization variables for next suspend cycle.
	 */
	spin_lock(&am62l_lpm_lock);
	am62l_lpm_state = TI_K3_SLEEP_MODE_INVALID;
	in_s2idle[core] = false;
	spin_unlock(&am62l_lpm_lock);
}

static void am62l_get_sys_suspend_power_state(psci_power_state_t *req_state)
{
	unsigned int i;

	/* System suspend */
	for (i = MPIDR_AFFLVL0; i <= PLAT_MAX_PWR_LVL; i++) {
		req_state->pwr_domain_state[i] = PLAT_MAX_OFF_STATE;
	}
}

static plat_psci_ops_t am62l_plat_psci_ops = {
	.cpu_standby = am62l_cpu_standby,
	.pwr_domain_on = am62l_pwr_domain_on,
	.pwr_domain_off_early = am62l_pwr_domain_off_early,
	.pwr_domain_off = am62l_pwr_domain_off,
	.pwr_domain_pwr_down = am62l_pwr_down_domain,
	.pwr_domain_on_finish = am62l_pwr_domain_on_finish,
	.system_reset = am62l_system_reset,
	.system_off = am62l_system_off,
	.pwr_domain_suspend = am62l_pwr_domain_suspend,
	.pwr_domain_suspend_finish = am62l_pwr_domain_suspend_finish,
	.get_sys_suspend_power_state = am62l_get_sys_suspend_power_state,
	.validate_power_state = am62l_validate_power_state,
	.pwr_domain_validate_suspend = am62l_pwr_domain_validate_suspend,
};

void  __aligned(16) jump_to_atf_func(void *unused)
{
	/*
	 * MISRA Deviation observed:
	 * Rule 11.1 (MISRA C:2012) Prohibits conversion performed between a
	 * pointer to a function and another incompatible type.
	 * This conversion is required for handling secure boot entry points.
	 * The conversion is safe as the address is verified before execution.
	 */
	void (*bl31_loc_warm_entry)(void) = (void *)am62l_sec_entrypoint_glob;

	bl31_loc_warm_entry();
}

int plat_setup_psci_ops(uintptr_t sec_entrypoint,
			const plat_psci_ops_t **psci_ops)
{
	am62l_sec_entrypoint_glob = sec_entrypoint;
	/* Note that boot vector reg in sec mmr requires 16B aligned start address */
	am62l_sec_entrypoint = (uint64_t)(void *)&jump_to_atf_func;
	VERBOSE("am62l_sec_entrypoint = 0x%lx\n", am62l_sec_entrypoint);

	*psci_ops = &am62l_plat_psci_ops;

	return 0;
}
