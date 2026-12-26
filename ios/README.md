# ETA Remote

An iPhone app that steers ETA Player on your Mac, and Apple's Music app through it. It sends button presses, never music.

**Status:** first version, not released. Tried on a real iPhone: it connects, and the buttons work in the app and on the Lock Screen.

## Put it on your own iPhone

1. Open `ETA Remote.xcodeproj` in Xcode, and connect the iPhone with its cable. Xcode may first download its support for your iOS.
2. Xcode > Settings > Accounts: sign in with your Apple Account.
3. Click **ETA Remote** at the top left, then **Signing & Capabilities**, and choose your team.
4. Choose your iPhone at the top and press the play button.

The iPhone needs Settings > Privacy & Security > Developer Mode. With a free account the app must be installed again every 7 days.

## Connect

In ETA Player, choose "iPhone Remote…" in the ... menu at the top and switch it on. Scan the code with the iPhone's Camera app. Both must be on the same network. If the Mac's firewall is on, it must let ETA Player accept incoming connections (System Settings > Network > Firewall > Options).

## On the Lock Screen and in the Dynamic Island

Open the app while music plays, and the song stays there with its buttons. iOS lets the app sleep in the background, so each press wakes it for a moment. When the Mac goes to the next song by itself, the iPhone doesn't hear of it: "Show what plays now" or any button brings it up to date. Doing that by itself needs Apple's push service, which free accounts don't have.

## How it is protected

Each code holds a key of 256 random bits, which encrypts the connection (TLS with a pre-shared key). Without it there is no connection. A phone can only do what `Press` in `mac/App/RemoteLink.swift` lists: play, pause, skip, move in a song, pick a song from the list, and choose a receiver or play mode. "Disconnect All" in ETA Player makes a new key.
