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

#if __has_include("../../AllAlike/Z1Alike/plugin/z1FrontPanel.c")

#include "synthGraphics.h"

#include "../../AllAlike/Z1Alike/plugin/z1FrontPanel.h"
#include "../../AllAlike/Z1Alike/plugin/z1Draw.h"
#include "../../AllAlike/Z1Alike/plugin/z1Params.h"
#include "../../AllAlike/Z1Alike/plugin/z1Patch.h"

#include "frontPanelHooks.h"

#define MODEL_DIALS       (1200)            // notes §9: of the oscillator and effect types, in both their places
#define MODEL_SECTIONS    (200)

enum {
    kArpSpeed = kZ1ParamCount,             // the layout's own, which the plug-in takes from its host
    kModelDials,
    kParams   = kModelDials + MODEL_DIALS
};

static tSynthLibParam  gParams[kParams];
static tZ1Control      gModelControls[MODEL_DIALS];
static tZ1Section      gModelPages[MODEL_SECTIONS];
static tZ1ModelSection gModels[MODEL_SECTIONS];
static uint32_t        gModelCount;

// slot 1, 2 the oscillators; 3, 4 the insert effects, 5 the master effect
static uint32_t slot_model(const double * values, int slot) {
    static const uint32_t kType[] = {0, kZ1ParamOsc1Type, kZ1ParamOsc2Type, kZ1ParamFx1Type, kZ1ParamFx2Type, kZ1ParamMasterFxType};

    return (uint32_t)(values[kType[slot]] * gParams[kType[slot]].stepCount + 0.5);
}

static double usual_tempo(void) {
    return 120.0;
}

static void pad_not_here(void * user, double x, double y, bool letGo) {
    (void)user;
    (void)x;
    (void)y;
    (void)letGo;
}

#define gZ1Params               gParams
#define gZ1ModelSections        gModels
#define gZ1ModelSectionCount    gModelCount
#define z1_slot_model           slot_model
#define z1_draw_pad_move        pad_not_here
#define z1_draw_play_key        front_panel_play_key
#define z1_draw_tempo           usual_tempo
#define preset_banks_banks(b)    front_panel_banks()

#include "../../AllAlike/Z1Alike/plugin/z1FrontPanel.c"

