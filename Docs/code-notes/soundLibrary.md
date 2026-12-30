# soundLibrary.c - notes

No window and no MIDI port in it: the messages, the files and the asking. `libraryPage.c` is its page (libraryPage.md).

## 1. The messages
A request with the bank and the place in it, and a reply: its head, the sound, a sum of 7 bits, F7. A layout's `library` line gives both
(panelConfig.h notes §72). `sumAny` is a sum that is always taken as right: the Blofeld's document says 7Fh is one. What is written here
always has the true sum.

## 2. Files
SysEx, or a MIDI file, where the message's length stands between F0 and the rest. Anything between the sounds is passed over. A sound of the
right length that is damaged, or for a bank the instrument does not have, is counted and left out. A file is written beside the old one and moved over
it, so a full disk loses nothing.

## 3. Reading the instrument
One sound at a time: the request, its reply, a gap, the next. No answer in 1.5 s: asked again, three times in all, then it stops and says where.
Only the place asked for is taken. A sound whose sum is `sumAny` proves nothing, so it is asked for again and kept once two copies are the same.

`sound_library_request()` is the only thing `sound_reader_tick()` sends. `sound_library_message()` is for files; nothing sends it.

The gap matters. A Blofeld answers in 0.13 s, but passes over a request that comes too soon after a sound: of 40 sounds, at 20 and 40 ms 7 came
in 11 s, at 60 ms 22, at 100 ms all of them at the first asking. Its layout has 120.

## 4. Sounds in wrapped chunks
The ASM Hydrasynth, from Edisyn's published notes on it. Its messages hold bytes of 8 bits: head, Base64 of an inverted CRC-32 (low byte first) and
the bytes, F7 (`payloadWrap.c`). A link is opened and answered, a sound asked for, and each chunk of 128 bytes must be acknowledged before the next
is sent; the link is closed at the end, on Stop and after a silence. `sound_reader_hear()` acknowledges at once, on the MIDI thread; a chunk starts the
1.5 s again. A chunk that is lost costs the whole sound, asked for again.

Only open, the request, the acknowledgement and close are ever sent. The instrument's own message that stores a sound has no place in a layout's
`library` line.

A sound says its own bank and place, and the two again as one number. All are 0 in the sounds held, so that the same sound in two places is the same
bytes, and filled in for the place it has when a file is written. A file holds the chunks as the instrument sends them. Names end at a 0; what follows
it is left from an older, longer name.
