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

#if __has_include("../../AllAlike/Nl3Alike/plugin/nl3FrontPanel.c")

#include <math.h>
#include <string.h>

#include "../../AllAlike/Nl3Alike/plugin/nl3FrontPanel.h"
#include "../../AllAlike/Nl3Alike/plugin/nl3Draw.h"
#include "../../AllAlike/Nl3Alike/plugin/nl3Params.h"
#include "../../AllAlike/Nl3Alike/plugin/nl3Patch.h"

#include "frontPanelHooks.h"

static tSynthLibParam gParams[kNl3ParamCount];

static int at_step(const double * v, uint32_t id) {
    return (int)lround(v[id] * gParams[id].stepCount);
}

// notes §7: what the knob edits as the sound stands
static uint32_t knob_target(const double * v, uint32_t id) {
    int wave1 = at_step(v, kNl3ParamOsc1Waveform), wave2 = at_step(v, kNl3ParamOsc2Waveform);

    switch (id) {
        case kNl3ParamOsc2Coarse:

            if (wave2 == 5) {
                return (v[kNl3ParamOsc2Kbt] >= 0.5) ? id : kNl3ParamOsc2Carrier;
            }
            return (wave2 == 4) ? kNl3ParamOsc2NoiseFreq : id;

        case kNl3ParamOsc2Fine:
            return (wave2 == 5) ? kNl3ParamOsc2Modulator : ((wave2 == 4) ? kNl3ParamOsc2NoiseType : id);

        case kNl3ParamOsc1Shape:

            if (v[kNl3ParamOsc1Sync] < 0.5) {
                return id;
            }
            return (wave1 == 5) ? kNl3ParamOsc1FmAmount : ((wave1 == 4) ? kNl3ParamOsc1NoiseSeed : kNl3ParamOsc1SyncTune);

        case kNl3ParamOsc2Shape:

            if (v[kNl3ParamOsc2Sync] < 0.5) {
                return id;
            }
            return (wave2 == 5) ? kNl3ParamOsc2FmAmount : ((wave2 == 4) ? kNl3ParamOsc2NoiseSeed : kNl3ParamOsc2SyncTune);

        default:
            return id;
    }
}

static bool values_unmoved(const double * v, float velocity, int note, double * out) {
    (void)velocity;
    (void)note;
    memcpy(out, v, kNl3ParamCount * sizeof(out[0]));
    return false;
}

// the oscillator figures count from the note
static bool units(uint32_t id, const double * v, char * out, size_t len) {
    if (((id == kNl3ParamOsc2Coarse) || (id == kNl3ParamOsc2Carrier) || (id == kNl3ParamOsc2Modulator)) && (v[kNl3ParamOsc2Kbt] < 0.5)) {
        if ((id == kNl3ParamOsc2Coarse) && (v[kNl3ParamOsc2Partial] < 0.5)) {
            snprintf(out, len, "%+d st", at_step(v, id) - 64);
        } else {
            snprintf(out, len, "%d", at_step(v, id));
        }
        return true;
    }
    return front_panel_unit_text(id, v, out, len);
}

static const char * no_category(void) {
    return "";
}

static void not_here(void * user) {
    (void)user;
}

static double usual_tempo(void) {
    return 120.0;
}

#define gNl3Params               gParams
#define nl3_param_knob_target    knob_target
#define nl3_morph_values         values_unmoved
#define nl3_param_units          units
#define nl3_draw_category        no_category
#define nl3_draw_panic           not_here
#define nl3_draw_play_key        front_panel_play_key
#define nl3_draw_step_sort       front_panel_not_here
#define nl3_draw_tempo           usual_tempo
#define preset_banks_count(b)    (front_panel_banks() * 128)

#include "../../AllAlike/Nl3Alike/plugin/nl3FrontPanel.c"

