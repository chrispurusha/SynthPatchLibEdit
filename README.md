# SynthPatchLibEdit

An editor and librarian for hardware synthesizers, for macOS, Windows (experimental) and Linux (experimental), built to support a variety of synthesizers. Synth-specific data — panel layout, controls, SysEx identity — lives in per-device layout files (see `layouts/`), not hardcoded in the app. Work in progress.

**The easiest way to install it is with [ChrisPurushaInstaller](https://github.com/chrispurusha/ChrisPurushaInstaller)**, for macOS and Windows. That also keeps it up to date, and can remove it.
Every download, the Linux version included, is on the [releases page](https://github.com/chrispurusha/SynthPatchLibEdit/releases).

It was called SynthEdit until December 2026. Settings carry over on the first launch, and the old GitHub address still leads here.

## What it supports today

| Synth | State |
|---|---|
| Korg Z1 | The most complete: every Program, Multi Set, Arpeggio pattern and Global/MIDI parameter on its own page, envelope and key-track graphs you can drag, an arpeggio step grid, patch names, Prev/Next across both banks, and backup/restore of programs |
| Moog Voyager | Most controls checked on the hardware, patch names, Prev/Next, backup/restore |
| Korg Kronos | Live sync. Programs: HD-1 and the eight EXi engines (AL-1, CX-3, STR-1, MS-20EX, PolysixEX, MOD-7, SGX-1, EP-1), effects with all 185 types, KARMA, drum track, vector and controllers. Combis and Songs: timbres, zones, KARMA, effects. Tone Adjust for all three. Set List slots, names, comments and EQ, Global, wave sequences and drum kits. Edits go to its working memory: click the name to rename, and Store... keeps a Program, Combi, Set List, wave sequence or drum kit in the Kronos |
| Novation Supernova II | 230 dials on the same pages as Sn2Alike, values in their units, read from a program dump; 94 edit live by controller, the rest send the whole program to the edit buffer, never to memory; banks A-H followed in both directions. The controllers are not yet checked on the instrument |
| Nord Lead 3 | 216 dials, values in their units, read from a program dump; the 61 controllers edit the sound live and were checked on the instrument, the rest are read-only for now; slot A only |
| Waldorf Pulse 2 | 91 dials, values in their units, on its own USB port, read from the edit buffer; edits go live by controller (not yet checked on the instrument), or as the whole sound to the edit buffer where there is none, never to a memory slot |
| Access Virus TI | New and not yet checked on the instrument: 255 dials on the same pages as TiAlike, on its own USB port, read from the edit buffer; every edit is one parameter change to the edit buffer, never to a bank |
| Moog Minitaur | 37 controls from Moog's published controller chart, read from one state request and each checked on the instrument; Legato Glide unconfirmed |
| Waldorf Blofeld | Every control of a sound, each checked on the instrument; a library of its 1,024 stored sounds to read, search, rename, reorder and save, which writes nothing to the instrument; a wavetable editor that opens SysEx, WAV and AIFF, not yet tried on the instrument |
| ASM Hydrasynth | The controls of a patch, sent as NRPNs (set Param TX and Param RX to NRPN on the instrument) - macros, ribbon and scales not yet; a library of its 1,024 stored patches to read, search, rename, reorder and save, which writes nothing to the instrument. It shows the stored patch that is selected: the instrument cannot send its edit buffer |

The Supernova II, Nord Lead 3, Pulse 2 and Virus TI layouts are generated from the matching plug-ins in [AllAlike](https://github.com/chrispurusha/AllAlike), so their parameter maps are shared.

## Still to do

What a user would notice is missing, by synth. Things built but not yet tried on a real synth are marked *untested*.

**All synths**
- Find the synth automatically: send one identity request and pick the matching layout, instead of choosing it first
- Ship the layouts inside the app on macOS (they currently sit beside it, and Layouts > Choose Layouts Folder... points elsewhere)
- A plug-in that restores the synth's whole state from a DAW project (long term)
- Some long rows of controls run off the right edge of a narrow window

**Korg Z1**
- Show and edit the Multi Set name and the arpeggio pattern name
- Tables too big for dials: User Scale 2 (128 notes), the 16 user group names, the program and multi select maps
- The performance editor knobs' parameter list names the oscillator model's own parameters only as "OSC Model n"
- Backup, restore, load and store for Multi Sets, arpeggio patterns and the Global settings (programs only so far)
- Confirm each write: wait for the Z1's "data load completed" or "error" reply instead of assuming it landed
- Edit a bank file offline: reorder, copy and rename programs without the synth, search by name, print a list
- Start a new program from a template
- An on-screen keyboard and a controller panel that sends CCs
- *Untested*: Store Patch to Current Slot, writing Global/MIDI settings, a non-default bank select map

**Moog Voyager**
- Restoring a patch from a file may not set every control (one filter setting has been seen to differ)
- The Voyager's Panel Dump reports where the knobs are, not the loaded patch, so after a restore the editor shows the file rather than re-reading the synth
- The Pot Map settings are not yet confirmed on the hardware

**Korg Kronos**
- Wave sequences and drum kits: picking another one drops the edits to the last, unless it was stored first
- *Not yet tried on the instrument*: Store... for a Set List, wave sequence or drum kit
- Songs can be renamed but are saved on the Kronos itself, and so are whole banks (Disk > Save)
- In a Combi or Song, Tone Adjust shows a number for the settings only one engine has: the Kronos does not say which engine a timbre uses
- The Sampling and Disk tabs only switch the Kronos to that mode
- **Samples and files**: Device > Samples and Files... shows the Kronos's own drive. Send and fetch files and folders, and turn a folder of WAV files or an SFZ into a multisample the Kronos loads (Disk > Load, the `.KSC` file)
  - The Kronos needs one of the USB Ethernet adapters its manual lists. Its Global > Basic > Network page shows the name and password it expects
  - Address is `kronos.local`, or the number on that page. Type the name and password once: on a Mac they can be kept in the Keychain
  - If you prefer a `~/.netrc` file, leave the password empty. The file holds `machine kronos.local login NAME password PASSWORD` on one line, and `chmod 600 ~/.netrc` keeps it to yourself
  - The first time, macOS asks whether the application may use your local network. If you said no: System Settings > Privacy & Security > Local Network
  - FTP is not encrypted, so use it on your own network only
  - Deleting always asks first, and the `FACTORY` folder is left alone. Velocity layers become one multisample each

**Novation Supernova II**
- Store to a memory slot and bank backup (only the edit buffer is written today)

**Nord Lead 3**
- Slots B-D (each its own sound and MIDI channel)
- The parameters with no controller: send them as a whole program
- Store to a memory location, bank backup, names

**Waldorf Pulse 2**
- Sound dumps: request and save single sounds and all sounds as `.syx`

**Moog Minitaur**
- Legato Glide (CC 83), and the controllers the instrument answers that the chart does not name (26, 31, 64, 80, 85, 103-106, 112)
- Presets (128, by program change) and the panel restyle

**All synths, later**
- Layouts for the Virus TI (from TiAlike) and the Korg Prophecy (from ProphAlike)

**Windows (experimental)**
- Reconnect MIDI after the PC sleeps
- The minimum window size does not yet allow for display scaling

Suggestions and reports are welcome as GitHub issues.

## Working with LLMs

Development started as a solo project. As the project has evolved, I've recently incorporated LLM-assisted development into the workflow, using it as a tool for research, coding, debugging, and experimentation.

## Building

### Prerequisites

Install the following via Homebrew (https://brew.sh):

```
brew install cmake uncrustify
```

- **cmake** — builds glfw and freetype
- **uncrustify** — code formatter (optional, only needed when editing source)

Xcode and its command line tools are also required:

```
xcode-select --install
```

### 1. Clone beside SynthLib

SynthLib is a shared checkout beside this project, not part of it:

```
git clone --recurse-submodules https://github.com/chrispurusha/SynthLib.git
git clone https://github.com/chrispurusha/SynthPatchLibEdit.git
git clone https://github.com/chrispurusha/AllAlike.git     # optional: the drawn front panels
```

A project builds against whatever SynthLib is checked out, so keep it up to date with `git -C ../SynthLib pull`.

### 2. Build SynthLib

Nothing to do by hand: each build runs `SynthLib/do-build` first, which builds the library and its third-party
libraries when they are out of date. See `SynthLib/Docs/build.md`.

### 3. Build

`./do-build` builds a universal Release app, with the layouts inside it, and installs it in `/Applications` (`--no-install` builds only; it will not replace a running copy). Or open `SynthPatchLibEdit.xcodeproj` and build normally; either runs `../SynthLib/do-build` first.

### 4. Code formatting (optional)

After editing source files, run from the repository root:

```
./do-uncrustify
```

### Windows

Built on the Mac by cross-compiling, or on Windows itself - see `Docs/windows-port.md`. `./do-release-windows beta`
makes the release zip, one file with an `x64` and an `arm64` folder.

### Linux

Cross-compiled on the Mac with zig - see `Docs/linux-port.md`. `./do-release-linux beta` makes the release `.tar.gz`, one file with an
`x86_64` and an `aarch64` folder. How to install and set it up is in its `Read Me First.txt` (`platform/linux/`).

See [THIRD_PARTY.md](./THIRD_PARTY.md) for open-source acknowledgments.

## Support

If this is useful to you, you can [buy me a coffee](https://www.buymeacoffee.com/chrispurusha).
