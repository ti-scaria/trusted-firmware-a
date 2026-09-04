#
# Copyright (C) 2024-2026 Texas Instruments Incorporated - https://www.ti.com/
#
# SPDX-License-Identifier: BSD-3-Clause
#

#
# Standalone build rules for the AM62L LPM WKUP SRAM stub.
#
# The stub is compiled and linked independently into a flat binary, then
# converted to a linkable .o blob via objcopy and added to BL31 as rodata.
#

LPM_STUB_DIR      := ${PLAT_PATH}/common/drivers/lpm
LPM_STUB_BUILD    := ${BUILD_PLAT}/lpm_stub
LPM_STUB_ELF      := ${LPM_STUB_BUILD}/lpm_stub.elf
LPM_STUB_BIN      := ${LPM_STUB_BUILD}/lpm_stub.bin
LPM_STUB_BLOB_O   := ${BUILD_PLAT}/bl31/lpm_stub_blob.o
LPM_STUB_LD_S     := ${LPM_STUB_DIR}/lpm_stub.ld.S
LPM_STUB_LD       := ${LPM_STUB_BUILD}/lpm_stub.ld

include common/backtrace/backtrace.mk
include lib/libc/libc_common.mk
# Source files compiled into the standalone stub binary.
LPM_STUB_SOURCES  := \
	${LPM_STUB_DIR}/lpm_resume.S        \
	${LPM_STUB_DIR}/lpm_stub.c          \
	${LPM_STUB_DIR}/lpm_psc_raw.c       \
	${LPM_STUB_DIR}/lpm_pll_16fft_raw.c \
	${LPM_STUB_DIR}/lpm_ddr.c           \
	${LPM_STUB_DIR}/lpm_trace.c         \
	drivers/delay_timer/delay_timer.c   \
	drivers/delay_timer/generic_delay_timer.c   \
	drivers/ti/uart/aarch64/16550_console.S	    \
	plat/ti/common/k3_helpers.S	    \
	$(LIBC_SRCS)			    \
	$(BL_COMMON_SOURCES)

LPM_STUB_SOURCES := $(sort $(LPM_STUB_SOURCES))

LPM_STUB_OBJS := $(addprefix ${LPM_STUB_BUILD}/,\
	$(patsubst %.c,%.o,$(patsubst %.S,%.o,$(notdir ${LPM_STUB_SOURCES}))))

LPM_STUB_CFLAGS    = ${TF_CFLAGS} -DIMAGE_LPM_STUB

LPM_STUB_ASFLAGS   = ${ASFLAGS}

LPM_STUB_LDFLAGS = $(filter-out -flto% -fuse-linker-plugin,${TF_LDFLAGS})

# LPM_STUB_MAKE_C builds a C source file and generates the dependency file
#   $(1) = source file (%.c)
define LPM_STUB_MAKE_C
$(eval OBJ := ${LPM_STUB_BUILD}/$(patsubst %.c,%.o,$(notdir $(1))))
$(eval DEP := $(patsubst %.o,%.d,$(OBJ)))

$(OBJ): $(1) $(config-header) $(filter-out %.d,$(MAKEFILE_LIST)) | $(build-message-header) $$$$(@D)/
	$$(s)echo "  CC [stub]  $$<"
	$$(q)$($(ARCH)-cc) $$(LPM_STUB_CFLAGS) $(call MAKE_DEP,$(DEP),$(OBJ)) -c $$< -o $$@

-include $(DEP)

endef

# LPM_STUB_MAKE_S builds an assembly source file and generates the dependency
#   $(1) = source file (%.S)
define LPM_STUB_MAKE_S
$(eval OBJ := ${LPM_STUB_BUILD}/$(patsubst %.S,%.o,$(notdir $(1))))
$(eval DEP := $(patsubst %.o,%.d,$(OBJ)))

$(OBJ): $(1) $(config-header) $(filter-out %.d,$(MAKEFILE_LIST)) | $(build-message-header) $$$$(@D)/
	$$(s)echo "  AS [stub]  $$<"
	$$(q)$($(ARCH)-cc) -x assembler-with-cpp $$(LPM_STUB_CFLAGS) $$(LPM_STUB_ASFLAGS) $(call MAKE_DEP,$(DEP),$(OBJ)) -c $$< -o $$@

-include $(DEP)

endef

# Generate one rule per source file.
$(eval $(foreach src,$(filter %.c,${LPM_STUB_SOURCES}),$(call LPM_STUB_MAKE_C,$(src))))
$(eval $(foreach src,$(filter %.S,${LPM_STUB_SOURCES}),$(call LPM_STUB_MAKE_S,$(src))))

${LPM_STUB_LD}: ${LPM_STUB_LD_S} | ${LPM_STUB_BUILD}/
	$(s)echo "  CPP     $<"
	$(q)${$(ARCH)-cc} -E -P -x assembler-with-cpp  ${TF_CFLAGS} $< -o $@

${LPM_STUB_ELF}: ${LPM_STUB_OBJS} ${LPM_STUB_LD} | ${LPM_STUB_BUILD}/
	$(s)echo "  LD [stub]  $@"
	$(q)${$(ARCH)-ld} -o $@ \
		-T ${LPM_STUB_LD} \
		${LPM_STUB_LDFLAGS} \
		${LPM_STUB_OBJS}

${LPM_STUB_BIN}: ${LPM_STUB_ELF}
	$(s)echo "  BIN [stub] $@"
	$(q)${$(ARCH)-oc} -O binary $< $@

# objcopy -I binary derives symbol names from the input filename.  cd-ing into
# the build directory and passing the bare filename produces the short names
# _binary_lpm_stub_bin_{start,end,size} that k3_lpm_ctrl.c references.
${LPM_STUB_BLOB_O}: ${LPM_STUB_BIN} | $$(@D)/
	$(s)echo "  BLOB    $@"
	$(q)cd ${LPM_STUB_BUILD} && ${$(ARCH)-oc}		\
		-I binary -O elf64-littleaarch64 -B aarch64	\
		--rename-section .data=.rodata.lpm_stub		\
		--set-section-alignment .data=8			\
		$(notdir ${LPM_STUB_BIN}) ${LPM_STUB_BLOB_O}

${LPM_STUB_BUILD}/:
	$(q)mkdir -p $@
