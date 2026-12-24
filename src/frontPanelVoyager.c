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

// Notes: Docs/code-notes/frontPanel.md - "// notes §k" refers there. The panel itself is AllAlike's, from the checkout beside this one.

#include "frontPanel.h"

#if __has_include("../../AllAlike/VoyAlike/plugin/vyFrontPanel.c")

#include <math.h>

#include "../../AllAlike/VoyAlike/plugin/vyFrontPanel.h"
#include "../../AllAlike/VoyAlike/plugin/vyDraw.h"
#include "../../AllAlike/VoyAlike/plugin/vyParams.h"
#include "../../AllAlike/VoyAlike/plugin/vyVoyager.h"

#include "frontPanelHooks.h"

static tSynthLibParam    gParams[kVyParamCount];

#define OCTAVE_CC           (74)
#define FREQ2_CC            (10)
#define KB_CONT_CC          (79)
#define OCTAVE_PLACE        (16)
#define FREQ_DIAL_MIDDLE    (8192)

static const char *const kOctaveDial[3] = {"osc1Octave", "osc2Octave", "osc3Octave"};
static const char *const kFreqDial[3]   = {NULL, "osc2Freq", "osc3Freq"};

// notes §8: the panel asks for an oscillator's pitch as the instrument's own controllers, which are dials here
static int controllers_of(const double * values, uint32_t id, int channel, uint8_t out[VY_VOYAGER_CC_OUT_MAX][3]) {
    int      osc  = (id == kVyParamOsc1Semitone) ? 0 : ((id == kVyParamOsc2Semitone) ? 1 : 2);
    uint32_t freq = (osc > 0) ? front_panel_dial(kFreqDial[osc], FREQ_DIAL_MIDDLE) : 0;

    (void)values;
    (void)channel;
    out[0][2] = (uint8_t)(front_panel_dial(kOctaveDial[osc], 3) * OCTAVE_PLACE);
    out[1][2] = (uint8_t)(freq >> 7);
    out[2][2] = (uint8_t)(freq & 127);
    return (osc > 0) ? 3 : 1;
}

static int controller_in(const tVyVoyagerCc * s, const double * values, int control, int value, uint32_t * ids, double * to) {
    (void)values;
    (void)ids;
    (void)to;

    if ((control >= OCTAVE_CC) && (control < (OCTAVE_CC + 3))) {
        front_panel_set_dial(kOctaveDial[control - OCTAVE_CC], (uint32_t)value / OCTAVE_PLACE);
    } else if (control == KB_CONT_CC) {
        front_panel_set_dial("osc3KB", (value >= 64) ? 1 : 0);
    } else {
        front_panel_set_dial((control == FREQ2_CC) ? kFreqDial[1] : kFreqDial[2], ((uint32_t)value << 7) | (uint32_t)s->lsb[control]);
    }
    return 0;
}

static void no_reset(tVyVoyagerCc * s) {
    (void)s;
}

// VoyAlike's vyLfo.c notes §1
static double lamp_hz(double speed) {
    return 2.677 * exp2(1.0734 * ((speed * 16383.0 / 127.0) - 8192.0) / 2048.0);
}

#define gVyParams              gParams
#define vy_voyager_cc_out      controllers_of
#define vy_voyager_cc          controller_in
#define vy_voyager_cc_reset    no_reset
#define vy_lfo_hz              lamp_hz
#define vy_draw_clip           front_panel_never
#define vy_draw_rest           front_panel_rest_lines

#include "../../AllAlike/VoyAlike/plugin/vyFrontPanel.c"

