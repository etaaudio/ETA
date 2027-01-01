# ETA Player.app (the Mac music player). Included by mac/Makefile.
# The binary is built without spaces in its path (make can't quote targets), then bundled.
# The app carries ETA's system parts in Contents/Resources/Install and installs them itself
# (Installer/install.sh, with an administrator's password), so the DMG is drag-to-Applications.
# TUI=<path to eta-tui> adds eta-tui to them, with TUIMAN, its manual page: ETA passes both in, from eta-receiver.
# VERSION=<number> is the app's version: ETA passes its own, as "Check for Updates…" compares it with ETA's releases.
TUI ?=
TUIMAN ?=
VERSION ?= $(shell cat ../VERSION)
APP := $(OUT)/ETA Player.app
LIBRARY := $(addprefix ../eta-library/,Library.swift Albums.swift SameCover.swift WordList.swift FolderScan.swift SongTags.swift Art.swift SoundFormat.swift Tempo.swift CoverFlow.swift Covers.swift SearchBubble.swift)   # it uses App/Cover.swift and CoverHue.swift
# Internet radio: the stream and the stations, without the view; with RADIOVIEW, all of it.
RADIO := $(addprefix ../eta-radio/,Stations.swift RadioStream.swift) App/RadioPlay.swift
RADIOVIEW := ../eta-radio/RadioView.swift
# The list that ETA makes, without its page (MixPage.swift).
LIST := App/ETAList.swift App/MixShuffle.swift App/Versions.swift App/SuggestAddon.swift App/Chooser.swift App/Insights.swift
# What it shares with ETA Player for Windows, in C.
LIBCORE := ../eta-library/LibraryCore
# META=<whole path to eta-meta> puts ETA Meta beside the player, once packaging/meta-check.sh finds nothing wrong; its license is beside it, as eta-meta-LICENSE.txt. An installer has it if META is set for ETA's packaging/mac-pkg.sh. Without it, "Tidy Up Library" and "Album Art" aren't in the menu.
# "make addon META=<one with live search>" puts that into this user's folder for add-ons, signed with ETA's key: the player takes no other.
META ?=
# BUNDLED=<whole path to a folder> puts the add-ons in it into the app, as they are: <folder>/<add-on>/<its files>, as ETA signed and released them. ETA's packaging/addons.sh makes it.
# The app's signature covers them and leaves their own alone. Without it, the player finds only add-ons in the user's folder.
BUNDLED ?=
TIDY := App/Tidy.swift App/CoverCopy.swift App/ArtPicker.swift App/AlbumInside.swift App/ReleaseDates.swift App/FoundDates.swift App/MetaEngine.swift App/OddNumbers.swift
WHOLE = $(TIDY) App/ETAPlayer.swift App/Output.swift App/PlayTo.swift App/Crossfeed.swift App/Cover.swift App/CoverHue.swift App/Install.swift App/UpdateReceiver.swift App/CheckUpdate.swift App/Remote.swift App/RemoteBell.swift App/RemoteLibrary.swift App/RemoteLink.swift App/MusicApp.swift App/MediaKeys.swift App/ListeningLog.swift App/MenuBar.swift App/Etad.swift $(SENDER)/App/EtaPanel.swift $(LIBRARY) $(LIST) App/MixPage.swift App/MixCards.swift $(RADIO) $(RADIOVIEW)   # the whole app, in Swift
TAGS := ../eta-library/SongTags.swift ../eta-library/SoundFormat.swift $(OUT)/LibraryCore.o
# This Mac's own outputs: Output.c with eta-send's player and etad's decoder. player.c gets OutputFiles.c's names for its decoder; the system calls only
# Linux has are in a branch that never runs here (the files are the user's own), so any number does.
OUTC := $(CC) -std=gnu11 -O2 -g -Wall -Wextra -target $(ARCH)-apple-macos14.0 -I../eta-sender/eta-protocol/common -I../eta-sender/linux/eta-send -I$(SENDER)/Shared -I$(SENDER)/Daemon \
	$(addprefix -I../eta-sender/eta-protocol/third_party/,monocypher sha-2)
