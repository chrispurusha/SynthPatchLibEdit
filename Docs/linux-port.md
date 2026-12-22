# Linux port

Living note, started 2026-12-19 (CT and Claude, with an Ubuntu 26.04 ARM VM in Parallels for testing). The plan for
every product, and the platform layers they share, are in `../SynthLib/Docs/linux-port-plan.md`.

## Building

Cross-built on the Mac with zig, for `x86_64-linux` and `aarch64-linux` at glibc 2.31. zig and the Linux sysroot it
links against are described in `../SynthLib/Docs/build.md`, "Linux".

```
tools/do-linux                # x86_64 and aarch64: build-linux-<arch>/SynthPatchLibEdit
tools/do-linux aarch64 --debug
./do-release-linux beta       # SynthPatchLibEdit-<version>-linux.tar.gz; ./do-release runs it after the Windows .zip
```

The sources are those of the Windows build: `src/` and `../SynthLib/src/`, less what `platform/linux/swaps.txt` names,
plus `platform/linux/*.c`. MIDI is SynthLib's ALSA sequencer layer, behind the handful of CoreMIDI names the
application uses (`coreMidiLinux.h`). GLFW (X11 only) and FreeType are compiled from `SynthLib/ThirdParty` once per
architecture into `build-linux-<arch>/deps`; `--clean` builds them again. The result needs glibc 2.31, libGL and
libasound; GLFW opens libX11 and its extensions itself when it runs.

The application looks for `layouts` in its working folder until one is chosen, and a Linux file manager does not
start a program in its own folder, so the Read Me says to start it from a terminal there.

## Not yet tested

A real synth on Linux (the VM tests used a fake device answering identity requests), the x86_64 build on any
machine, dial drags with the cursor hidden (`GLFW_CURSOR_DISABLED`) on real hardware, and reconnecting after sleep
(`miscLinux.c` has a TODO for logind's PrepareForSleep).

The 2026-12-21 build (eight layouts, shaded look, `midi_hold_layout()`) is cross-built for both machines but has not been run on
Linux: test build and steps in the VM transfer folder.
