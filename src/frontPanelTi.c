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

#if __has_include("../../AllAlike/TiAlike/plugin/tiFrontPanel.c")

#include "../../AllAlike/TiAlike/plugin/tiFrontPanel.h"
#include "../../AllAlike/TiAlike/plugin/tiDraw.h"
#include "../../AllAlike/TiAlike/plugin/tiParams.h"

#include "frontPanelHooks.h"

static tSynthLibParam gParams[kTiParamCount];

#define gTiParams       gParams
#define ti_draw_rest    front_panel_rest_lines

#include "../../AllAlike/TiAlike/plugin/tiFrontPanel.c"

// notes §2
/* *INDENT-OFF* */
#define SAME(name)          {kTiParam ## name, #name, NULL}
#define DIAL(name, dial)    {kTiParam ## name, #dial, NULL}
static const tFrontPanelDial kDials[] = {
    SAME(Volume), SAME(OscShape), SAME(PulseWidth), SAME(Cutoff), SAME(Resonance), SAME(FilterMode), SAME(Cutoff2), SAME(Resonance2),
    SAME(Filter2Mode), SAME(Routing), SAME(Balance), SAME(FilterLink), SAME(AmpAttack), SAME(AmpDecay), SAME(AmpSustain), SAME(AmpSustainTime),
    SAME(AmpRelease), SAME(Osc1Wave), DIAL(Osc1Wave, Osc1Waveb), SAME(Osc1Semi), SAME(Osc2Shape), SAME(Osc2Width), SAME(Osc2Wave),
    DIAL(Osc2Wave, Osc2Waveb), SAME(Osc2Semi), SAME(Osc2Detune), SAME(Fm), SAME(Sync), SAME(OscBalance), SAME(Sub), SAME(SubShape), SAME(OscVolume),
    SAME(Noise), SAME(NoiseColor), SAME(Ring), SAME(EnvAmount1), SAME(EnvAmount2), SAME(Key1), SAME(Key2), SAME(Saturation), SAME(FilterAttack),
    SAME(FilterDecay), SAME(FilterSustain), SAME(FilterSustainTime), SAME(FilterRelease), SAME(Lfo1Rate), SAME(Lfo1Shape), SAME(Lfo1Pitch),
    SAME(Lfo2Rate), SAME(Lfo2Shape), SAME(Lfo2Cutoff), SAME(KeyMode), SAME(Portamento), SAME(Pan), SAME(Transpose), SAME(Punch), SAME(Osc3Mode),
    SAME(Osc3Volume), SAME(Osc3Semi), SAME(Osc3Detune), SAME(Lfo3Rate), SAME(Lfo3Shape), SAME(Lfo3Amount), SAME(Lfo3Fade), SAME(Env3Attack),
    SAME(Env3Decay), SAME(Env3Sustain), SAME(Env3SustainTime), SAME(Env3Release), SAME(Env4Attack), SAME(Env4Decay), SAME(Env4Sustain),
    SAME(Env4SustainTime), SAME(Env4Release), SAME(UnisonVoices), SAME(UnisonDetune), SAME(UnisonSpread), SAME(UnisonPhase), SAME(Osc1Model),
    SAME(Osc2Model), SAME(Mod1Source), SAME(Mod1Dest), SAME(Mod1Amount), SAME(Mod2Source), SAME(Mod2Dest), SAME(Mod2Amount), SAME(Mod3Source),
    SAME(Mod3Dest), SAME(Mod3Amount), SAME(Mod4Source), SAME(Mod4Dest), SAME(Mod4Amount), SAME(Mod5Source), SAME(Mod5Dest), SAME(Mod5Amount),
    SAME(Mod6Source), SAME(Mod6Dest), SAME(Mod6Amount), DIAL(A21Osc1Keyfollow, Osc1Keyfollow), DIAL(A31Osc2Keyfollow, Osc2Keyfollow),
    DIAL(A29Osc2FiltEnvAmt, Osc2FiltEnvAmt), DIAL(A30FmFiltEnvAmt, FmFiltEnvAmt), DIAL(B34OscFmMode, OscFmMode), DIAL(B35OscInitPhase, OscInitPhase),
    DIAL(B30Filter1EnvPolarity, Filter1EnvPolarity), DIAL(B31Filter2EnvPolarity, Filter2EnvPolarity), DIAL(B33FilterKeytrackBase, FilterKeytrackBase),
    DIAL(B47Osc1ShapeVelocity, Osc1ShapeVelocity), DIAL(B48Osc2ShapeVelocity, Osc2ShapeVelocity), DIAL(B49PulsewidthVelocity, PulsewidthVelocity),
    DIAL(B50FmAmountVelocity, FmAmountVelocity), DIAL(B54Flt1EnvamtVelocity, Flt1EnvamtVelocity), DIAL(B55Flt2EnvamtVelocity, Flt2EnvamtVelocity),
    DIAL(B56Resonance1Velocity, Resonance1Velocity), DIAL(B57Resonance2Velocity, Resonance2Velocity), DIAL(B60AmpVelocity, AmpVelocity),
    DIAL(B61PanoramaVelocity, PanoramaVelocity), DIAL(A69Lfo1EnvMode, Lfo1EnvMode), DIAL(A70Lfo1Mode, Lfo1Mode), DIAL(A71Lfo1Symmetry, Lfo1Symmetry),
    DIAL(A72Lfo1Keyfollow, Lfo1Keyfollow), DIAL(A73Lfo1Keytrigger, Lfo1Keytrigger), DIAL(B18Lfo1Clock, Lfo1Clock),
    DIAL(A75Osc2Lfo1Amount, Osc2Lfo1Amount), DIAL(A76PwLfo1Amount, PwLfo1Amount), DIAL(A77ResoLfo1Amount, ResoLfo1Amount),
    DIAL(A78FiltgainLfo1Amount, FiltgainLfo1Amount), DIAL(A81Lfo2EnvMode, Lfo2EnvMode), DIAL(A82Lfo2Mode, Lfo2Mode),
    DIAL(A83Lfo2Symmetry, Lfo2Symmetry), DIAL(A84Lfo2Keyfollow, Lfo2Keyfollow), DIAL(A85Lfo2Keytrigger, Lfo2Keytrigger),
    DIAL(B19Lfo2Clock, Lfo2Clock), DIAL(A86ShapeLfo2Amount, ShapeLfo2Amount), DIAL(A87FmLfo2Amount, FmLfo2Amount),
    DIAL(A89Cutoff2Lfo2Amount, Cutoff2Lfo2Amount), DIAL(A90PanLfo2Amount, PanLfo2Amount), DIAL(B9Lfo3Mode, Lfo3Mode),
    DIAL(B10Lfo3Keyfollow, Lfo3Keyfollow), DIAL(B11Lfo3Destination, Lfo3Destination), DIAL(B21Lfo3Clock, Lfo3Clock),
    DIAL(B79Lfo1AssignDest, Lfo1AssignDest), DIAL(B80Lfo1AssignAmount, Lfo1AssignAmount), DIAL(B81Lfo2AssignDest, Lfo2AssignDest),
    DIAL(B82Lfo2AssignAmount, Lfo2AssignAmount), DIAL(B16ClockTempo, ClockTempo), DIAL(B25ControlSmoothMode, ControlSmoothMode),
    DIAL(B26BenderRangeUp, BenderRangeUp), DIAL(B27BenderRangeDown, BenderRangeDown), DIAL(C37Osc1WavetableSync, Osc1WavetableSync),
    DIAL(C42Osc1WavetableFormantshift, Osc1WavetableFormants), DIAL(C43Osc1WavetableInternalDetune, Osc1WavetableInternal),
    DIAL(C44Osc1WavetableInterpolation, Osc1WavetableInterpol), DIAL(C57Osc2WavetableSync, Osc2WavetableSync),
    DIAL(C62Osc2WavetableFormantshift, Osc2WavetableFormants), DIAL(C63Osc2WavetableInternalDetune, Osc2WavetableInternal),
    DIAL(C64Osc2WavetableInterpolation, Osc2WavetableInterpol), DIAL(B100DistortionCurve, DistortionCurve),
    DIAL(B101DistortionIntensity, DistortionIntensity), DIAL(C70PatchDistortionTrebleBooster, PatchDistortionTreble),
    DIAL(C71PatchDistortionHighCut, PatchDistortionHighCu), DIAL(C72PatchDistortionMix, PatchDistortionMix),
    DIAL(C73PatchDistortionQuality, PatchDistortionQualit), DIAL(C74PatchDistortionTone127, PatchDistortionTone12),
    DIAL(C26CharacterType, CharacterType), DIAL(B97BassIntensity, BassIntensity), DIAL(B98BassTune, BassTune),
    DIAL(C19FilterBankType, FilterBankType), DIAL(C20FilterBankMix, FilterBankMix), DIAL(C21FilterBankCombFrequency, FilterBankCombFrequen),
    DIAL(C22FilterBankStereoPhase, FilterBankStereoPhase), DIAL(C23FilterBankFilterType, FilterBankFilterType),
    DIAL(C24FilterBankShapeR, FilterBankShapeR), DIAL(C25FilterBankResonance, FilterBankResonance), DIAL(A103ChorusType, ChorusType),
    DIAL(A104ChorusMix2, ChorusMix2), DIAL(A105ChorusMix, ChorusMix), DIAL(A106ChorusRate, ChorusRate), DIAL(A107ChorusDistance, ChorusDistance),
    DIAL(A108ChorusAmount, ChorusAmount), DIAL(A109ChorusFeedback, ChorusFeedback), DIAL(A110ChorusLfoShape, ChorusLfoShape),
    DIAL(A111ChorusXOver, ChorusXOver), DIAL(B84PhaserMode, PhaserMode), DIAL(B85PhaserMix, PhaserMix), DIAL(B86PhaserRate, PhaserRate),
    DIAL(B87PhaserDepth, PhaserDepth), DIAL(B88PhaserFrequency, PhaserFrequency), DIAL(B89PhaserFeedback, PhaserFeedback),
    DIAL(B90PhaserSpread, PhaserSpread), DIAL(B95LoweqGain, LoweqGain), DIAL(B45LoweqFrequency, LoweqFrequency), DIAL(B92MideqGain, MideqGain),
    DIAL(B93MideqFrequency, MideqFrequency), DIAL(B94MideqQFactor, MideqQFactor), DIAL(B96HigheqGain, HigheqGain),
    DIAL(B46HigheqFrequency, HigheqFrequency), DIAL(A112DelayMode, DelayMode), DIAL(A113DelaySend, DelaySend),
    DIAL(A114DelayTapeDelayTime, DelayTapeDelayTime), DIAL(A115DelayFeedback, DelayFeedback), DIAL(A116DlyRateRevDecay, DlyRateRevDecay),
    DIAL(A117DlyDepth, DlyDepth), DIAL(A118DelayLfoShape, DelayLfoShape), DIAL(A119DelayColor, DelayColor), DIAL(B20DelayClock, DelayClock),
    DIAL(C10DelayType, DelayType), DIAL(C12DelayTapeDelayRatio, DelayTapeDelayRatio), DIAL(C13DelayTapeDelayLeftClock, DelayTapeDelayLeftClo),
    DIAL(C14DelayTapeDelayRightClock, DelayTapeDelayRightCl), DIAL(C17DelayTapeDelayBandwidth, DelayTapeDelayBandwid), DIAL(C1ReverbMode, ReverbMode),
    DIAL(C2ReverbSend, ReverbSend), DIAL(C3ReverbType, ReverbType), DIAL(C4ReverbTime, ReverbTime), DIAL(C5ReverbDamping, ReverbDamping),
    DIAL(C6ReverbColor, ReverbColor), DIAL(C7ReverbPredelay, ReverbPredelay), DIAL(C8ReverbClock, ReverbClock),
    DIAL(C9ReverbFeedback, ReverbFeedback), DIAL(C90Assign1Destination2, Assign1Destination2), DIAL(C91Assign1Amount2, Assign1Amount2),
    DIAL(C92Assign1Destination3, Assign1Destination3), DIAL(C93Assign1Amount3, Assign1Amount3), DIAL(B70Assign2Destination2, Assign2Destination2),
    DIAL(B71Assign2Amount2, Assign2Amount2), DIAL(C94Assign2Destination3, Assign2Destination3), DIAL(C95Assign2Amount3, Assign2Amount3),
    DIAL(B75Assign3Destination2, Assign3Destination2), DIAL(B76Assign3Amount2, Assign3Amount2), DIAL(B77Assign3Destination3, Assign3Destination3),
    DIAL(B78Assign3Amount3, Assign3Amount3), DIAL(C96Assign4Destination2, Assign4Destination2), DIAL(C97Assign4Amount2, Assign4Amount2),
    DIAL(C98Assign4Destination3, Assign4Destination3), DIAL(C99Assign4Amount3, Assign4Amount3), DIAL(C100Assign5Destination2, Assign5Destination2),
    DIAL(C101Assign5Amount2, Assign5Amount2), DIAL(C102Assign5Destination3, Assign5Destination3), DIAL(C103Assign5Amount3, Assign5Amount3),
    DIAL(C104Assign6Destination2, Assign6Destination2), DIAL(C105Assign6Amount2, Assign6Amount2), DIAL(C106Assign6Destination3, Assign6Destination3),
    DIAL(C107Assign6Amount3, Assign6Amount3), DIAL(B15ArpMode, ArpMode), DIAL(B2ArpPattern, ArpPattern), DIAL(B3ArpOctaves, ArpOctaves),
    DIAL(B4ArpHold, ArpHold), DIAL(B5ArpNoteLength, ArpNoteLength), DIAL(B6ArpSwing, ArpSwing), DIAL(B17ArpClock, ArpClock),
};
/* *INDENT-ON* */

const tFrontPanelDef gFrontPanelTi = {
    .name = "virusti", .panel = &gTiFrontPanel, .dials = kDials, .dialCount = sizeof(kDials) / sizeof(kDials[0]), .params = gParams, .paramCount = kTiParamCount,
};

#else

const tFrontPanelDef gFrontPanelTi = {0};

#endif
