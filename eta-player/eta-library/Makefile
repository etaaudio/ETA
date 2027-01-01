# make: the library as a small app of its own. make test: search, order, tempo and scanning (needs ffmpeg for the tagged files).
ARCH  ?= $(shell uname -m)
SWIFT := swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header LibraryCore.h
PARTS := Library.swift Albums.swift SameCover.swift WordList.swift FolderScan.swift SongTags.swift Art.swift SoundFormat.swift Tempo.swift from-eta/Cover.swift from-eta/CoverHue.swift

CORE  := build/LibraryCore.o

APP   := build/ETA Library.app

app: build/eta-library
	mkdir -p "$(APP)/Contents/MacOS"
	cp demo/Info.plist "$(APP)/Contents/Info.plist"
	cp build/eta-library "$(APP)/Contents/MacOS/ETA Library"
	codesign -s - -f "$(APP)"

$(CORE): LibraryCore.c LibraryCore.h SongTags.c SongSound.c
	@mkdir -p build
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c LibraryCore.c -o $@

build/eta-library: $(PARTS) CoverFlow.swift Covers.swift SearchBubble.swift demo/Demo.swift $(CORE)
	@mkdir -p build
	$(SWIFT) -O $^ -o $@

test: core-test $(PARTS) tests/library_test.swift $(CORE)
	@mkdir -p build
	$(SWIFT) -O $(filter-out core-test,$^) -o build/library_test
	sh tests/make_music.sh build/music
	build/library_test build/music

# How long loading and saving the index takes. INDEX=<file> for another than this Mac's own.
index-bench: $(PARTS) tests/index_bench.swift $(CORE)
	@mkdir -p build
	$(SWIFT) -O $^ -o build/index_bench
	build/index_bench $(if $(INDEX),"$(INDEX)")

# The C alone, on Linux too.
core-test:
	@mkdir -p build
	$(CC) -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all tests/core_test.c -o build/core_test -lm
	build/core_test

clean:
	rm -rf build

.PHONY: app test index-bench core-test clean
