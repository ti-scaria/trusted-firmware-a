/*
 * Copyright (c) 2015-2026, Renesas Electronics Corporation. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef STACK_UTILS_H
#define STACK_UTILS_H

#include <stdint.h>

uint32_t switch_stack(uintptr_t jump, uintptr_t stack, uintptr_t arg);

#endif /* STACK_UTILS_H */
