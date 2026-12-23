# Mac build (development). make -C mac; sudo sh mac/dev_install.sh to install.
# Builds for this Mac; for the other chip: make -C mac ARCH=x86_64 (or arm64). Intel tests run under Rosetta.
# ponytail: plain make until the signed installer (items 50, 53) needs XcodeGen's project.yml.
# Each component's rules live in its own build.mk, owned by whoever builds that component.
# This Mac's chip, even from a Rosetta shell (the plug-in must match coreaudiod). Override: ARCH=x86_64 or arm64.
ARCH    ?= $(if $(filter 1,$(shell sysctl -n hw.optional.arm64 2>/dev/null)),arm64,x86_64)
CC      := clang -arch $(ARCH)
COMMON  := ../common
CFLAGS  := -O2 -g -std=c11 -Wall -Wextra -Werror -mmacosx-version-min=13.0 -I$(COMMON) -IShared $(RELEASE)
OUT     ?= build

all: driver daemon cli app

include Driver/build.mk
include Daemon/build.mk
include CLI/build.mk
include App/build.mk

clean:
	rm -rf $(OUT)

.PHONY: all clean driver daemon cli
