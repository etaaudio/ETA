# ETA Player.app (the Mac music player). Included by mac/Makefile.
# The binary is built without spaces in its path (make can't quote targets), then bundled.
# The app carries ETA's system parts in Contents/Resources/Install and installs them itself
# (Installer/install.sh, with an administrator's password), so the DMG is drag-to-Applications.
# TUI=<path to eta-tui> adds eta-tui to them: by default a local cargo build, if there is one.
TUI ?= $(wildcard ../eta-receiver/tools/eta-tui/target/release/eta-tui)
APP := $(OUT)/ETA Player.app
WIDGET := $(APP)/Contents/PlugIns/PlayerWidget.appex/Contents
WIDGETSRC := App/Widget.swift App/Moment.swift App/Etad.swift App/CoverHue.swift
LIBRARY := $(addprefix ../eta-library/,Library.swift Albums.swift WordList.swift FolderScan.swift FLACHeader.swift SoundFormat.swift Tempo.swift CoverFlow.swift Covers.swift SearchBubble.swift)   # it uses App/Cover.swift, CoverHue.swift and DSDTags.swift
# The library's innermost loops, in C.
LIBCORE := ../eta-library/LibraryCore

app: $(OUT)/eta-player $(OUT)/PlayerWidget driver daemon cli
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
	mkdir -p "$(WIDGET)/MacOS" "$(WIDGET)/Resources"
	cp App/Widget.plist "$(WIDGET)/Info.plist"
	for k in CFBundleShortVersionString CFBundleVersion; do plutil -replace $$k -string "$$(cat ../VERSION)" "$(WIDGET)/Info.plist"; done   # macOS remembers a widget by its version
	cp $(OUT)/PlayerWidget "$(WIDGET)/MacOS/"
	cp -R $(OUT)/Metadata.appintents "$(WIDGET)/Resources/"
	sh ../packaging/mac-sign.sh --entitlements App/Widget.entitlements "$(WIDGET:/Contents=)"
	sh ../packaging/mac-sign.sh "$(APP)"

$(OUT)/LibraryCore.o: $(LIBCORE).c $(LIBCORE).h
	@mkdir -p $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -target $(ARCH)-apple-macos14.0 -c $(LIBCORE).c -o $@

$(OUT)/eta-player: App/ETAPlayer.swift App/DSDTags.swift App/Cover.swift App/CoverHue.swift App/Install.swift App/UpdateReceiver.swift App/CheckUpdate.swift App/Remote.swift App/RemoteBell.swift App/RemoteLibrary.swift App/RemoteLink.swift App/MusicApp.swift App/MediaKeys.swift App/SmallPlayer.swift App/Etad.swift App/Moment.swift App/WidgetFeed.swift $(SENDER)/App/EtaPanel.swift $(LIBRARY) $(OUT)/LibraryCore.o App/Info.plist App/ETAPlayer.icns App/Assets.car
	@mkdir -p $(OUT)
	swiftc -O -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 -import-objc-header $(LIBCORE).h App/ETAPlayer.swift App/DSDTags.swift App/Cover.swift App/CoverHue.swift App/Install.swift App/UpdateReceiver.swift App/CheckUpdate.swift App/Remote.swift App/RemoteBell.swift App/RemoteLibrary.swift App/RemoteLink.swift App/MusicApp.swift App/MediaKeys.swift App/SmallPlayer.swift App/Etad.swift App/Moment.swift App/WidgetFeed.swift $(SENDER)/App/EtaPanel.swift $(LIBRARY) $(OUT)/LibraryCore.o -o $@

# What a receiver's state means, from the panel: the widget needs that alone.
$(OUT)/Tell.swift: $(SENDER)/App/EtaPanel.swift
	@mkdir -p $(OUT)
	{ echo "import SwiftUI"; sed -n '/^struct Tell/,/^}/p' $<; } > $@

# The widget, and the list of its buttons that macOS wants beside it (Xcode makes it in the same way).
$(OUT)/PlayerWidget: $(WIDGETSRC) $(OUT)/Tell.swift App/Widget.plist App/Widget.entitlements
	echo '["AppIntent"]' > $(OUT)/intents.json
	swiftc -O -wmo -swift-version 5 -parse-as-library -application-extension -module-name PlayerWidget -target $(ARCH)-apple-macos14.0 -Xlinker -e -Xlinker _NSExtensionMain \
		-emit-const-values-path $(OUT)/widget.swiftconstvalues -Xfrontend -const-gather-protocols-file -Xfrontend $(OUT)/intents.json $(WIDGETSRC) $(OUT)/Tell.swift -o $@
	for f in $(WIDGETSRC) $(OUT)/Tell.swift; do echo "$$PWD/$$f"; done > $(OUT)/widget.sources
	echo "$$PWD/$(OUT)/widget.swiftconstvalues" > $(OUT)/widget.constvalues
	rm -rf $(OUT)/Metadata.appintents
	xcrun appintentsmetadataprocessor --output $(OUT) --toolchain-dir "$$(dirname "$$(dirname "$$(dirname "$$(xcrun --find swiftc)")")")" --module-name PlayerWidget --sdk-root "$$(xcrun --show-sdk-path)" \
		--xcode-version "$$(xcodebuild -version | awk '/Build/ {print $$3}')" --platform-family macOS --deployment-target 14.0 --target-triple $(ARCH)-apple-macos14.0 \
		--source-file-list $(OUT)/widget.sources --swift-const-vals-list $(OUT)/widget.constvalues --force
	test -d $(OUT)/Metadata.appintents || { rm -f $@; exit 1; }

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
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/DSDTags.swift App/Etad.swift ../eta-library/SoundFormat.swift ../eta-library/FLACHeader.swift $(OUT)/playlist_test.swift -o $(OUT)/playlist_test
	$(OUT)/playlist_test
	$(MAKE) $(OUT)/Tell.swift
	swiftc -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/Moment.swift $(OUT)/Tell.swift ../tests/widget_test.swift -o $(OUT)/widget_test
	$(OUT)/widget_test

.PHONY: app test-app
