/*
 * Copyright (C) 2024-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <bl31/bl31.h>
#include <common/debug.h>
#include <lib/mmio.h>
#include <lib/mmio_poll.h>
#include <lib/stack_utils.h>
#include <plat/common/platform.h>
#include <ti_sci.h>

#include <board_def.h>
#include <k3_lpm_ctrl.h>

#define WKUP0_EN				(0x4030U)
#define WKUP0_EN_ALL_SOURCES			(0x7FFFFU)
#define WKUP0_SRC				(0x4040U)
#define WKUP_CTRL_PMCTRL_IO_0			(0x84U)
#define WKUP_CTRL_PMCTRL_IO_1			(0x88U)
#define WKUP_CTRL_DEEPSLEEP_CTRL		(0x160U)

#define WKUP_CTRL_DEEPSLEEP_CTRL_ENABLE_IO	(0x101U)
#define WKUP_CTRL_DEEPSLEEP_CTRL_DISABLE_IO	0U
#define WKUP_CTRL_PMCTRL_IO_ISOCLK_OVRD		BIT(0)
#define WKUP_CTRL_PMCTRL_IO_ISOOVR_EXTEND	BIT(4)
#define WKUP_CTRL_PMCTRL_IO_ISO_BYPASS		BIT(6)
#define WKUP_CTRL_PMCTRL_IO_WUCLK_CTRL		BIT(8)
#define WKUP_CTRL_PMCTRL_IO_IO_ISO_STATUS	BIT(25)
#define WKUP_CTRL_PMCTRL_IO_GLOBAL_WUEN		BIT(16)
#define WKUP_CTRL_PMCTRL_IO_IO_ISO_CTRL		BIT(24)
#define WKUP_CTRL_PMCTRL_IO_WRITE_MASK		\
	(WKUP_CTRL_PMCTRL_IO_ISOCLK_OVRD	\
	 | WKUP_CTRL_PMCTRL_IO_ISOOVR_EXTEND	\
	 | WKUP_CTRL_PMCTRL_IO_ISO_BYPASS	\
	 | WKUP_CTRL_PMCTRL_IO_WUCLK_CTRL	\
	 | WKUP_CTRL_PMCTRL_IO_GLOBAL_WUEN	\
	 | WKUP_CTRL_PMCTRL_IO_IO_ISO_CTRL)
#define WKUP_CTRL_PMCTRL_IO_ISO_STATUS_TIMEOUT	(1000U) /* 1ms */

#define SCTLR_EL3_M_BIT		((uint32_t)1U << 0)

/*
 * Symbols injected by objcopy -I binary when lpm_stub.bin is embedded into
 * BL31.
 */
extern const uint8_t _binary_lpm_stub_bin_start[];
extern const uint8_t _binary_lpm_stub_bin_end[];

void k3low_enable_wake_sources(void)
{
	mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP0_EN,
			WKUP0_EN_ALL_SOURCES);
}

void k3low_disable_wake_sources(void)
{
	uint32_t wake_up_src;

	wake_up_src = mmio_read_32(WKUP_CTRL_MMR_SEC_5_BASE +
				   WKUP0_SRC);
	mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP0_EN, 0x00U);
	mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP0_SRC,
		      wake_up_src);
}

void k3low_lpm_config_magic_words(uint32_t mode)
{
	if (mode == TI_K3_SLEEP_MODE_RTC_PLUS_DDR) {
		mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE +
			      CANUART_WAKE_OFF_MODE,
			      RTC_ONLY_PLUS_DDR_MAGIC_WORD);
	} else {
		mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE +
			      CANUART_WAKE_OFF_MODE,
			      DEEP_SLEEP_MAGIC_WORD);
	}
}

int32_t k3low_lpm_set_io_isolation(void)
{
	uint32_t reg;
	int32_t ret;

	mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE +
		      WKUP_CTRL_DEEPSLEEP_CTRL,
		      WKUP_CTRL_DEEPSLEEP_CTRL_ENABLE_IO);

	/* Set global wuen */
	mmio_setbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_0,
		      WKUP_CTRL_PMCTRL_IO_GLOBAL_WUEN);
	mmio_setbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_1,
		      WKUP_CTRL_PMCTRL_IO_GLOBAL_WUEN);

	/* Set global isoin */
	mmio_setbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_0,
		      WKUP_CTRL_PMCTRL_IO_IO_ISO_CTRL);
	mmio_setbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_1,
		      WKUP_CTRL_PMCTRL_IO_IO_ISO_CTRL);

	/* Wait for IO isolation status on PMCTRL_IO_0 */
	ret = mmio_read_32_poll_timeout(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_0,
					reg,
					(reg & WKUP_CTRL_PMCTRL_IO_IO_ISO_STATUS) ==
					 WKUP_CTRL_PMCTRL_IO_IO_ISO_STATUS,
					WKUP_CTRL_PMCTRL_IO_ISO_STATUS_TIMEOUT);
	if (ret != 0) {
		return ret;
	}

	/* Wait for IO isolation status on PMCTRL_IO_1 */
	ret = mmio_read_32_poll_timeout(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_1,
					reg,
					(reg & WKUP_CTRL_PMCTRL_IO_IO_ISO_STATUS) ==
					 WKUP_CTRL_PMCTRL_IO_IO_ISO_STATUS,
					WKUP_CTRL_PMCTRL_IO_ISO_STATUS_TIMEOUT);
	if (ret != 0) {
		return ret;
	}

	return 0;
}

