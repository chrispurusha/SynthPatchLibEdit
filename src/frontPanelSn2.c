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

#if __has_include("../../AllAlike/Sn2Alike/plugin/sn2FrontPanel.c")

#include "../../AllAlike/Sn2Alike/plugin/sn2FrontPanel.h"
#include "../../AllAlike/Sn2Alike/plugin/sn2Draw.h"
#include "../../AllAlike/Sn2Alike/plugin/sn2Params.h"

#include "frontPanelHooks.h"

static tSynthLibParam gParams[kSn2ParamCount];

#define gSn2Params       gParams
#define sn2_draw_clip    front_panel_never
#define sn2_draw_rest    front_panel_rest_lines

#include "../../AllAlike/Sn2Alike/plugin/sn2FrontPanel.c"

// notes §2
/* *INDENT-OFF* */
#define SAME(name)    {kSn2Param ## name, #name, NULL}
static const tFrontPanelDial kDials[] = {
    SAME(Volume), SAME(OscShape), SAME(PulseWidth), SAME(Cutoff), SAME(Resonance), SAME(FilterType), SAME(FilterSlope), SAME(AmpAttack),
    SAME(AmpDecay), SAME(AmpSustain), SAME(AmpSustainTime), SAME(AmpRelease), SAME(OscSoften), SAME(OscSync), SAME(OscLevel), SAME(Osc2Shape),
    SAME(Osc2Width), SAME(Osc2Soften), SAME(Osc2Sync), SAME(Osc2Level), SAME(Osc3Shape), SAME(Osc3Width), SAME(Osc3Soften), SAME(Osc3Sync),
    SAME(Osc3Level), SAME(Osc1Octave), SAME(Osc1Semitone), SAME(Osc1Fine), SAME(Osc2Octave), SAME(Osc2Semitone), SAME(Osc2Fine), SAME(Osc3Octave),
    SAME(Osc3Semitone), SAME(Osc3Fine), SAME(FilterTrack), SAME(FilterDrive), SAME(AmpVelocity), SAME(Env2Attack), SAME(Env2Decay), SAME(Env2Sustain),
    SAME(Env2Release), SAME(Env2Velocity), SAME(Env3Attack), SAME(Env3Decay), SAME(Env3Sustain), SAME(Env3Release), SAME(Env3Velocity),
    SAME(Env2Cutoff), SAME(Env3Cutoff), SAME(NoiseLevel), SAME(NoiseSoften), SAME(Ring13), SAME(Ring23), SAME(FilterQ), SAME(EffectsDry),
    SAME(ChorusSend), SAME(ChorusSpeed), SAME(ChorusDepth), SAME(ChorusFeedback), SAME(ChorusType), SAME(DelaySend), SAME(DelayTime),
    SAME(DelayFeedback), SAME(DelayDamp), SAME(DelayWidth), SAME(DelayRatio), SAME(DelaySync), SAME(GlideTime), SAME(GlideStyle), SAME(GlideCurve),
    SAME(GlideType), SAME(ReverbSend), SAME(ReverbDecay), SAME(ReverbDamp), SAME(ReverbType), SAME(OscTrigger), SAME(DistLevel), SAME(DistComp),
    SAME(DistOutput), SAME(EqBass), SAME(EqTreble), SAME(Osc1BendRange), SAME(Osc2BendRange), SAME(Osc3BendRange), SAME(Osc1WheelPitch),
    SAME(Osc2WheelPitch), SAME(Osc3WheelPitch), SAME(Osc1WheelLevel), SAME(Osc2WheelLevel), SAME(Osc3WheelLevel), SAME(WheelCutoff),
    SAME(WheelResonance), SAME(PolyMode), SAME(Lfo1Shape), SAME(Lfo1Speed), SAME(Lfo1Range), SAME(Lfo1Delay), SAME(Lfo1Offset), SAME(Lfo1Trigger),
    SAME(Lfo1Cutoff), SAME(Lfo2Shape), SAME(Lfo2Speed), SAME(Lfo2Range), SAME(Lfo2Delay), SAME(Lfo2Offset), SAME(Lfo2Trigger), SAME(Lfo2Cutoff),
    SAME(Lfo1Fade), SAME(Lfo2Fade), SAME(Pan), SAME(PanSpeed), SAME(PanDepth), SAME(PanEffects), SAME(Fm13), SAME(Fm23), SAME(FmNoise),
    SAME(AmpSustainRate), SAME(Env2SustainTime), SAME(Env2SustainRate), SAME(Env3SustainTime), SAME(Env3SustainRate), SAME(OneShot), SAME(OscsBypass),
    SAME(Ring13WheelLevel), SAME(Ring23WheelLevel), SAME(NoiseWheelLevel), SAME(Osc1Env2Level), SAME(Osc2Env2Level), SAME(Osc3Env2Level),
    SAME(Ring13Env2Level), SAME(Ring23Env2Level), SAME(NoiseEnv2Level), SAME(Osc1Env3Level), SAME(Osc2Env3Level), SAME(Osc3Env3Level),
    SAME(Ring13Env3Level), SAME(Ring23Env3Level), SAME(NoiseEnv3Level), SAME(Osc1Lfo1Level), SAME(Osc2Lfo1Level), SAME(Osc3Lfo1Level),
    SAME(Ring13Lfo1Level), SAME(Ring23Lfo1Level), SAME(NoiseLfo1Level), SAME(Osc1Lfo2Level), SAME(Osc2Lfo2Level), SAME(Osc3Lfo2Level),
    SAME(Ring13Lfo2Level), SAME(Ring23Lfo2Level), SAME(NoiseLfo2Level), SAME(FilterWidth), SAME(Osc1SyncEnv2), SAME(Osc2SyncEnv2), SAME(Osc3SyncEnv2),
    SAME(Osc1SyncLfo1), SAME(Osc2SyncLfo1), SAME(Osc3SyncLfo1), SAME(Osc1SyncLfo2), SAME(Osc2SyncLfo2), SAME(Osc3SyncLfo2), SAME(Osc1PitchEnv2),
    SAME(Osc2PitchEnv2), SAME(Osc3PitchEnv2), SAME(Osc1PitchEnv3), SAME(Osc2PitchEnv3), SAME(Osc3PitchEnv3), SAME(Osc1SyncSkew), SAME(Osc2SyncSkew),
    SAME(Osc3SyncSkew), SAME(Osc1SyncFormant), SAME(Osc2SyncFormant), SAME(Osc3SyncFormant), SAME(Osc1SyncEnv3), SAME(Osc2SyncEnv3),
    SAME(Osc3SyncEnv3), SAME(Osc1SyncWheel), SAME(Osc2SyncWheel), SAME(Osc3SyncWheel), SAME(Osc1SoftenEnv2), SAME(Osc1HardEnv3), SAME(Osc1HardLfo1),
    SAME(Osc1HardLfo2), SAME(Osc1HardWheel), SAME(Osc2SoftenEnv2), SAME(Osc2HardEnv3), SAME(Osc2HardLfo1), SAME(Osc2HardLfo2), SAME(Osc2HardWheel),
    SAME(Osc3SoftenEnv2), SAME(Osc3HardEnv3), SAME(Osc3HardLfo1), SAME(Osc3HardLfo2), SAME(Osc3HardWheel), SAME(ResEnv2), SAME(ResEnv3),
    SAME(ResLfo1), SAME(ResLfo2), SAME(Env2Delay), SAME(Env3Delay), SAME(Lfo1Sync), SAME(Lfo2Sync), SAME(Osc1WidthWheel), SAME(Osc1WidthEnv2),
    SAME(Osc1WidthEnv3), SAME(Osc2WidthWheel), SAME(Osc2WidthEnv2), SAME(Osc2WidthEnv3), SAME(Osc3WidthWheel), SAME(Osc3WidthEnv2),
    SAME(Osc3WidthEnv3), SAME(Osc1KeySync), SAME(Osc2KeySync), SAME(Osc3KeySync), SAME(Unison), SAME(UnisonDetune), SAME(ArpOn), SAME(ArpBank),
    SAME(ArpPattern), SAME(ArpSync), SAME(ArpGate), SAME(ArpOctaves), SAME(ArpFill), SAME(ArpVelocity), SAME(ArpKeysync), SAME(ArpQuantise),
    SAME(ArpLatch), SAME(ArpLatchType),
};
/* *INDENT-ON* */

const tFrontPanelDef gFrontPanelSn2 = {
    .name = "sn2", .panel = &gSn2FrontPanel, .dials = kDials, .dialCount = sizeof(kDials) / sizeof(kDials[0]), .params = gParams, .paramCount = kSn2ParamCount,
};

#else

const tFrontPanelDef gFrontPanelSn2 = {0};

#endif
