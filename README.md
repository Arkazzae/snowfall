# Snowfall

A four-track ambient synth and sequencer for the M-VAVE FM-1.

Soft bells drift over hazy chords and a deep, steady bass. It feels like walking home through fresh snow on the street where you grew up.

**[Play Snowfall in your browser](https://snowfall-fm1-demo.vercel.app/)** · [Download firmware](https://github.com/Arkazzae/snowfall/releases/download/v0.1.0-alpha.1/Snowfall.fwsc)

![Adjusting Air, unmuting Dust and switching to Motif on the FM-1](assets/snowfall.gif)

## Install on the FM-1

**Experimental firmware.** Tested in emulation only. Installing Snowfall replaces your current firmware and may erase saved data.

1. Back up your projects, samples and sounds. Get **M-UPGRADE** and a copy of the stock FM-1 firmware from [M-VAVE](https://www.m-vave.com/product?id=fm-1).
2. Download [Snowfall.fwsc](https://github.com/Arkazzae/snowfall/releases/download/v0.1.0-alpha.1/Snowfall.fwsc) from the [experimental release](https://github.com/Arkazzae/snowfall/releases/tag/v0.1.0-alpha.1).
3. Connect the FM-1 to your computer with a USB data cable. Close other MIDI apps and open **M-UPGRADE**.
4. Select `Snowfall.fwsc` and follow the prompts. Keep the FM-1 powered and connected until the update finishes.

## Play

Press **PLAY** to start. In the browser, you can also press **Space**. Turn **PRESETS** to choose **Snowfall** for the full arrangement, **Motif** for an eight-bar loop or **Blank** to start your own sequence. During playback, the next scene starts on the first beat of the next bar.

| Control | Tap | Hold |
| --- | --- | --- |
| **FX** | Freeze or release the reverb | Turn K1–K4 for Air, Comp, Space and Width |
| **SEL** | Mute or unmute the track selected with **SELECT** | Turn K1–K4 for levels or tap white keys 1–4 to mute individual tracks |

In the browser, Shift-click a button to hold it. Click again to release.

<details>
<summary>More controls</summary>

**Felt** plays the bells, **Veil** holds the chords, and **Sub** keeps the bass in mono. Hold **SEL** and tap the fourth white key to bring in **Dust** on drums.

**Air** controls the overtones above the chords. **Comp** blends in the compressed high frequencies of the reverb. The dry keys and bass bypass it.

| Panel control | Action |
| --- | --- |
| ALGORITHM | Set tempo |
| HOME, then K1–K4 | Tone, drift, echo, space |
| ENV, then K1–K4 | Levels for Felt, Veil, Sub and Dust |
| GLO, then K1–K4 | Tuning, transpose, decay, stereo width |
| LFO / ARP | Toggle pitch drift / toggle extra accents |
| REC | Record onto a sixteenth-note grid |
| SEQ | Toggle steps with the 16 white keys. OCT −/+ changes bars. |
| Hold EDIT for 0.85 s | Clear the current bar on the selected track |
| SAVE | Save the bank after playback and the reverb tail stop |

HOME, ENV and GLO select a page. Use the instrument panel to edit and save. The stock Workbench project editor and `.fm1` files use a different format.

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

### Tests

Run `python3 build.py test` with PowerShell 7, Node.js, a C11 compiler and [WASI SDK 27](https://github.com/WebAssembly/wasi-sdk/releases/tag/wasi-sdk-27). Set `FM1_WASI_SDK` to the extracted SDK directory. The tests exercise the firmware in the official simulator and check the reverb separately. No device or JieLi toolchain is required.

</details>

## License

[GPLv3 with the FM1 SDK linking exception](LICENSE.md). The binary SDK and bundled components have [separate terms](THIRD_PARTY.md).
