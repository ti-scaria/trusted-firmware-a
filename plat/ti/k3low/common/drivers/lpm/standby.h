/*
 * Copyright (c) 2026, Texas Instruments Inc. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

/*
 * AM62L Low Power Management - CPU standby modes.
 *
 * Standby keeps DRAM and the A53 context alive and relies on WFI. To save
 * additional power while both cores are idle, a few clocks and peripherals
 * are gated or slowed down and restored on exit.
 */

#ifndef AM62L_LPM_STANDBY_H
#define AM62L_LPM_STANDBY_H

#include <stdint.h>

/* Standby modes, ordered by increasing power saving */
#define AM62L_STANDBY_MODE_NONE		0U
#define AM62L_STANDBY_MODE_LOW_LATENCY	1U
#define AM62L_STANDBY_MODE_LOW_POWER	2U

/*
 * Register the calling core as idle in the given standby mode and, if it
 * is the first core to enter or requests a deeper mode than the other core,
 * program the SoC for that mode. Routes IRQ/FIQ to EL3 so that the
 * following WFI is woken by a pending interrupt.
 *
 * Must be called with the MMU and data cache enabled.
 */
void am62l_enter_standby(uint32_t core, uint32_t standby_mode);

/*
 * Undo am62l_enter_standby() for the calling core. The SoC configuration
 * is restored once the core that requested the deepest mode wakes up.
 */
void am62l_exit_standby(uint32_t core);

#endif /* AM62L_LPM_STANDBY_H */