// notes §2
/* *INDENT-OFF* */
static const tFrontPanelDial kDials[] = {
    {kZ1PHold, "hold", NULL}, {kZ1PKeyPriority, "keyPriority", NULL}, {kZ1ParamRetriggerController, "retrigCtrl", NULL},
    {kZ1ParamRetriggerThreshold, "retrigThresh", NULL}, {kZ1PZUnisonType, "unisonType", NULL}, {kZ1PZUnisonSwitch, "unisonSW", NULL},
    {kZ1PZUnisonMode, "unisonMode", NULL}, {kZ1PZUnisonDetune, "unisonDetune", NULL}, {kZ1PScaleKey, "scaleKey", NULL},
    {kZ1PScaleType, "scaleType", NULL}, {kZ1PRandomPitchIntensity, "randomPitch", NULL}, {kZ1PEG1AttackTime, "eg1attacktime", NULL},
    {kZ1PEG1DecayTime, "eg1decaytime", NULL}, {kZ1PEG1SustainLevel, "eg1sustainlevel", NULL}, {kZ1PEG1ReleaseTime, "eg1releasetime", NULL},
    {kZ1PEG2AttackTime, "eg2attacktime", NULL}, {kZ1PEG2DecayTime, "eg2decaytime", NULL}, {kZ1PEG2SustainLevel, "eg2sustainlevel", NULL},
    {kZ1PEG2ReleaseTime, "eg2releasetime", NULL}, {kZ1PEG3AttackTime, "eg3attacktime", NULL}, {kZ1PEG3DecayTime, "eg3decaytime", NULL},
    {kZ1PEG3SustainLevel, "eg3sustainlevel", NULL}, {kZ1PEG3ReleaseTime, "eg3releasetime", NULL}, {kZ1PEG4AttackTime, "eg4attacktime", NULL},
    {kZ1PEG4DecayTime, "eg4decaytime", NULL}, {kZ1PEG4SustainLevel, "eg4sustainlevel", NULL}, {kZ1PEG4ReleaseTime, "eg4releasetime", NULL},
    {kZ1PPitchBenderIntensityPlusX, "pbIntPlus", NULL}, {kZ1PPitchBenderIntensityMinusX, "pbIntMinus", NULL},
    {kZ1PPitchBenderStepPlusX, "pbStepPlus", NULL}, {kZ1PPitchBenderStepMinusX, "pbStepMinus", NULL}, {kZ1PZCommonPitchModSource, "p167", NULL},
    {kZ1PZCommonPitchModIntensity, "p168", NULL}, {kZ1PPortamentoSW, "portSW", NULL}, {kZ1PPortamentoFingeredMode, "portMode", NULL},
    {kZ1PPortamentoTime, "portTime", NULL}, {kZ1PZPortamentoTimeModSource, "p172", NULL}, {kZ1PZPortamentoTimeModIntensity, "p173", NULL},
    {kZ1PZSubOctave, "suboct", NULL}, {kZ1PZSubSemitone, "subsemi", NULL}, {kZ1PZSubFineTune, "subfine", NULL},
    {kZ1PZSubFrequencyOffset, "subfreq", NULL}, {kZ1PZSubCenterKey, "p206", NULL}, {kZ1PZSubLowerSlope, "p207", NULL},
    {kZ1PZSubHigherSlope, "p208", NULL}, {kZ1PZSubPitchMod1Source, "p209", NULL}, {kZ1PZSubPitchMod1Intensity, "p210", NULL},
    {kZ1PZSubPitchMod1Controller, "p211", NULL}, {kZ1PZSubPitchMod1ControllerIntensity, "p212", NULL}, {kZ1PZSubPitchMod2Source, "p213", NULL},
    {kZ1PZSubPitchMod2Intensity, "p214", NULL}, {kZ1PSubOSCWaveForm, "subwave", NULL}, {kZ1PZNoiseFilterType, "noisetype", NULL},
    {kZ1PZNoiseFilterInputTrim, "noisetrim", NULL}, {kZ1PNoiseLPFFrequency, "noisecut", NULL}, {kZ1PZNoiseFilterCutoffMod1Source, "p219", NULL},
    {kZ1PZNoiseFilterCutoffMod1Intensity, "p220", NULL}, {kZ1PZNoiseFilterCutoffMod2Source, "p221", NULL},
    {kZ1PZNoiseFilterCutoffMod2Intensity, "p222", NULL}, {kZ1PZNoiseFilterResonance, "noiseres", NULL}, {kZ1ParamOsc1Mix, "mo1o1", NULL},
    {kZ1POSC1MixerOutput2Level, "mo1o2", NULL}, {kZ1POSC2MixerOutput1Level, "mo2o1", NULL}, {kZ1POSC2MixerOutput2Level, "mo2o2", NULL},
    {kZ1PSubOSCMixerOutput1Level, "msubo1", NULL}, {kZ1PSubOSCMixerOutput2Level, "msubo2", NULL}, {kZ1PNoiseMixerOutput1Level, "mnoiseo1", NULL},
    {kZ1PNoiseMixerOutput2Level, "mnoiseo2", NULL}, {kZ1PFeedbackMixerOutput1Level, "mfbo1", NULL}, {kZ1PFeedbackMixerOutput2Level, "mfbo2", NULL},
    {kZ1PZMixerSwitchOSC1, "mo1sw", NULL}, {kZ1PZMixerSwitchOSC2, "mo2sw", NULL}, {kZ1PZMixerSwitchSub, "msubsw", NULL},
    {kZ1PZMixerSwitchNoise, "mnoisesw", NULL}, {kZ1PFilterRouting, "route", NULL}, {kZ1ParamFilterLink, "f2link", NULL},
    {kZ1ParamFilterType, "f1type", NULL}, {kZ1ParamFilterTrim, "f1trim", NULL}, {kZ1ParamCutoff, "f1cut", NULL},
    {kZ1PFilter1CutoffFrequencyKBDTRKLowKey, "f1lowkey", NULL}, {kZ1PFilter1CutoffFrequencyKBDTRKHighKey, "f1highkey", NULL},
    {kZ1PFilter1CutoffFrequencyKBDTRKLowerIntensity, "f1lowint", NULL}, {kZ1PFilter1CutoffFrequencyKBDTRKHigherIntensity, "f1highint", NULL},
    {kZ1PFilter1CutoffFrequencyModEG, "f1modeg", NULL}, {kZ1PFilter1CutoffFrequencyModEGInt, "f1modegint", NULL},
    {kZ1PFilter1CutoffFrequencyModSource, "f1mod1src", NULL}, {kZ1PFilter1CutoffFrequencyModIntensity, "f1mod1int", NULL},
    {kZ1PZFilter1CutoffMod2Source, "f1mod2src", NULL}, {kZ1PZFilter1CutoffMod2Intensity, "f1mod2int", NULL}, {kZ1ParamResonance, "f1res", NULL},
    {kZ1PFilter1ResonanceModSource, "f1resmodsrc", NULL}, {kZ1PFilter1ResonanceModIntensity, "f1resmodint", NULL},
    {kZ1PZFilter1BInputTrim, "f1btrim", NULL}, {kZ1PZFilter1BCutoff, "f1bcut", NULL}, {kZ1PZFilter1BKBDTRKLowKey, "f1blowkey", NULL},
    {kZ1PZFilter1BKBDTRKHighKey, "f1bhighkey", NULL}, {kZ1PZFilter1BKBDTRKLowerIntensity, "f1blowint", NULL},
    {kZ1PZFilter1BKBDTRKHigherIntensity, "f1bhighint", NULL}, {kZ1PZFilter1BCutoffModEGIntensity, "f1bmodegint", NULL},
    {kZ1PZFilter1BCutoffMod1Intensity, "f1bmod1int", NULL}, {kZ1PZFilter1BCutoffMod2Intensity, "f1bmod2int", NULL},
    {kZ1PZFilter1BResonance, "f1bres", NULL}, {kZ1PZFilter1BResonanceModIntensity, "f1bresmodint", NULL}, {kZ1PFilter2FilterType, "f2type", NULL},
    {kZ1PFilter2InputTrim, "f2trim", NULL}, {kZ1PFilter2CutoffFrequency, "f2cut", NULL}, {kZ1PFilter2CutoffFrequencyKBDTRKLowKey, "f2lowkey", NULL},
    {kZ1PFilter2CutoffFrequencyKBDTRKHighKey, "f2highkey", NULL}, {kZ1PFilter2CutoffFrequencyKBDTRKLowerIntensity, "f2lowint", NULL},
    {kZ1PFilter2CutoffFrequencyKBDTRKHigherIntensity, "f2highint", NULL}, {kZ1PFilter2CutoffFrequencyModEG, "f2modeg", NULL},
    {kZ1PFilter2CutoffFrequencyModEGInt, "f2modegint", NULL}, {kZ1PFilter2CutoffFrequencyModSource, "f2mod1src", NULL},
    {kZ1PFilter2CutoffFrequencyModIntensity, "f2mod1int", NULL}, {kZ1PZFilter2CutoffMod2Source, "f2mod2src", NULL},
    {kZ1PZFilter2CutoffMod2Intensity, "f2mod2int", NULL}, {kZ1PFilter2Resonance, "f2res", NULL}, {kZ1PFilter2ResonanceModSource, "f2resmodsrc", NULL},
    {kZ1PFilter2ResonanceModIntensity, "f2resmodint", NULL}, {kZ1PZFilter2BInputTrim, "f2btrim", NULL}, {kZ1PZFilter2BCutoff, "f2bcut", NULL},
    {kZ1PZFilter2BKBDTRKLowKey, "f2blowkey", NULL}, {kZ1PZFilter2BKBDTRKHighKey, "f2bhighkey", NULL},
    {kZ1PZFilter2BKBDTRKLowerIntensity, "f2blowint", NULL}, {kZ1PZFilter2BKBDTRKHigherIntensity, "f2bhighint", NULL},
    {kZ1PZFilter2BCutoffModEGIntensity, "f2bmodegint", NULL}, {kZ1PZFilter2BCutoffMod1Intensity, "f2bmod1int", NULL},
    {kZ1PZFilter2BCutoffMod2Intensity, "f2bmod2int", NULL}, {kZ1PZFilter2BResonance, "f2bres", NULL},
    {kZ1PZFilter2BResonanceModIntensity, "f2bresmodint", NULL}, {kZ1ParamAmpAttack, "ampegattacktime", NULL},
    {kZ1ParamAmpAttackLevel, "ampegattacklevel", NULL}, {kZ1ParamAmpDecay, "ampegdecaytime", NULL}, {kZ1ParamAmpBreak, "ampegbreaklevel", NULL},
    {kZ1ParamAmpSlope, "ampegslopetime", NULL}, {kZ1ParamAmpSustain, "ampegsustainlevel", NULL}, {kZ1ParamAmpRelease, "ampegreleasetime", NULL},
    {kZ1POutputPanpot, "panpot", NULL}, {kZ1POutputPanpotModSource, "panpotmodsrc", NULL}, {kZ1ParamFxSend, "p356", NULL},
    {kZ1ParamFxSendModSource, "p357", NULL}, {kZ1ParamFxSendModIntensity, "p358", NULL}, {kZ1ParamFx1Type, "p359", NULL},
    {kZ1ParamFx2Type, "p359", "Prog|Effects|Insert 2"}, {kZ1ParamMasterFxType, "p361", NULL}, {kZ1PZEQLowFreq, "p362", NULL},
    {kZ1PZEQLowGain, "p363", NULL}, {kZ1PZEQHighFreq, "p364", NULL}, {kZ1PZEQHighGain, "p365", NULL}, {kZ1ParamOsc1Type, "o1type", NULL},
    {kZ1ParamOsc2Type, "o1type", "Prog|OSC 2"}, {kZ1ParamArpOn, "p379", NULL}, {kZ1ParamArpPattern, "p374", NULL}, {kZ1ParamArpLatch, "p375", NULL},
    {kZ1ParamArpKeySync, "p376", NULL}, {kZ1ParamArpOctave, "p377", NULL}, {kZ1ParamArpKeyboard, "p378", NULL}, {kZ1ParamArpVelKnob, "p380", NULL},
    {kZ1ParamArpGateKnob, "p381", NULL}, {kZ1ParamArpResolution, "p382", NULL}, {kArpSpeed, "p383", NULL}, {kZ1ParamSw1Function, "p366", NULL},
    {kZ1ParamSw1Mode, "p367", NULL}, {kZ1ParamSw2Function, "p368", NULL}, {kZ1ParamSw2Mode, "p369", NULL}, {kZ1ParamFootSwFunction, "p370", NULL},
    {kZ1ParamFootSwMode, "p371", NULL}, {kZ1ParamPedalFunction, "p372", NULL}, {kZ1ParamPadHold, "p373", NULL}, {kZ1ParamPitchBend, "@bend", NULL},
    {kZ1ParamModWheel, "@1", NULL}, {kZ1ParamSw1, "@80", NULL}, {kZ1ParamSw2, "@81", NULL},
};
/* *INDENT-ON* */

