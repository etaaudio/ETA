# Mac build (development). make -C mac; sudo sh mac/dev_install.sh to install.
# Builds for this Mac; for the other chip: make -C mac ARCH=x86_64 (or arm64). Intel tests run under Rosetta.
# ponytail: plain make until the signed installer (items 50, 53) needs XcodeGen's project.yml.
# This Mac's chip, even from a Rosetta shell (the plug-in must match coreaudiod). Override: ARCH=x86_64 or arm64.
ARCH    ?= $(if $(filter 1,$(shell sysctl -n hw.optional.arm64 2>/dev/null)),arm64,x86_64)
OUT     ?= build
SENDER  := ../eta-sender/mac

all: app

# The plug-in, etad and eta come from eta-sender, built into this folder's $(OUT).
driver daemon cli test-driver test-etad test-panel test-host:
	@[ -e $(SENDER)/Makefile ] && [ -e ../eta-library/Makefile ] && [ -e ../eta-radio/Makefile ] || { echo "parts are missing from this repository" >&2; exit 1; }
	$(MAKE) -C $(SENDER) ARCH=$(ARCH) OUT=../../mac/$(OUT) RELEASE="$(RELEASE)" $@

include App/build.mk

clean:
	rm -rf $(OUT)

.PHONY: all clean driver daemon cli test-driver test-etad test-panel test-host
