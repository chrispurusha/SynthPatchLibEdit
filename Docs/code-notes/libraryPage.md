# libraryPage.c - notes

## 1. The page
The list is on this computer. Reading and opening fill it; renaming, moving, exchanging and pasting change it here only, and **nothing on this page
writes to the instrument**. An orange edge marks a sound that differs from what was read or opened. A move or a drag exchanges places, so no
sound is lost by it. Show: Doubles lists sounds held more than once, byte for byte, name included. Undo holds 16 states of the whole list.

Open replaces the list; Undo brings the old one back. Another instrument's layout starts an empty list.

## 2. Two threads
The MIDI thread hands every SysEx message to `library_page_hear()` with the layout held; the reader is only touched with it held. A layout load
stops the reading first, or the old instrument's requests would go to the next one.
