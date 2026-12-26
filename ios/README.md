# ETA Remote

An iPhone app that steers ETA Player on your Mac, and Apple's Music app through it. It sends button presses, never music.

**Status:** first version, not released. Tested on a Mac only, not on an iPhone yet.

## Put it on your own iPhone

1. Open `ETA Remote.xcodeproj` in Xcode, and connect the iPhone with its cable. Xcode may first download its support for your iOS.
2. Xcode > Settings > Accounts: sign in with your Apple Account.
3. Click **ETA Remote** at the top left, then **Signing & Capabilities**, and choose your team.
4. Choose your iPhone at the top and press the play button.

With a free account the app must be installed again every 7 days.

## Connect

In ETA Player, choose "iPhone Remote…" in the ... menu at the top and switch it on. Scan the code with the iPhone's Camera app. Both must be on the same network.

## How it is protected

Each code holds a key of 256 random bits, which encrypts the connection (TLS with a pre-shared key). Without it there is no connection. A phone can only do what `Press` in `mac/App/RemoteLink.swift` lists: play, pause, skip, move in a song, pick a song from the list, and choose a receiver or play mode. "Disconnect All" in ETA Player makes a new key.
