# Windows (MSYS2 UCRT64: pacman -S mingw-w64-ucrt-x86_64-gcc make). Run from windows/: make
# ETA Player is here; the sender, ETA Direct and the driver's tools are built in ../eta-sender/windows.
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Werror -DNET_UDP_ONLY -D_WIN32_WINNT=0x0A00 -I.

all: sender eta-player.exe

sender:
	sh ../packaging/check-parts.sh
	$(MAKE) -C ../eta-sender/windows

# ETA Player (player.c): playlist, status, pairing and settings, over eta-send's status socket.
eta-player.exe: player.c buffer_fit.h eta-player.rc eta-player.ico eta-player.manifest
	windres eta-player.rc -o eta-player.res.o
	$(CC) $(CFLAGS) -municode -mwindows player.c eta-player.res.o -o $@ -lws2_32 -lcomctl32 -lcomdlg32 -lshell32 -lshlwapi -lole32 -ladvapi32 -lmfplat -lmfreadwrite -lmfuuid -static
	rm -f eta-player.res.o

clean:
	$(MAKE) -C ../eta-sender/windows clean
	rm -f eta-player.exe

.PHONY: all sender clean
