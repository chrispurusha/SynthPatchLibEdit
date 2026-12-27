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
