# Windows (MSYS2 UCRT64: pacman -S mingw-w64-ucrt-x86_64-gcc make). Run from windows/: make
# Builds the parts: the sender, ETA Direct and the driver's tools in ../eta-sender/windows, ETA Player in ../eta-player/windows,
# with ETA's version, which its update check compares.
all:
	sh ../packaging/check-parts.sh
	$(MAKE) -C ../eta-sender/windows
	$(MAKE) -C ../eta-player/windows eta-player.exe VERSION=$(shell cat ../VERSION)

clean:
	$(MAKE) -C ../eta-sender/windows clean
	rm -f ../eta-player/windows/eta-player.exe

.PHONY: all clean
