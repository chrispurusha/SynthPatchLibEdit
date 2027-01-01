# frontPanel - an instrument's drawn front panel, worked by the layout's dials

`src/frontPanel.c/.h`, `src/frontPanelHooks.h` and one `src/frontPanel<Name>.c` per instrument (2026-12-24). The panels are
AllAlike's own (`<Alike>/plugin/*FrontPanel.c`), compiled here from the checkout beside this one, and drawn and pressed by
SynthLib's `synthlibFrontPanel`. A layout asks for one with `frontPanel <name>`, and gets the Front Panel page.

This is the one exception to "devices are layouts, never C": the wrapper of each instrument says which dial each of the
panel's parameters is. `frontPanel.c` itself knows no instrument. Without AllAlike beside it a wrapper compiles to an empty
definition, the page is absent and the rest of the editor is the same.

## 1. Where it is drawn
As large as fits the page, by its plates' own extent, without the plug-ins' blanking plates; the interface scale is
multiplied for the draw only. A panel with a `viewWidth` (the Z1) would be too small to read whole, so it is drawn as high
as fits and slid by its map or the scroll wheel, as in its plug-in.

## 2. Parameters and dials
`tFrontPanelDial` gives a parameter its dial by id. The parameter table (title, steps, units) is filled from the layout when
it loads, so nothing of the plug-in's engine is needed. The same parameter twice: the second dial is used while the first is
disabled. `page` names a pageVariant (the Z1's OSC 2 and Insert 2), whose value is read from the cached dump at the variant's
offset, whichever variant is on show; an edit makes it active for the send and puts the other back. "@80" or "@bend" is a
played controller, sent as MIDI and kept nowhere. A parameter with no dial is dimmed on the panel.

## 3. Derived parameters
`get`/`set` in the definition, for a parameter that is not one dial: the Nord's filter mode and both type lists are one dial.

## 4. What a panel asks of a plug-in
Programs, banks, load, store, rename and Undo go to the editor's own; the browser and the store browser are its Load and
Store Patch. Keys and wheels are sent on the instrument's channel, only while connected. Compare and Init Sound answer "Not in
this editor" (`tSynthLibFrontSource.host`).

## 5. Turning a knob
The editor's dial modes: rotary, or a straight drag with the pointer locked. A step is sent when the value reaches it.

## 6. Pulse 2
The panel's display takes its figures from the plug-in's page tables. `loaded()` makes one page of every parameter from the
layout. The layout has no arpeggiator step dials, so STEPS shows nothing.

## 7. Nord Lead 3
Osc 2's Coarse and Fine and both Shapes edit another parameter by waveform and Sync, as on the instrument. Morph depths are
read only in the layout, so they are shown and not turned.

## 8. Voyager
Octave and Frequency are dials of their own here, where the plug-in has one pitch; the panel asks for them as controllers and
is answered from the dials. The mixer's switches are the instrument's, which the plug-in does not have.

## 9. Z1
The panel's pages for each oscillator and effect type are built from the layout's sections with that `showIf`. The arpeggiator
Speed knob is the layout's dial; in the plug-in the host has the tempo.

## 10. Minitaur
Drawn here, in `src/frontPanelMinitaur.c`, not taken from AllAlike, so it is there without that checkout too. Every sound control of
the layout but the Mod Wheel, the envelopes' Delay, Hold and Release switch included.

## 11. Tooltips
`synthlib_front_panel_under()` says which part the pointer is over. Words: panelHelp.md §4. A control the editor cannot work says so.