// notes §2
/* *INDENT-OFF* */
#define DIAL(name, dial)    {kVyParam ## name, #dial, NULL}
static const tFrontPanelDial kDials[] = {
    DIAL(Lfo1Speed, lfoRate), DIAL(LfoSync, lfoSync), DIAL(GlideRate, glideRate), DIAL(MwSource, mwSource), DIAL(MwDest, mwDestination),
    DIAL(MwShaping, mwShaping), DIAL(MwAmount, mwAmount), DIAL(PedSource, pedalSource), DIAL(PedDest, pedalDestination),
    DIAL(PedShaping, pedalShaping), DIAL(PedAmount, pedalAmount), DIAL(Osc1Width, osc1Wave), DIAL(Osc2Width, osc2Wave), DIAL(Osc3Wave, osc3Wave),
    DIAL(Cutoff, cutoff), DIAL(Spacing, fltSpacing), DIAL(Resonance, res), DIAL(FilterKeytrack, fltKBAmount), DIAL(FilterType, fltMode),
    DIAL(FilterAPoles, fltAPole), DIAL(FilterBPoles, fltBPole), DIAL(EnvFAttack, fltEnvAttack), DIAL(EnvFDecay, fltEnvDecay),
    DIAL(EnvFSustain, fltEnvSustain), DIAL(EnvFRelease, fltEnvRelease), DIAL(FilterEnvAmount, fltEnvAmount), DIAL(EnvAAttack, volEnvAttack),
    DIAL(EnvADecay, volEnvDecay), DIAL(EnvASustain, volEnvSustain), DIAL(EnvARelease, volEnvRelease), DIAL(Volume, volume), DIAL(ExtLevel, extLevel),
    DIAL(Osc1Level, osc1Level), DIAL(Osc2Level, osc2Level), DIAL(Osc3Level, osc3Level), DIAL(NoiseLevel, noiseLevel), DIAL(GlideOn, glide),
    DIAL(ReleaseOn, release), DIAL(Osc3Keytrack, osc3KB), DIAL(Osc3Range, osc3FreqRange), DIAL(OscSync, oscSync), DIAL(OscFm, oscFM),
    DIAL(VoyGlideMode, glideMode), DIAL(KbMode, keyboardMode), DIAL(EnvFTrigger, filEnvGateSrc), DIAL(EnvATrigger, volEnvGateSrc),
    DIAL(BendUp, pitchBendUp), DIAL(BendDown, pitchBendDown), DIAL(PgmMwSource, pgmMwSource), DIAL(PgmMwDest, pgmMwDest),
    DIAL(PgmPedSource, pgmPedalSource), DIAL(PgmPedDest, pgmPedalDest), DIAL(PgmShape1Source, pgmShaping1Src),
    DIAL(PgmShape1Value, pgmShaping1FixedValue), DIAL(PgmShape2Source, pgmShaping2Src), DIAL(PgmShape2Value, pgmShaping2FixedValue),
    DIAL(TsGateSwitch, tsGateControl), DIAL(TsGateCtrl, tsGateCtrl), DIAL(TsGatePolarity, tsGatePolarity), DIAL(TsGateLfo, tsGateLfoRestart),
    DIAL(TsMemModBus, tsMemModBus), DIAL(TsMemory, tsMemGlobal), DIAL(Pot1Source, potMap1Src), DIAL(Pot1Dest, potMap1Dest),
    DIAL(Pot1Invert, potMap1Direction), DIAL(Pot1Amount, potMap1Amount), DIAL(Pot2Source, potMap2Src), DIAL(Pot2Dest, potMap2Dest),
    DIAL(Pot2Invert, potMap2Direction), DIAL(Pot2Amount, potMap2Amount), DIAL(Pot3Source, potMap3Src), DIAL(Pot3Dest, potMap3Dest),
    DIAL(Pot3Invert, potMap3Direction), DIAL(Pot3Amount, potMap3Amount), DIAL(Pot4Source, potMap4Src), DIAL(Pot4Dest, potMap4Dest),
    DIAL(Pot4Invert, potMap4Direction), DIAL(Pot4Amount, potMap4Amount), DIAL(TsxDest, tsxDest), DIAL(TsxCtrl, tsxCtrl), DIAL(TsxDir, tsxDirection),
    DIAL(TsxAmount, tsxAmount), DIAL(TsyDest, tsyDest), DIAL(TsyCtrl, tsyCtrl), DIAL(TsyDir, tsyDirection), DIAL(TsyAmount, tsyAmount),
    DIAL(TsaDest, tsaDest), DIAL(TsaCtrl, tsaCtrl), DIAL(TsaDir, tsaDirection), DIAL(TsaAmount, tsaAmount),
};
/* *INDENT-ON* */

// notes §8: the mixer's switches are the instrument's own here
static tSynthLibFrontPanel gVoyagerPanel;
static const char *const kSwitchDial[kMixes] = {"extToggle", "osc1Toggle", "osc2Toggle", "osc3Toggle", "noiseToggle"};

static bool is_switch(uint32_t id) {
    return (id >= kPressMix) && (id < (kPressMix + kMixes));
}

static uint32_t knob_here(void * user, uint32_t id, const int32_t * group, const double * values) {
    return is_mix(id) ? kMixLevel[id - kKnobMix] : knob(user, id, group, values);
}

static void press_here(void * user, uint32_t id, const int32_t * group, const double * values) {
    if (is_switch(id)) {
        front_panel_set_dial(kSwitchDial[id - kPressMix], (front_panel_dial(kSwitchDial[id - kPressMix], 0) != 0) ? 0 : 1);
    } else {
        press(user, id, group, values);
    }
}

static bool lit_here(void * user, uint32_t id, const int32_t * group, const double * values) {
    return is_switch(id) ? (front_panel_dial(kSwitchDial[id - kPressMix], 0) != 0) : lit(user, id, group, values);
}

static void loaded(void) {
    gVoyagerPanel       = gVyFrontPanel;
    gVoyagerPanel.knob  = knob_here;
    gVoyagerPanel.press = press_here;
    gVoyagerPanel.lit   = lit_here;
}

const tFrontPanelDef gFrontPanelVoyager = {
    .name   = "voyager", .panel = &gVoyagerPanel, .dials = kDials, .dialCount = sizeof(kDials) / sizeof(kDials[0]), .params = gParams, .paramCount = kVyParamCount,
    .loaded = loaded,
};

#else

const tFrontPanelDef gFrontPanelVoyager = {0};

#endif
