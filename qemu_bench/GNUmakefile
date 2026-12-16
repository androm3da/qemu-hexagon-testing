# Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
# SPDX-License-Identifier: BSD-3-Clause-Clear
#
# Build the benchmarks and time them on hexagon-sim and qemu-system-hexagon.
# See README.md.
#
#   make                        # build everything
#   make standalone hlx qurt    # build some platforms
#   make run                    # build everything and run it
#   make run PLATFORMS="h2"     # build and run some platforms
#   make run ARGS="--repeat 5"  # pass options to scripts/bench.py
#   make plot                   # graph the newest results (needs matplotlib)
#   make linux LINUX_SRC=~/src/linux

SDK        ?= /opt/Hexagon_SDK/6.7.0.0
TOOLS      ?= $(SDK)/tools/HEXAGON_Tools/21.0.04/Tools
LINUX_SRC  ?= $(HOME)/src/linux
HEXAGON_LINUX_TOOLCHAIN ?= /opt/clang+llvm-20.1.4-cross-hexagon-unknown-linux-musl/x86_64-linux-gnu/bin
PLATFORMS  ?= standalone hlx qurt h2 linux

BENCH      := $(CURDIR)
ROOT       := $(abspath $(CURDIR)/..)
BUILD      := $(BENCH)/build
CC         := $(TOOLS)/bin/hexagon-clang
OS_SRCS    := $(wildcard os/os_*.c)
OS_TESTS   := $(basename $(notdir $(OS_SRCS)))
OS_HDRS    := os/bos.h common/bench_common.h
OS_CFLAGS  := -O2 -G0 -Wall -mhvx -mhvx-length=128B -Icommon -Ios

all: $(PLATFORMS)

# --- Standalone OS: the compute benchmarks -----------------------------------

standalone:
	OUT_DIR=$(BUILD)/standalone TARGET=standalone SDK=$(SDK) scripts/build.sh

# --- Standalone OS on v85: the HLX benchmarks --------------------------------

hlx:
	OUT_DIR=$(BUILD)/hlx TARGET=standalone HEXAGON_ARCH=v85 KERNELS=hlx \
	  SDK=$(SDK) scripts/build.sh

# --- QuRT --------------------------------------------------------------------

QURT_ARCH   := v73
QURT        := $(SDK)/rtos/qurt/compute$(QURT_ARCH)
QURT_LIBDIR := $(TOOLS)/target/hexagon/lib/$(QURT_ARCH)/G0
# Link line from $(SDK)/build/cmake/hexagon_toolchain.cmake (EXE_QURT_LD_FLAGS)
QURT_LDFLAGS := -m$(QURT_ARCH) -nodefaultlibs -nostdlib \
	-Wl,--section-start -Wl,.interp=0x23000000 -Wl,--dynamic-linker= \
	-Wl,--force-dynamic -Wl,-E -Wl,-z -Wl,muldefs -Wl,--whole-archive
QURT_LIBS := $(QURT_LIBDIR)/init.o $(QURT)/lib/crt1.o $(QURT)/lib/debugmon.o \
	$(QURT)/lib/libqurt.a $(QURT_LIBDIR)/libc.a $(QURT_LIBDIR)/libqcc.a \
	$(QURT_LIBDIR)/libhexagon.a $(QURT)/lib/libqurtcfs.a \
	$(QURT)/lib/libtimer_island.a $(QURT)/lib/libtimer_main.a \
	$(QURT)/lib/libposix.a

qurt: $(addprefix $(BUILD)/qurt/,$(OS_TESTS))
	$(MAKE) -C $(ROOT)/qurt_tests SDK=$(SDK) TOOLS=$(TOOLS) ARCH=$(QURT_ARCH)

$(BUILD)/qurt/%: os/%.c $(OS_HDRS)
	@mkdir -p $(@D)
	$(CC) $(OS_CFLAGS) -m$(QURT_ARCH) -DBOS_QURT -I$(QURT)/include \
	  -I$(QURT)/include/qurt -I$(QURT)/include/posix -c -o $@.o $<
	$(CC) $(QURT_LDFLAGS) -o $@ -Wl,--start-group $(QURT_LIBS) $@.o \
	  $(QURT_LIBDIR)/fini.o -Wl,--end-group > $@.link.log 2>&1 || \
	  { cat $@.link.log; exit 1; }

# --- h2 ----------------------------------------------------------------------

# One h2 build (kernel, booter, libh2, loadlinux) serves both simulators; the
# h2 and Linux platforms use it.
H2_MACHINE := qcs6490-cdsp
include $(ROOT)/h2_builds/configs/$(H2_MACHINE).mk
H2_BUILD   := $(ROOT)/h2_builds/build/$(H2_MACHINE)
H2_INSTALL := $(H2_BUILD)/install

$(H2_INSTALL)/bin/booter:
	$(MAKE) -C $(ROOT)/h2_builds $(H2_MACHINE) SDK=$(SDK) TOOLS=$(TOOLS)

h2: $(addprefix $(BUILD)/h2/,$(OS_TESTS))
	$(MAKE) -C $(ROOT)/h2_tests MACHINE=$(H2_MACHINE) SDK=$(SDK) TOOLS=$(TOOLS)

$(BUILD)/h2/%: os/%.c $(OS_HDRS) | $(H2_INSTALL)/bin/booter
	@mkdir -p $(@D)
	$(CC) $(OS_CFLAGS) -mv$(ARCHV) -DBOS_H2 -I$(H2_INSTALL)/include -c -o $@.o $<
	PATH=$(TOOLS)/bin:$$PATH $(CC) -mv$(ARCHV) -moslib=h2 -L$(H2_INSTALL)/lib -Qunused-arguments \
	  -Wl,-e=start -Wl,--section-start=.start=$(H2K_GUEST_START) -o $@ $@.o

# --- Linux boot --------------------------------------------------------------

linux: $(H2_INSTALL)/bin/booter
	SDK=$(SDK) TOOLS=$(TOOLS) LINUX_SRC=$(LINUX_SRC) \
	  HEXAGON_LINUX_TOOLCHAIN=$(HEXAGON_LINUX_TOOLCHAIN) \
	  H2_MACHINE=$(H2_MACHINE) scripts/build_linux_boot.sh $(BUILD)/linux

# --- Run ---------------------------------------------------------------------

run: all
	scripts/bench.py --sdk $(SDK) $(addprefix --platform ,$(PLATFORMS)) $(ARGS)

plot:
	scripts/plot.py

clean:
	rm -rf $(BUILD) output

.PHONY: all standalone hlx qurt h2 linux run plot clean