OUTSRC := App/OutputFiles.c $(SENDER)/Daemon/decode.c $(addprefix ../eta-sender/eta-protocol/common/,eta_decode.c eta_flac.c eta_format.c eta_proto.c)
OUTPLAYER := ../eta-sender/linux/eta-send/player.c
OUTNAMES := $(foreach f,open open_part ready read seek close set_dop set_pcm,-Deta_dec_$f=out_dec_$f) -DSYS_setfsuid=0 -DSYS_setfsgid=0 -Wno-deprecated-declarations -Wno-pointer-sign

# Both programs are signed in the app, below: the linker needn't before. With RELEASE, no path of the building computer (its user's name): there the linker names every C object file.
LINK := -Xlinker -no_adhoc_codesign $(if $(RELEASE),-Xlinker -S)

app: $(OUT)/eta-player driver daemon cli
	rm -rf "$(APP)" && mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources/Install"
	cp App/Info.plist "$(APP)/Contents/Info.plist"
	plutil -replace CFBundleShortVersionString -string "$(VERSION)" "$(APP)/Contents/Info.plist"   # not the driver's: a changed driver restarts Core Audio
	cp App/ETAPlayer.icns App/Assets.car "$(APP)/Contents/Resources/"   # the icon: tools/app_icon.py
	cp $(OUT)/eta-player "$(APP)/Contents/MacOS/ETA Player"
	[ -z "$(META)" ] || { sh ../packaging/meta-check.sh "$(META)" && cp "$(META)" "$(APP)/Contents/MacOS/eta-meta" && cp "$(META)-LICENSE.txt" "$(APP)/Contents/Resources/" && sh ../packaging/mac-sign.sh "$(APP)/Contents/MacOS/eta-meta"; }
	cp -R $(OUT)/ETA.driver "$(APP)/Contents/Resources/Install/"
	cp $(OUT)/etad $(OUT)/eta Installer/install.sh Installer/uninstall.sh Installer/com.etaaudio.etad.plist "$(APP)/Contents/Resources/Install/"
	cp $(SENDER)/Daemon/etad.conf "$(APP)/Contents/Resources/Install/etad.conf"
	cp ../eta-sender/man/eta.1 ../eta-sender/man/etad.8 $(TUIMAN) "$(APP)/Contents/Resources/Install/"
	[ -z "$(TUI)" ] || cp "$(TUI)" "$(APP)/Contents/Resources/Install/eta-tui"
	date +%s > "$(APP)/Contents/Resources/Install/build"   # which parts are newer: ETA Player never installs older ones
	[ -z "$(BUNDLED)" ] || cp -R "$(BUNDLED)" "$(APP)/Contents/Resources/Add-ons"
	sh ../packaging/mac-sign.sh "$(APP)"
	[ -z "$(BUNDLED)" ] || { diff -r "$(BUNDLED)" "$(APP)/Contents/Resources/Add-ons" && codesign --verify --strict "$(APP)"; }

$(OUT)/RadioCore.o: ../eta-radio/RadioCore.c ../eta-radio/RadioCore.h
	@mkdir -p $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c $< -o $@

