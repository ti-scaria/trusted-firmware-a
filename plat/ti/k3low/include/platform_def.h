/*
 * Copyright (C) 2025-2026 Texas Instruments Incorporated - https://www.ti.com/
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef PLATFORM_DEF_H
#define PLATFORM_DEF_H

#include <ti_platform_defs.h>

#define TI_MAILBOX_TX_BASE		UL(0x44240000) /* TFA sending IPC messages to TIFS */
#define TI_MAILBOX_RX_BASE		UL(0x44250000) /* TIFS sending IPC messages to A53 */

/* We just need 512 bytes starting from TX/RX each, but simpler to just remap a 128K page */
#define TI_MAILBOX_RX_TX_SIZE		UL(0x20000)

#define WKUP_CTRL_MMR0_BASE		UL(0x43000000)
#define WKUP_CTRL_MMR0_SIZE		UL(0x80000)

#define WKUP_CTRL_MMR0_DEVICE_RESET_OFFSET	UL(0x54000)

#define BL1_RO_BASE	0x70800000 /* SRAM base address used as readonly segment */
#define BL1_RO_LIMIT	0x7080BFFF /* end of readonly segment */

#define	BL1_RW_BASE	0x7080D000 /* RW segment for data, stack and others */
#ifdef DEBUG
/*
 * HACK: Extended by 4K for debug builds to fit larger xlat tables.
 * This build is NOT FUNCTIONAL - do not use in production.
 */
#define	BL1_RW_LIMIT	0x70811000 /* end of RW segment (debug: +4K hack) */
#else
#define	BL1_RW_LIMIT	0x70810000 /* end of RW segment */
#endif

#define BL2_BASE	0x80000000 /* BL2 base at start of DDR memory */
#define BL2_LIMIT	0x100000000 /* BL2 limit */

#define MAX_IO_HANDLES 1
#define MAX_IO_DEVICES 1

#define PLAT_PROC_START_ID              U(32)
#define PLAT_PROC_DEVICE_START_ID       U(135)
#define PLAT_CLUSTER_DEVICE_START_ID    U(134)
#define PLAT_BOARD_DEVICE_ID            U(157)

#define MAILBOX_SHMEM_REGION_BASE       UL(0x70810000)
#define MAILBOX_SHMEM_REGION_SIZE       UL(0x6000)

/* Pre-decided SRAM Addresses for sending and receiving messages */
#define MAILBOX_TX_START_REGION         UL(0x70814000)
#define MAILBOX_RX_START_REGION         UL(0x70815000)
/* 1 slot in the memory buffer dedicated for IPC is 64 bytes */
#define MAILBOX_RX_SLOT_SZ              U(64)
/* There are 5 slots in the memory buffer dedicated for IPC */
#define MAILBOX_RX_NUM_SLOTS            U(5)
/*
 * Pre-calculated MAX size of a message
 * sec_hdr + (type/host/seq + flags) + payload
 * 4 + 16 + 36
 */
#define MAILBOX_MAX_MESSAGE_SIZE        U(56)

/* Ensure the RX Slot size is not smaller than the max message size */
#if (MAILBOX_MAX_MESSAGE_SIZE > MAILBOX_RX_SLOT_SZ)
#error "MAILBOX_MAX_MESSAGE_SIZE > MAILBOX_RX_SLOT_SZ"
#endif

/*
 * SCMI shared memory intentionally aliases BL1_RO_BASE (0x70800000).
 * This is safe: BL1 has exited and transferred control to BL2 in DDR
 * before any SCMI channel is initialised, so the SRAM previously used
 * for BL1 read-only code/rodata is repurposed as SCMI transport buffer
 * at runtime.
 */
#define SCMI_SHMEM_ADDR		(0x70800000UL)
#define SCMI_SHMEM_SIZE		(0x100UL)	/* 256 bytes */

#define TI_SCMI_NO_OF_CHANNELS		U(1)

