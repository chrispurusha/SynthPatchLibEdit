# libraryPage.c - notes

## 1. The page
The list is on this computer. Reading and opening fill it; renaming, moving, exchanging and pasting change it here only, and **nothing on this page
changes what the instrument has stored**; Load writes to its edit buffer only (§6). An orange edge marks a sound that differs from what was read or opened. A move or a drag exchanges places, so no
sound is lost by it. Show: Doubles lists sounds held more than once, byte for byte, name included. Undo holds 16 states of the whole list.

Open replaces the list; Undo brings the old one back. Another instrument's layout starts an empty list.

## 2. Two threads
The MIDI thread hands every SysEx message to `library_page_hear()` with the layout held; the reader is only touched with it held. A layout load
stops the reading first, or the old instrument's requests would go to the next one.

## 3. Select on Synth
Bank select and program change for the one sound picked: the instrument plays what **it** has stored there, which is not what the list shows if that has
been moved or edited. Shown only where the layout has a `bankSelect` for every bank.

## 6. Load, and Prev and Next through the list
Load sends the one sound picked to the instrument's edit buffer (synthComms.c notes §121) and shows it on every page; what is stored there stays as it
was. Prev and Next in the top bar do the same with the sound before or after the last one loaded, whatever page is showing, passing over empty places;
with none loaded they start at the one picked, or the first. The label beside them is the list's place for as long as the name shown is that sound's.
Where the instrument's stored programs can be selected (`bankSelect`), Prev and Next do that instead and there is no need to read the banks first.
