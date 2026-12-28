# objectStore.c and storeWindow.c notes

Naming, writing and storing the objects of an instrument that speaks Korg's object messages. The layout says what there is (`storeObject`,
panelConfig.h notes §88).

## 1. The messages
74 asks for the object being edited and 75 is it, with a version that has to go back unchanged; 72 and 73 are the same for a stored one, with its bank and
number; 76 keeps a bank that 73 changed, which is otherwise lost at power-off. 24 is the answer to anything written: 0, or why not. 32 and 33 say
which performance is selected. One job at a time: each step waits for its answer, and a refusal is told in words.

## 2. Changing words
A name or a comment has no parameter of its own, so the edit copy is read afresh, the bytes are changed and the whole goes back. Read afresh and not
taken from the page's copy: the instrument may have moved on. Nothing is stored by this.

## 3. Storing
The edit copy is read afresh, sent to the bank and number, and the bank kept. The list then shows the name that went.

## 4. The names in a bank
Asked for one at a time, some 20 ms each on the Kronos: its message for a whole bank of names answers for the first internal bank only. One that
does not come is left blank and the next is asked for.

## 5. Where it plays from
The window opens on the bank and number of the selected performance where the instrument tells. The Kronos numbers banks differently there.

## 6. Long messages
A Set List is 79 KB on the wire. SynthLib's sender splits what a CoreMIDI packet cannot hold.

## 7. The window
Banks on the left, what is in them on the right. Choosing writes nothing; Store Here asks once more and names what is lost. The File menu of such a
device has only Rename and Store: the other items ask in ways it does not answer.

## 8. The instrument's mode
Before the edit copy is read the instrument is asked its mode (12, answered by 42), and nothing is stored or changed unless it is the one the page's
tab names (`modeTab`). An edit copy can be incomplete before its mode has been entered: a Kronos in Global mode gave a Combi with the KARMA sliders of
its scenes at zero, until Combi mode had been entered once, and storing that would lose them (seen 2026-12-28). It is refused and not put right by
changing the mode, as entering a mode filled the edit copy in again, and an edit made before that may not survive it. The Store window keeps the mode
of the page it was opened from, since the page follows the instrument.