/* Device Control Region - covers PSC, PLL, and other control registers */
#define K3LOW_DEVCTRL_BASE    UL(0x200000)    /* Start of device control registers */
#define K3LOW_DEVCTRL_SIZE    UL(0x9000000)   /* Size of device control region */

#define K3LOW_WKUP_RTC_BASE   UL(0x2b1f0000)
#define K3LOW_WKUP_RTC_SIZE   UL(0x2000)

#define K3LOW_WKUP_UART_BASE	UL(0x2b300000)

#define WKUP_CTRL_MMR_SEC_2_BASE	UL(0x43020000)
#define WKUP_CTRL_MMR_SEC_4_BASE	UL(0x43040000)
#define WKUP_CTRL_MMR_SEC_5_BASE	UL(0x43050000)
#define PMCTRL_SYS			UL(0x80)
#define PMCTRL_SYS_PMIC_DISABLED	U(0x0)
#define CANUART_WAKE_OFF_MODE		UL(0x1310)
#define CANUART_WAKE_OFF_MODE_STAT	UL(0x1318)

#define RTC_ONLY_PLUS_DDR_MAGIC_WORD	U(0x6D555555)
#define DEEP_SLEEP_MAGIC_WORD		U(0xD5555555)

#define K3_MAIN_PSC_BASE		UL(0x400000)
#define K3_MAIN_PLL_MMR_BASE		UL(0x04060000)

#define DEVICE_WKUP_SRAM_BASE		UL(0x707f0000)
#define DEVICE_WKUP_SRAM_STACK_SIZE	UL(0x1000)
#define DEVICE_WKUP_SRAM_SIZE		UL(0x00010000)
#define DEVICE_WKUP_SRAM_CODE_SIZE	(DEVICE_WKUP_SRAM_SIZE - \
					 DEVICE_WKUP_SRAM_STACK_SIZE)
#define DEVICE_WKUP_SRAM_STACK_BASE	(DEVICE_WKUP_SRAM_BASE + \
					 DEVICE_WKUP_SRAM_SIZE)
#define DEVICE_WKUP_SRAM_STACK_BASE_L	(DEVICE_WKUP_SRAM_STACK_BASE & 0xFFFFU)
#define DEVICE_WKUP_SRAM_STACK_BASE_H	(DEVICE_WKUP_SRAM_STACK_BASE >> 16)

/*
 * Defines the maximum number of regions that are allocated by the translation
 * table library code. A region consists of physical base address, virtual base
 * address, size and attributes (Device/Memory, RO/RW, Secure/Non-Secure), as
 * defined in the `mmap_region_t` structure. The platform defines the regions
 * that should be mapped. Then, the translation table library will create the
 * corresponding tables and descriptors at runtime. To minimize the amount of
 * runtime memory used, choose the smallest value needed to register the
 * required regions for each BL stage.
 */
#if USE_COHERENT_MEM
#define MAX_MMAP_REGIONS	13
#else
#define MAX_MMAP_REGIONS	12
#endif

/*******************************************************************************
 * Memory layout constants
 ******************************************************************************/

/*
 * This RAM will be used for the bootloader including code, bss, and stacks.
 * It may need to be increased if BL31 grows in size.
 *
 * The link addresses are determined by BL31_BASE + offset.
 * When ENABLE_PIE is set, the TF images can be loaded anywhere, so
 * BL31_BASE is really arbitrary.
 *
 * When ENABLE_PIE is unset, BL31_BASE should be chosen so that
 * it matches to the physical address where BL31 is loaded, that is,
 * BL31_BASE should be the base address of the RAM region.
 *
 * Lets make things explicit by mapping BL31_BASE to 0x0 since ENABLE_PIE is
 * defined as default for our platform.
 */
#define BL31_BASE	UL(0x00000000) /* PIE remapped on fly */
#define BL31_SIZE	UL(0x00050000) /* 320k */
#define BL31_LIMIT	(BL31_BASE + BL31_SIZE)

#endif /* PLATFORM_DEF_H */
