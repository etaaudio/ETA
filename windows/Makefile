# Windows sender (MSYS2 UCRT64: pacman -S mingw-w64-ucrt-x86_64-gcc make). Run from windows/: make
# ponytail: plain make, like linux/ and mac/; a Visual Studio project only if someone needs MSVC.
CC      ?= gcc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Werror -DNET_UDP_ONLY -D_WIN32_WINNT=0x0A00 -I../common -I../linux/eta-send -I.
COMMON  := ../common
SRC     := ../linux/eta-send/main.c net_tx_win.c source_wasapi.c source_drv.c ../linux/eta-send/status.c ../linux/eta-send/player.c \
           $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c $(COMMON)/eta_clock.c $(COMMON)/eta_testsignal.c $(COMMON)/eta_format.c \
           $(COMMON)/eta_decode.c $(COMMON)/eta_flac.c
LIBS    := -lws2_32 -liphlpapi -lole32 -luuid -lavrt -lwinmm -lbcrypt -lsetupapi -static

all: eta-send.exe drv-check.exe eta-driver.exe eta-proppage.dll eta-direct.dll direct-check.exe eta-player.exe

eta-send.exe: $(SRC) $(wildcard *.h) $(wildcard ../linux/eta-send/*.h) driver/Source/Inc/eta_drv.h $(wildcard $(COMMON)/*.h)
	$(CC) $(CFLAGS) $(SRC) -o $@ $(LIBS)

# Bit-perfect check of the ETA speaker driver (windows/driver): exclusive-mode test signal in, ring out.
drv-check.exe: drv_check.c source_drv.c source_drv.h drv_point.h driver/Source/Inc/eta_drv.h $(COMMON)/eta_testsignal.c $(COMMON)/eta_format.c $(COMMON)/eta_proto.c
	$(CC) $(CFLAGS) drv_check.c source_drv.c $(COMMON)/eta_testsignal.c $(COMMON)/eta_format.c $(COMMON)/eta_proto.c -o $@ -lole32 -luuid -lwinmm -lsetupapi -static

# Adds or removes the root-enumerated ETA device (devcon isn't redistributable).
eta-driver.exe: eta_driver.c
	$(CC) $(CFLAGS) -municode eta_driver.c -o $@ -lsetupapi -lnewdev -static

# The ETA tab in Speakers (ETA) > Properties; install.ps1 registers it.
eta-proppage.dll: proppage.c proppage.h proppage.rc
	windres proppage.rc -o proppage.res.o
	$(CC) $(CFLAGS) -shared proppage.c proppage.res.o -o $@ -Wl,--kill-at -lws2_32 -lcomctl32 -luuid -lole32 -static
	rm -f proppage.res.o

# ETA Player (player.c): playlist, status, pairing and settings, over eta-send's status socket.
eta-player.exe: player.c buffer_fit.h eta-player.rc eta-player.ico eta-player.manifest
	windres eta-player.rc -o eta-player.res.o
	$(CC) $(CFLAGS) -municode -mwindows player.c eta-player.res.o -o $@ -lws2_32 -lcomctl32 -lcomdlg32 -lshell32 -lshlwapi -lole32 -ladvapi32 -lmfplat -lmfreadwrite -lmfuuid -static
	rm -f eta-player.res.o

# ETA Direct (eta_direct.c): for DAWs and players that use ASIO drivers; install.ps1 registers it. 64-bit hosts only.
eta-direct.dll: eta_direct.c eta_direct.h win_plat.h driver/Source/Inc/eta_drv.h
	$(CC) $(CFLAGS) -shared eta_direct.c -o $@ -Wl,--kill-at -lole32 -luuid -lavrt -lwinmm -lbcrypt -static

# Bit-perfect check of eta-direct.dll: a host writing a counter, read back as eta-send reads it.
direct-check.exe: direct_check.c eta_direct.c eta_direct.h source_drv.c source_drv.h drv_point.h win_plat.h $(COMMON)/eta_format.c $(COMMON)/eta_proto.c $(COMMON)/eta_testsignal.c
	$(CC) $(CFLAGS) direct_check.c source_drv.c $(COMMON)/eta_format.c $(COMMON)/eta_proto.c $(COMMON)/eta_testsignal.c -o $@ -lole32 -luuid -lavrt -lwinmm -lbcrypt -lsetupapi -static

clean:
	rm -f eta-send.exe drv-check.exe eta-driver.exe eta-proppage.dll eta-direct.dll direct-check.exe eta-player.exe

.PHONY: all clean
