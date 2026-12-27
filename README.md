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

## What is C++ and what is not

| Part | Where | Language |
|---|---|---|
| Screens and drawing | `screens/`, `ui/`, `framework/` | C++ |
| Call signalling, UDP transport | `net/` | C++ (POSIX sockets) |
| Jitter buffer, Opus, AAudio | `audio/` | C++ |
| Wi-Fi Direct, permissions, ringtone, audio routing, foreground service | `app/src/main/java/com/ozora/connect/` | **Java** |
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
  dropped) and two running copies of the desktop app completing a call.
* Checked for compile errors only: the Java bridge, JNI code and AAudio code.
* **Not tested: the APK build and anything on a real phone**, including Wi-Fi Direct, echo cancellation, delay, range and
  background behaviour.

Range is whatever the two phones' Wi-Fi radios manage. Start at a few metres, then try 50 to 100 m in the open. Kilometre
range is not realistic with ordinary phones.

## Credits

Emoji font: Twemoji (see `app/src/main/assets/Fonts/Twemoji-LICENSE.txt`). Fonts and framework come from Ozora Mail.
