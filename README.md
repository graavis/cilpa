# Cilpa (alpha)

A granular loop synthesizer with Casio VL-1 inspired tones, fluttery texture and bendy tape pitch. *Cilpa* is Latvian for "loop".

![The Cilpa window](docs/window.png)

- 51 presets: pads, keys, plucks, bass, percussive, and noise & FX ([full list](docs/presets.png))
- 13 grain sources, from a pocket calculator to a whale
- Tape drift, wow, flutter, sag, hiss, echo and space
- A Randomize button

**Listen:** [pads and keys](docs/audio/pads-and-keys.mp3) · [plucks](docs/audio/plucks.mp3) · [bass](docs/audio/bass.mp3) · [percussive and FX](docs/audio/percussive-and-fx.mp3)

## Install

| | Mac | Windows |
|---|---|---|
| Download | [Cilpa-alpha-0.3.0.pkg](../../raw/main/downloads/Cilpa-alpha-0.3.0.pkg) | [Cilpa-alpha-0.3.0-win.zip](../../raw/main/downloads/Cilpa-alpha-0.3.0-win.zip) |
| Format | Audio Unit, for Logic Pro | VST3, for Cubase, Ableton Live 10.1+, Reason 12.5+ |
| Needs | macOS 11 or later, Apple silicon or Intel | 64-bit Windows 10 or 11 |

The installers are not signed, so your computer will warn you the first time.

- **Mac:** quit Logic and open the `.pkg`. If macOS blocks it, go to System Settings > Privacy & Security and choose Open Anyway. Cilpa is then under AU Instruments > Cilpa.
- **Windows:** close your music app, unzip, and open the `.exe`. If Windows says it protected your PC, choose More info, then Run anyway.

This is an alpha. The Windows version has passed Steinberg's VST3 validator under Wine, but had not been tried on a real Windows PC or in a music app when 0.3.0 was made.

## Build

**Mac**, with the Xcode command line tools:

```sh
./build.sh        # component and installer, into build/
./build.sh test   # also runs auval and the test host
```

**Windows**, cross-compiled on Linux: see the top of [`win/build.sh`](win/build.sh) for what it needs.

## Where things are

| Folder | What is in it |
|---|---|
| `downloads/` | The installers |
| `src/` | Sound engine, parameters, presets, Audio Unit wrapper |
| `ui/` | The window, in HTML and JavaScript |
| `win/` | VST3 wrapper, Windows window and installer |
| `pkg/` | Mac installer files |
| `tools/` | Offline renderer, test host, font builder |

## Credits

The typeface is a condensed cut of Noto Serif JP Black, under the [SIL Open Font License](pkg/FONT-LICENSE.txt). The Windows version uses Steinberg's VST 3 SDK and Microsoft's WebView2, which are not included in this repository.

Not affiliated with Casio, Apple or Steinberg.
