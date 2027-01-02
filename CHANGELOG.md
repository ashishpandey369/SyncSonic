# SyncSonic Changelog

All releases from **`v1.3.5`** onward are **Stable** builds.

## v1.4.3 — Stable (Ultra-Low-Latency Gaming Sync & Full Bug-Audit Fixes)
**Low-Latency Gaming & Simultaneous Output:**
- **Cut ~60 ms of hardcoded streaming lag:** Lowered network presentation target from `80 ms` to **`20 ms`** on both Windows (`NetworkHost`) and Android (`HostCaptureService`).
- **Tightened jitter buffer for real-time gaming:** Default buffer reduced to **`20 ms`** (configurable down to `5 ms`), hard-resync threshold tightened from `45 ms` to **`25 ms`**, and clock-drift tracking increased to `±0.8%` for faster lock-on.
- **Lowered WASAPI & Android hardware buffers:** Reduced Windows WASAPI capture/render buffers to **`20 ms` / `15 ms`** with `1 ms` real-time wakeup polling; reduced Android `AudioTrack` / `AudioRecord` buffers with `PERFORMANCE_MODE_LOW_LATENCY`.
- **True parallel multi-output playback on Android:** Gave each selected output `AudioTrack` its own writer thread fed by the exact same frame so Phone Speaker + Bluetooth/wired earphones play simultaneously instead of sequentially at half speed.
- **Consumer-side ring-buffer trimming:** All enabled Windows output workers trim stale backlog on their own consumer thread (100% SPSC-safe), keeping every output locked to live game audio with zero drift buildup.

**Fixed (Critical / High / Medium):**
- **Core (`v1.4.1`):** Fixed `AdpcmChannelState` padding bytes on the wire (explicit 5-byte unaligned-safe serialization), `AudioCodec::decode` 32-bit integer overflow, `parse_packet_header` overflow/null checks, premature playback start & destructive negative-drift resync loop in `SyncJitterBuffer`, off-by-one sample drop per 10 ms frame, `NaN`/`Inf` poisoning in DSP/calibrator/codec, and replaced `assert` with always-on `CHECK` macros.
- **Windows Engine (`v1.4.2`):** Fixed `SpscRingBuffer` producer-side `discard()` race, concurrent `dispatch_audio_frame()` race & dead `capture_loop()` on live source switch, `NetworkHost::stop()` socket close race, `Pcm16` MTU fragmentation (>1500 B split into ≤240-frame chunks), `SO_EXCLUSIVEADDRUSE`, multi-homed directed subnet broadcast via `GetAdaptersAddresses`, separate control/audio client addressing, `MediaPlayer` format-change/error handling & null-sample spin, 24-bit packed PCM + `nBlockAlign`, passthrough volume races, silent fallback speaker bug, `calibrate_endpoint()` `AUDCLNT_BUFFERFLAGS_SILENT`/192 kHz bugs, and `extern "C"` exception boundaries.
- **Windows App & Android (`v1.4.3`):** Fixed `_engine` use-after-free on exit/update while calibrating, UTF-8 vs. ANSI P/Invoke marshaling (`NativeBridge.cs`), updater path traversal / untrusted URI execution / `X`-close cancellation, atomic `.part` downloads, JSON type-mismatch aborts, `ScanLocalLibrary()` filter order, null-safe atomic `settings.json`, hot-plug cutting off in-app playback, async search/radio/lyrics races, EOF loop, offline update badge, Light-theme brush resources, Android port 47200 discovery/host collision (`pauseDiscovery`/`resumeDiscovery`), API 34+ `foregroundServiceType` crash + `MediaProjection.Callback`, `ReceiverHandle*` native UAF, JNI `channels`/bounds/null checks, `prepareForPackageInstall()` destroying `musicPlayer`, `READ_MEDIA_AUDIO` / `READ_EXTERNAL_STORAGE` permissions, `UpdateChecker` SemVer pre-release & relative redirects, `MusicCatalogRepository` atomic downloads & content URIs, float PCM audio tee, ViewModel races, `MainActivity` saved-state persistence, lyrics auto-scroll, scrub-on-release seek slider, EQ chip scroll, and unguarded external intents.
- **CI & Installer:** Required `android` job success before GitHub Release creation, added Windows test build check in CI, and prevented duplicate Windows Firewall rules on installer upgrade.

**Note on Wire Format:**
- `v1.4.1+` packs IMA-ADPCM per-channel state explicitly to 5 bytes (previously 8 bytes with 3 compiler padding bytes). Please update **both** Windows and Android clients to `v1.4.3+` for cross-device IMA-ADPCM streaming.

## v1.4.0 — Stable
**Fixed (Critical Compatibility Fix):**
- **Fixed crash on other Windows laptops (`libwinpthread-1.dll` missing):** Changed MinGW link options in `windows/engine/CMakeLists.txt` to `-static -static-libgcc -static-libstdc++` so `syncsonic_engine.dll` no longer requires external MinGW runtime DLLs (`libwinpthread-1.dll`, `libstdc++-6.dll`, `libgcc_s_seh-1.dll`) that aren't present on clean Windows 10/11 PCs.
- Added an automated `objdump -p` check in GitHub Actions (`.github/workflows/build.yml`) to fail the build if any dynamic MinGW runtime DLL dependency ever reappears.
- Bumped versions to Windows `1.4.0.0` / Android `1.4.0` (`versionCode 16`).

**Removed:**
- Removed dynamic runtime dependency on `libwinpthread-1.dll`.

