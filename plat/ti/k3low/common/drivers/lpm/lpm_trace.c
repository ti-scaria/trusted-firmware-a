/*
 * Copyright (C) 2024-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <plat/common/platform.h>

#include <lpm_trace.h>

#define TRACE_HEX_DIGITS	8U /* 32 bits value */
#define TRACE_NIBBLE_BITS	4U
#define TRACE_NIBBLE_MASK	0xFU

extern int console_16550_core_putc(int c, uintptr_t base_addr);

/*
 * Write a 32-bit value to the debug UART as a hex trace value, e.g.
 * "0x1A2B\r\n". Output most significant first, with no leading zeros.
 */
void k3low_lpm_trace_debug(uint32_t value)
{
	int32_t i;
	bool started = false;
	uint32_t nibble;
	uint8_t hex_char;

	/* Output "0x" prefix */
	console_16550_core_putc((int)'0', (uintptr_t)K3LOW_WKUP_UART_BASE);
	console_16550_core_putc((int)'x', (uintptr_t)K3LOW_WKUP_UART_BASE);

	for (i = (int32_t)TRACE_HEX_DIGITS - 1; i >= 0; i--) {
		nibble = (value >> ((uint32_t)i * TRACE_NIBBLE_BITS)) &
			 TRACE_NIBBLE_MASK;
		/*
		 * Leading zeroes are skipped until the first non-zero nibble is seen;
		 * Last nibble is always emitted.
		 */
		if ((nibble != 0U) || (started == true) || (i == 0)) {
			if (nibble < 10U) {
				hex_char = (uint8_t)(nibble + (uint8_t)'0');
			} else {
				hex_char = (uint8_t)((nibble - 10U) + (uint8_t)'A');
			}

			console_16550_core_putc((int)hex_char,
						(uintptr_t)K3LOW_WKUP_UART_BASE);
			started = true;
		}
	}

	/* Carriage return for terminals that require it. */
	console_16550_core_putc((int)'\r', (uintptr_t)K3LOW_WKUP_UART_BASE);
	/* Move cursor to new line. */
	console_16550_core_putc((int)'\n', (uintptr_t)K3LOW_WKUP_UART_BASE);
}
