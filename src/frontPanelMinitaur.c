/*
 * The SynthPatchLibEdit application.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

// Notes: Docs/code-notes/frontPanel.md - "// notes §k" refers there.

#include "frontPanel.h"

#define COUNT(a)    ((uint32_t)(sizeof(a) / sizeof((a)[0])))
#define WHITE    (0xE6E4DC)
#define CASE     (0x1C1C1D)
#define BACK     (0x262627)
#define DARK     (0x111112)
#define SMALL    (18.0)
#define PLAIN    (27.0)
#define BIG      (52.0)

enum {   // one for each dial of layouts/minitaur.txt on the panel, in kDials' order
    kVco1Wave,
    kVco2Wave,
    kVco2Freq,
    kVco2Beat,
    kHardSync,
    kNoteSync,
    kVco1Level,
    kVco2Level,
    kExtLevel,
    kCutoff,
    kRes,
    kEgAmount,
    kKbTrack,
    kFltVelocity,
    kVcfDelay,
    kVcfAttack,
    kVcfHold,
    kVcfDecay,
    kVcfSustain,
    kVcfRelease,
    kVcaDelay,
    kVcaAttack,
    kVcaHold,
    kVcaDecay,
    kVcaSustain,
    kVcaRelease,
    kReleaseSwitch,
    kTriggerMode,
    kLfoRate,
    kLfoShape,
    kLfoVcoAmount,
    kVco2Only,
    kLfoVcfAmount,
    kLfoMidiSync,
    kLfoClockDiv,
    kLfoKeyTrigger,
    kGlideSwitch,
    kGlideRate,
    kGlideType,
    kLegatoGlide,
    kBendDown,
    kBendUp,
    kKeyPriority,
    kVolVelocity,
    kVolume,
    kParamCount
};

static tSynthLibParam gParams[kParamCount];

/* *INDENT-OFF* */   // hand-aligned: a row is a line of the panel
#define BOX(x, y, w, h)              {eSynthLibFrontRound, 0, x, y, w, h, NULL, NULL, 0, WHITE, eSynthLibFrontNothing, 0, 5}, {eSynthLibFrontRound, 0, (x) + 1, (y) + 1, (w) - 2, (h) - 2, NULL, NULL, 0, BACK, eSynthLibFrontNothing, 0, 4}
#define TAB(x, y, w, label)          {eSynthLibFrontRound, 0, x, y, w, 12, NULL, NULL, 0, WHITE, eSynthLibFrontNothing, 0, 3}, {eSynthLibFrontText, 0, (x) + ((w) / 2.0), (y) + 2, (w) - 6, 8.0, label, NULL, DARK, 0, eSynthLibFrontNothing, 0, 0}
#define TEXT(x, y, w, label)         {eSynthLibFrontText, 0, x, y, w, 7.4, label, NULL, WHITE, 0, eSynthLibFrontNothing, 0, 0}
#define TINY(x, y, w, label)         {eSynthLibFrontText, 0, x, y, w, 6.2, label, NULL, WHITE, 0, eSynthLibFrontNothing, 0, 0}
#define RULE(x, y, x2, y2)           {eSynthLibFrontLine, 0, x, y, x2, y2, NULL, NULL, WHITE, 0, eSynthLibFrontNothing, 0, 1}
#define DRAWN(x, y, w, h, points)    {eSynthLibFrontStroke, 0, x, y, w, h, points, NULL, WHITE, 0, eSynthLibFrontNothing, 0, 1}
#define DIAL(id, x, y, size)         {eSynthLibFrontKnob, id, x, y, size, 72, NULL, NULL, WHITE, WHITE, eSynthLibFrontNothing, 0, 0}
#define PICK(id, x, y, from, sweep)  {eSynthLibFrontSelector, id, x, y, 23, 0, NULL, NULL, WHITE, WHITE, eSynthLibFrontNothing, 180 + (from), sweep}
#define PUSH(id, x, y)               {eSynthLibFrontButton, 0, x, y, 13, 13, NULL, NULL, 0, 0, eSynthLibFrontToggle, id, 0}
#define SAW(x, y)                    DRAWN(x, y, 9, 6, "09009990")
#define SQUARE(x, y)                 DRAWN(x, y, 9, 6, "09005059999090")
#define K(id, x, y, label)           DIAL(id, x, y, PLAIN), TEXT(x, (y) + 34, 74, label)
#define ENV_KNOBS(y, a, d, s, r)     DIAL(a, 581, y, PLAIN), DIAL(d, 657, y, PLAIN), DIAL(s, 733, y, PLAIN), DIAL(r, 809, y, PLAIN)
#define ENV_NAMES(y)                 TEXT(581, y, 60, "ATTACK"), TEXT(657, y, 60, "DECAY"), TEXT(733, y, 60, "SUSTAIN"), TEXT(809, y, 60, "RELEASE")
#define BEND_PLACES(x)               TINY((x) - 27, 556, 20, "OFF"), TINY((x) - 36, 533, 10, "2"), TINY((x) - 32, 507, 10, "3"), TINY((x) - 13, 492, 10, "4"), TINY((x) + 13, 492, 10, "5"), TINY((x) + 32, 507, 10, "7"), TINY((x) + 36, 533, 14, "12"), TINY((x) + 27, 556, 14, "24")

