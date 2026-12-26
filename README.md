# SyncSonic — One Source. Every Ear.

Cross-platform multi-Bluetooth & synchronized Wi-Fi audio streaming for **Windows** and **Android**, powered by a shared **C++20 real-time audio & clock-sync core**.

## Direct Downloads
- **Windows Setup Installer (`SyncSonic-Setup.exe`) & Android APK (`SyncSonic-Android.apk`):** [GitHub Releases](https://github.com/ashishpandey369/SyncSonic/releases)
- **Windows Portable App (`.exe` in repo — requires .NET 9 Desktop Runtime):** [`downloads/SyncSonic.exe`](downloads/SyncSonic.exe)

### Code Signing Attribution
Free code signing provided by [SignPath.io](https://signpath.io/), using a certificate by [SignPath Foundation](https://signpath.org/).

### Privacy & Security
SyncSonic streams audio strictly over local hardware and local Wi-Fi/Hotspot networks and collects no user telemetry. See [PRIVACY.md](PRIVACY.md) and [LICENSE](LICENSE).

### Windows SmartScreen & Public Code Signing
Until binaries are Authenticode-signed with a publicly trusted Code Signing Certificate, Windows Defender SmartScreen shows *"Windows protected your PC"* on first launch for newly released `.exe` files.
- **For Open-Source Maintainers (Recommended — Free or Low-Cost Public Signing):**
  - **Free OSS option:** Apply at [SignPath Foundation](https://signpath.org/) for your public GitHub repo.
  - **Microsoft Official option:** Enable **Azure Trusted Signing** and set GitHub Secrets `AZURE_CLIENT_ID`, `AZURE_CLIENT_SECRET`, `AZURE_TENANT_ID`, `AZURE_SIGNING_ENDPOINT`, `AZURE_SIGNING_ACCOUNT`, `AZURE_SIGNING_PROFILE` (or `SIGNING_CERT_BASE64` + `SIGNING_CERT_PASSWORD` for any DigiCert/Sectigo PFX). [`.github/workflows/build.yml`](.github/workflows/build.yml) automatically signs `SyncSonic-Setup.exe` when configured.

## Architecture
- [`core/`](core/): Shared OS-independent C++20 engine
  - `SpscRingBuffer`: lock-free single-producer/single-consumer audio buffers
  - `AudioCodec`: PCM16 + ultra-low-latency 4:1 IMA-ADPCM codec
  - `ListenerDsp`: per-earphone delay line (0–500 ms), 1-earbud Mono downmix, 3-band Biquad EQ, soft limiter
  - `AcousticCalibrator`: logarithmic chirp generator & normalized cross-correlation latency finder
  - `ClockSyncEstimator` & `SyncJitterBuffer`: NTP/PTP-lite clock offset estimation + drift-compensating resampler
- [`windows/engine/`](windows/engine/): Native Windows WASAPI loopback capture, multi-endpoint isolated output workers, Whisper Mic ducking mixer, and UDP broadcast host (`syncsonic_engine.dll` + `syncsonic_cli.exe`)
- [`windows/app/`](windows/app/): .NET 9 WPF desktop application (`SyncSonic.exe`)
- [`android/`](android/): Kotlin + Jetpack Compose Android app + C++20 NDK JNI bridge (`libsyncsonic_jni.so`)

## Building & Testing
### Windows Core & Engine
```powershell
cmake -S windows/engine -B windows/engine/build -G "MinGW Makefiles" -DCMAKE_CXX_COMPILER=g++
cmake --build windows/engine/build -j 4
ctest --test-dir windows/engine/build --output-on-failure -V
```

### Windows Desktop App (.NET 9 WPF)
```powershell
dotnet build windows/app/SyncSonic.Windows.csproj -c Release
dotnet run --project windows/app/Tests/SyncSonic.Windows.Tests.csproj
```

### Android App (Gradle + C++20 NDK)
```powershell
cd android
gradle testDebugUnitTest assembleDebug
```