## v1.3.9 — Stable
**Added:**
- **Auto-resume Android APK install after granting permission:** Added a `LifecycleEventObserver` (`ON_RESUME`) that automatically triggers the downloaded APK installer the moment you return from **"Install unknown apps"** settings.
- **Persistent Android CI signing support:** Updated `.github/workflows/build.yml` to restore `ANDROID_KEYSTORE_BASE64` into `~/.android/debug.keystore` so future APK updates share the same signature and install cleanly in place without `"App not installed"`.

**Changed / Fixed:**
- Added `prepareForPackageInstall()` to stop foreground streaming services (`ReceiverService`, `HostCaptureService`) and release audio playback before launching the Android package installer.
- Bumped versions to Windows `1.3.9.0` / Android `1.3.9` (`versionCode 15`).

**Removed:**
- None.

## v1.3.8 — Stable
**Added:**
- **Android Back button navigation (`BackHandler`):** Pressing Back now closes open overlays (Language Picker, Now Playing, Settings / Every Ear, Guide, Update dialog) or returns to the **Home** tab instead of exiting the app immediately.
- **Windows green pill toggle switches (`GreenSwitchStyle`):** Upgraded all Settings toggles in the Windows desktop app to mobile-style rounded green pill switches matching Android.

**Changed / Fixed:**
- **Real Dark / Light / System Theme on Android:** Wired `app.themeMode` (`DARK`, `LIGHT`, `SYSTEM` via `isSystemInDarkTheme()`) across `SyncSonicScreen.kt` and `MultiEarSettingsSheet.kt` so backgrounds, cards, borders, segmented selectors, switches, and text polarity actually switch cleanly.
- **Real Dark / Light / System Theme on Windows:** Added Windows registry `AppsUseLightTheme` detection for `System` mode and dynamically updated the root backdrop, DWM title bar, floating nav pill, mini-player bar, and Settings cards for Dark/Light modes.
- Bumped versions to Windows `1.3.8.0` / Android `1.3.8` (`versionCode 14`).

**Removed:**
- Removed plain square checkboxes in Windows Settings (replaced by pill toggle switches).

## v1.3.7 — Stable
**Added:**
- Added **`System Media Output (Samsung Dual Audio / Auracast)`** shortcut button inside Android **Every Ear → Audio Outputs on This Device** (opens the system Media Output panel with fallback to Volume panel / Bluetooth Settings).

**Changed / Fixed:**
- Moved Android in-app APK installer and unknown-apps permission launches (`installApk`, `openInstallPermissionSettings`) onto **`Dispatchers.Main`** with `FLAG_ACTIVITY_CLEAR_TOP` for reliable handoff to the system installer dialog right after download reaches 100%.
- Added a clear fallback message if Android blocks auto-launching the installer.
- Bumped versions to Windows `1.3.7.0` / Android `1.3.7` (`versionCode 13`).

**Removed:**
- None.

## v1.3.6 — Stable
**Added:**
- **Windows Settings:** Added full Appearance, Player, Artwork & Lyrics settings matching Android (**Theme**, **Font**, **Reduce animation**, **Reduce dynamic blur**, **Disable blend effects**, **Liquid Glass**, **Better Performance for Glass**, **Progressive Blur**, **Full-screen cover art**, **4:3 cover art**, **Full-screen album/playlist cover**, **Show total duration**, **Player theme**, **Animated cover art**, **Disable artist's looping video**, **Play animated cover over cellular**, **Artist signatures**, **Hide Lyrics Preview**, **Blur unfocused lyrics**, **Lyrics sources**, **Translation language**).
- **Windows Settings:** Added explicit green **`Save Settings`** button (`✓ Saved!` confirmation) that immediately saves and applies all glass, font, and animation settings.
- **Windows Top Nav Pill:** Added a gliding **Liquid Glass magnifying-glass lens** (`NavGlassLens`) with radial refraction and specular rim that animates smoothly under the active tab.
- **Android Appearance Settings:** Added **`Set up Spotify Canvas`** info row to complete the Appearance list.
- **Android App Logo:** Added full **adaptive launcher icon set** (`mipmap-anydpi-v26/ic_launcher.xml`, `ic_launcher_round.xml`, `ic_launcher_foreground.png` across `mdpi`–`xxxhdpi`, `#090C12` background) plus regenerated `ic_launcher.png`, `ic_launcher_round.png`, and `syncsonic_logo.png` from `assets/cropped_circle_image(1).png`.

**Changed / Fixed:**
- **Android Bottom Nav Glass:** Upgraded the draggable magnifying-glass lens to a brighter radial-gradient refraction fill with a sharper specular rim border.
- Updated `AndroidManifest.xml` to reference `@mipmap/ic_launcher_round`.
- Bumped versions to Windows `1.3.6.0` / Android `1.3.6` (`versionCode 12`).

**Removed:**
- Removed the older flat active-tab background highlight on the Windows top nav pill (replaced by the gliding `NavGlassLens`).
- Removed reliance on legacy-only launcher icon config on Android (replaced by adaptive + round icons).

## v1.3.5 — Stable
**Status:** Stable baseline release (all releases from `v1.3.5` onward are stable).

**Added:**
- **Android Audio Outputs:** Added live on-screen listing of all connected audio outputs (`Phone Speaker`, `Bluetooth / LE Audio` earphones, `Wired / USB` headsets) with deduplicated names, type badges, and a **Refresh** button in **Every Ear**.
- **Per-Device AudioTrack Routing:** Added selectable checkboxes (Phone Speaker, Earphones, or Both) that dynamically pin a dedicated `AudioTrack` per selected output via `setPreferredDevice(...)` when receiving a Wi-Fi Room stream.
- Bumped versions to Windows `1.3.5.0` / Android `1.3.5` (`versionCode 11`).

**Removed:**
- None.
