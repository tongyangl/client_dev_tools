# DroidLens

<p align="center">
  <strong>A lightweight, native macOS multi-platform mobile debugging &amp; mirroring companion</strong><br/>
  Unified workflow for <strong>Android</strong> · <strong>HarmonyOS NEXT</strong> · <strong>iOS (Physical Devices &amp; Simulators)</strong>
</p>

<p align="center">
  <a href="README.md">简体中文</a> · <strong>English</strong>
</p>

<p align="center">
  <img alt="Platform" src="https://img.shields.io/badge/macOS-13.0%2B-000000?logo=apple&logoColor=white" />
  <img alt="Language" src="https://img.shields.io/badge/C%2B%2B20%20%2F%20ObjC%2B%2B-Qt%206-41CD52?logo=qt&logoColor=white" />
  <img alt="Targets" src="https://img.shields.io/badge/Targets-Android%20%7C%20HarmonyOS%20NEXT%20%7C%20iOS-007AFF" />
  <a href="https://github.com/tongyangl/client_dev_tools/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/tongyangl/client_dev_tools?label=Download%20DMG&color=blue" /></a>
  <a href="LICENSE"><img alt="License" src="https://img.shields.io/badge/License-MIT-green" /></a>
</p>

<p align="center">
  <a href="https://github.com/tongyangl/client_dev_tools/releases/latest"><strong>⬇️ Download Latest macOS (arm64) DMG</strong></a>
</p>

![DroidLens Workspace Preview](docs/images/droidlens-preview.jpg)

> **Workspace Overview**: Segmented top bar (**Interact / Inspect / Measure**) with live foreground status pill; 4-pane collapsible layout (**Device Sidebar + View Tree + Central Mirror & Measurement Canvas + Property Inspector**); full-width bottom 5-in-1 drawer (**Logcat/HiLog/Syslog · Page Stack · System Switches · Schema DeepLink · Run Log**).

---

## Table of Contents