static tSynthLibFrontPanel gZ1Panel;

static uint32_t knob_here(void * user, uint32_t id, const int32_t * group, const double * values) {
    return (id == kKnobSpeed) ? (uint32_t)kArpSpeed : knob(user, id, group, values);
}

// notes §9: the layout's sections for each oscillator and effect type, as the panel's pages want them
static uint32_t add_models(uint32_t used, const char * page, int32_t typeAt, int slot, const char * variant) {
    tPanelConfig * cfg = synth_panel_config();

    for (uint32_t s = 0; (s < cfg->sectionCount) && (gModelCount < MODEL_SECTIONS); s++) {
        tPanelSection * section = &cfg->sections[s];
        uint32_t        first   = used;

        if ((section->showIfOffset != typeAt) || !panel_page_is_under(section->page, page)) {
            continue;
        }

        for (uint32_t d = 0; (d < section->dialCount) && (used < MODEL_DIALS); d++) {
            front_panel_bind_dial(kModelDials + used, &section->dials[d], front_panel_variant(variant));
            gModelControls[used] = (tZ1Control){
                .paramId = kModelDials + used, .label = section->dials[d].label
            };
            used++;
        }

        gModelPages[gModelCount] = (tZ1Section){
            .title = section->title, .controls = &gModelControls[first], .count = used - first
        };
        gModels[gModelCount]     = (tZ1ModelSection){
            .section = &gModelPages[gModelCount], .slot = (uint8_t)slot, .model = (uint8_t)section->showIfValue
        };
        gModelCount++;
    }

    return used;
}

static void loaded(void) {
    uint32_t used = 0;

    gZ1Panel      = gZ1FrontPanel;
    gZ1Panel.knob = knob_here;
    gModelCount   = 0;
    used          = add_models(used, "Prog|OSC 1", 154, 1, NULL);
    used          = add_models(used, "Prog|OSC 1", 154, 2, "Prog|OSC 2");
    used          = add_models(used, "Prog|Effects|Insert 1", 410, 3, NULL);
    used          = add_models(used, "Prog|Effects|Insert 1", 410, 4, "Prog|Effects|Insert 2");
    (void)add_models(used, "Prog|Effects|Master", 456, 5, NULL);
}

const tFrontPanelDef gFrontPanelZ1 = {
    .name   = "z1",   .panel = &gZ1Panel, .dials = kDials, .dialCount = sizeof(kDials) / sizeof(kDials[0]), .params = gParams, .paramCount = kParams,
    .loaded = loaded,
};

#else

const tFrontPanelDef gFrontPanelZ1 = {0};

#endif