static const tSynthLibFrontPart kParts[] = {
    {eSynthLibFrontRound, 0, 24, 98, 838, 488, NULL, NULL, 0, CASE, eSynthLibFrontNothing, 0, 6},
    {eSynthLibFrontTextLeft, 0, 36, 104, 0, 17, "MINITAUR", NULL, WHITE, 0, eSynthLibFrontNothing, 0, 0},
    {eSynthLibFrontTextLeft, 0, 136, 111, 0, 9.5, "analog bass synthesizer", NULL, WHITE, 0, eSynthLibFrontNothing, 0, 0},

    BOX(36, 128, 114, 347),  TAB(37, 129, 90, "OSCILLATORS"),
    TEXT(64, 150, 12, "1"),  TEXT(120, 150, 12, "2"),
    PUSH(kVco1Wave, 64, 177), PUSH(kVco2Wave, 120, 177),
    SAW(50, 199), SQUARE(74, 199), SAW(108, 199), SQUARE(132, 199), TINY(62, 196, 6, "|"), TINY(120, 196, 6, "|"),
    K(kVco2Freq, 92, 254, "VCO 2 FREQ"),  TINY(68, 276, 8, "-"),  TINY(116, 276, 8, "+"),
    K(kVco2Beat, 92, 346, "VCO 2 BEAT FREQ"),
    PUSH(kHardSync, 64, 428), TEXT(64, 442, 40, "HARD\nSYNC"), PUSH(kNoteSync, 120, 428), TEXT(120, 442, 40, "NOTE\nSYNC"),

    BOX(152, 128, 153, 347), TAB(153, 129, 94, "MODULATION"),
    K(kLfoRate, 191, 191, "LFO RATE"),
    PICK(kLfoShape, 263, 197, -75, 150),
    DRAWN(229, 188, 9, 6, "094099"), DRAWN(236, 171, 9, 6, "09005059999090"), DRAWN(253, 161, 9, 6, "09009990"), DRAWN(273, 161, 9, 6, "0990999999"), DRAWN(289, 171, 10, 7, "050022226060889999"), TINY(294, 184, 16, "FILT\nEG"),
    TEXT(263, 225, 60, "LFO SHAPE"),
    K(kLfoVcoAmount, 191, 304, "VCO LFO AMT"), K(kLfoVcfAmount, 267, 304, "VCF LFO AMT"),
    PUSH(kVco2Only, 179, 377), TEXT(179, 390, 40, "VCO 2\nONLY"), PUSH(kLfoKeyTrigger, 229, 377), TEXT(229, 390, 44, "KEY\nTRIGGER"), PUSH(kLfoMidiSync, 279, 377), TEXT(279, 390, 40, "MIDI\nSYNC"),
    {eSynthLibFrontSlider, kLfoClockDiv, 229, 438, 116, 13, NULL, NULL, WHITE, WHITE, eSynthLibFrontNothing, 0, 0},
    TEXT(229, 458, 110, "LFO CLOCK DIVIDER"),

    BOX(307, 128, 78, 347),  TAB(308, 129, 38, "MIX"),
    K(kVco1Level, 346, 191, "VCO 1 LVL"), K(kVco2Level, 346, 304, "VCO 2 LVL"), K(kExtLevel, 346, 418, "EXT INPUT"),

    BOX(387, 128, 154, 347), TAB(388, 129, 48, "FILTER"),
    DIAL(kCutoff, 463, 195, BIG), TEXT(463, 247, 60, "CUTOFF"),
    TINY(424, 239, 26, "20 Hz"), TINY(404, 193, 24, "80 Hz"), TINY(420, 154, 28, "320 Hz"), TINY(508, 154, 30, "1.2 kHz"), TINY(523, 193, 26, "5 kHz"), TINY(506, 239, 30, "20 kHz"),
    K(kRes, 426, 304, "RES"), K(kEgAmount, 502, 304, "EG AMOUNT"),
    K(kKbTrack, 426, 418, "KB TRACKING"), K(kFltVelocity, 502, 418, "VEL SENS"),
    TINY(426, 384, 26, "100%"), TINY(402, 442, 8, "0"), TINY(451, 442, 22, "200%"), TINY(478, 442, 8, "0"), TINY(527, 442, 22, "100%"),

    BOX(543, 128, 307, 347), TAB(544, 129, 76, "ENVELOPES"),
    ENV_NAMES(147), ENV_KNOBS(190, kVcfAttack, kVcfDecay, kVcfSustain, kVcfRelease),
    RULE(546, 226, 546, 233), RULE(546, 233, 672, 233), RULE(716, 233, 847, 233), RULE(847, 226, 847, 233), TEXT(694, 229, 40, "FILTER"),
    RULE(546, 268, 546, 261), RULE(546, 261, 666, 261), RULE(722, 261, 847, 261), RULE(847, 261, 847, 268), TEXT(694, 257, 50, "AMPLIFIER"),
    DRAWN(581, 247, 20, 11, "092999 2920456599" ), DRAWN(657, 247, 20, 11, "0920456599"), DRAWN(733, 247, 20, 11, "0920456599 45496569"), DRAWN(809, 247, 20, 11, "0920456599 6569"),
    ENV_KNOBS(304, kVcaAttack, kVcaDecay, kVcaSustain, kVcaRelease), ENV_NAMES(338),
    PICK(kTriggerMode, 614, 418, -45, 90), TINY(576, 386, 36, "LEGATO\nON"), TINY(614, 375, 60, "LEGATO OFF"), TINY(652, 386, 30, "EG\nRESET"), TEXT(614, 458, 90, "EG TRIGGER MODE"),
    TEXT(728, 372, 30, "FILTER"), TEXT(809, 372, 44, "AMPLIFIER"),
    DIAL(kVcfDelay, 709, 403, SMALL), DIAL(kVcfHold, 749, 403, SMALL), DIAL(kVcaDelay, 789, 403, SMALL), DIAL(kVcaHold, 829, 403, SMALL),
    TINY(709, 422, 34, "DELAY"), TINY(749, 422, 34, "HOLD"), TINY(789, 422, 34, "DELAY"), TINY(829, 422, 34, "HOLD"),
    PUSH(kReleaseSwitch, 769, 446), TEXT(769, 458, 60, "RELEASE"),

    BOX(36, 478, 311, 98),   TAB(37, 479, 42, "GLIDE"),
    PUSH(kGlideSwitch, 76, 527), TEXT(76, 552, 40, "GLIDE"),
    DIAL(kGlideRate, 151, 525, PLAIN), TEXT(151, 562, 60, "GLIDE RATE"),
    PICK(kGlideType, 236, 529, -45, 90), TINY(207, 495, 20, "LCR"), TINY(236, 487, 20, "LCT"), TINY(265, 495, 20, "EXP"), TEXT(236, 562, 60, "GLIDE TYPE"),
    PUSH(kLegatoGlide, 307, 527), TEXT(307, 552, 44, "LEGATO"),

    BOX(349, 478, 191, 98),  TAB(350, 479, 76, "PITCH BEND"),
    PICK(kBendDown, 396, 529, -138, 276), BEND_PLACES(396), TEXT(396, 565, 70, "DOWN RANGE"),
    PICK(kBendUp, 492, 529, -138, 276), BEND_PLACES(492), TEXT(492, 565, 70, "UP RANGE"),

    BOX(543, 478, 147, 98),  TAB(544, 479, 88, "KB RESPONSE"),
    PICK(kKeyPriority, 614, 529, -45, 90), TINY(580, 495, 24, "LOW\nNOTE"), TINY(614, 492, 44, "HIGH NOTE"), TINY(650, 495, 24, "LAST\nNOTE"), TEXT(614, 562, 70, "KEY PRIORITY"),

    BOX(692, 478, 158, 98),  TAB(693, 479, 34, "VCA"),
    DIAL(kVolVelocity, 733, 525, PLAIN), TINY(710, 550, 8, "0"), TINY(757, 550, 22, "100%"), TEXT(733, 562, 60, "VEL SENS"),
    DIAL(kVolume, 809, 525, PLAIN), TEXT(809, 562, 60, "VOLUME"),
};
/* *INDENT-ON* */

