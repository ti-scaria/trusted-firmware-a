/*
 * Copyright (C) 2024-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef LPM_TRACE_H
#define LPM_TRACE_H

#include <common/debug.h>
#include <plat/common/platform.h>

/*
 * Output a uint32_t trace value to the configured trace destinations.
 *
 * value: trace value to output.
 */
void k3low_lpm_trace_debug(uint32_t value);

#define TRACE_PM_ACTION_LPM_SEQ_SHIFT		8U
#define TRACE_DEBUG_CHANNEL_LPM			5U
#define TRACE_DEBUG_DOMAIN_SHIFT		29U
#define TRACE_PM_ACTION_LPM_SEQUENCE		0x30U
#define TRACE_DEBUG_ACTION_SHIFT		22U
#define TRACE_PM_ACTION_FAIL			0x40U

/* LPM sequence trace step values */
#define LPM_SEQ_SECONDARY_CORE_DOWN		0x1U
#define LPM_SEQ_TIFS_WFI_WAIT			0x2U
#define LPM_SEQ_DDR_SELF_REFRESH		0x3U
#define LPM_SEQ_DDR_LPSC_DISABLE		0x4U
#define LPM_SEQ_SAVE_MAIN_PLL			0x5U
#define LPM_SEQ_DISABLE_MAIN_PLL		0x6U
#define LPM_SEQ_PMIC_CONFIG			0x7U
#define LPM_SEQ_USB_LPSC_DISABLE		0x8U
#define LPM_SEQ_SAVE_DDR_REGS			0x9U
#define LPM_SEQ_BEFORE_WFI			0xAU
#define LPM_SEQ_RESTORE_MAIN_PLL		0xBU
#define LPM_SEQ_ENABLE_DDR_LPSC			0xCU
#define LPM_SEQ_RESTORE_DDR_REGS		0xDU
#define LPM_SEQ_ENABLE_USB_LPSC			0xEU
#define LPM_SEQ_MAILBOX_SEND			0xFU
#define LPM_SEQ_AFTER_WFI_RESUME		0x10U
#define LPM_SEQ_UNEXPECTED_WFI_RETURN		0xF0U
#define LPM_SEQ_INVALID_MODE			0xF1U
#define LPM_SEQ_ABORT				0xF5U

#define LPM_TRACE_BASE \
	(TRACE_DEBUG_CHANNEL_LPM << TRACE_DEBUG_DOMAIN_SHIFT)

#define LPM_TRACE_SEQ_ACTION \
	(((uint32_t)TRACE_PM_ACTION_LPM_SEQUENCE) << TRACE_DEBUG_ACTION_SHIFT)

#define LPM_TRACE_SEQ_FAIL_ACTION \
	((((uint32_t)TRACE_PM_ACTION_LPM_SEQUENCE | TRACE_PM_ACTION_FAIL)) << \
	 TRACE_DEBUG_ACTION_SHIFT)

#define LPM_TRACE_STEP(step) \
	(((uint32_t)(step)) << TRACE_PM_ACTION_LPM_SEQ_SHIFT)

#if LOG_LEVEL >= LOG_LEVEL_INFO
#define LPM_SEQ_TRACE(step) \
	k3low_lpm_trace_debug(LPM_TRACE_BASE | LPM_TRACE_SEQ_ACTION | \
			      LPM_TRACE_STEP(step) | (0U))

#define LPM_SEQ_TRACE_VAL(step, val) \
	k3low_lpm_trace_debug(LPM_TRACE_BASE | LPM_TRACE_SEQ_ACTION | \
			      LPM_TRACE_STEP(step) | (val))
#else
#define LPM_SEQ_TRACE(step)
#define LPM_SEQ_TRACE_VAL(step, val)
#endif

#if LOG_LEVEL >= LOG_LEVEL_ERROR
#define LPM_SEQ_TRACE_FAIL(step) \
	k3low_lpm_trace_debug(LPM_TRACE_BASE | LPM_TRACE_SEQ_FAIL_ACTION | \
			      LPM_TRACE_STEP(step) | (0U))
#else
#define LPM_SEQ_TRACE_FAIL(step)
#endif

#endif /* LPM_TRACE_H */
