# Mac build (development). make -C mac; sudo sh mac/dev_install.sh to install.
# ponytail: plain make until the signed installer (items 50, 53) needs XcodeGen's project.yml.
# Each component's rules live in its own build.mk, owned by whoever builds that component.
CC      := clang
COMMON  := ../common
CFLAGS  := -O2 -g -std=c11 -Wall -Wextra -Werror -arch arm64 -mmacosx-version-min=13.0 -I$(COMMON) -IShared
OUT     := build

all: driver daemon cli app

include Driver/build.mk
include Daemon/build.mk
include CLI/build.mk
include App/build.mk

clean:
	rm -rf $(OUT)

.PHONY: all clean driver daemon cli
