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

#if __has_include("../../AllAlike/Pulse2Alike/plugin/p2FrontPanel.c")

#include "../../AllAlike/Pulse2Alike/plugin/p2FrontPanel.h"
#include "../../AllAlike/Pulse2Alike/plugin/p2Draw.h"
#include "../../AllAlike/Pulse2Alike/plugin/p2Params.h"
#include "../../AllAlike/Pulse2Alike/plugin/p2Patch.h"

#include "frontPanelHooks.h"

static tSynthLibParam gParams[kP2ParamCount];

// notes §6: every parameter as a control of one section, for the figures the display gives
static tP2Control     gControls[kP2ParamCount];
static tP2Section     gSection = {.title = "", .controls = gControls};
static tP2Page        gPage    = {.sections = &gSection, .count = 1};

static const char * const * names_of(uint32_t id) {
    static const char *const kSome[1] = {""};

    return front_panel_is_list(id) ? kSome : NULL;
}

static uint8_t class_of(int number) {
    (void)number;
    return 0;
}

static int class_count(void) {
    return 0;
}

static const char * class_name(int kind) {
    (void)kind;
    return "";
}

static const char * step_text(int field, int value) {
    (void)field;
    (void)value;
    return "";
}

static double value_of(uint32_t id) {
    return front_panel_values()[id];
}

static const char * location_name(int number) {
    static char text[8];

    snprintf(text, sizeof(text), "%d", number);
    return text;
}

#define gP2Params                   gParams
#define gP2Pages                    (&gPage)
#define gP2PageCount                (1u)
#define p2_param_names              names_of
#define p2_draw_preset_class        class_of
#define p2_draw_class_count         class_count
#define p2_draw_class_name          class_name
#define p2_draw_step_text           step_text
#define p2_draw_value               value_of
#define p2_draw_send_to_hardware    front_panel_not_here
#define p2_draw_backup              front_panel_not_here
#define preset_banks_name(b, n)    location_name(n)
#define preset_panel_store(n)      front_panel_store_browser()

#include "../../AllAlike/Pulse2Alike/plugin/p2FrontPanel.c"

// notes §2
/* *INDENT-OFF* */
#define SAME(name)    {kP2Param ## name, #name, NULL}
static const tFrontPanelDial kDials[] = {
    SAME(Osc1Shape), SAME(Osc1Width), SAME(Osc1Level), SAME(Osc2Shape), SAME(Osc2Width), SAME(Osc2Semitone), SAME(Osc2Level), SAME(Volume),
    SAME(Cutoff), SAME(Resonance), SAME(FilterType), SAME(Osc1Semitone), SAME(Osc1Detune), SAME(Osc1Keytrack), SAME(Osc2Detune), SAME(Osc2Keytrack),
    SAME(Osc3Shape), SAME(Osc3Routing), SAME(Osc3Semitone), SAME(Osc3Detune), SAME(Osc3Sync), SAME(Osc3Level), SAME(NoiseLevel), SAME(GlideRate),
    SAME(GlideMode), SAME(UnisonDetune), SAME(FilterEnvAmount), SAME(FilterKeytrack), SAME(FilterVelocity), SAME(Drive), SAME(DriveCurve), SAME(Pan),
    SAME(AmpVelocity), SAME(EnvFAttack), SAME(EnvFDecay), SAME(EnvFSustain), SAME(EnvFRelease), SAME(EnvFLoop), SAME(EnvFTrigger), SAME(EnvAAttack),
    SAME(EnvADecay), SAME(EnvASustain), SAME(EnvARelease), SAME(EnvALoop), SAME(EnvATrigger), SAME(Lfo1Speed), SAME(Lfo1Shape), SAME(Lfo1Phase),
    SAME(Lfo2Speed), SAME(Lfo2Delay), SAME(Lfo2Phase), SAME(Mod1Source), SAME(Mod1Amount), SAME(Mod1Target), SAME(Mod2Source), SAME(Mod2Amount),
    SAME(Mod2Target), SAME(Mod3Source), SAME(Mod3Amount), SAME(Mod3Target), SAME(Mod4Source), SAME(Mod4Amount), SAME(Mod4Target), SAME(Mod5Source),
    SAME(Mod5Amount), SAME(Mod5Target), SAME(Mod6Source), SAME(Mod6Amount), SAME(Mod6Target), SAME(Mod7Source), SAME(Mod7Amount), SAME(Mod7Target),
    SAME(Mod8Source), SAME(Mod8Amount), SAME(Mod8Target), SAME(ArpActive), SAME(ArpRange), SAME(ArpTempo), SAME(ArpClock), SAME(ArpPattern),
    SAME(ArpMode), SAME(ArpStep), SAME(ArpSwing), SAME(ArpDelay), SAME(ArpLength), SAME(BendUp), SAME(BendDown), SAME(Osc1Fade), SAME(Osc2Fade),
    SAME(ArpAccent),
};
/* *INDENT-ON* */

static void loaded(void) {
    for (uint32_t i = 0; i < kP2ParamCount; i++) {
        gControls[i] = (tP2Control){
            .paramId = i, .label = gParams[i].title, .steps = gParams[i].stepCount, .plainMin = gParams[i].plainMin, .plainStep = 1.0
        };
    }

    gSection.count = kP2ParamCount;
}

const tFrontPanelDef gFrontPanelP2 = {
    .name   = "pulse2", .panel = &gP2FrontPanel, .dials = kDials, .dialCount = sizeof(kDials) / sizeof(kDials[0]), .params = gParams, .paramCount = kP2ParamCount,
    .loaded = loaded,
};

#else

const tFrontPanelDef gFrontPanelP2 = {0};

#endif
