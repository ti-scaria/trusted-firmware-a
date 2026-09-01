/*
 * Copyright (C) 2024-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>

#include <lib/mmio.h>
#include <lib/mmio_poll.h>
#include <plat/common/platform.h>
#include <ti_psc.h>

#include <lpm_psc_raw.h>

/*
 * Register fields per AM62L TRM
 * Section 14.2.2.1: Power and Sleep Controller (PSC) Registers
 */
#define MDCTL_STATE_MASK	GENMASK(4, 0)
#define MDCTL_FORCE		BIT(31)
#define PDCTL_FORCE		BIT(31)

/*
 * Maximum number of 1 us poll iterations to wait for a PSC transition.
 * Chosen to be long enough for the slowest expected transition.
 */
#define PSC_TRANSITION_TIMEOUT		10000U

int32_t k3low_psc_raw_pd_wait(uint32_t psc_base, uint8_t pd)
{
	uint32_t reg_val;

	return mmio_read_32_poll_timeout(psc_base + PSC_PTSTAT, reg_val,
					 (reg_val & BIT(pd)) == 0U,
					 PSC_TRANSITION_TIMEOUT);
}

void k3low_psc_raw_pd_initiate(uint32_t psc_base, uint8_t pd)
{
	mmio_write_32(psc_base + PSC_PTCMD, BIT(pd));
}

void k3low_psc_raw_pd_set_state(uint32_t psc_base, uint8_t pd,
				uint32_t state, bool force)
{
	uint32_t pdctl;

	pdctl = mmio_read_32(psc_base + psc_reg(PSC_PDCTL_BASE, pd));

	pdctl &= ~PDCTL_STATE_MASK;
	pdctl |= state;

	if (force) {
		pdctl |= PDCTL_FORCE;
	} else {
		pdctl &= ~PDCTL_FORCE;
	}

	mmio_write_32(psc_base + psc_reg(PSC_PDCTL_BASE, pd), pdctl);
}

void k3low_psc_raw_lpsc_set_state(uint32_t psc_base, uint8_t lpsc,
				  uint32_t state, bool force)
{
	uint32_t mdctl;

	mdctl = mmio_read_32(psc_base + psc_reg(PSC_MDCTL_BASE, lpsc));

	mdctl &= ~MDCTL_STATE_MASK;
	mdctl |= state;

	if (force) {
		mdctl |= MDCTL_FORCE;
	} else {
		mdctl &= ~MDCTL_FORCE;
	}

	mmio_write_32(psc_base + psc_reg(PSC_MDCTL_BASE, lpsc), mdctl);
}

/*
 * Read the current LPSC state from MDSTAT.
 *
 * Returns the lower 6-bit state field.
 */
uint8_t k3low_psc_raw_lpsc_get_state(uint32_t psc_base, uint8_t lpsc)
{
	return (uint8_t)(MDSTAT_STATE_MASK &
			 mmio_read_32(psc_base + psc_reg(PSC_MDSTAT_BASE, lpsc)));
}
