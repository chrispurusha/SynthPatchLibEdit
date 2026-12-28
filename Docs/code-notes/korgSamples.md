# korgSamples.c

## 1. What is made
Korg's own files, as its Parameter Guide lays them down, all big-endian: `<name>.KSC` lists the multisamples, `<name>/*.KMP` has one each, and each
KMP's samples are `.KSF` files in a folder of the KMP's name. Samples are 16-bit; anything else is converted.

A KMP is mono. A stereo multisample is two of them whose names end in `-L` and `-R`.

## 2. From an SFZ or a bank
SynthLib's `emuBank` reads SFZ, E4B and EXB. A KMP has no velocity: each velocity range becomes a multisample of its own, V1, V2 and so on, for the
program's velocity zones on the instrument. A KMP's keys cannot overlap, so a second zone on the same keys and velocities is left out, and so are
release samples. The status line counts what was left out.

Volumes are worked into the samples, with one gain for all so that none clips. Tuning becomes the original key and cents.

## 3. From a folder of WAV files
Keys come from, in this order: the note in each file's name (`Piano F#3.wav`), a number in the name, the root key inside the WAV, and failing all of
them one key each from C2 up, as for drums. A sample reaches halfway to its neighbours. C4 is 60 unless the window says the names count from C3.

## 4. Loops
From the WAV's `smpl` chunk or the SFZ. The loop end is taken as the last frame played, as in a WAV. The guide does not say so outright: if loops
click on the instrument, look here first.

## Checks
The files were read back with a separate reader (2026-12-28): keys, tuning, levels, loops, stereo pairs and velocity ranges agree with the sources.
None has been loaded on an instrument yet.
