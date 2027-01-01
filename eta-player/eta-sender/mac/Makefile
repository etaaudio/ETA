# Mac build (development). make -C mac; the installers and ETA Player are in ETA.
# Builds for this Mac; for the other chip: make -C mac ARCH=x86_64 (or arm64). Intel tests run under Rosetta.
# ponytail: plain make until the signed installer (items 50, 53) needs XcodeGen's project.yml.
# Each component's rules live in its own build.mk, owned by whoever builds that component.
# This Mac's chip, even from a Rosetta shell (the plug-in must match coreaudiod). Override: ARCH=x86_64 or arm64.
ARCH    ?= $(if $(filter 1,$(shell sysctl -n hw.optional.arm64 2>/dev/null)),arm64,x86_64)
CC      := clang -arch $(ARCH)
COMMON  := ../eta-protocol/common
CFLAGS  := -O2 -g -std=c11 -Wall -Wextra -Werror -mmacosx-version-min=13.0 -I$(COMMON) -IShared $(RELEASE)
OUT     ?= build

all: driver daemon cli

include Driver/build.mk
include Daemon/build.mk
include CLI/build.mk

# The settings panel ETA Player and BAE Player build in: it compiles with only a small Player beside it.
test-panel:
	swiftc -typecheck -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/EtaPanel.swift ../tests/panel_stub.swift
	@mkdir -p $(OUT)
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/EtaPanel.swift ../tests/panel_stub.swift ../tests/test_play_track.swift -o $(OUT)/test_play_track
	$(OUT)/test_play_track

# eta-send's main.c inside another program, as BAE Sender builds it.
test-host:
	$(CC) $(CFLAGS) -fsyntax-only -I../linux/eta-send -I../windows ../tests/host_stub.c

clean:
	rm -rf $(OUT)

.PHONY: all clean driver daemon cli test-panel test-host