// notes §2
/* *INDENT-OFF* */
#define SAME(name)          {kNl3Param ## name, #name, NULL}
#define DIAL(name, dial)    {kNl3Param ## name, #dial, NULL}
static const tFrontPanelDial kDials[] = {
    SAME(Osc1Waveform), SAME(Osc1Shape), SAME(Osc1Sync), SAME(Osc1SyncTune), SAME(Osc1NoiseSeed), SAME(Osc1FmAmount), SAME(Osc2Waveform),
    SAME(Osc2Shape), SAME(Osc2Sync), SAME(Osc2Coarse), SAME(Osc2Fine), SAME(Osc2Kbt), SAME(Osc2Partial), SAME(Osc2SyncTune), SAME(Osc2NoiseSeed),
    SAME(Osc2FmAmount), SAME(Osc2Carrier), SAME(Osc2Modulator), SAME(Osc2NoiseType), SAME(Osc2NoiseFreq), SAME(OscModAmount), SAME(OscModType),
    SAME(OscMix), SAME(OscMixNoise), SAME(FilterSlope), SAME(Cutoff), SAME(Cutoff2), SAME(Resonance), SAME(FilterDist), SAME(FilterTrack),
    SAME(FilterBypass), SAME(Filter2Env), SAME(FEnvAttack), SAME(FEnvDecay), SAME(FEnvSustain), SAME(FEnvRelease), SAME(FEnvAmount),
    SAME(FEnvVelocity), SAME(FEnvInvert), SAME(FEnvExpAttack), SAME(AmpAttack), SAME(AmpDecay), SAME(AmpSustain), SAME(AmpRelease),
    SAME(AmpExpAttack), SAME(Level), SAME(Lfo1Rate), SAME(Lfo1Amount), SAME(Lfo1Waveform), SAME(Lfo1Dest), SAME(Lfo1EnvKbs), SAME(Lfo1Mono),
    SAME(Lfo1Invert), SAME(Lfo1ClockSync), SAME(Lfo1Divisor), SAME(Lfo2Rate), SAME(Lfo2Amount), SAME(Lfo2Waveform), SAME(Lfo2Dest), SAME(Lfo2EnvKbs),
    SAME(Lfo2Mono), SAME(Lfo2Invert), SAME(Lfo2ClockSync), SAME(Lfo2Divisor), SAME(MEnvAttack), SAME(MEnvDecay), SAME(MEnvAmount), SAME(MEnvDest),
    SAME(MEnvInvert), SAME(MEnvRelease), SAME(MEnvRepeat), SAME(MEnvExpAttack), SAME(GlideRate), SAME(GlideMode), SAME(VibratoRate),
    SAME(VibratoAmount), SAME(VibratoSource), SAME(Mono), SAME(Legato), SAME(MonoPriority), SAME(Unison), SAME(UnisonDetune), SAME(OctaveShift),
    SAME(Transpose), SAME(ChordMemory), SAME(ArpRun), SAME(ArpRate), SAME(ArpMode), SAME(ArpRange), SAME(ArpClockSync), SAME(ArpDivisor),
    SAME(MorphWheel_Lfo1Rate), SAME(MorphWheel_Lfo1Amount), SAME(MorphWheel_Lfo2Rate), SAME(MorphWheel_Lfo2Amount),
    DIAL(MorphWheel_ModEnvAttack, MorphWheel_ModEnvAtta), DIAL(MorphWheel_ModEnvDecayRelease, MorphWheel_ModEnvDeca),
    DIAL(MorphWheel_ModEnvAmount, MorphWheel_ModEnvAmou), DIAL(MorphWheel_Osc2FinePitch, MorphWheel_Osc2FinePi),
    DIAL(MorphWheel_Osc2CoarsePitch, MorphWheel_Osc2Coarse), SAME(MorphWheel_Oscmod), SAME(MorphWheel_Oscmix), SAME(MorphWheel_Osc1Shape),
    SAME(MorphWheel_Osc2Shape), DIAL(MorphWheel_AmpEnvAttack, MorphWheel_AmpEnvAtta), DIAL(MorphWheel_AmpEnvDecay, MorphWheel_AmpEnvDeca),
    DIAL(MorphWheel_AmpEnvSustain, MorphWheel_AmpEnvSust), DIAL(MorphWheel_AmpEnvRelease, MorphWheel_AmpEnvRele),
    DIAL(MorphWheel_FiltEnvAttack, MorphWheel_FiltEnvAtt), DIAL(MorphWheel_FiltEnvDecay, MorphWheel_FiltEnvDec),
    DIAL(MorphWheel_FiltEnvSustain, MorphWheel_FiltEnvSus), DIAL(MorphWheel_FiltEnvRelease, MorphWheel_FiltEnvRel),
    DIAL(MorphWheel_FiltEnvAmount, MorphWheel_FiltEnvAmo), DIAL(MorphWheel_FiltFrequency1, MorphWheel_FiltFreque),
    DIAL(MorphWheel_FiltFrequency2, MorphWheel_FiltFrequeb), DIAL(MorphWheel_FiltResonance, MorphWheel_FiltResona),
    DIAL(MorphWheel_OutputLevel, MorphWheel_OutputLeve), SAME(MorphTouch_Lfo1Rate), SAME(MorphTouch_Lfo1Amount), SAME(MorphTouch_Lfo2Rate),
    SAME(MorphTouch_Lfo2Amount), DIAL(MorphTouch_ModEnvAttack, MorphTouch_ModEnvAtta), DIAL(MorphTouch_ModEnvDecayRelease, MorphTouch_ModEnvDeca),
    DIAL(MorphTouch_ModEnvAmount, MorphTouch_ModEnvAmou), DIAL(MorphTouch_Osc2FinePitch, MorphTouch_Osc2FinePi),
    DIAL(MorphTouch_Osc2CoarsePitch, MorphTouch_Osc2Coarse), SAME(MorphTouch_Oscmod), SAME(MorphTouch_Oscmix), SAME(MorphTouch_Osc1Shape),
    SAME(MorphTouch_Osc2Shape), DIAL(MorphTouch_AmpEnvAttack, MorphTouch_AmpEnvAtta), DIAL(MorphTouch_AmpEnvDecay, MorphTouch_AmpEnvDeca),
    DIAL(MorphTouch_AmpEnvSustain, MorphTouch_AmpEnvSust), DIAL(MorphTouch_AmpEnvRelease, MorphTouch_AmpEnvRele),
    DIAL(MorphTouch_FiltEnvAttack, MorphTouch_FiltEnvAtt), DIAL(MorphTouch_FiltEnvDecay, MorphTouch_FiltEnvDec),
    DIAL(MorphTouch_FiltEnvSustain, MorphTouch_FiltEnvSus), DIAL(MorphTouch_FiltEnvRelease, MorphTouch_FiltEnvRel),
    DIAL(MorphTouch_FiltEnvAmount, MorphTouch_FiltEnvAmo), DIAL(MorphTouch_FiltFrequency1, MorphTouch_FiltFreque),
    DIAL(MorphTouch_FiltFrequency2, MorphTouch_FiltFrequeb), DIAL(MorphTouch_FiltResonance, MorphTouch_FiltResona),
    DIAL(MorphTouch_OutputLevel, MorphTouch_OutputLeve), DIAL(MorphVelocity_Lfo1Rate, MorphVelocity_Lfo1Rat),
    DIAL(MorphVelocity_Lfo1Amount, MorphVelocity_Lfo1Amo), DIAL(MorphVelocity_Lfo2Rate, MorphVelocity_Lfo2Rat),
    DIAL(MorphVelocity_Lfo2Amount, MorphVelocity_Lfo2Amo), DIAL(MorphVelocity_ModEnvAttack, MorphVelocity_ModEnvA),
    DIAL(MorphVelocity_ModEnvDecayRelease, MorphVelocity_ModEnvD), DIAL(MorphVelocity_ModEnvAmount, MorphVelocity_ModEnvAb),
    DIAL(MorphVelocity_Osc2FinePitch, MorphVelocity_Osc2Fin), DIAL(MorphVelocity_Osc2CoarsePitch, MorphVelocity_Osc2Coa), SAME(MorphVelocity_Oscmod),
    SAME(MorphVelocity_Oscmix), DIAL(MorphVelocity_Osc1Shape, MorphVelocity_Osc1Sha), DIAL(MorphVelocity_Osc2Shape, MorphVelocity_Osc2Sha),
    DIAL(MorphVelocity_AmpEnvAttack, MorphVelocity_AmpEnvA), DIAL(MorphVelocity_AmpEnvDecay, MorphVelocity_AmpEnvD),
    DIAL(MorphVelocity_AmpEnvSustain, MorphVelocity_AmpEnvS), DIAL(MorphVelocity_AmpEnvRelease, MorphVelocity_AmpEnvR),
    DIAL(MorphVelocity_FiltEnvAttack, MorphVelocity_FiltEnv), DIAL(MorphVelocity_FiltEnvDecay, MorphVelocity_FiltEnvb),
    DIAL(MorphVelocity_FiltEnvSustain, MorphVelocity_FiltEnvc), DIAL(MorphVelocity_FiltEnvRelease, MorphVelocity_FiltEnvd),
    DIAL(MorphVelocity_FiltEnvAmount, MorphVelocity_FiltEnve), DIAL(MorphVelocity_FiltFrequency1, MorphVelocity_FiltFre),
    DIAL(MorphVelocity_FiltFrequency2, MorphVelocity_FiltFreb), DIAL(MorphVelocity_FiltResonance, MorphVelocity_FiltRes),
    DIAL(MorphVelocity_OutputLevel, MorphVelocity_OutputL), SAME(MorphKbd_Lfo1Rate), SAME(MorphKbd_Lfo1Amount), SAME(MorphKbd_Lfo2Rate),
    SAME(MorphKbd_Lfo2Amount), SAME(MorphKbd_ModEnvAttack), DIAL(MorphKbd_ModEnvDecayRelease, MorphKbd_ModEnvDecayR), SAME(MorphKbd_ModEnvAmount),
    DIAL(MorphKbd_Osc2FinePitch, MorphKbd_Osc2FinePitc), DIAL(MorphKbd_Osc2CoarsePitch, MorphKbd_Osc2CoarsePi), SAME(MorphKbd_Oscmod),
    SAME(MorphKbd_Oscmix), SAME(MorphKbd_Osc1Shape), SAME(MorphKbd_Osc2Shape), SAME(MorphKbd_AmpEnvAttack), SAME(MorphKbd_AmpEnvDecay),
    DIAL(MorphKbd_AmpEnvSustain, MorphKbd_AmpEnvSustai), DIAL(MorphKbd_AmpEnvRelease, MorphKbd_AmpEnvReleas),
    DIAL(MorphKbd_FiltEnvAttack, MorphKbd_FiltEnvAttac), SAME(MorphKbd_FiltEnvDecay), DIAL(MorphKbd_FiltEnvSustain, MorphKbd_FiltEnvSusta),
    DIAL(MorphKbd_FiltEnvRelease, MorphKbd_FiltEnvRelea), DIAL(MorphKbd_FiltEnvAmount, MorphKbd_FiltEnvAmoun),
    DIAL(MorphKbd_FiltFrequency1, MorphKbd_FiltFrequenc), DIAL(MorphKbd_FiltFrequency2, MorphKbd_FiltFrequencb),
    DIAL(MorphKbd_FiltResonance, MorphKbd_FiltResonanc), SAME(MorphKbd_OutputLevel), SAME(ArpVariation), SAME(ArpSubDirection), SAME(ArpSubRange),
    SAME(ArpMaskLength), SAME(ArpMask1), SAME(ArpMask2), SAME(ArpMask3), SAME(ArpMask4), SAME(ArpMask5), SAME(ArpMask6), SAME(ArpMask7),
    SAME(ArpMask8), SAME(ArpMask9), SAME(ArpMask10), SAME(ArpMask11), SAME(ArpMask12), SAME(ArpMask13), SAME(ArpMask14), SAME(ArpMask15),
    SAME(ArpMask16), {kNl3ParamPitchBend, "@bend", NULL}, {kNl3ParamModWheel, "@1", NULL}, {kNl3ParamSustainPedal, "@64", NULL},
};
/* *INDENT-ON* */

