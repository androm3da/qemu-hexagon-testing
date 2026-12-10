# Build the h2 hypervisor (cloned from github unless H2_SRC points at a checkout)
# and the h2 guest test programs.  See README.md.
#
#   make                 # build h2 + all tests into build/v$(ARCHV)/
#   make check           # run all tests on hexagon-sim
#   make ARCHV=68 ...    # target v68 instead of v73 (also builds h2 for v68)
#   make MACHINE=qcs6490-cdsp   # build for a ../h2_builds machine, with the
#                               # booter and libh2 built there
#   make MACHINE=... check-machine   # run on that machine in qemu-system-hexagon
#   make V=1             # show full command lines

ARCHV       ?= 73
SDK         ?= /opt/Hexagon_SDK/6.7.0.0
TOOLS       ?= $(SDK)/tools/HEXAGON_Tools/21.0.04/Tools
H2_REPO     ?= https://github.com/qualcomm/hexagon-hypervisor
H2_REF      ?= master
H2_SRC      ?= $(CURDIR)/build/h2-src
H2_INSTALL  := $(H2_SRC)/artifacts/v$(ARCHV)/opt/install
BUILD       := $(CURDIR)/build/v$(ARCHV)

# For a machine in ../h2_builds/configs: take its ARCHV and guest placement,
# and use the booter and libh2 built there (h2_builds/patches included).
ifneq ($(MACHINE),)
include ../h2_builds/configs/$(MACHINE).mk
GUEST_START ?= $(H2K_GUEST_START)
H2_INSTALL  := $(CURDIR)/../h2_builds/build/$(MACHINE)/install
BUILD       := $(CURDIR)/build/$(MACHINE)
endif

Q := $(if $(V),,@)

export PATH := $(TOOLS)/bin:$(PATH)

CC      := hexagon-clang
CFLAGS  := -O2 -mv$(ARCHV) -G0 -Wall -Werror -DARCHV=$(ARCHV) -Iinclude \
           -I$(H2_INSTALL)/include -mhvx -mhvx-length=128B -mhmx $(EXTRA_CFLAGS)
GUEST_START ?= 0x02000000
LDFLAGS := -mv$(ARCHV) -moslib=h2 -L$(H2_INSTALL)/lib -Qunused-arguments \
           -Wl,-e=start -Wl,--section-start=.start=$(GUEST_START)

TESTS := $(basename $(notdir $(wildcard src/*.c)))
# h2_functional without HMX, for a QEMU machine that does not implement it yet
VARIANTS := h2_functional_nohmx
EXES  := $(addprefix $(BUILD)/,$(TESTS) $(VARIANTS))

all: $(EXES)

ifneq ($(MACHINE),)
$(H2_INSTALL)/bin/booter:
	$(MAKE) -C ../h2_builds $(MACHINE)
else
$(H2_INSTALL)/bin/booter:
	scripts/build_h2.sh "$(H2_REPO)" "$(H2_REF)" "$(H2_SRC)" $(ARCHV)
endif

$(BUILD)/%.o: src/%.c include/h2t.h | $(H2_INSTALL)/bin/booter
	@mkdir -p $(BUILD)
	$(Q)$(if $(Q),echo "  CC   $(notdir $<)")
	$(Q)$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD)/h2_functional_nohmx.o: src/h2_functional.c include/h2t.h | $(H2_INSTALL)/bin/booter
	@mkdir -p $(BUILD)
	$(Q)$(if $(Q),echo "  CC   h2_functional_nohmx")
	$(Q)$(CC) $(CFLAGS) -DHAVE_HMX=0 -Wno-unused -DTEST_NAME='"h2_functional_nohmx"' -c -o $@ $<

# Relink when the guest address (or the h2 build) changes.
$(BUILD)/.link-config: FORCE
	@mkdir -p $(BUILD)
	@echo '$(GUEST_START) $(H2_INSTALL)' | cmp -s - $@ || echo '$(GUEST_START) $(H2_INSTALL)' > $@

$(BUILD)/%: $(BUILD)/%.o $(BUILD)/.link-config
	$(Q)$(if $(Q),echo "  LINK $(notdir $@)")
	$(Q)$(CC) $(LDFLAGS) -o $@ $<

.SECONDARY:

check: all
	@ARCHV=$(ARCHV) TOOLS=$(TOOLS) H2_INSTALL=$(H2_INSTALL) \
	  scripts/run_tests.sh sim $(EXES)

check-qemu: all
	@ARCHV=$(ARCHV) SDK=$(SDK) H2_INSTALL=$(H2_INSTALL) \
	  scripts/run_tests.sh qemu $(EXES)

# Run on a ../h2_builds machine in qemu-system-hexagon: the machine's booter is
# passed with -bios and told to load the test through semihosting.  BOOTER can
# name another booter, e.g. QEMU's pc-bios/hexagon_booter_<machine>, whose
# guests are linked at 0xa2000000 (GUEST_START=0xa2000000 for such a build).
check-machine: all
	@test -n "$(MACHINE)" || { echo "set MACHINE=<name>" >&2; exit 1; }
	@ARCHV=$(ARCHV) QEMU_MACHINE=$(QEMU_MACHINE) BOOTER=$(or $(BOOTER),$(CURDIR)/../h2_builds/build/$(MACHINE)/booter) \
	  H2_INSTALL=$(H2_INSTALL) OUT=$(BUILD)/logs \
	  scripts/run_tests.sh qemu-machine $(EXES)

clean:
	rm -rf $(BUILD)

.PHONY: all check check-qemu check-machine clean FORCE
