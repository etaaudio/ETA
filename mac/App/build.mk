# ETA Player.app (the Mac music player). Included by mac/Makefile.
# The binary is built without spaces in its path (make can't quote targets), then bundled.
app: $(OUT)/eta-player

$(OUT)/eta-player: App/ETAPlayer.swift App/Info.plist App/ETAPlayer.icns
	@mkdir -p $(OUT)
	swiftc -O -swift-version 5 -parse-as-library -target $(ARCH)-apple-macos14.0 App/ETAPlayer.swift -o $@
	rm -rf "$(OUT)/ETA Player.app" && mkdir -p "$(OUT)/ETA Player.app/Contents/MacOS"
	mkdir -p "$(OUT)/ETA Player.app/Contents/Resources"
	cp App/Info.plist "$(OUT)/ETA Player.app/Contents/Info.plist"
	cp App/ETAPlayer.icns "$(OUT)/ETA Player.app/Contents/Resources/"
	cp $@ "$(OUT)/ETA Player.app/Contents/MacOS/ETA Player"
	codesign -s - -f "$(OUT)/ETA Player.app"

.PHONY: app