// notes §3: one dial has both filter modes' types, six each
#define FILTER_TYPES    (6)

static void loaded(void) {
    gParams[kNl3ParamFilterMode]  = (tSynthLibParam){
        .id = kNl3ParamFilterMode, .title = "Filter Mode", .stepCount = 1
    };
    gParams[kNl3ParamFilterType]  = (tSynthLibParam){
        .id = kNl3ParamFilterType, .title = "Filter Type", .stepCount = FILTER_TYPES - 1
    };
    gParams[kNl3ParamFilter2Type] = (tSynthLibParam){
        .id = kNl3ParamFilter2Type, .title = "Filter Type", .stepCount = FILTER_TYPES - 1
    };
}

static bool get(uint32_t param, const double * v, double * out) {
    uint32_t type = front_panel_dial("filtertype", 0);

    (void)v;

    if (param == kNl3ParamFilterMode) {
        *out = (type >= FILTER_TYPES) ? 1.0 : 0.0;
    } else if ((param == kNl3ParamFilterType) || (param == kNl3ParamFilter2Type)) {
        *out = (double)(type % FILTER_TYPES) / (FILTER_TYPES - 1);
    } else {
        return false;
    }
    return true;
}

static bool set(uint32_t param, double value) {
    uint32_t type = front_panel_dial("filtertype", 0);
    uint32_t to   = (uint32_t)lround(value * (FILTER_TYPES - 1));

    if (param == kNl3ParamFilterMode) {
        front_panel_set_dial("filtertype", (type % FILTER_TYPES) + ((value >= 0.5) ? FILTER_TYPES : 0));
    } else if ((param == kNl3ParamFilterType) || (param == kNl3ParamFilter2Type)) {
        front_panel_set_dial("filtertype", to + ((param == kNl3ParamFilter2Type) ? FILTER_TYPES : 0));
    } else {
        return false;
    }
    return true;
}

const tFrontPanelDef gFrontPanelNl3 = {
    .name   = "nl3",  .panel = &gNl3FrontPanel, .dials = kDials, .dialCount = sizeof(kDials) / sizeof(kDials[0]), .params = gParams, .paramCount = kNl3ParamCount,
    .loaded = loaded, .get   = get,             .set   = set,
};

#else

const tFrontPanelDef gFrontPanelNl3 = {0};

#endif
