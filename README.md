<h1><img src="assets/banner.png" alt="Snowfall"></h1>

Custom firmware that turns the [M-VAVE FM-1](https://www.m-vave.com/product?id=fm-1) into a four-track ambient synth and sequencer: bells, chords, a sub bass and drums, with tape wobble, echo and a lot of reverb. Don't let the name fool you: it sounds warm, soft and a little nostalgic. More blanket than blizzard.

**[Play it in your browser](https://snowfall-fm1-demo.vercel.app/)** · [Download firmware](https://github.com/Arkazzae/snowfall/releases/download/v0.1.0-alpha.3/Snowfall.fwsc)

![Adjusting Air, unmuting Dust and switching to Motif on the FM-1](assets/snowfall.gif)

## What's in the box

Snowfall has four tracks.

- **Felt** plays the bells.
- **Veil** plays the chords. One key, one whole chord.
- **Sub** is the bass. Mono, and two octaves below whatever you press.
- **Dust** is the drums: kick, snare and hat.

In **Distant**, K1–K4 control **Keys**, **Pad**, **Bass** and **High** on the **ENV** page. Pad plays one note per key. High plays the upper melody.

Turn **PRESETS** to choose one of six scenes. The alpha.3 release and hosted demo still have five. To play Distant, build the firmware from this branch.

| Scene | What it is |
| --- | --- |
| **Snowfall** | The whole piece. 48 bars at 95 BPM, and it plays itself. |
| **Distant** | 32 bars at 76 BPM. Plays once by default. Press **ARP** to loop. |
| **Motif** | Snowfall’s main theme as an 8-bar loop |
| **Hush** | Slow and sparse, 76 BPM |
| **Blue hour** | Faster, with drums, 108 BPM |
| **Blank** | Empty. Your turn. |

Dust starts muted in Snowfall, Motif and Hush. Hold **SEL** and tap the fourth white key to bring it in. The white keys are the lower row of 16.

Existing banks keep their scenes and settings. Saving with this build adds Distant to the bank. Older versions cannot read the expanded bank.

## Install on the FM-1

> [!WARNING]
> **Experimental firmware.** Tested in emulation only. Installing Snowfall replaces your current firmware and may erase saved data.

Not feeling brave? The [browser version](https://snowfall-fm1-demo.vercel.app/) needs no flashing at all.

1. Back up your projects, samples and sounds. Get **M-UPGRADE** and a copy of the stock FM-1 firmware from [M-VAVE](https://www.m-vave.com/product?id=fm-1).
2. For all six scenes, use `build/Snowfall.fwsc` from the **Build from source** section below. For the five original scenes, download [Snowfall.fwsc](https://github.com/Arkazzae/snowfall/releases/download/v0.1.0-alpha.3/Snowfall.fwsc) from the [experimental release](https://github.com/Arkazzae/snowfall/releases/tag/v0.1.0-alpha.3).
3. Connect the FM-1 to your computer with a USB data cable. Close other MIDI apps and open **M-UPGRADE**.
4. Select `Snowfall.fwsc` and follow the prompts. Keep the FM-1 powered and connected until the update finishes.

## Play

Press **PLAY** and let it run. In the browser, **Space** starts it too. Then start poking at things:

| Control | What it does |
| --- | --- |
| **PRESETS** | Picks a scene. While playing, the switch waits for the next bar. |
| **SELECT** | Picks the track the keys play |
| **FX** | Tap to freeze the reverb, tap again to let it go. Hold and turn K1–K4 for Air, Comp, Space and Width. |
| **SEL** | Tap to mute the selected track. Hold and turn K1–K4 for levels, or tap white keys 1–4 to mute tracks. |

In the browser, Shift-click a button to hold it. Click again to release.

<details>
<summary>Every other knob and button, plus MIDI</summary>

| Control | What it does |
| --- | --- |
| **ALGORITHM** | Tempo, 50–160 BPM |
| **OCT −/+** | Moves the keys up or down, two octaves at most |
| **LFO** | Tape wobble on or off. Drift sets how seasick it gets. |
| **ARP** | Toggles looping in Distant and extra Felt notes in the other scenes |
| **REC** | Records what you play onto a sixteenth-note grid |
| **SEQ** | Step view. The 16 white keys are the 16 steps of a bar, and **OCT −/+** changes the bar. |
| Hold **EDIT** for 0.85 s | Clears the current bar on the selected track |
| **SAVE** | Saves the bank. Stop playback and let the reverb tail fade first. **Save failed** means the last four project slots hold a project saved by FM1 Open, which Snowfall won't overwrite. |
| **MASTER** | Volume. The output stays 6 dB below full scale, where the FM-1's amplifier distorts. On the built-in speaker the lowest bass is also cut, because the speaker can only rattle at it, and the harmonics above it are raised a little. The speaker plays in mono. Headphones and USB recording get the full bass in stereo, and the screen shows **Headphones** or **Speaker** when that changes. On headphones, very wide and loud passages are narrowed a little, because the FM-1's headphone amplifier crackles at them, as [ECHOFIELD](https://github.com/Philip-Bos/echofield-fm1) found. USB recording keeps the full width. |
| Hold **SEL**, press **HOME** | Shows the longest audio interrupt since boot as a percentage of one audio block (around 87 is the limit). The browser shows the overrun count instead. **Audio overload** pops up by itself whenever blocks are dropped. |

Outside Distant, each key on the Veil track plays a four-note chord. Three held chords sound at once, and a fourth replaces the oldest.

K1–K4 follow the page you're on:

| Page | K1 | K2 | K3 | K4 |
| --- | --- | --- | --- | --- |
| **HOME** | Tone | Drift | Echo | Space |
| **ENV** | Felt level | Veil level | Sub level | Dust level |
| **GLO** | Cents | Shift | Tail | Width |

Cents is fine tuning (±50), Shift transposes (±12 semitones) and Tail is how long the notes ring.

In Snowfall, **Air** controls the overtones above the chords. **Comp** blends in the compressed high frequencies of the reverb. The dry keys and bass bypass it.

In Distant, **Air** adds a soft texture to the reverb. **Comp** controls a stereo compressor on the whole mix. The bass has less influence on the compressor so sustained low notes leave room for the melody.

**MIDI works too.** Notes play the selected track, CC 20–23 are Tone, Drift, Echo and Space, CC 120 or 123 is all notes off, and Program Change 0–5 follows the order above. Distant uses 1, moving Motif through Blank up one number.

**No `.fm1` files.** Edit and save on the instrument panel. The stock Workbench project editor and `.fm1` files use a different format, so import and export are disabled.

</details>

<details>
<summary>Build from source</summary>

Install Python 3.9+ and Git. The first build fetches [FM1 Open V14](https://github.com/m-vave/fm1_open/tree/4c7496daac04a95ff10d1afdcc8f9ead2dbabc41) into `build/fm1.git`. Later builds reuse that exact revision offline. Each build applies [the integration patch](tools/fm1.patch) and the [Snowfall sources](app/snowfall) in a temporary directory.

**Windows x64** · Install [JieLi 2.5.3](https://jl-update.oss-cn-shenzhen.aliyuncs.com/2.5.3.exe) and point `FM1_PI32_TOOLCHAIN` at the directory containing `bin/clang.exe`.

```powershell
$env:FM1_PI32_TOOLCHAIN = 'C:\JL\pi32'
py build.py
```

**Linux** · Install PowerShell 7 and the [JieLi Linux toolchain](https://jl-update.oss-cn-shenzhen.aliyuncs.com/jieli-linux-toolchains-20260730.1.tar.xz). Set `JIELI_TOOLCHAIN` to the directory containing `pi32v2/bin/clang` and `common/bin/objdump`. On macOS, also set `JIELI_RUN` to an executable that runs the Linux tools.

```sh
python3 build.py
```

Both builds write `build/Snowfall.fwsc`. The release uses the Linux toolchain.

To redraw the artwork in `assets/`, run `python3 tools/brand.py` with a C11 compiler installed. It checks that the landscape matches the firmware before drawing the artwork.

### Tests

Run `python3 build.py test` with PowerShell 7, Node.js, a C11 compiler and [WASI SDK 27](https://github.com/WebAssembly/wasi-sdk/releases/tag/wasi-sdk-27). Set `FM1_WASI_SDK` to the extracted SDK directory. The tests exercise the firmware in the official simulator and check the reverb separately. No device or JieLi toolchain is required.

</details>

## License

[GPLv3 with the FM1 SDK linking exception](LICENSE.md). The binary SDK and bundled components have [separate terms](THIRD_PARTY.md).

Distant by øneheart and liminalyx. Rights to the music remain with its authors.