- [Quick Download & Installation](#quick-download--installation)
- [Why DroidLens?](#why-droidlens)
- [Cross-Platform Capability Matrix](#cross-platform-capability-matrix)
- [Core Features](#core-features)
  - [1. Low-Memory 60fps Mirroring & Remote Control](#1-low-memory-60fps-mirroring--remote-control)
  - [2. Multi-Engine View Hierarchy Inspector & Live Runtime Editing](#2-multi-engine-view-hierarchy-inspector--live-runtime-editing)
  - [3. Visual Precision & Spatial Measurement Suite](#3-visual-precision--spatial-measurement-suite)
  - [4. Bottom 5-in-1 Debugging Drawer](#4-bottom-5-in-1-debugging-drawer)
  - [5. Native macOS Polish & In-App Updates](#5-native-macos-polish--in-app-updates)
- [Keyboard Shortcuts](#keyboard-shortcuts)
- [Architecture & Project Layout](#architecture--project-layout)
- [Requirements & Dependencies](#requirements--dependencies)
- [Build, CLI Diagnostics & Unit Tests](#build-cli-diagnostics--unit-tests)
- [Self-Contained DMG Packaging & Release](#self-contained-dmg-packaging--release)
- [License](#license)

---

## Quick Download & Installation

1. Download the latest `DroidLens-<version>-arm64.dmg` from [**GitHub Releases**](https://github.com/tongyangl/client_dev_tools/releases/latest).
2. Open the DMG and drag `DroidLens.app` into `/Applications`.
3. **First-launch note**: Because release builds currently use ad-hoc signing without Apple Notarization, if macOS Gatekeeper warns that the app is damaged or from an unidentified developer, clear the quarantine attribute once in Terminal:

```bash
xattr -cr /Applications/DroidLens.app
```

> On first launch, DroidLens runs an automatic Environment Check wizard to detect local `adb`, `hdc`, and Xcode CLI tools. Qt 6, FFmpeg, and `scrcpy-server` are bundled inside the DMG—no extra runtime libraries needed.

---

## Why DroidLens?

Mobile developers and QA engineers often juggle half a dozen disconnected tools every day: `scrcpy` + Layout Inspector + CodeLocator + `adb` for Android; DevEco + `hdc` + `uitest` for HarmonyOS NEXT; QuickTime + Simulator + Lookin + Xcode for iOS.

**DroidLens** unifies those high-frequency workflows into a single native macOS desktop companion:

- **Native Performance & Ultra-Low Memory (~90 MB)**: Built with **C++20 / Objective-C++20 + Qt 6 Widgets** and native Apple frameworks (`VideoToolbox`, `Accelerate/vImage`, `CoreMediaIO`, `IOSurface`). **Zero Electron, zero WebView, and deliberately no OpenGL/OpenGLWidgets**, completely avoiding macOS `AppleMetalOpenGLRenderer`'s ~430 MB memory overhead. Pure `QWidget` partial repaints backed by a 3-slot reused `QImage::Format_RGB32` frame buffer deliver smooth 60fps mirroring.
- **Unified Device Discovery**: Automatically fuses devices discovered via ADB, HDC, `usbmuxd`, `xcrun devicectl`, and `xcrun simctl` into one sidebar—switch between Android, HarmonyOS NEXT, and iOS devices/simulators with a single click.
- **Multi-Engine Automatic Fallback**: Inspect UI trees out of the box without touching app code; if your app integrates **CodeLocator** (Android) or **LookinServer** (iOS), DroidLens seamlessly unlocks full property inspection and **live runtime UI editing**.
- **Self-Contained Distribution**: Ships as a standalone `arm64` DMG verified to have zero Homebrew/local path leaks, complete with SHA-256 verified in-app updates.

---

## Cross-Platform Capability Matrix

| Feature | Android | HarmonyOS NEXT | iOS Physical Device | iOS Simulator |
| :--- | :--- | :--- | :--- | :--- |
| **Live Mirroring** | scrcpy 4.x/3.x/2.x + VideoToolbox HW decode (60fps) | `uitest` 8012 dual TCP RPC JPEG stream (auto snapshot fallback & recovery) | Native `CoreMediaIO` capture | Runtime `dlopen` `CoreSimulator` / `SimulatorKit` zero-copy `IOSurface` (`simctl` fallback) |
| **Remote Input** | scrcpy control channel (touch, swipe, wheel, keys, IME) | `uitest` 8012 dedicated control channel + `hdc` fallback | USB WDA (`8100`) 80ms segmented drag or full gesture mode | 320B `IndigoHID` millisecond touch, swipe, left-edge back, hardware buttons & USB HID keys |
| **View Tree Engines** | CodeLocator → UIAutomator → Dumpsys 3-tier fallback | UITest JSON ↔ ArkUI Hidumper | LookinServer (`usbmuxd` ports `47175..47179`) | LookinServer (localhost ports `47164..47169`) |
| **Live Runtime Edit** | Yes (CodeLocator: text, colors, font size, alpha, visibility, padding) | — | Yes (Lookin: text, colors, font size, alpha, visibility) | Yes (Lookin: text, colors, font size, alpha, visibility) |
| **Locator Codegen** | `UiAutomator` / `Espresso` | `Hypium (ON)` / `Hypium (BY)` | `XCUITest` / `NSPredicate` | `XCUITest` / `NSPredicate` |
| **Live Log Stream** | Logcat (8,000-line ring buffer + foreground PID filter) | HiLog (8,000-line ring buffer) | Syslog (`idevicesyslog`, 8,000-line buffer) | Syslog (`simctl`, 8,000-line buffer) |
| **Page Stack** | Tasks / Activity / Fragment / Windows (3-column) | Ability / Window stack | ViewController / Window hierarchy | ViewController / Window hierarchy |
| **Drag & Drop Install** | `.apk` | `.hap` / `.hsp` | `.ipa` | `.app` |
| **Clipboard Sync** | Bidirectional clipboard + auto-sync + push & paste | — | — | Push text to simulator pasteboard |
| **Debug Switches** | Layout bounds / GPU overdraw / Anim scale / ADB 5037 restart | Layout bounds | WDA 80ms segmented drag toggle | — |
| **Ruler & Size Units** | `dp` / `px` / `sp` | `vp` / `px` / `sp` | `pt` / `px` | `pt` / `px` |

---

## Core Features

### 1. Low-Memory 60fps Mirroring & Remote Control

- **Android (scrcpy Protocol + Apple Hardware Pipeline)**
  - Native C++ scrcpy protocol encoder/decoder supporting scrcpy `4.x / 3.x / 2.x` servers.
  - FFmpeg **VideoToolbox** hardware decoding + Apple **Accelerate / vImage SIMD** color conversion into a lock-free 3-slot reused `LatestFrameBuffer` (`QImage::Format_RGB32`).
  - Full mouse/touch, scroll wheel, navigation keys, keyboard & IME text commit, plus **bidirectional clipboard auto-sync** and one-click *Push & Paste*.
- **HarmonyOS NEXT (HDC + uitest 8012 Dual Channels)**
  - Dual TCP RPC sessions on port `8012` for high-FPS JPEG streaming and a bounded 24-action input control queue.
  - Built-in stop-capture drain state machine with automatic snapshot fallback and background reconnection.
- **iOS (CoreMediaIO + WDA for Devices / Zero-Copy IOSurface + IndigoHID for Simulators)**
  - **Physical Devices**: Captures USB screen video via `CoreMediaIO` / `AVFoundation`; forwards touch input over `usbmuxd` to WebDriverAgent (`8100`) with toggleable **80ms low-latency segmented dragging** vs. **full gesture mode**, anti-accidental-tap protection, and scroll coalescing.
  - **Simulators**: Dynamically loads private `CoreSimulator` / `SimulatorKit` frameworks via `dlopen` for zero-copy **IOSurface** frames and injects millisecond-latency **320B IndigoHID** touch, swipe, edge-back, hardware button, and HID keyboard events.
- **Quick Action Pill & Drag-and-Drop App Install**
  - Floating bottom action bar: Back, Home, Recents, Save Screenshot to `Downloads`, Install Package, Clear Foreground App Data, and Force Stop App.
  - Drag and drop `.apk`, `.hap`, `.hsp`, `.ipa`, or `.app` directly onto the window to install onto the active device.

### 2. Multi-Engine View Hierarchy Inspector & Live Runtime Editing

- **Unified Compact `ViewTreeArena`**: Normalizes heterogeneous platform hierarchies into a flat cache-friendly arena for instant hit-testing, overlapping-node cycling, inspection, and locator generation.
- **Automatic Engine Fallback**:
  - **Android**: `CodeLocator` (broadcast/remote file protocol) → `UIAutomator` (standard & compressed) → `Dumpsys` fallback, with an inline amber banner whenever a fallback occurs.
  - **HarmonyOS NEXT**: `UITest JSON` (`uitest dumpLayout`) ↔ `ArkUI Hidumper` (`hidumper WindowManagerService -element`).
  - **iOS**: Native `Peertalk` framing + `NSKeyedArchiver` codec compatible with open-source **LookinServer**.
- **Smart Tree Navigation & Filtering**:
  - Switch between **Hierarchy Tree** and **Grouped-by-Class** views.
  - 6 color-coded category chips (**Button / Text / Image / List / Container / Other**), live keyword search (ID, class, text), plus **Visible Only** and **Clickable Only** toggles.
  - Cycle through overlapping nodes under the cursor with synchronized highlighting across canvas, tree, and properties.
- **Property Inspector, Locator Codegen & Context Menu**:
  - Inspect class, Resource ID, text, content description, pixel & `dp/vp/pt` bounds, visibility, alpha, text/background color swatches, font size, drawable tag, Padding/Margin, state flags, memory address, host ViewController, and ivar name. Double-click any row to copy its value.
  - One-click automation locator copy: `UiAutomator`, `Espresso`, `Hypium (ON/BY)`, `XCUITest`, and `NSPredicate`.
  - Right-click context menu: copy ID/text/class/bounds/locator, select parent/sibling, filter by same class, set as measure baseline, tap widget center, crop widget screenshot (to clipboard or `Downloads`), and quick hide / 0.35 alpha toggle.
- **Live Runtime Editing (`RuntimeEditPanel`)**:
  - Modify **text, text color, font size (`sp`/`pt`), background color, opacity, visibility (`VISIBLE`/`INVISIBLE`/`GONE`), and padding (Android)** on the fly without recompiling via CodeLocator (Android) or LookinServer (iOS).

### 3. Visual Precision & Spatial Measurement Suite

- **Three Canvas Modes**:
  - **Interact (`1`)**: Normal remote touch & keyboard control.
  - **Inspect (`2`)**: Hover-highlight widgets with floating summary tooltip (class, ID, size, color) and click to inspect.
  - **Measure (`3`)**: Lock a baseline widget and hover over any target widget to render redline horizontal/vertical distances and alignment guides in both `px` and `dp/vp/pt`.
- **Precision Overlays**:
  - Live `dp / vp / pt` rulers and cursor coordinate readout.
  - **Frame Freeze**: Pause transient animations or toasts for pixel-accurate color picking and measurement.
  - **Dual-Color All-Bounds Wireframe**: Toggle full-screen layout bounds overlay.
  - **3×3 Pixel Magnifier Eyedropper & Box Model**: Built right into the Property Inspector alongside **Margin / Padding / Content** visualization.
- **Minimal Floating Dock Mode**: Every side pane collapses independently with persisted widths (double-click splitter handles to reset to `184 / 244 / 288 px`). Hiding all side panes reveals a sleek **40px Minimal Float Dock** for distraction-free mirroring.

### 4. Bottom 5-in-1 Debugging Drawer

Starts collapsed (`34px`) at the bottom of the window and expands on click or shortcut:

1. **Multi-Platform Live Logs (`Logcat` / `HiLog` / `Syslog`)**: Virtualized `QListView` over an 8,000-entry ring buffer with level, keyword, **regex**, and **foreground app PID** filters plus async file export.
2. **3-Column Page Stack**: Side-by-side **Tasks / Activity (or Ability / VC)**, **Fragments**, and **Windows** trees with one-click refresh and component launching.
3. **System Debug Switches**: Toggle Layout Bounds, GPU Overdraw, Animation Scale (`0x`–`5x`), iOS WDA 80ms segmented drag, and **ADB 5037 server self-healing restart**.
4. **Schema / DeepLink Launcher**: Fire custom schemes, DeepLinks, or Universal Links (e.g., `myapp://detail?id=1`) directly on the active device.
5. **Run Log**: Timestamped internal telemetry, engine fallbacks, and action confirmations (capped at 400 lines).

### 5. Native macOS Polish & In-App Updates

- **System / Dark / Light** appearance cycling with custom Cocoa `MacWindowChrome.mm` integration and vector icons.
- **Startup Environment Check**: Automatically detects missing tools and shows actionable install hints.
- **Secure In-App Updates (`UpdateService`)**: Checks HTTPS `latest.json` feeds with strict SemVer & minimum macOS validation, plus streaming **SHA-256** verification on downloads.

---

## Keyboard Shortcuts

> On macOS, shortcuts use `Command (⌘)`. Single-key canvas shortcuts (`1`/`2`/`3`) automatically yield whenever a local text field has focus.

| Shortcut | Action |
| :--- | :--- |
| `1` / `2` / `3` | Switch canvas mode: **Interact / Inspect / Measure** |
| `⌘ R` | Capture current View hierarchy tree |
| `⌘ 1` / `⌘ 2` / `⌘ 3` | Toggle **Device Sidebar / View Tree / Property Inspector** |
| `⌘ I` | Open package installer dialog (`.apk` / `.hap` / `.hsp` / `.ipa` / `.app`) |
| `⌘ L` | Open / toggle bottom Live Log panel (Logcat / HiLog / Syslog) |
| `⌘ ⇧ S` | Open Page Stack tab and refresh immediately |
| `⌘ ⇧ E` | Open Environment Check dialog |
| `⌘ C` / `⌘ V` | Sync Android clipboard in Interact mode; copy selected node ID/class in Inspect mode (`⌘ C`) |
| `⌘ ⇧ C` / `⌘ ⇧ V` | Force pull Android clipboard / force push & paste local clipboard to Android |

---

## Architecture & Project Layout

[CMakeLists.txt](CMakeLists.txt) organizes the project into 4 cleanly decoupled targets:

1. **`droidlens_core`** (UI-free static library): Core utilities, ADB/scrcpy, HDC/HarmonyOS, iOS device/simulator backends, and the unified View Inspector—directly linkable by unit tests.
2. **`droidlens_update`** (UI-free static library): Standalone HTTPS manifest checker, streaming downloader, and SHA-256 verifier.
3. **`DroidLens.app`** (macOS Bundle GUI): Pure Qt 6 Widgets + Cocoa window chrome frontend.
4. **`test_droidlens_core`** (Qt Test suite): 24 unit & protocol tests covering parsers, coordinate mapping, and interaction state machines.

```text
.
├── CMakeLists.txt                # CMake build config (4 targets, C++20 / ObjC++20)
├── VERSION                       # Single-source strict SemVer version
├── LICENSE                       # MIT License
├── docs/images/                  # Documentation screenshots
├── resources/                    # BuildConfig.h.in & Info.plist.in templates
├── scripts/
│   ├── package_dmg.sh            # Self-contained arm64 DMG packager (BFS dylib rewrite + sign + smoke)
│   ├── create_update_manifest.py # Generates latest.json update manifest with SHA-256
│   └── release_tag.sh            # End-to-end build, test, package, git tag & GitHub Release
├── tests/
│   └── test_core_and_inspector.cpp  # 24 Qt Test unit & protocol tests
└── src/
    ├── main.cpp                  # GUI entry point & --check-env / --smoke-* CLI utilities
    ├── core/                     # Platform capabilities, device info, coordinate mapper, config, env checker
    ├── adb/                      # ADB client/runner, device manager, Logcat streamer
    ├── scrcpy/                   # scrcpy protocol, VideoToolbox decoder, vImage converter, 3-slot frame buffer
    ├── inspector/                # Unified UiNode / ViewTreeArena, CodeLocator/UIAutomator/Dumpsys/PageStack parsers
    ├── hdc/                      # HDC manager, uitest 8012 dual-channel mirror, HiLog, ArkUI/UITest parsers
    ├── ios/                      # usbmuxd client, CoreMediaIO & CoreSimulator bridges, WDA touch, Lookin, Syslog
    ├── update/                   # HTTPS manifest parser, streaming download & SHA-256 verification
    └── ui/                       # Main window, 4-pane stage, canvas, box model, runtime edit, drawer, theme & icons
```

---

## Requirements & Dependencies

### Build Environment

- **OS**: macOS 13.0 (Ventura) or later (Apple Silicon `arm64` recommended)
- **Toolchain**: Xcode Command Line Tools (Clang C++20 / ObjC++20), CMake ≥ 3.24, Ninja, pkg-config, Python 3
- **Libraries**: Qt 6 (`Core`, `Gui`, `Widgets`, `Network`, `Test`), FFmpeg (`libavcodec`, `libavutil`)

```bash
brew install cmake ninja pkg-config qt ffmpeg scrcpy android-platform-tools
```

### Runtime Platform Tools (Optional per Target Platform)

| Platform | Tools / Components | Notes |
| :--- | :--- | :--- |
| **Android** | `adb`, `scrcpy` (`scrcpy-server`) | Auto-detected from `ANDROID_HOME`, Homebrew, or `$PATH`. Integrate CodeLocator in your app to unlock live runtime editing. |
| **HarmonyOS NEXT** | `hdc` | Auto-detected from DevEco Studio, `OHOS_SDK_HOME` / `HOS_SDK_HOME` / `DEVECO_SDK_HOME`, or `$PATH`. |
| **iOS Device / Simulator** | Xcode (`xcrun devicectl`, `xcrun simctl`), `usbmuxd` | Optional: `libimobiledevice` (`idevicesyslog` for device logs), WebDriverAgent (device touch on port `8100`), LookinServer (View tree & runtime editing). |

---

## Build, CLI Diagnostics & Unit Tests

```bash
# 1. Configure & build (Release)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# 2. Run all 24 core unit & protocol tests
ctest --test-dir build --output-on-failure

# 3. Launch the desktop app
open build/DroidLens.app
```

### Headless CLI Diagnostics & Smoke Tests

```bash
# Check local toolchain & FFmpeg VideoToolbox hardware decoding availability
./build/DroidLens.app/Contents/MacOS/DroidLens --check-env

# Android mirroring smoke test (verifies >= 3 decoded frames)
./build/DroidLens.app/Contents/MacOS/DroidLens --smoke-mirror <ANDROID_SERIAL>

# HarmonyOS NEXT live stream & control channel smoke test
./build/DroidLens.app/Contents/MacOS/DroidLens --smoke-harmony <HDC_TARGET>

# iOS Simulator IOSurface capture + IndigoHID swipe smoke test
./build/DroidLens.app/Contents/MacOS/DroidLens --smoke-ios-sim <SIMULATOR_UDID>
```

---

## Self-Contained DMG Packaging & Release

### 1. Build a Self-Contained `arm64` DMG

```bash
./scripts/package_dmg.sh
```

The packaging pipeline outputs `dist/DroidLens-<VERSION>-arm64.dmg` and automatically enforces:
1. Strict `VERSION` ↔ `Info.plist` consistency check;
2. Bundling `scrcpy-server` (while intentionally leaving `adb` external to prevent daemon version clashes);
3. `macdeployqt` + **Python BFS dependency closure rewrite** into `Contents/Frameworks` using `@rpath`;
4. Full Mach-O verification asserting **zero `/opt/homebrew`, `/usr/local`, or `/Users/` path leaks**;
5. Bottom-up ad-hoc `codesign` with `--verify --deep --strict`;
6. Clean-`HOME` `--check-env` smoke test verifying `ffmpeg_hw`;
7. Maximum-compression `UDZO` (`zlib-level=9`) DMG creation with size and SHA-256 report.

### 2. Tag & Publish a GitHub Release

Requires GitHub CLI (`brew install gh && gh auth login`):

```bash
# Dry run: build with baked update feed URL -> run 24 tests -> package DMG -> generate latest.json
./scripts/release_tag.sh --dry-run

# Publish: create annotated v<VERSION> tag, push, and upload DMG + latest.json to GitHub Releases
./scripts/release_tag.sh
```

---

## License

DroidLens is released under the [MIT License](LICENSE). Third-party runtime dependencies (Qt 6, FFmpeg, `scrcpy-server`) remain subject to their respective licenses.

If **DroidLens** speeds up your mobile development or QA workflow, please consider giving it a **Star** ⭐ — issues, feature ideas, and PRs are always welcome!