$(OUT)/LibraryCore.o: $(wildcard ../eta-library/*.c) $(LIBCORE).h
	@mkdir -p $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c $(LIBCORE).c -o $@

$(OUT)/cd.o: App/cd.c App/cd.h
	@mkdir -p $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c App/cd.c -o $@

$(OUT)/art_query.o: App/art_query.c App/art_query.h
	@mkdir -p $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c App/art_query.c -o $@

$(OUT)/output.a: App/Output.c $(OUTSRC) $(OUTPLAYER) $(wildcard App/*.h ../windows/device.h ../windows/lossy.h ../windows/convert.h ../windows/eta_filter_load.h ../addon/addon_check.h ../windows/dsd.h)
	@rm -rf $(OUT)/output && mkdir -p $(OUT)/output
	for f in App/Output.c $(OUTSRC); do $(OUTC) -Werror -c $$f -o $(OUT)/output/$$(basename $$f .c).o || exit 1; done
	$(OUTC) -Werror $(OUTNAMES) -c $(OUTPLAYER) -o $(OUT)/output/player.o
	rm -f $@ && ar rcs $@ $(OUT)/output/*.o

$(OUT)/eta-player: $(TIDY) App/cd.h App/steps.h $(OUT)/cd.o $(OUT)/art_query.o App/ETAPlayer.swift App/Output.swift App/PlayTo.swift App/Crossfeed.swift App/Bridge.h App/Output.h $(OUT)/output.a App/Cover.swift App/CoverHue.swift App/Install.swift App/UpdateReceiver.swift App/CheckUpdate.swift App/Remote.swift App/RemoteBell.swift App/RemoteLibrary.swift App/RemoteLink.swift App/MusicApp.swift App/MediaKeys.swift App/ListeningLog.swift App/MenuBar.swift App/Etad.swift $(SENDER)/App/EtaPanel.swift $(LIBRARY) $(LIST) App/MixPage.swift App/MixCards.swift $(RADIO) $(RADIOVIEW) $(OUT)/RadioCore.o $(OUT)/LibraryCore.o App/Info.plist App/ETAPlayer.icns App/Assets.car
	@mkdir -p $(OUT)
	swiftc -O -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header App/Bridge.h $(WHOLE) $(OUT)/RadioCore.o $(OUT)/LibraryCore.o $(OUT)/output.a $(OUT)/cd.o $(OUT)/art_query.o -framework AudioToolbox -framework CoreAudio $(LINK) -o $@


# The whole app compiles: checked without making it, which ETA does for its installer.
check:
	swiftc -typecheck -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header App/Bridge.h $(WHOLE)

# Which release "Check for update" offers, on answers like GitHub's (nothing is asked over the network).
test-app: $(OUT)/RadioCore.o $(OUT)/LibraryCore.o $(OUT)/output.a $(OUT)/cd.o $(OUT)/art_query.o
	@mkdir -p $(OUT)
	$(OUTC) -Werror ../tests/mac_output_test.c $(addprefix $(OUT)/output/,OutputFiles.o decode.o eta_decode.o eta_flac.o eta_format.o eta_proto.o player.o) -framework AudioToolbox -framework CoreAudio -framework CoreFoundation -framework Security -o $(OUT)/mac_output_test
	$(OUT)/mac_output_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/Versions.swift App/CheckUpdate.swift App/UpdateReceiver.swift App/Install.swift ../tests/check_update_test.swift -o $(OUT)/check_update_test
	$(OUT)/check_update_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header $(LIBCORE).h App/Cover.swift App/CoverHue.swift App/CoverCopy.swift ../eta-library/FolderScan.swift $(TAGS) ../tests/cover_test.swift -o $(OUT)/cover_test
	$(OUT)/cover_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/FoundDates.swift ../tests/found_dates_test.swift -o $(OUT)/found_dates_test
	$(OUT)/found_dates_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header $(LIBCORE).h $(filter-out %/CoverFlow.swift %/Covers.swift %/SearchBubble.swift,$(LIBRARY)) App/Cover.swift App/CoverHue.swift $(OUT)/LibraryCore.o App/AlbumInside.swift ../tests/album_inside_test.swift -o $(OUT)/album_inside_test
	$(OUT)/album_inside_test
	$(CC) -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g App/art_query.c ../tests/test_art_query.c -o $(OUT)/art_query_test
	$(OUT)/art_query_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/MetaEngine.swift ../tests/addon_test.swift -o $(OUT)/addon_test
	codesign -f -s - -i addon_test $(OUT)/addon_test   # the linker signs only arm64 programs
	$(OUT)/addon_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header $(LIBCORE).h $(addprefix ../eta-library/,Albums.swift SameCover.swift WordList.swift) $(TAGS) App/RemoteLink.swift ../tests/remote_test.swift -o $(OUT)/remote_test
	$(OUT)/remote_test
	swiftc -O -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/MixShuffle.swift App/Versions.swift App/SuggestAddon.swift ../tests/suggest_test.swift -o $(OUT)/suggest_test
	$(OUT)/suggest_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/Insights.swift App/MixShuffle.swift ../tests/insights_test.swift -o $(OUT)/insights_test
	$(OUT)/insights_test
	{ sed -n '/^struct Told/,/^}/p' App/MediaKeys.swift; cat ../tests/media_keys_test.swift; } > $(OUT)/media_keys_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 $(OUT)/media_keys_test.swift -o $(OUT)/media_keys_test
	$(OUT)/media_keys_test
	{ sed '/^\/\/ MARK: - Views/,$$d' App/ETAPlayer.swift; sed '/^\/\/ MARK: - How it looks/,$$d' App/MenuBar.swift; cat ../tests/playlist_test.swift; } > $(OUT)/playlist_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header App/Bridge.h App/Etad.swift App/Output.swift App/Crossfeed.swift App/MetaEngine.swift $(LIST) $(RADIO) $(OUT)/RadioCore.o $(TAGS) $(OUT)/output.a $(OUT)/playlist_test.swift ../tests/list_test.swift -framework Security -o $(OUT)/playlist_test
	$(OUT)/playlist_test
	{ sed '/^\/\/ MARK: - Views/,$$d' App/ETAPlayer.swift; cat ../tests/listening_log_test.swift; } > $(OUT)/listening_log_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header App/Bridge.h App/Etad.swift App/Output.swift App/Crossfeed.swift App/MetaEngine.swift App/ListeningLog.swift $(LIST) $(RADIO) $(OUT)/RadioCore.o $(TAGS) $(OUT)/output.a $(OUT)/listening_log_test.swift -framework Security -o $(OUT)/listening_log_test
	$(OUT)/listening_log_test
	{ sed '/^\/\/ MARK: - How it looks/,$$d' App/Tidy.swift; cat ../tests/tidy_test.swift; } > $(OUT)/tidy_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header $(LIBCORE).h App/MetaEngine.swift App/CoverCopy.swift $(TAGS) $(OUT)/tidy_test.swift -o $(OUT)/tidy_test
	$(OUT)/tidy_test
	{ sed '/^\/\/ MARK: - How it looks/,$$d' App/OddNumbers.swift; cat ../tests/odd_numbers_test.swift; } > $(OUT)/odd_numbers_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header $(LIBCORE).h $(filter-out %/CoverFlow.swift %/Covers.swift %/SearchBubble.swift,$(LIBRARY)) App/Cover.swift App/CoverHue.swift $(OUT)/LibraryCore.o $(OUT)/odd_numbers_test.swift -o $(OUT)/odd_numbers_test
	$(OUT)/odd_numbers_test
	{ sed 's/^@main enum Start/enum Start/' App/ETAPlayer.swift; cat ../tests/window_test.swift; } > $(OUT)/window_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header App/Bridge.h $(filter-out App/ETAPlayer.swift,$(WHOLE)) $(OUT)/window_test.swift $(OUT)/RadioCore.o $(OUT)/LibraryCore.o $(OUT)/output.a $(OUT)/cd.o $(OUT)/art_query.o -framework AudioToolbox -framework CoreAudio -o $(OUT)/window_test
	CFFIXED_USER_HOME=$$(mktemp -d) $(OUT)/window_test

ADDONS ?= $(HOME)/Library/Application Support/ETA/Add-ons
addon:
	[ -n "$(META)" ]
	mkdir -p "$(ADDONS)"
	cp "$(META)" "$(ADDONS)/eta-meta.new" && sh ../packaging/mac-sign.sh -i eta-meta "$(ADDONS)/eta-meta.new" && mv -f "$(ADDONS)/eta-meta.new" "$(ADDONS)/eta-meta"
# "make addon-suggest SUGGEST=<whole path to eta-suggest>": the same for the engine of the moods.
addon-suggest:
	[ -n "$(SUGGEST)" ]
	mkdir -p "$(ADDONS)"
	cp "$(SUGGEST)" "$(ADDONS)/eta-suggest.new" && sh ../packaging/mac-sign.sh -i eta-suggest "$(ADDONS)/eta-suggest.new" && mv -f "$(ADDONS)/eta-suggest.new" "$(ADDONS)/eta-suggest"
.PHONY: app check test-app addon addon-suggest