void k3low_lpm_unset_io_isolation(void)
{
	/* Clear global wuen */
	mmio_clrbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_0,
		       (WKUP_CTRL_PMCTRL_IO_GLOBAL_WUEN));
	mmio_clrbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_1,
		       (WKUP_CTRL_PMCTRL_IO_GLOBAL_WUEN));

	/* Clear global isoin */
	mmio_clrbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_0,
		       (WKUP_CTRL_PMCTRL_IO_IO_ISO_CTRL));
	mmio_clrbits_32(WKUP_CTRL_MMR_SEC_5_BASE + WKUP_CTRL_PMCTRL_IO_1,
		       (WKUP_CTRL_PMCTRL_IO_IO_ISO_CTRL));

	mmio_write_32(WKUP_CTRL_MMR_SEC_5_BASE +
		      WKUP_CTRL_DEEPSLEEP_CTRL,
		      WKUP_CTRL_DEEPSLEEP_CTRL_DISABLE_IO);
}

/*
 * Get a pointer to the lpm_stub_header located at the last 16 bytes of the
 * embedded lpm_stub binary blob. The header is placed at the end of
 * .lpm_stub_data by the linker script (lpm_stub.ld.S).
 */
static const struct lpm_stub_header *lpm_stub_get_header(void)
{
	return (const struct lpm_stub_header *)
	       ((uintptr_t)_binary_lpm_stub_bin_end -
		sizeof(struct lpm_stub_header));
}

void k3low_suspend_to_ram(uint32_t mode)
{
	const struct lpm_stub_header *hdr;
	uintptr_t suspend_entry;
	const uintptr_t stack = (uintptr_t)DEVICE_WKUP_SRAM_STACK_BASE;
	uint64_t sctlr;

	hdr = lpm_stub_get_header();
	suspend_entry = (uintptr_t)DEVICE_WKUP_SRAM_BASE + hdr->suspend_offset;

	/* Disable the EL3 MMU */
	sctlr = read_sctlr_el3();
	sctlr &= ~(uint64_t)SCTLR_EL3_M_BIT;
	write_sctlr_el3(sctlr);

	/* Ensure MMU disable takes effect before subsequent instructions */
	isb();
	dsb();

	/*
	 * The final LPM sequence in executed from a dedicated stub in WKUP SRAM.
	 * Set up the SRAM stack and transfer execution to the stub's suspend entry point.
	 */
	(void)switch_stack(suspend_entry, stack, mode);
}

int32_t k3low_lpm_stub_copy_to_sram(void)
{
	const uintptr_t sram_base  = (uintptr_t)DEVICE_WKUP_SRAM_BASE;
	const uintptr_t sram_limit = sram_base +
				     (uintptr_t)DEVICE_WKUP_SRAM_CODE_SIZE;
	const struct lpm_stub_header *hdr;
	size_t bin_len;
	uintptr_t bss_start;
	uintptr_t bss_end;

	bin_len = (size_t)(_binary_lpm_stub_bin_end - _binary_lpm_stub_bin_start);

	if ((sram_base + bin_len) > sram_limit) {
		ERROR("LPM stub binary (0x%zx bytes) exceeds SRAM code region (0x%zx bytes)\n",
		      bin_len,
		      (size_t)(sram_limit - sram_base));
		return -ERANGE;
	}

	hdr = lpm_stub_get_header();

	bss_start = sram_base + hdr->bss_offset;
	bss_end   = bss_start + hdr->bss_size;

	if (bss_end > sram_limit) {
		ERROR("LPM stub BSS (0x%x bytes at offset 0x%x) exceeds SRAM code region\n",
		      hdr->bss_size, hdr->bss_offset);
		return -ERANGE;
	}

	(void)memcpy((void *)sram_base, _binary_lpm_stub_bin_start, bin_len);
	flush_dcache_range(sram_base, bin_len);

	if (hdr->bss_size > 0U) {
		(void)memset((void *)bss_start, 0, hdr->bss_size);
		flush_dcache_range(bss_start, hdr->bss_size);
	}

	return 0;
}
