/*
 * Copyright (c) 2015-2026, Renesas Electronics Corporation. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <arch.h>
#include <asm_macros.S>

/*
 * switch_stack - Switch stack, call function, restore stack
 *
 * @x0: jump address (function to call)
 * @x1: stack address to switch to
 * @x2: argument to pass to the function
 *
 * This function switches to the provided stack pointer, calls the specified
 * function with the given argument, then restores the original stack pointer
 * and returns.
 */
	.globl	switch_stack
func switch_stack

	func_prologue

	/* change stack pointer */
	mov	x3, sp
	mov	sp, x1

	/* save original stack pointer */
	str	x3, [sp,#-16]!

	/* jump to code */
	mov	x1, x0
	mov	x0, x2
	blr	x1

	/* load original stack pointer */
	ldr 	x2, [sp], #16

	/* restore original stack pointer */
	mov	sp, x2

	/* return */
	func_epilogue
	ret
endfunc switch_stack
