# Streamer Presence

Streamer Presence is a small Windows desktop utility for Streamlabs Desktop. It uses local person detection to switch to a BRB scene and mute your selected microphone when you leave the camera, then restores the previous scene and microphone state when you return.

**Downloads:** [Official GitHub releases](https://github.com/justinthefortunate/StreamerPresence/releases). Windows x64, v0.1.0.

## FEATURES

✨Automatic BRB switching✨  
    Switches to your BRB scene when you leave the camera and restores your previous scene when you return.  
✨Automatic microphone control✨  
    Mutes your microphone while you're away and preserves your previous mute state.  
✨Local AI person detection✨  
    Runs entirely on your CPU without a dedicated GPU, cloud services or subscriptions.  
✨Privacy focused✨  
    No video or audio recording, uploads or analytics.  
✨Customizable detection✨  
    Adjustable absence and return delays, sensitivity, detection rate and live preview.  
✨Automatic recovery✨  
    Monitors camera and Streamlabs connectivity and attempts safe recovery from interruptions.  
✨Flexible automation✨  
    Scene exclusions, manual override protection and an optional global pause/resume hotkey.  
✨Set it and forget it✨  
    Remembers your settings, starts with Windows, runs quietly in the system tray and checks for updates.  
✨Free and open source✨  
    MIT-licensed with no paid features.  

## Requirements

- 64-bit Windows 10 or 11 (live testing performed on Windows 10).
- Streamlabs Desktop with its official virtual webcam installed. Streamlabs Desktop 1.22.5 was used in live testing.
- A webcam source, normal streaming scene, BRB scene, and the same selected microphone source available in both scenes.
- No separate Python installation, AI API account, or GPU required.

## First-time setup

1. Install Streamer Presence from its Windows installer.
2. Open Streamlabs Desktop and select your normal streaming scene.
3. Open Streamer Presence. Refresh the source list if necessary.
4. Select the webcam source, microphone, and BRB scene.
5. Prepare the webcam and choose the Streamlabs virtual camera if prompted.
6. Verify the preview shows only the intended webcam source, then enable automation.
7. Test leaving and returning while offline before using it during a broadcast.

Once approved, the app remembers the configuration. Start with Windows and Automatically enable automation on launch are enabled by default; both can be changed under Advanced settings. Closing the window minimizes the app to its notification-area icon; use the tray menu to pause or exit.

## Controls

- Absence and return delay: both default to zero seconds.
- Detection FPS: 1–5, default 2.
- Detection sensitivity: confidence threshold 15–80%, default 35%. Lower values accept weaker detections.
- Advanced settings: startup preferences, preview boxes, tray notifications, status indicators, diagnostic logging, optional global pause/resume hotkey, and excluded scenes.

## Recovery and safety

Person detection is not infallible. Check the preview and test offline. Brief occlusion, low light, a frozen feed or a changed camera configuration can affect detection. Automation respects observable manual changes and preserves a previously muted microphone. It does not replay uncertain writes. It attempts camera and connection recovery when safe, including a verified camera-only interruption during an app-owned BRB. If a transition or connection is uncertain, automation may pause and require manual review. Verify the live microphone and scene before re-enabling. Polling cannot distinguish every manual action (for example, setting an already-muted microphone to muted again).

The background watchdog checks camera/API health every minute and records process resource counters hourly while monitoring. Normal frame-freshness checks continue more frequently. A blocked driver may prevent recovery; the app does not forcibly restart Streamlabs.

## Privacy and networking

Detection runs locally on CPU. The app communicates with Streamlabs Desktop via loopback TCP (127.0.0.1:28194), uses the selected virtual webcam, and does not intentionally record or upload video or audio. Optional local diagnostic logs contain operational messages and resource counters; review them before sharing. Settings and transition safety state are stored per Windows user. The app checks GitHub for a newer public release at startup; downloads are made only when approved. GitHub receives ordinary HTTPS request metadata. There is no analytics or cloud inference integration.

## Troubleshooting

- No sources: open Streamlabs Desktop and refresh.
- Camera unavailable: install/enable the official Streamlabs virtual webcam in Streamlabs, verify the selected source, and follow the app's recovery instructions.
- Microphone unavailable: confirm the selected source is available in both normal and BRB scenes.
- Attention required: verify scene and microphone state manually before enabling automation.
- Diagnostic logs: Advanced settings > Open diagnostic log folder.

## Development and release

Native C++20, wxWidgets, OpenCV DNN, Boost.Asio/JSON and Windows DirectShow/WinHTTP. The consolidated native source has passed an independent Windows build, all eight regression suites and installer smoke tests. See docs/dependency-audit.md for the reviewed vcpkg revision. To build locally, use CMake with the reviewed vcpkg toolchain, an x64 static triplet, Visual Studio 2022 C++ tools, and SP_BUILD_GUI=ON; enable SP_BUILD_DETECTOR to build the benchmark. Run ctest --test-dir build -C Release --output-on-failure after compiling. The installer and application are currently unsigned; Windows may display a SmartScreen warning. Windows-only for this release; macOS is not implemented.

Third-party components retain their own licenses. See THIRD_PARTY_NOTICES.md and the license files shipped with the installer. Original Streamer Presence source code is licensed under the [MIT License](LICENSE). The bundled model and third-party components remain under their respective licenses.

Streamer Presence is an independent utility and is not affiliated with or endorsed by Streamlabs.
