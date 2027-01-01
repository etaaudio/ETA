# make test: titles, decoding, a lost station and the directory's answers, with a made-up station on this Mac (needs ffmpeg and python3).
ARCH  ?= $(shell uname -m)
SWIFT := swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header RadioCore.h
PORT  ?= 18088

test: core-test build/RadioCore.o
	$(SWIFT) Stations.swift RadioStream.swift tests/radio_test.swift build/RadioCore.o -framework AudioToolbox -o build/radio_test
	$(SWIFT) -typecheck Stations.swift RadioStream.swift RadioView.swift
	cd build && ffmpeg -v error -y -f lavfi -i "sine=440:r=44100:d=20" -af volume=4 -ac 2 -bitexact -c:a pcm_s16le t.wav && ffmpeg -v error -y -i t.wav -b:a 128k -write_xing 0 -id3v2_version 0 t.mp3 \
		&& ffmpeg -v error -y -i t.wav -ar 48000 -c:a aac -f adts t.aac && ffmpeg -v error -y -i t.wav t.flac
	python3 tests/station.py $(PORT) build/t.mp3 build/t.aac build/t.flac > build/asked.txt & p=$$!; \
		n=0; until nc -z 127.0.0.1 $(PORT); do n=$$((n+1)); [ $$n -lt 150 ] || { echo "FAIL the made-up station does not answer"; kill $$p; exit 1; }; sleep 0.2; done; echo "The station answered after $$n x 0.2 s"; \
		build/radio_test $(PORT) build/t.wav; r=$$?; kill $$p; exit $$r
	grep -q "^mp3 ETA-Player/test$$" build/asked.txt

build/RadioCore.o: RadioCore.c RadioCore.h
	@mkdir -p build
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c RadioCore.c -o $@

# The C alone, on Linux too.
core-test:
	@mkdir -p build
	$(CC) -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all tests/core_test.c -o build/core_test
	build/core_test

clean:
	rm -rf build
.PHONY: test core-test clean