// notes §2
/* *INDENT-OFF* */
#define SAME(id, name)    {id, name, NULL}
static const tFrontPanelDial kDials[] = {
    SAME(kVco1Wave, "vco1Wave"),
    SAME(kVco2Wave, "vco2Wave"),
    SAME(kVco2Freq, "vco2Freq"),
    SAME(kVco2Beat, "vco2Beat"),
    SAME(kHardSync, "hardSync"),
    SAME(kNoteSync, "noteSync"),
    SAME(kVco1Level, "vco1Level"),
    SAME(kVco2Level, "vco2Level"),
    SAME(kExtLevel, "extLevel"),
    SAME(kCutoff, "cutoff"),
    SAME(kRes, "res"),
    SAME(kEgAmount, "egAmount"),
    SAME(kKbTrack, "kbTrack"),
    SAME(kFltVelocity, "fltVelocity"),
    SAME(kVcfDelay, "vcfDelay"),
    SAME(kVcfAttack, "vcfAttack"),
    SAME(kVcfHold, "vcfHold"),
    SAME(kVcfDecay, "vcfDecay"),
    SAME(kVcfSustain, "vcfSustain"),
    SAME(kVcfRelease, "vcfRelease"),
    SAME(kVcaDelay, "vcaDelay"),
    SAME(kVcaAttack, "vcaAttack"),
    SAME(kVcaHold, "vcaHold"),
    SAME(kVcaDecay, "vcaDecay"),
    SAME(kVcaSustain, "vcaSustain"),
    SAME(kVcaRelease, "vcaRelease"),
    SAME(kReleaseSwitch, "releaseSwitch"),
    SAME(kTriggerMode, "triggerMode"),
    SAME(kLfoRate, "lfoRate"),
    SAME(kLfoShape, "lfoShape"),
    SAME(kLfoVcoAmount, "lfoVcoAmount"),
    SAME(kVco2Only, "vco2Only"),
    SAME(kLfoVcfAmount, "lfoVcfAmount"),
    SAME(kLfoMidiSync, "lfoMidiSync"),
    SAME(kLfoClockDiv, "lfoClockDiv"),
    SAME(kLfoKeyTrigger, "lfoKeyTrigger"),
    SAME(kGlideSwitch, "glideSwitch"),
    SAME(kGlideRate, "glideRate"),
    SAME(kGlideType, "glideType"),
    SAME(kLegatoGlide, "legatoGlide"),
    SAME(kBendDown, "bendDown"),
    SAME(kBendUp, "bendUp"),
    SAME(kKeyPriority, "keyPriority"),
    SAME(kVolVelocity, "volVelocity"),
    SAME(kVolume, "volume"),
};
/* *INDENT-ON* */

