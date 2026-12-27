# waveTable.c and waveEditor.c - notes

## 1. The message
64 waves of 128 points, one wave a message: the layout's `head`, 128 points of three 7-bit bytes, highest first (21 bits, signed), the name,
the spare bytes, a sum of 7 bits and F7. For the Blofeld that is 410 bytes, as Waldorf's SysEx document gives it.

## 2. What it opens
- A SysEx file. Anything between the messages is passed over. A wrong sum refuses the file: half a table is worse than none. Several tables
  in one file are stepped through with < Table and Table >.
- A WAV or AIFF of cycles. The cycle's length is what the user chose, else the file's `clm ` chunk, else: up to 4096 samples is one
  cycle, a multiple of 2048 is cycles of 2048, and anything else is cut into 64. The cycles are spread over the 64 waves and morphed between.
  Each is rebuilt from its first 63 harmonics, so nothing folds back. The level is only changed if it would clip.

## 3. The tools
They work on the selected waves. Normalise takes one factor for them all, so their levels stay in proportion. Moving a harmonic keeps its
phase, a new one starts as a sine, and a wave that would clip comes down as a whole. Harmonic 64 of a drawn wave has no bar and is left alone.

## 4. The page
The wave drawn on, its harmonics (60 dB), the whole table in perspective and the 64 waves. A drag over the waves selects a run. The line at
the bottom says what the button under the pointer does. Undo holds 24 states; the slot is not one of them.

## 5. Sending
It writes the instrument's memory, so it asks first, naming the slot. A copy is sent, so editing can go on. The instrument does not answer,
so "Sent" means only that every message left. User wavetables cannot be asked for: keep the file.
