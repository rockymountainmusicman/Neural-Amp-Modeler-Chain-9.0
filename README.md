# NamChain

NAM + IR + hosted-VST3 signal chain player (JUCE, C++20). Builds as a **Standalone** app and a **VST3** plugin.

## Build

    cmake -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build --config Release

Needs network on first configure (fetches JUCE 8.0.12 and NeuralAmpModelerCore with its Eigen submodule).
Linux also needs JUCE's usual dev packages (ALSA, freetype, X11, etc.).

## Master section
- **Input / Output gain** (+-24 dB), saved with the app state and automatable as plugin parameters.
- **Level meters** (peak, with hold and a 0 dBFS marker) before the chain and after the output stage.
- **Auto gain**: matches the chain's output loudness to the dry input loudness (about 1 s response, limited to +-18 dB, only adapts while there is signal).
- **Oversampling** Off / 2x / 4x / 8x for the whole chain. Experimental for NAM models, which are trained at a fixed sample rate; test by ear.

## Mixer (v5)
- **Two independent channels, A and B.** Each has its own chain (NAM / IR / VST3), input select (Input 1, Input 2 or 1+2), input and output gain, meters, auto gain, mute, solo, phase invert (the O-with-stroke button) and pan. Defaults: A = input 1 panned left, B = input 2 panned right. Set both to the same input to run one guitar through two amps.
- **VST3 inserts can be mono or stereo**: right-click a slot. Mono runs the plugin on one channel; plugins that refuse a layout are left unchanged.
- **Master** fader and left/right meters. Oversampling is global.
- **Rigs** (`.nrig`) save both channels and every setting. Older `.nchain` files load into channel A.
- **Resizable window**; on Windows the Settings dialog also offers *Windows Audio (Exclusive Mode)* for low latency without ASIO.

## Layout
- `Source/Nodes.*` - chain nodes: NAM, IR (convolution), hosted VST3, gain
- `Source/ChainEngine.*` - ordered chain, thread-safe edits, reorder
- `Source/Preset.*` - save/load chains (`.nchain` XML, VST3 state embedded)
- `Source/Tone3000Client.*` - TONE3000 search/download (blocking; run off the UI thread)
- `Source/PluginProcessor.*`, `PluginEditor.*` - audio I/O, VST3 scanning/hosting, UI

## Known gaps / verify before relying on it
- **Not compiled yet.** Written without a build environment; expect small compile fixes.
- NeuralAmpModelerCore's `process()` signature and header names vary by version. Pin a tag and adjust `Nodes.cpp`.
- TONE3000: endpoints, auth and parameter names follow a community client's docs, not official ones. TONE3000 uses OAuth 2.0 + PKCE with a partner key and has design/commercial terms; implement the real login flow (the token box is a stand-in) and check licences before redistributing models.
- Hosting a VST3 inside a VST3 works in most DAWs but some hosts restrict nested plugin windows.
- Scanning runs in-process; a crashing plugin can take the app down. Consider an out-of-process scanner.
- Stereo-in NAM is processed mono (channel 0) and copied; no sample-rate-matched resampling for models trained at other rates.

## v7 additions
- Move slots with the up/down arrows, drag-reorder, or right-click Move up/down.
- Drag a slot onto the other channel to copy it; "Copy A > B" / "Copy B > A" copy a whole chain.
- `installer.iss` + workflow build `NamChain-Setup.exe` (Program Files + Common Files\VST3).
- `NamChain-Manual.pdf` user manual.

## v9 additions
- New VST3 plugins load as MONO by default on each channel (button "New VST3: Mono/Stereo" next to + VST3).
- STEREO BUS panel: plugins that process the A+B mix in true stereo, before the Master fader.
- Per-channel input noise gate (threshold + release).
- Searchable VST3 picker.

## v9.1 additions
- **Open empty** (top bar): when on, a saved session restores the knobs and gains but not the chains, so projects always open with empty chains. Off by default; the setting is stored per user. Saving a session still saves the chains, so turning it off later brings them back.
- **Clear all**: empties channels A, B and the stereo bus in one click.
- **Full screen** (button, F11, Esc to leave): the standalone app goes truly full screen. As a plugin the window grows to fill the screen it is on and returns to its old size; some hosts refuse plugin window size changes.
- Hosted VST3 plugins are now fed blocks no bigger than the size they were prepared for (protects plugins that size internal buffers from the block size).