static uint32_t knob(void * user, uint32_t id, const int32_t * group, const double * values) {
    (void)user;
    (void)group;
    (void)values;
    return (id < kParamCount) ? id : SYNTHLIB_FRONT_NONE;
}

static const tSynthLibFrontPanel gMinitaurPanel = {
    .x             =                       31.0,
    .y             =                      -10.0,
    .originX       =                       24.0,
    .scaleX        =                        1.0,
    .scaleY        =                        1.0,
    .parts         = kParts,
    .count         = COUNT(kParts),
    .knobSize      = PLAIN,
    .buttonW       =                       13.0,
    .buttonH       =                       13.0,
    .ledSize       =                        6.0,
    .textH         =                        7.4,
    .textMinH      =                        5.0,
    .placeH        =                        6.2,
    .roundButtons  = true,
    .knobStyle     = eSynthLibFrontKnobsPointer,
    .knobLines     =                         15,
    .knobColour    =                   0xC4C6C9,
    .valueTags     = true,
    .buttonColour  =                   0x36373A,
    .litColour     =                   0xFF8A3A,
    .dimInk        =                   0x7C7B76,
    .shiftInk      = WHITE,
    .displayValues =                          1,
    .shiftGroup    =                         -1,
    .knob          = knob,
};

const tFrontPanelDef             gFrontPanelMinitaur = {
    .name = "minitaur", .panel = &gMinitaurPanel, .dials = kDials, .dialCount = COUNT(kDials), .params = gParams, .paramCount = kParamCount,
};
