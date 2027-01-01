SynthPatchLibEdit TODO

Things to do. ONE LINE PER ITEM - keep it that way.
Measurements, reasoning and completed-work narrative go in findings.md, NOT here.
Built-but-unchecked work goes in to-test.md.

CT (priority order)

- Minitaur (layout rebuilt and checked 2026-12-10, findings): Legato Glide CC 83 always answers 2 - check by ear with Glide on; name CCs 26, 31, 64, 80, 85, 103-106, 112 (EG hold times? from the Minitaur Editor or by turning the GLIDE-shift functions with the log open); presets (128, program change, v2.1) and the panel restyle
- Minitaur: look at Moog's own Minitaur editor for ideas (CT 2026-12-10) - which parameters it shows and how it groups them, as ideas only; nothing from it goes into the public repo
- Minitaur CC map editing (idea): Moog's "Set MIDI CC Map" SysEx (F0 04 08 18, findings 2026-12-10) - read only from Moog's own zip, never sent until the format is confirmed; could let the app restore a factory map
- Next week (CT 2026-12-10): optimisations and architecture improvements across the projects, and code shared into SynthLib (the parts reader, layout parsing, MIDI port choice) - see SynthLib/TODO.md
- The to test items below, need to go into a to-test.md, similar to G2Alike.
- Corruption on Voyager panel - corrupted name string. Possible when merging MIDI note data from Ableton whilst changing parameters.
- CHECK ON HARDWARE Pulse 2: every dial but LFO 1/2 Phase and Arp Pattern now goes out on its controller (channel 12), live
- Pulse 2 sound dumps (CT 2026-10-17): request and save single sounds and DUMP ALL SOUNDS as .syx through the layout, the way the other synths back up; Pulse2Alike will import them for A/B against the instrument

- Hardware-patch plug-in (CT 2026-12-10, idea): like Moog's Minitaur plug-in, a VST3/AU that keeps a hardware synth's patch in the DAW project and sends it to the instrument when the project loads, for every device with a layout - the patch saved with the song, not in the synth's memory
- With it: presets held in the plug-in (our collection), sent to the hardware's edit buffer on a program change from the host, so the DAW selects sounds without storing them in the synth

- Blofeld Library page: send sounds back to the instrument, asking first (reading is done, libraryPage.md); build the page on Windows and Linux
- CHECK ON HARDWARE Blofeld: Library page's Load, and Prev/Next through the downloaded sounds (tried against a pretend Blofeld only, 2026-12-30)
- Hydrasynth: the macros' names, where a patch has its own; the vibrato's tenths; editing the scales and the voice colour, which have no NRPN of their own
- CHECK ON HARDWARE Hydrasynth (2027-01-01): the Macros and Scale and Ribbon pages, and the effects' own dials - read right from every stored patch, edits never sent to one
- Hydrasynth: send patches back to a stored place, asking first, with a copy of what is there taken before
- CHECK ON HARDWARE Hydrasynth: turn its own knobs with the page open - the dials follow in a simulation only; the arp's Tap Trig and Latch have no NRPN that works
- Nord Wave (CT 2027-01-01): a layout, and all that Nord Sound Manager does, over USB - list, back up, restore, move, rename and delete programs, and the samples too: send, delete, relink, show the memory left. Reading first; anything that writes asks first and takes a copy of what was there

Converge on the AllAlike panels (CT 2026-11-23; after the current priority) - the rules are AllAlike/Docs/panel-layout.md

