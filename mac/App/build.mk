# ETA Player.app (the Mac music player). Included by mac/Makefile.
# The binary is built without spaces in its path (make can't quote targets), then bundled.
# The app carries ETA's system parts in Contents/Resources/Install and installs them itself
# (Installer/install.sh, with an administrator's password), so the DMG is drag-to-Applications.
# TUI=<path to eta-tui> adds eta-tui to them: by default a local cargo build, if there is one.
TUI ?= $(wildcard ../eta-receiver/tools/eta-tui/target/release/eta-tui)
APP := $(OUT)/ETA Player.app
LIBRARY := $(addprefix ../eta-library/,Library.swift FolderScan.swift FLACHeader.swift Tempo.swift CoverFlow.swift)   # it uses App/Cover.swift, CoverHue.swift and DSDTags.swift
# The library's innermost loops, in C.
LIBCORE := ../eta-library/LibraryCore

app: $(OUT)/eta-player driver daemon cli
	rm -rf "$(APP)" && mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources/Install"
	cp App/Info.plist "$(APP)/Contents/Info.plist"
	plutil -replace CFBundleShortVersionString -string "$$(cat ../VERSION)" "$(APP)/Contents/Info.plist"   # not the driver's: a changed driver restarts Core Audio
	cp App/ETAPlayer.icns App/Assets.car "$(APP)/Contents/Resources/"   # the icon: tools/app_icon.py
	cp $(OUT)/eta-player "$(APP)/Contents/MacOS/ETA Player"
	cp -R $(OUT)/ETA.driver "$(APP)/Contents/Resources/Install/"
	cp $(OUT)/etad $(OUT)/eta Installer/install.sh Installer/uninstall.sh Installer/com.etaaudio.etad.plist "$(APP)/Contents/Resources/Install/"
	cp $(SENDER)/Daemon/etad.conf "$(APP)/Contents/Resources/Install/etad.conf"
	cp ../eta-sender/man/eta.1 ../eta-receiver/man/eta-tui.1 ../eta-sender/man/etad.8 "$(APP)/Contents/Resources/Install/"
	[ -z "$(TUI)" ] || cp "$(TUI)" "$(APP)/Contents/Resources/Install/eta-tui"
	date +%s > "$(APP)/Contents/Resources/Install/build"   # which parts are newer: ETA Player never installs older ones
	codesign -s - -f "$(APP)"

$(OUT)/LibraryCore.o: $(LIBCORE).c $(LIBCORE).h
	@mkdir -p $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c $(LIBCORE).c -o $@

$(OUT)/eta-player: App/ETAPlayer.swift App/DSDTags.swift App/Cover.swift App/CoverHue.swift App/Install.swift App/UpdateReceiver.swift App/CheckUpdate.swift App/Remote.swift App/RemoteBell.swift App/RemoteLink.swift App/MusicApp.swift App/MediaKeys.swift App/SmallPlayer.swift $(SENDER)/App/EtaPanel.swift $(LIBRARY) $(OUT)/LibraryCore.o App/Info.plist App/ETAPlayer.icns App/Assets.car
	@mkdir -p $(OUT)
	swiftc -O -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header $(LIBCORE).h App/ETAPlayer.swift App/DSDTags.swift App/Cover.swift App/CoverHue.swift App/Install.swift App/UpdateReceiver.swift App/CheckUpdate.swift App/Remote.swift App/RemoteBell.swift App/RemoteLink.swift App/MusicApp.swift App/MediaKeys.swift App/SmallPlayer.swift $(SENDER)/App/EtaPanel.swift $(LIBRARY) $(OUT)/LibraryCore.o -o $@

# Which release "Check for update" offers, on answers like GitHub's (nothing is asked over the network).
test-app:
	@mkdir -p $(OUT)
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/CheckUpdate.swift App/UpdateReceiver.swift ../tests/check_update_test.swift -o $(OUT)/check_update_test
	$(OUT)/check_update_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/DSDTags.swift App/Cover.swift App/CoverHue.swift ../tests/cover_test.swift -o $(OUT)/cover_test
	$(OUT)/cover_test
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/RemoteLink.swift ../tests/remote_test.swift -o $(OUT)/remote_test
	$(OUT)/remote_test
	{ sed -n '/^struct Told/,/^}/p' App/MediaKeys.swift; cat ../tests/media_keys_test.swift; } > $(OUT)/media_keys_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 $(OUT)/media_keys_test.swift -o $(OUT)/media_keys_test
	$(OUT)/media_keys_test
	{ sed '/^\/\/ MARK: - Views/,$$d' App/ETAPlayer.swift; cat ../tests/playlist_test.swift; } > $(OUT)/playlist_test.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/DSDTags.swift $(OUT)/playlist_test.swift -o $(OUT)/playlist_test
	$(OUT)/playlist_test

.PHONY: app test-app
