# Windows (MSYS2 UCRT64: pacman -S mingw-w64-ucrt-x86_64-gcc make). Run from windows/: make
# ETA Player is here; the sender, ETA Direct and the driver's tools are built in ../eta-sender/windows.
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Werror -DNET_UDP_ONLY -D_WIN32_WINNT=0x0A00 -I.

all: sender eta-player.exe

sender:
	sh ../packaging/check-parts.sh
	$(MAKE) -C ../eta-sender/windows

# ETA Player (app.h says which part is where); the covers' order and the search are the Mac's own (eta-library).
PARTS   = player send decode scan covers panel small system access draw library tags
LIBRARY = ../eta-player/eta-library
LIBS    = -lws2_32 -lcomctl32 -lshell32 -lshlwapi -lole32 -loleaut32 -luuid -loleacc -ladvapi32 -lgdi32 -ld2d1 -ldwrite -lwindowscodecs -ldwmapi \
          -lmfplat -lmfreadwrite -lmfuuid -lwinhttp -lbcrypt -lruntimeobject -lshcore -liphlpapi

eta-player.exe: $(PARTS:%=%.c) $(LIBRARY)/LibraryCore.c $(wildcard *.h) $(LIBRARY)/LibraryCore.h ../VERSION eta-player.rc eta-player.ico eta-player.manifest
	windres eta-player.rc -o eta-player.res.o
	$(CC) $(CFLAGS) -D_Nullable= -D_Nonnull= -DETA_VERSION='"$(shell cat ../VERSION)"' -I$(LIBRARY) -municode -mwindows $(PARTS:%=%.c) $(LIBRARY)/LibraryCore.c eta-player.res.o -o $@ $(LIBS) -static
	rm -f eta-player.res.o

clean:
	$(MAKE) -C ../eta-sender/windows clean
	rm -f eta-player.exe

.PHONY: all sender clean
