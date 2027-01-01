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
// Notes: Docs/code-notes/waveEditor.md - "// notes §k" refers there.

#ifdef __cplusplus
extern "C" {
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "defs.h"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "sysIncludes.h"
#include "synthlibDefs.h"
#include "types.h"
#include "tooltip.h"
#include "utilsGraphics.h"
#include "alertDialog.h"
#include "buttonPress.h"
#include "audioFile.h"
#include "contextMenu.h"
#include "fileBrowser.h"
#include "globalVars.h"
#include "midiComms.h"
#include "synthComms.h"
#include "waveEditor.h"

#define UNDO_MOST        24
#define THUMBS_ACROSS    16
#define GAP              4.0
#define BUTTON_H         12.0
#define BUTTON_GAP       14.0
#define HARMONIC_DB      60.0   // the bars' range

typedef enum {
    eDoOpen = 0,
    eDoCycle,
    eDoTableBefore,
    eDoTableAfter,
    eDoSave,
    eDoSlot,
    eDoSend,
    eDoSine,
    eDoTriangle,
    eDoSaw,
    eDoSquare,
    eDoSmooth,
    eDoNormalise,
    eDoInvert,
    eDoReverse,
    eDoFill,
    eDoCopy,
    eDoPaste,
    eDoUndo,
    eDoRedo,
    eDoAll,
    eDoCount
} eDo;

typedef struct {
    const char * label;
    const char * hint;
} tDo;

static const tDo           kDo[eDoCount] = {
    [eDoOpen]        = {"Open...",          "Open a wavetable file, or a WAV or AIFF of one or more cycles"         },
    [eDoCycle]       = {"Cycle: Auto",      "How many samples one cycle has in a WAV or AIFF; Auto works it out"    },
    [eDoTableBefore] = {"< Table",          "The wavetable before this one in the same file"                        },
    [eDoTableAfter]  = {"Table >",          "The next wavetable in the same file"                                   },
    [eDoSave]        = {"Save...",          "Save the wavetable as a SysEx file"                                    },
    [eDoSlot]        = {"Slot",             "The user wavetable Send writes to"                                     },
    [eDoSend]        = {"Send to Synth...", "Write the wavetable into the instrument, in the slot shown; asks first"},
    [eDoSine]        = {"Sine",             "Replace the selected waves with a sine"                                },
    [eDoTriangle]    = {"Triangle",         "Replace the selected waves with a triangle"                            },
    [eDoSaw]         = {"Saw",              "Replace the selected waves with a sawtooth"                            },
    [eDoSquare]      = {"Square",           "Replace the selected waves with a square"                              },
    [eDoSmooth]      = {"Smooth",           "Round the selected waves off a little; click again for more"           },
    [eDoNormalise]   = {"Normalise",        "Bring the selected waves up to full level together"                    },
    [eDoInvert]      = {"Invert",           "Turn the selected waves upside down"                                   },
    [eDoReverse]     = {"Reverse",          "Turn the selected waves back to front"                                 },
    [eDoFill]        = {"Fill Between",     "Morph from the first selected wave to the last"                        },
    [eDoCopy]        = {"Copy",             "Copy the selected waves"                                               },
    [eDoPaste]       = {"Paste",            "Paste the copied waves from the first selected wave on"                },
    [eDoUndo]        = {"Undo",             "Take back the last change"                                             },
    [eDoRedo]        = {"Redo",             "Put back what Undo took away"                                          },
    [eDoAll]         = {"Select All",       "Select all 64 waves"                                                   },
};

typedef enum {
    eHoldNone = 0,
    eHoldButton,
    eHoldWave,
    eHoldHarmonic,
    eHoldThumbs
} eHold;

static tWaveTable          gTable;
static tWaveTable *        gUndo[UNDO_MOST];
static uint32_t            gUndoCount;
static uint32_t            gUndoAt;                    // the state shown, among gUndo
static bool                gReady;
static float               gCopied[WAVE_TABLE_WAVES][WAVE_TABLE_POINTS];
static uint32_t            gCopiedCount;
static uint32_t            gFrom;                      // the selection: where it began ...
static uint32_t            gTo;                        // ... and the wave shown
static uint32_t            gCycle;
static char                gPath[1024];
static uint32_t            gFileTables;
static uint32_t            gFileWhich;
static bool                gNaming;

static const tPanelWaves * gWaves;
static tRectangle          gButtons[eDoCount];
static tRectangle          gNameRect, gWaveRect, gHarmonicRect, gThumbRect;
static eHold               gHold;
static int                 gHeld     = -1;
static int                 gHover    = -1;
static tCoord              gLast;

// what is being sent - notes §5
static tWaveTable          gSending;
static tWaveFormat         gSendFormat;
static uint32_t            gSendGapMs;
static uint32_t            gSendNext = WAVE_TABLE_WAVES;
static double              gSendDue;
static char                gStatus[96];

// ---- The table and its history ---------------------------------------------------------------------------------

static uint32_t first_wave(void) {
    return (gFrom < gTo) ? gFrom : gTo;
}

static uint32_t last_wave(void) {
    return (gFrom < gTo) ? gTo : gFrom;
}

static void remember(void) {
    tWaveTable * copy = (tWaveTable *)malloc(sizeof(*copy));

    if (copy == NULL) {
        return;
    }

    while (gUndoCount > gUndoAt + 1) {
        free(gUndo[--gUndoCount]);
    }

    if (gUndoCount == UNDO_MOST) {
        free(gUndo[0]);
        memmove(gUndo, gUndo + 1, (UNDO_MOST - 1) * sizeof(gUndo[0]));
        gUndoCount--;
    }
    *copy               = gTable;
    gUndo[gUndoCount++] = copy;
    gUndoAt             = gUndoCount - 1;
}

static void go_to(uint32_t at) {
    int slot = gTable.slot;

    gUndoAt     = at;
    gTable      = *gUndo[at];
    gTable.slot = slot;
}

static void make_ready(void) {
    if (gReady) {
        return;
    }
    gReady     = true;
    wave_table_apply(&gTable, eWaveSine, 0, 0);          // a sine that opens into a saw: something to start from
    wave_table_apply(&gTable, eWaveSaw, WAVE_TABLE_WAVES - 1, WAVE_TABLE_WAVES - 1);
    wave_table_apply(&gTable, eWaveFill, 0, WAVE_TABLE_WAVES - 1);
    strcpy(gTable.name, "New Table");
    gUndoCount = 0;
    gUndoAt    = 0;
    remember();
}

// ---- Files -----------------------------------------------------------------------------------------------------

static bool lists_file(const char * name) {
    const char * dot = strrchr(name, '.');

    return audio_file_is_one(name) || ((dot != NULL) && (strcasecmp(dot, ".syx") == 0));
}

static void read_file(uint32_t which) {
    static tWaveTable table;                             // 32 KB: not on the stack
    const char *      why  = NULL;
    uint32_t          held = (gWaves != NULL) ? wave_table_read(gPath, &gWaves->format, which, gCycle, &table, &why) : 0;

    if (held == 0) {
        show_alert("Open Wavetable", (why != NULL) ? why : "That file cannot be read.");
        return;
    }

    if (table.slot < 0) {
        table.slot = gTable.slot;
    }
    gTable      = table;
    gFileTables = held;
    gFileWhich  = which;
    gStatus[0]  = '\0';
    remember();
}

static void on_open(const char * path) {
    set_file_browser_filter(NULL);

    if (path == NULL) {
        return;
    }
    snprintf(gPath, sizeof(gPath), "%s", path);
    read_file(0);
    synthlib_request_redraw();
}

static void on_save(const char * path) {
    char         full[1024];

    if ((path == NULL) || (gWaves == NULL)) {
        return;
    }
    const char * dot = strrchr(path, '.');

    snprintf(full, sizeof(full), "%s%s", path, ((dot != NULL) && (strcasecmp(dot, ".syx") == 0)) ? "" : ".syx");

    if (!wave_table_write(full, &gWaves->format, &gTable)) {
        show_alert("Save Wavetable", "The file could not be written.");
    }
}

static void choose_cycle(int index) {
    gCycle = (index == 0) ? 0 : (32u << index);

    if ((gPath[0] != '\0') && audio_file_is_one(gPath)) {
        read_file(0);
    }
    synthlib_request_redraw();
}

static void choose_slot(int index) {
    gTable.slot = index;
    synthlib_request_redraw();
}

static void open_slot_menu(tCoord at) {
    static char      labels[128][PANEL_ID_LEN + 8];
    static tMenuItem items[129];
    uint32_t         count = (gWaves->format.slots <= 128) ? gWaves->format.slots : 128;

    for (uint32_t i = 0; i < count; i++) {
        snprintf(labels[i], sizeof(labels[i]), "%s %u", gWaves->slotName, i + 1);
        items[i] = (tMenuItem){
            labels[i], (tRgb)RGB_GREY_3, choose_slot, i, NULL, 0, 0.0
        };
    }

    items[count] = (tMenuItem){
        NULL, (tRgb)RGB_BLACK, NULL, 0, NULL, 0, 0.0
    };
    open_context_menu(at, items, (count + 12) / 13, 0.0);
}

static void open_cycle_menu(tCoord at) {
    static const char *const kLabels[] = {"Auto", "64", "128", "256", "512", "1024", "2048", "4096"};
    static tMenuItem         items[9];

    for (uint32_t i = 0; i < 8; i++) {
        items[i] = (tMenuItem){
            (char *)kLabels[i], (tRgb)RGB_GREY_3, choose_cycle, i, NULL, 0, 0.0
        };
    }

    items[8] = (tMenuItem){
        NULL, (tRgb)RGB_BLACK, NULL, 0, NULL, 0, 0.0
    };
    open_context_menu(at, items, 0, 0.0);
}

// ---- Sending - notes §5 ----------------------------------------------------------------------------------------

static bool sending(void) {
    return gSendNext < WAVE_TABLE_WAVES;
}

static void on_send_confirmed(bool confirmed) {
    if (!confirmed || (gWaves == NULL) || sending()) {
        return;
    }
    gSending    = gTable;
    gSendFormat = gWaves->format;
    gSendGapMs  = gWaves->gapMs;
    gSendNext   = 0;
    gSendDue    = 0.0;
}

static void ask_to_send(void) {
    char message[256];

    if (!gDevice.connected) {
        show_alert("Send Wavetable", "The instrument is not connected.");
        return;
    }
    snprintf(message, sizeof(message), "Write \"%s\" into %s %d in the instrument's memory? The wavetable there now is replaced, and it cannot be read back from the instrument first.",
             gTable.name, gWaves->slotName, gTable.slot + 1);
    show_confirm("Send Wavetable", message, "Send", on_send_confirmed);
}

void wave_editor_flush_send(void) {
    if (!sending() || (glfwGetTime() < gSendDue)) {
        return;
    }
    uint8_t  message[WAVE_TABLE_MESSAGE];
    uint32_t length = wave_table_message(&gSendFormat, &gSending, gSendNext, message);

    if (!midi_send(message, length)) {
        snprintf(gStatus, sizeof(gStatus), "Stopped at wave %u: the instrument could not be reached. Send it again.", gSendNext + 1);
        gSendNext = WAVE_TABLE_WAVES;
        synthlib_request_redraw();
        return;
    }
    gSendNext++;
    gSendDue = glfwGetTime() + (gSendGapMs / 1000.0);
    snprintf(gStatus, sizeof(gStatus), sending() ? "Sending wave %u of %u..." : "Sent: %u waves", sending() ? (gSendNext + 1) : WAVE_TABLE_WAVES, WAVE_TABLE_WAVES);
    synthlib_request_redraw();
}

// ---- Drawing - notes §4 ----------------------------------------------------------------------------------------

static bool offered(int which) {
    switch (which) {
        case eDoTableBefore:
            return (gFileTables > 1) && (gFileWhich > 0);

        case eDoTableAfter:
            return (gFileTables > 1) && (gFileWhich + 1 < gFileTables);

        case eDoFill:
            return last_wave() > first_wave() + 1;

        case eDoPaste:
            return gCopiedCount > 0;

        case eDoUndo:
            return gUndoAt > 0;

        case eDoRedo:
            return gUndoAt + 1 < gUndoCount;

        case eDoSend:
            return !sending();

        default:
            return true;
    }
}

static double button_row(tArea area, double x, double y, int from, int to) {
    for (int i = from; i <= to; i++) {
        char       label[64];

        if (((i == eDoTableBefore) || (i == eDoTableAfter)) && (gFileTables < 2)) {
            gButtons[i] = (tRectangle){{
                                           0
                                       }
            };
            continue;
        }
        snprintf(label, sizeof(label), "%s", kDo[i].label);

        if (i == eDoSlot) {
            snprintf(label, sizeof(label), "%s %d", gWaves->slotName, gTable.slot + 1);
        } else if ((i == eDoCycle) && (gCycle != 0)) {
            snprintf(label, sizeof(label), "Cycle: %u", gCycle);
        }
        tRectangle rect = {{x, y}, {get_text_width(label, BUTTON_H, eNoCache), BUTTON_H}};
        tRgb       face = offered(i) ? (tRgb)RGB_GREY_7 : (tRgb)RGB_GREY_3;

        draw_button(area, rect, label, ((gHold == eHoldButton) && (gHeld == i)) ? synthlib_button_held_colour(face) : face);
        gButtons[i] = draw_button_bounds(rect);

        if (tooltip_wanted(gButtons[i])) {
            char tip[160];

            snprintf(tip, sizeof(tip), "%s\n%s", label, kDo[i].hint);
            tooltip_at(gButtons[i], tip);
        }
        x          += rect.size.w + BUTTON_GAP;
    }

    return x;
}

static void draw_wave(tArea area, const float * wave, tRectangle box, double thickness) {
    double middle = box.coord.y + (box.size.h / 2.0);
    double half   = (box.size.h / 2.0) - 2.0;
    double step   = box.size.w / WAVE_TABLE_POINTS;

    for (uint32_t i = 0; i + 1 < WAVE_TABLE_POINTS; i++) {
        render_line(area, (tCoord){box.coord.x + ((i + 0.5) * step), middle - (wave[i] * half)},
                    (tCoord){box.coord.x + ((i + 1.5) * step), middle - (wave[i + 1] * half)}, thickness);
    }
}

static void draw_box(tArea area, tRectangle box, bool middle) {
    set_rgb_colour((tRgb)RGB_GREY_2);
    render_rectangle(area, box);

    if (middle) {
        set_rgb_colour((tRgb)RGB_GREY_3);
        render_line(area, (tCoord){box.coord.x, box.coord.y + (box.size.h / 2.0)}, (tCoord){box.coord.x + box.size.w, box.coord.y + (box.size.h / 2.0)}, 1.0);
    }
}

static void draw_harmonics(tArea area, tRectangle box) {
    float  amount[WAVE_TABLE_HARMONICS];
    double step = box.size.w / WAVE_TABLE_HARMONICS;

    wave_harmonics(gTable.wave[gTo], amount, NULL);
    draw_box(area, box, false);
    set_rgb_colour((tRgb){0.35, 0.72, 0.62});

    for (uint32_t h = 0; h < WAVE_TABLE_HARMONICS; h++) {
        double share = (amount[h] > 1e-6f) ? (1.0 + (20.0 * log10(amount[h]) / HARMONIC_DB)) : 0.0;

        share = (share < 0.0) ? 0.0 : (share > 1.0) ? 1.0 : share;

        if (share > 0.0) {
            render_rectangle(area, (tRectangle){{box.coord.x + (h * step) + 1.0, box.coord.y + (box.size.h * (1.0 - share))}, {step - 2.0, box.size.h * share}});
        }
    }
}

// the whole table at a glance, wave 1 in front
static void draw_stack(tArea area, tRectangle box) {
    double shift = box.size.w * 0.22;
    double rise  = box.size.h * 0.62;
    double high  = box.size.h * 0.30;

    draw_box(area, box, false);

    for (int w = WAVE_TABLE_WAVES - 1; w >= 0; w--) {
        double     back  = (double)w / (WAVE_TABLE_WAVES - 1);
        bool       shown = ((uint32_t)w == gTo);
        double     light = 0.75 - (back * 0.5);
        tRectangle one   = {{box.coord.x + 10.0 + (back * shift), box.coord.y + box.size.h - high - 8.0 - (back * rise)}, {box.size.w - shift - 20.0, high}};

        if (((w % 2) != 0) && !shown) {
            continue;
        }
        set_rgb_colour(shown ? (tRgb){1.0, 0.75, 0.2}
                                                      : (tRgb){0.35 * light, 0.75 * light, 1.0 * light});
        draw_wave(area, gTable.wave[w], one, shown ? 2.0 : 1.0);
    }
}

static void draw_thumbs(tArea area) {
    double wide = gThumbRect.size.w / THUMBS_ACROSS;
    double tall = gThumbRect.size.h / (WAVE_TABLE_WAVES / THUMBS_ACROSS);

    for (uint32_t w = 0; w < WAVE_TABLE_WAVES; w++) {
        tRectangle box      = {{gThumbRect.coord.x + ((w % THUMBS_ACROSS) * wide), gThumbRect.coord.y + ((w / THUMBS_ACROSS) * tall)}, {wide - GAP, tall - GAP}};
        bool       selected = (w >= first_wave()) && (w <= last_wave());
        char       number[8];

        set_rgb_colour((w == gTo) ? (tRgb){0.42, 0.34, 0.14}
                                                             : selected ? (tRgb){0.18, 0.30, 0.42}
                                                                                                   : (tRgb)RGB_GREY_2);
        render_rectangle(area, box);
        set_rgb_colour(selected ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_7);
        draw_wave(area, gTable.wave[w], box, 1.0);
        snprintf(number, sizeof(number), "%u", w + 1);
        set_rgb_colour((tRgb)RGB_GREY_5);
        render_text(area, (tRectangle){{box.coord.x + 2.0, box.coord.y + 1.0}, {wide, 9.0}}, number);
    }
}

static void text_at(tArea area, double x, double y, double height, tRgb colour, const char * text) {
    set_rgb_colour(colour);
    render_text(area, (tRectangle){{x, y}, {BLANK_SIZE, height}}, text);
}

void wave_editor_render(tArea area, const tPanelWaves * waves, tRectangle place) {
    double x     = place.coord.x;
    double y     = place.coord.y;
    double left  = floor(place.size.w * 0.56);
    double thumb = 4.0 * 40.0;
    double tall  = place.size.h - thumb - 126.0;
    char   text[96];

    gWaves        = waves;
    make_ready();

    if ((gTable.slot < 0) || ((uint32_t)gTable.slot >= waves->format.slots)) {
        gTable.slot = 0;
    }
    tall          = (tall < 160.0) ? 160.0 : tall;

    // the name, then what is done with the whole table
    snprintf(text, sizeof(text), "%s%s", gTable.name, gNaming ? "|" : "");
    text_at(area, x, y, 18.0, gNaming ? (tRgb)RGB_GREEN_ON : (tRgb)RGB_WHITE, (text[0] != '\0') ? text : "(no name)");
    gNameRect     = (tRectangle){{
                                     x, y
                                 }, {
                                     200.0, 20.0
                                 }
    };
    tooltip_at(gNameRect, "Name\nThe name the wavetable has in the instrument and in its file. Click to type a new one.");
    button_row(area, x + 220.0, y + 3.0, eDoOpen, eDoSend);
    y            += 30.0;
    button_row(area, x, y, eDoSine, eDoAll);
    y            += 26.0;

    if (gFrom == gTo) {
        snprintf(text, sizeof(text), "WAVE %u - draw on it", gTo + 1);
    } else {
        snprintf(text, sizeof(text), "WAVE %u - waves %u to %u selected", gTo + 1, first_wave() + 1, last_wave() + 1);
    }
    text_at(area, x, y, 11.0, (tRgb)RGB_GREY_7, text);
    y            += 16.0;

    gWaveRect     = (tRectangle){{
                                     x, y
                                 }, {
                                     left, tall * 0.68
                                 }
    };
    draw_box(area, gWaveRect, true);
    set_rgb_colour((tRgb){1.0, 0.75, 0.2});
    draw_wave(area, gTable.wave[gTo], gWaveRect, 2.0);
    tooltip_at(gWaveRect, "The wave\nOne cycle of the wave being edited. Draw on it to change its shape.");
    draw_stack(area, (tRectangle){{x + left + 12.0, y}, {place.size.w - left - 12.0, tall}});

    double under = y + (tall * 0.68) + 4.0;

    text_at(area, x, under, 11.0, (tRgb)RGB_GREY_7, "HARMONICS 1 to 63 - drag them up and down");
    gHarmonicRect = (tRectangle){{
                                     x, under + 15.0
                                 }, {
                                     left, (tall * 0.32) - 19.0
                                 }
    };
    draw_harmonics(area, gHarmonicRect);
    tooltip_at(gHarmonicRect, "Harmonics\nHow strong each overtone of the wave is, the lowest on the left. More on the right is brighter.");
    y            += tall + 8.0;

    gThumbRect    = (tRectangle){{
                                     x, y
                                 }, {
                                     place.size.w, thumb
                                 }
    };
    draw_thumbs(area);
    tooltip_at(gThumbRect, "The 64 waves\nThe sound runs through these as the wave position moves. Click one to edit it.");
    y            += thumb + 2.0;
    text_at(area, x, y, 11.0, (tRgb)RGB_GREY_7,
            sending() ? gStatus : (gHover >= 0) ? kDo[gHover].hint : (gStatus[0] != '\0') ? gStatus : "Click a wave to edit it. Drag across waves, or Shift-click, to select several. Click the name to change it.");
}

// ---- The mouse and keys ----------------------------------------------------------------------------------------

static int button_at(tCoord at) {
    for (int i = 0; i < eDoCount; i++) {
        if ((gButtons[i].size.w > 0.0) && within_rectangle(at, gButtons[i])) {
            return i;
        }
    }

    return -1;
}

static void copy_waves(void) {
    gCopiedCount = last_wave() - first_wave() + 1;
    memcpy(gCopied, gTable.wave[first_wave()], gCopiedCount * sizeof(gCopied[0]));
}

static void paste_waves(void) {
    uint32_t to   = first_wave();
    uint32_t room = WAVE_TABLE_WAVES - to;

    memcpy(gTable.wave[to], gCopied, ((gCopiedCount < room) ? gCopiedCount : room) * sizeof(gCopied[0]));
    remember();
}

static void action(int which, tCoord at) {
    if (!offered(which)) {
        return;
    }

    switch (which) {
        case eDoOpen:
            set_file_browser_filter(lists_file);
            open_file_browser_read(on_open);
            break;

        case eDoCycle:
            open_cycle_menu(at);
            break;

        case eDoTableBefore:
            read_file(gFileWhich - 1);
            break;

        case eDoTableAfter:
            read_file(gFileWhich + 1);
            break;

        case eDoSave:
        {
            char name[WAVE_TABLE_NAME + 8];

            snprintf(name, sizeof(name), "%s.syx", (gTable.name[0] != '\0') ? gTable.name : "Wavetable");

            for (char * c = name; *c != '\0'; c++) {
                *c = ((*c == '/') || (*c == ':')) ? '-' : *c;
            }

            open_file_browser_write(on_save, name);
            break;
        }

        case eDoSlot:
            open_slot_menu(at);
            break;

        case eDoSend:
            ask_to_send();
            break;

        case eDoCopy:
            copy_waves();
            break;

        case eDoPaste:
            paste_waves();
            break;

        case eDoUndo:
            go_to(gUndoAt - 1);
            break;

        case eDoRedo:
            go_to(gUndoAt + 1);
            break;

        case eDoAll:
            gFrom = 0;
            gTo   = WAVE_TABLE_WAVES - 1;
            break;

        default:
            wave_table_apply(&gTable, (eWaveTool)(which - eDoSine), first_wave(), last_wave());
            remember();
            break;
    }
}

static double share_of(double v, double from, double size) {
    double share = (v - from) / size;

    return (share < 0.0) ? 0.0 : (share > 0.999999) ? 0.999999 : share;
}

// from the last point to this one, so a quick drag leaves no gaps
static void draw_on_wave(tCoord at) {
    int    from  = (int)(share_of(gLast.x, gWaveRect.coord.x, gWaveRect.size.w) * WAVE_TABLE_POINTS);
    int    to    = (int)(share_of(at.x, gWaveRect.coord.x, gWaveRect.size.w) * WAVE_TABLE_POINTS);
    double begin = 1.0 - (2.0 * share_of(gLast.y, gWaveRect.coord.y, gWaveRect.size.h));
    double end   = 1.0 - (2.0 * share_of(at.y, gWaveRect.coord.y, gWaveRect.size.h));
    int    steps = abs(to - from);

    for (int k = 0; k <= steps; k++) {
        double t = (steps > 0) ? ((double)k / steps) : 1.0;

        gTable.wave[gTo][from + ((to > from) ? k : -k)] = (float)(begin + (t * (end - begin)));
    }

    gLast = at;
}

static void draw_on_harmonics(tCoord at) {
    uint32_t h     = (uint32_t)(share_of(at.x, gHarmonicRect.coord.x, gHarmonicRect.size.w) * WAVE_TABLE_HARMONICS);
    double   share = 1.0 - share_of(at.y, gHarmonicRect.coord.y, gHarmonicRect.size.h);

    wave_set_harmonic(gTable.wave[gTo], h, (share < 0.02) ? 0.0f : (float)pow(10.0, (share - 1.0) * HARMONIC_DB / 20.0));
}

static uint32_t thumb_at(tCoord at) {
    uint32_t across = (uint32_t)(share_of(at.x, gThumbRect.coord.x, gThumbRect.size.w) * THUMBS_ACROSS);
    uint32_t down   = (uint32_t)(share_of(at.y, gThumbRect.coord.y, gThumbRect.size.h) * (WAVE_TABLE_WAVES / THUMBS_ACROSS));

    return (down * THUMBS_ACROSS) + across;
}

static void stop_naming(void) {
    if (gNaming) {
        gNaming = false;
        remember();
    }
}

bool wave_editor_press(tCoord at, bool extend) {
    int button = button_at(at);

    stop_naming();
    synthlib_request_redraw();

    if (button >= 0) {
        gHold = eHoldButton;
        gHeld = button;
    } else if (within_rectangle(at, gNameRect)) {
        gNaming = true;
    } else if (within_rectangle(at, gWaveRect)) {
        gHold = eHoldWave;
        gLast = at;
        draw_on_wave(at);
    } else if (within_rectangle(at, gHarmonicRect)) {
        gHold = eHoldHarmonic;
        draw_on_harmonics(at);
    } else if (within_rectangle(at, gThumbRect)) {
        gHold = eHoldThumbs;
        gTo   = thumb_at(at);
        gFrom = extend ? gFrom : gTo;
    } else {
        return false;
    }
    return true;
}

bool wave_editor_pointer(tCoord at) {
    int hover = button_at(at);

    if (hover != gHover) {
        gHover = hover;
        synthlib_request_redraw();
    }

    switch (gHold) {
        case eHoldNone:
            return false;

        case eHoldWave:
            draw_on_wave(at);
            break;

        case eHoldHarmonic:
            draw_on_harmonics(at);
            break;

        case eHoldThumbs:
            gTo = thumb_at(at);
            break;

        default:
            break;
    }
    synthlib_request_redraw();
    return true;
}

void wave_editor_release(tCoord at) {
    eHold was = gHold;
    int   on  = gHeld;

    gHold = eHoldNone;
    gHeld = -1;

    if ((was == eHoldWave) || (was == eHoldHarmonic)) {
        remember();
    } else if ((was == eHoldButton) && (button_at(at) == on)) {
        action(on, at);
    }
    synthlib_request_redraw();
}

bool wave_editor_holding(void) {
    return gHold != eHoldNone;
}

bool wave_editor_key(int key, int act) {
    if (!gNaming) {
        return false;
    }

    if ((act == GLFW_PRESS) || (act == GLFW_REPEAT)) {
        size_t length = strlen(gTable.name);

        if ((key == GLFW_KEY_BACKSPACE) && (length > 0)) {
            gTable.name[length - 1] = '\0';
        } else if ((key == GLFW_KEY_ENTER) || (key == GLFW_KEY_KP_ENTER) || (key == GLFW_KEY_ESCAPE)) {
            stop_naming();
        }
        synthlib_request_redraw();
    }
    return true;
}

bool wave_editor_char(unsigned int codepoint) {
    size_t length = strlen(gTable.name);

    if (!gNaming) {
        return false;
    }

    if ((codepoint >= 0x20) && (codepoint <= 0x7E) && (gWaves != NULL) && (length < gWaves->format.nameLen)) {
        gTable.name[length]     = (char)codepoint;
        gTable.name[length + 1] = '\0';
        synthlib_request_redraw();
    }
    return true;
}

#ifdef __cplusplus
}
#endif
