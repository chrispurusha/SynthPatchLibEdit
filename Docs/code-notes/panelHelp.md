# panelHelp - the words a tooltip shows

`src/panelHelp.c/.h` (2027-01-01). A tip is a control's section, label and value on one line, and what it does below. SynthLib's `tooltip.h`
draws it and its `controlHelp.h` holds the words every synth shares; this file decides which words a layout's control gets.

## 1. The order
For a dial: the layout's own `help` lines (panelConfig.h notes §91), then `kHardware` (§3), then SynthLib's shared words. The first row that matches
wins, and one whose words are empty stops the search, so a layout can say "no words here" rather than let a wrong shared row through.

## 2. Places
Shared words are found by section and label ("LFO", "Rate"). A layout says where a dial stands in several ways - its page, its section, its
section's column heading - so each is tried as the section, the nearest first. A name that only repeats the page adds nothing and is passed over.

## 3. `kHardware`
Some shared rows speak of a plug-in: the host's tempo, audio coming into the plug-in. Here the sound is an instrument's, so those are said again for an
instrument. Nothing in this table is about one device; that goes in its layout.

## 4. Front panels
A knob is its dial, in the same words. A button first takes the name in the panel's own words (AllAlike's `tips`), or its legend, and looks that up among
the layout's `help "PANEL"` lines; without one the panel's own words are used. Those were written for a plug-in, which is why a few are said again in the
layouts.
