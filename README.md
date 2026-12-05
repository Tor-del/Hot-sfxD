# Hot sfxD

[![Windows CI](https://github.com/Tor-del/Hot-sfxD/actions/workflows/windows.yml/badge.svg)](https://github.com/Tor-del/Hot-sfxD/actions/workflows/windows.yml)
[![Release](https://img.shields.io/github/v/release/Tor-del/Hot-sfxD)](https://github.com/Tor-del/Hot-sfxD/releases/latest)

Trigger temporary audio effects on an OBS Studio source with a hotkey. Hold a key for a momentary effect, or switch to toggle mode when you want the effect to stay on until the next press.

Hot sfxD is a third-party audio filter. Current presets include **Voice Mail**, **Only The Twitter**, **Receiver**, **Underwater Shallow**, **Underwater Deeper**, and **Club Downstairs**. Each effect can have its own hotkey. The Windows x64 build is tested with OBS Studio 33.0.3.

## Installation

1. Close OBS Studio.
2. Download and run `Hot-sfxD-…-Windows-x64-Setup.exe`. Windows requests administrator privileges to install to the shared OBS plugin directory. [Latest release](https://github.com/Tor-del/Hot-sfxD/releases/latest)
3. Open OBS Studio. In the Audio Mixer, open **Filters** for the source you want to process, add **Hot sfxD**, and leave the filter enabled.
4. Open **Settings → Hotkeys** and assign keys to the effects listed under that source.

For manual installation, extract the release ZIP into `%ProgramData%\obs-studio\plugins`. The `hot-sfxd` folder should contain the DLL and a `data` folder. Each release includes `SHA256SUMS.txt` to verify the installer and ZIP.

## Using the filter

**Active effect** at the top of the filter settings shows the effect currently applied, including temporary hotkey selections and previews. Choose a **Permanent effect** to save it with the scene collection and restore it when OBS restarts. Choose **None** to clear that setting.

**Hotkey mode** controls how the keys behave.

- **Hold** applies the effect while you hold its key. The most recently pressed key takes priority. Releasing all effect keys restores the permanent effect or the dry signal.
- **Press to toggle** turns an effect on with one press and off with the next. If a temporary effect replaced the permanent one, switching it off restores the permanent effect. OBS starts with the saved permanent effect.

**Voice Mail**, **Only The Twitter**, and **Receiver** play a short radio cue when they switch on or off. In Hold mode the cue plays when you press and when you release the key. It plays over the current voice signal, including the dry signal after release. Uncheck **Radio sound on and off** in any of the three effects to mute its cue. The bundled clip is independent of **Output gain**.

## Preview and monitoring

Enable **Hear radio sounds locally** to hear the on/off cues through the monitoring device selected in OBS. This checkbox is off by default. It leaves the source's monitoring setting alone and sends only the cue to the monitoring device. If the source is already monitored, the cue is heard through that same source.

Check **Preview** under an effect to hear it. Use **Preview without effects** at the top to compare it with the dry signal. The filter temporarily enables monitoring on that source through the monitoring device selected in OBS. Clear the checkbox or close the filter window to restore the previous monitoring mode. Preview affects the source's live audio, including active recordings and streams.

## Intensity and output gain

Each effect has its own **Output gain** from −60 to +20 dB. The default is +9.54 dB, approximately three times the filtered amplitude. At 0 dB, the calculated preset level passes through at unity gain.

**Intensity** defaults to 100%. At 0% or with effects off, the input passes through with zero added latency. An active effect buffers 4,096 samples, about 85 ms at 48 kHz or 93 ms at 44.1 kHz. Switching the effect off drops the buffered tail so the output immediately returns to the current input.

## Adding an effect

To add an FFT preset, define its frequency response and register it in `src/fft-presets.cpp`. Use a unique effect ID and add the display name to `data/locale`. Effects with other processing algorithms can implement `AudioEffect`. The filter handles hotkeys, preview, and reset events.

The bundled `data/radio.pcm` clip uses mono signed 16-bit little-endian PCM at 48 kHz. The plugin loads and resamples it before playback.

## Building from source

Install CMake, Visual Studio 2022 with the C++ workload, and Inno Setup. Use the OBS Studio 33.0.3 source tree and matching Windows x64 runtime.

```powershell
./scripts/build-windows.ps1 -ObsSourceDir 'C:/src/obs-studio-33.0.3'
```

The script finds `ISCC.exe` on PATH. Use `-ObsInstallDir` and `-InnoCompiler` to point to other installations. It runs tests at 44.1 and 48 kHz and writes the installer, ZIP, and checksums to `dist`.

The `.clang-format` file defines C++ formatting for `src` and `tests`.

GitHub Actions checks formatting and tests changes to `main` and pull requests, including a silent install and uninstall test. A version tag such as `v2.0.0` publishes the installer, ZIP, and checksums to GitHub Releases when it matches the version in `CMakeLists.txt` and points to a commit on `main`.

## Support and license

Report bugs through [GitHub Issues](https://github.com/Tor-del/Hot-sfxD/issues), including your OBS Studio version, Windows version, and steps to reproduce the issue.

The project is distributed under the GNU General Public License v2.0 or later. [License text](LICENSE)