- CHECK ON HARDWARE the Front Panel page (2026-12-24) of Sn2, Virus TI, Pulse 2, Nord Lead 3, Voyager and Z1: knobs, switches, keys and program buttons; so far only against simulated MIDI
- Front Panel page for the Kronos: no panel here yet
- CHECK ON HARDWARE the Minitaur's Front Panel page (2026-12-28), Delay and Hold included; so far only with no instrument connected
- Restyle the existing layouts (Voyager, Minitaur, Z1, Kronos) to the AllAlike rules: controls left to right in signal order, uppercase section titles, the shared section colours (PLAY rose, OUTPUT sage, CONTROL wheat, PLUG-IN steel blue), global settings as the last tab
- CHECK ON HARDWARE Virus TI (layouts/virusti.txt, new 2026-12-21): read the edit buffer, turn dials both ways; edit buffer only, no store or bank list yet
- CHECK ON HARDWARE Supernova II: the 91 live controllers and the new Depths page (both right on an emulation)
- CHECK BY EYE: units on the dials, dimmed Off buttons, coloured pair buttons - all layouts
- Prophecy: a layout generated from ProphAlike's tables
- Apply the AllAlike work to SynthPatchLibEdit (CT 2026-12-08): each Alike's parameter tables, program dump map and hardware link become that instrument's layout and librarian here - Supernova II (Sn2Alike), Virus TI (TiAlike), Pulse 2 (Pulse2Alike), Nord Lead 3 (Nl3Alike), Prophecy (ProphAlike)
- Librarian from the Alikes' hardware code: send to the edit buffer, store to a slot (one flash write, confirmed), request and back up a bank, names - Pulse2Alike's Store Sound to Slot and Restore are the model
- The layout generator is private (reads each Alike's compiled tables); ask before adding it here - repo is public
- Emulation test rig (private, 2026-12-21) covers Supernova II and Virus TI; rerun it after a change to dumpFormat parts or partEdit
- With the same test rig: layouts from the makers' published MIDI specs for Virus A/B/C, Waldorf microQ and Microwave XT, and Nord Lead 2X - instruments no Alike covers yet

Nord Lead 3 (layouts/nl3.txt, generated from Nl3Alike 2026-12-10)

- The four slots (A-D, each its own sound and MIDI channel): the editor reads and edits slot A only (request byte 00, channel 2) - add a slot choice that sets both the channel and the request's slot byte, or one tab per slot
- The 51 parameters with no controller are read-only: send them as a whole program to the slot (command 30 back, the instrument plays it from the next note) - the librarian's send-to-edit-buffer, built generically
- Store to a memory location and bank backup (request 31 bank program), names through the same bitstream reader

Bugs


- Ultimately, a plugin similar to Minitaur, which could restore the full state of a synth from Ableton/Cubase project would be great. Long term plan...
- For voyager, controls are being sent, but not sure we're sending patches from files correctly. ...or when we request a patch to save, it's not the edit buffer patch maybe. I pulled a patch (SubAqWithPascal.syx - currently on my desktop, but when I send back to Voyager, the filter Voyager shows is 
- Voyager APPLIES Filter Cutoff from an incoming Panel Dump (audible) but goes on REPORTING the old value - a Panel Dump reports the pot, not the loaded patch, so a restore must show the file rather than re-read
- Device > MIDI Ports... (SynthLib's midiPortDialog, 2026-09-11) is the device UI SynthPatchLibEdit lacked: input and output chosen per device configuration, overriding the layout's midiPort - built, NOT yet opened on screen or tried against a synth
- MIDI channel is now chosen in the MIDI Ports dialogue (Auto/1-16, SynthLib 1a1b4fa, 2026-09-12): a fixed channel overrides the identity reply's and the layout's, and stops the CC auto-correct; Auto keeps both - check it with a no-identity device whose first guess is wrong
- Scan to FIND the synth, not just the loaded layout's (owner likes it, wants more thought): send the identity request, match the reply against EVERY identity-capable layout and switch to the one that answers. Open questions: several layouts answering at once; the port choice is saved per layout scope, so which scope a scan uses; switching layout under unsaved edits; the no-identity devices (Voyager, Minitaur) can only be found by listening for their own traffic
- CHECK ON HARDWARE (built 2026-09-12): a no-identity synth (Voyager) shows 'Sending to X - not verified' in MIDI Ports until a knob is turned on it, then 'Connected: heard from it on Y'
- CHECK ON HARDWARE (built 2026-09-12): an identity synth whose reply arrives on another input than the chosen one now connects, and MIDI Ports says 'heard on Y (not the chosen Z)'
- Finish the race review: synthBackup.c's 154 statics, the panel dial values and the name cache were not examined - see findings 2026-09-02
- CHECK BY EYE (built 2026-09-12): with the Voyager loaded and no Program Change seen, Prev and Next show as dim labels with no button face; after a program change on the synth they become buttons
- CHECK BY EYE (built 2026-12-21): Shaded Look - tabs, Prev/Next/Sync, toggles and value buttons push in while held; the backup progress box
- CHECK ON HARDWARE (built 2026-09-12): Voyager with a complete name cache, connect without a Program Change - a uniquely named patch shows 'Preset N (by name)' in grey and Prev/Next work; a duplicated name (e.g. two INITs) stays unknown
- CHECK ON HARDWARE (built 2026-09-12): change preset on the Voyager, or with Prev/Next - the label turns white 'Preset N' once the dump's name agrees with the cache; Store Patch to Current Slot... is refused in every other state, with the reason
- CHECK ON HARDWARE (built 2026-09-12, ONE flash write): Store Patch to Current Slot... on a confirmed preset, after an edit and after a rename in SynthPatchLibEdit - confirm dialog names the slot, the write lands, the cache takes the new name
- CHECK ON HARDWARE (Z1, built 2026-10-07): connect to a Z1 just powered up (on A000) with no name cache - the label shows "A000 (by name)" after one Program Dump; with Program Change Transmit off it says so instead
- CHECK ON HARDWARE (Z1, built 2026-10-07): set a non-default Program Bank Select Map on the Z1 (e.g. B = 0/5), reconnect - Prev/Next and Load from Bank still land on the right bank - LOW PRIORITY (owner 12-10): the setting was not found on the panel; the map is read fine (A Off/Off, B 0/1)
- CHECK ON HARDWARE (Z1, built 2026-11-07): a step between two programs of the same name still says unconfirmed (A000 -> A001 "Desert Winds" confirmed white 12-10)
- Z1: Multi Set name and arpeggio pattern name - shown nowhere yet, and not editable
- Z1: the program's Arpeggio fields (p374-383) do not change the arpeggiator that is playing when edited, and selecting the program over MIDI does not apply them either, even with Global Program Auto Arpeggio on (2026-12-20). What does reach the playing arpeggiator: NRPN 00/01-06 (pattern, on/off, octaves, latch, key sync, keyboard; pattern and octaves from its next switch-on) and CC 9/14/15 (resolution, gate, velocity, at once) - send those alongside the field edits, and say so on the Controllers page
- Z1 Global: a Parameter Change for Program Auto Arpeggio (group 0, parameter 13) does not take - the global dump read back unchanged, while Clock Source (parameter 420) did (2026-12-20); a whole Global dump with bit 3 of byte 7 set does. Check the other byte-7 bits (parameters 9-15) and send those through the dump
- CHECK BY HAND (Z1, built 2026-10-25): Arpeggio > Pattern > Grid after a Sync - the cells and Vel/Gate bars match the Steps pages; click and drag along a row sets the tones, a drag across the bars draws Vel/Gate, and the Z1 plays the edit; steps past Pattern Length dimmed
- Z1 Arpeggio > Steps > 13-18: step 15 (a117-a122) reported on the wrong page; z1.txt and the parser both put it on 13-18 (checked 2026-11-07) - look on screen for where it shows
- Section titles (built 2026-11-07, every Z1 page): titles for the Voyager, Kronos, Minitaur and Supernova II layouts
- Rows wider than the window run off the right edge (Z1 Control > Controllers, Multi Timbre MIDI Filter): wrap a section's dials, or split those rows narrower in the generator
- Grid/table control for the other big tables (User Scale 2, user group names, program-select maps): the `steps` element covers bit rows and bars; these want a value-per-cell table
- CHECK BY HAND (Z1, built 2026-10-20): in Multi mode on the Z1, turn a timbre's knob - the matching Timbre tab follows; edit Multi Effects and Arpeggio from SynthPatchLibEdit and hear them
- Z1: Global's User Scale 2 (128 notes), the 16 user group names and the MIDI program-select maps - tables too big for dials (see the grid/table item)
- CHECK BY HAND (Z1, built 2026-10-07): drag the envelope points on EG 1-4 and Amp > EG - times move sideways, levels up and down, Shift locks to one direction; the dials follow
- Z1: the PE knobs' Parameter list beyond entry 158 names the current oscillator model's own parameters; it shows "OSC Model n" for now

Linux

- Run the 2026-12-21 build in the Ubuntu VM (steps in linux-port.md's transfer folder), then on any x86_64 machine

SynthLib

- Maximise the C and reduce the C++ (CT 2026-10-21): port src/fileBrowser.cpp, bankBrowser.cpp and prefs.cpp to C; plugin/synthlibPluginVst3.cpp and the VST3 views stay C++/Obj-C++ as the SDK's interfaces require

Kronos

- CHECK ON HARDWARE: press COMBI / PROG on the Kronos - the top tab row should follow (Mode Change, func 4E)
- CHECK ON HARDWARE: turn a slot-1 knob on the Kronos while the EXi 2 tab is open - slot 2's display must not move; switching back shows the new slot-1 value
- CHECK ON HARDWARE: the Kronos's External sets and Global Basic / MIDI / Audio In, a control at a time: bulk checks froze it twice
- CHECK ON HARDWARE: Tone Adjust on a Program and on a Combi timbre, both slots or oscillators, and a switch's On Value
- CHECK ON HARDWARE: Store... a Set List, wave sequence and drum kit into a slot that may be lost (a Program and a Combi: confirmed 2026-12-28)
- Tone Adjust in a Combi: name the settings of the timbre's own engine (read the Program it uses)
- Song tracks' Mute and the Set List's Hold Time in seconds (23 steps, the document gives no times)
- Names for the vector joystick assignments and Control Assign
- Whole banks: backup and restore
- CHECK ON HARDWARE: edit a wave sequence step and a drum kit key on the Kronos itself, and pick another of each there - the open page should follow
- CHECK ON HARDWARE: the names of the wave sequence Base Note (0..10, taken as 1/32T..1/1) and the kinds of Swing Resolution (0..6, shown as numbers)
- Graphical envelopes on the engines' own EG pages (`graph`), a 32-bar graph for the step values, LFO and key-track pictures
- Picking a sample by name from a list, rather than by turning its number
- Wave sequences: step insert, cut, copy and paste; a bar graph over all 64 steps
- Tell which wave sequence or drum kit is the current one at connect (its number shows ? until one is picked)
- The STR-1's and MOD-7's PCM multisample banks: binary parameters (func 44), with the sample names the wave sequences use
- CHECK ON HARDWARE: load a multisample made by Device > Samples and Files on the Kronos (Disk > Load, the .KSC): keys, stereo and loops, a looped one above all
- Samples and Files: show the lists of banks and samples the Kronos reports beside its files

Supernova II

- layouts/sn2.txt is generated from Sn2Alike (2026-12-10): reads A000 and sends edits to the edit buffer. Still to do:
- Name editing, Store to a memory location (command 02 writes flash - one write, confirmed), and bank backup through the librarian
- At connect the current program is unknown, so A000 is shown whatever the instrument is on until it or the app changes program: settle it by name against the kept bank, as the Z1 does (startupProgram, synthComms.c notes §101)

- The same for the other devices the plug-ins have taught us about: Nord Lead 3, Virus TI, Pulse 2 - each a layout, the maps in each Alike's docs; buttons of two options flip rather than open a list
- Undo and redo (owner 2026-12-14: every app and plug-in needs them): edits in the editor, librarian moves, renames and deletes, through SynthLib's shared stack when built (SynthLib `TODO.md`); G2Alike's `undo.c` is the model
