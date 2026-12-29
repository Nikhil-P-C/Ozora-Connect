# Ozora Connect 1.28ff

Offline, phone-to-phone voice calls over Wi-Fi Direct. No internet, router or SIM. Written in C++ on the Ozora 2D
framework (SDL3), with the Ozora Mail menu look.

| Radar | Linked | Incoming | On air |
|---|---|---|---|
| ![](docs/1-radar.png) | ![](docs/2-linked.png) | ![](docs/3-incoming.png) | ![](docs/4-active.png) |

Screenshots come from the desktop development build with a test tone instead of a microphone.

## Build the APK

**Android Studio:** open this folder, let it install the NDK and CMake 3.22.1 when asked, then Run. The first build
downloads SDL3, SDL_ttf, FreeType and Opus from GitHub, so it needs internet once.

**GitHub (no local setup):** push this folder to a repository. `.github/workflows/android.yml` builds the APK; download it
from the run's "Artifacts".

Install the same APK on both phones (Android 9 or newer).

## Use

1. Turn Wi-Fi on (no network needed). Open the app on both phones and allow the permissions.
   On Android 12 and older, location must also be switched on for discovery.
2. On one phone tap the other on the radar. Accept Android's invitation on the second phone.
3. Press CALL. The other phone rings. ACCEPT.

Dots on the radar show that a phone was found. Their position is not a direction or distance.

## Saved devices

Tap SAVE next to a phone on the radar (or SAVE DEVICE once linked) and give it a name. Saved phones are listed first,
show OUT OF RANGE when not found, and link with one tap when nearby. EDIT renames or forgets them.

## Chat and pictures

Once two phones are linked, the CHAT button (top right, visible in every call state) opens a text chat with
picture sharing, over the same Wi-Fi Direct link used for calls — still no internet.

* Text and pictures are delivered reliably: each message is retried with backoff until the other phone
  acknowledges it, for up to 45 seconds, even over a lossy link. A message shows SENDING..., then JUST NOW once
  delivered, or FAILED - TAP TO RETRY if the other phone can't be reached.
* Pictures are downscaled and re-compressed before sending (to at most 1280 px on the long side, aiming for under
  700 KB) so they move over the radio link in a reasonable time; the original file is kept for TAP TO RETRY. Tap a
  picture bubble to view it full-screen. Received pictures are saved to this phone's Pictures folder.
* On Android, the IMG button opens the system picture picker, and you can also "Share" a picture into Ozora Connect
  from Photos or another app while a chat is open.
* Chat history lives only in memory for as long as the app is running — it is not saved to disk, and is cleared if
  you link to a different phone.

**Deliberately not here:** screen sharing/snapshots, keystroke logging and remote command execution were asked for
during development and declined — those are the building blocks of remote-access spyware regardless of the stated
reason, and this project does not include them.

## Range

Wi-Fi Direct is rated up to about 200 m in ideal conditions; expect less between two phones, and much less through
walls. PREFER RANGE (Settings, on by default) asks Android 10+ for a 2.4 GHz link when this phone starts it. Phones may
ignore the request.

## What is C++ and what is not

| Part | Where | Language |
|---|---|---|
| Screens and drawing | `screens/`, `ui/`, `framework/` | C++ |
| Call signalling, chat/picture transport, UDP sockets | `net/` | C++ (POSIX sockets) |
| Jitter buffer, Opus, AAudio | `audio/` | C++ |
| Picture resize/compression (JPEG, via stb_image) | `image/` | C++ |
| Wi-Fi Direct, permissions, ringtone, audio routing, foreground service, picture picker/share | `app/src/main/java/com/ozora/connect/` | **Java** |
| SDL's activity and surface glue | `app/src/main/java/org/libsdl/app/` | **Java** (from SDL, unmodified) |

Android has no native (NDK) API for Wi-Fi Direct, so the two Java files cannot be replaced with C++. They forward calls
and contain no call logic. No Kotlin is used.

## How a call works

One UDP socket (port 47128) carries everything. The client says HELLO to the group owner; then INVITE, ACCEPT and BYE
control the call. Voice is 48 kHz mono Opus in 20 ms frames with forward error correction. The receiver keeps a small
adaptive jitter buffer and conceals lost frames. The link is encrypted by Wi-Fi Direct (WPA2); the app adds no
encryption of its own.

## Desktop development build (Linux)

```
cmake -S app/src/main/cpp -B build -G Ninja && cmake --build build && ctest --test-dir build
./build/ozoraconnect --name ALPHA --fake-audio &  ./build/ozoraconnect --name BRAVO --fake-audio
```

Two copies on one computer stand in for two phones (`link/LanLink.cpp`).

## Status

* Tested here: the C++ call engine (two sessions over UDP on one machine, with 10% of one direction's voice packets
  dropped) and two running copies of the desktop app completing a call; the chat/picture transport (two sessions,
  with a third of all chat/image/ack packets each way dropped, proving retries recover a lost message and a lost
  picture) and two running copies of the desktop app sending text and a picture to each other and viewing it full-screen.
* Checked for compile errors only: the Java bridge (including the picture picker and share-intent handling), JNI
  code and AAudio code.
* **Not tested: the APK build and anything on a real phone**, including Wi-Fi Direct, echo cancellation, delay, range,
  background behaviour, and the Android picture picker/share flow.

Range is whatever the two phones' Wi-Fi radios manage. Start at a few metres, then try 50 to 100 m in the open. Kilometre
range is not realistic with ordinary phones.

## Credits

Emoji font: Twemoji (see `app/src/main/assets/Fonts/Twemoji-LICENSE.txt`). Fonts and framework come from Ozora Mail.
