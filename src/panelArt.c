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


#ifdef __cplusplus
extern "C" {
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "defs.h"
#include "synthlibDefs.h"
#include "types.h"
#include "globalVars.h"
#include "utilsGraphics.h"
#include "panelHelp.h"
#include "clickRegion.h"
#include "mouseHandle.h"
#include "synthComms.h"
#include "synthGraphics.h"
#include "panelArt.h"

#define ART_MAX_WHEN      3
#define ART_MAX_POINTS    12
#define ART_MAX_WORDS     40
#define ART_LINE_LEN      1024
#define ART_PATH_LEN      1024

typedef enum {
    eArtFill,
    eArtFrame,
    eArtLine,
    eArtText,
    eArtKeys,
    eArtEnvelope,       // from here to eArtResponse: drawn from several dials, and not clicked
    eArtLfo,
    eArtTrack,
    eArtSlope,
    eArtResponse,
    eArtKnob,           // from here on: one dial each
    eArtValue,
    eArtSwitch,
    eArtSlider,
    eArtDrawbar,
    eArtSegments,
    eArtRadio
} tArtType;

typedef struct {
    tPanelDial * dial;
    uint32_t     from;
    uint32_t     to;
} tArtWhen;

typedef struct {
    tArtType     type;
    tRectangle   rect;
    tRgb         colour;
    char *       text;
    double       align;                         // 0 left, 0.5 centre, 1 right
    tPanelDial * dial;
    tArtWhen     when[ART_MAX_WHEN];
    uint32_t     whenCount;
    tPanelDial * point[ART_MAX_POINTS];         // A graph's dials, NULL where one is fixed
    uint32_t     pointCount;
} tArtItem;

struct sPanelArtPage {
    char       name[PANEL_PAGE_LEN];
    double     width;
    double     height;
    tArtItem * items;
    uint32_t   itemCount;
};

static tPanelArtPage * gArtPages                    = NULL;
static uint32_t        gArtPageCount                = 0;
static char            gSwitchName[PANEL_LABEL_LEN] = "Panels";
static tArtItem *      gHeldFader                   = NULL;

typedef struct {
    const tArtItem * item;
    uint32_t         point;
    tRectangle       rect;
} tHeldPoint;

static tHeldPoint      gHeldPoint                   = {0};
static double          gScale                       = 1.0; // of the page last drawn

static void trim_labels(tPanelArtPage * page);

static bool art_folder(const char * configFile, char * out, size_t outSize) {
    const char * dot    = strrchr(configFile, '.');
    int          length = (dot != NULL) ? (int)(dot - configFile) : (int)strlen(configFile);

#if defined (_WIN32)
    const char * base   = getenv("APPDATA");
    const char * below  = "";
#elif defined (__APPLE__)
    const char * base   = getenv("HOME");
    const char * below  = "/Library/Application Support";
#else
    const char * base   = getenv("HOME");
    const char * below  = "/.config";
#endif

    if (base == NULL) {
        return false;
    }
    return snprintf(out, outSize, "%s%s/SynthPatchLibEdit/Panels/%.*s", base, below, length, configFile) < (int)outSize;
}

// Splits a line in place at spaces; "a quoted part" is one word.
static uint32_t split_words(char * line, char * words[], uint32_t maxWords) {
    uint32_t count = 0;
    char *   p     = line;

    while (count < maxWords) {
        while (isspace((unsigned char)*p)) {
            p++;
        }

        if ((*p == '\0') || (*p == '#')) {
            break;
        }

        if (*p == '"') {
            words[count++] = ++p;

            while ((*p != '\0') && (*p != '"')) {
                p++;
            }
        } else {
            words[count++] = p;

            while ((*p != '\0') && !isspace((unsigned char)*p)) {
                p++;
            }
        }

        if (*p == '\0') {
            break;
        }
        *p++ = '\0';
    }
    return count;
}

static tRgb parse_colour(const char * hex) {
    unsigned long v = strtoul(hex, NULL, 16);

    return (tRgb){
        (double)((v >> 16) & 255) / 255.0, (double)((v >> 8) & 255) / 255.0, (double)(v & 255) / 255.0
    };
}

// False for a line that is not understood, or names a dial the layout has not got.
static bool parse_item(tPanelConfig * config, char * words[], uint32_t count, tArtItem * item) {
    static const struct {
        const char * word;
        tArtType     type;
        uint32_t     args;   // after the rectangle
    } kItems[] = {
        {"fill",     eArtFill,     1}, {"frame", eArtFrame, 1}, {"line",   eArtLine,   1}, {"text",   eArtText,   3}, {"keys",     eArtKeys,     0},
        {"envelope", eArtEnvelope, 2}, {"lfo",   eArtLfo,   3}, {"track",  eArtTrack,  7}, {"slope",  eArtSlope,  1}, {"response", eArtResponse, 7},
        {"knob",     eArtKnob,     1}, {"value", eArtValue, 1}, {"switch", eArtSwitch, 1}, {"slider", eArtSlider, 1}, {"drawbar",  eArtDrawbar,  2},
        {"segments", eArtSegments, 1}, {"radio", eArtRadio, 1}
    };

    for (size_t k = 0; k < (sizeof(kItems) / sizeof(kItems[0])); k++) {
        if (strcmp(words[0], kItems[k].word) != 0) {
            continue;
        }

        if (count < (5 + kItems[k].args)) {
            return false;
        }
        char ** arg = &words[5];

        item->type = kItems[k].type;
        item->rect = (tRectangle){{
                                      atof(words[1]), atof(words[2])
                                  }, {
                                      atof(words[3]), atof(words[4])
                                  }
        };

        switch (item->type) {
            case eArtFill:
            case eArtFrame:
            case eArtLine:
                item->colour = parse_colour(arg[0]);
                return true;

            case eArtText:
                item->align  = atof(arg[0]);
                item->colour = parse_colour(arg[1]);
                item->text   = strdup(arg[2]);
                return true;

            case eArtKeys:
                return true;

            case eArtEnvelope:
            case eArtLfo:
            case eArtTrack:
            case eArtSlope:
            case eArtResponse:

                for (uint32_t i = 5; (i < count) && (item->pointCount < ART_MAX_POINTS); i++) {
                    item->point[item->pointCount++] = find_panel_dial_anywhere(config, words[i]);
                }

                return true;

            default:
                item->dial   = find_panel_dial_anywhere(config, arg[0]);

                if (item->type == eArtDrawbar) {
                    item->colour = parse_colour(arg[1]);
                }
                return item->dial != NULL;
        }
    }

    return false;
}

static void free_item(tArtItem * item) {
    free(item->text);
}

void panel_art_unload(void) {
    gHeldFader    = NULL;
    memset(&gHeldPoint, 0, sizeof(gHeldPoint));

    for (uint32_t p = 0; p < gArtPageCount; p++) {
        for (uint32_t i = 0; i < gArtPages[p].itemCount; i++) {
            free_item(&gArtPages[p].items[i]);
        }

        free(gArtPages[p].items);
    }

    free(gArtPages);
    gArtPages     = NULL;
    gArtPageCount = 0;
}

static bool add_page(const char * name, double width, double height) {
    tPanelArtPage * grown = realloc(gArtPages, (gArtPageCount + 1) * sizeof(tPanelArtPage));

    if (grown == NULL) {
        return false;
    }
    gArtPages = grown;
    tPanelArtPage * page  = &gArtPages[gArtPageCount++];

    *page     = (tPanelArtPage){
        .width = width, .height = height
    };
    snprintf(page->name, sizeof(page->name), "%s", name);
    return (width > 0.0) && (height > 0.0);
}

static bool add_item(const tArtItem * item) {
    tPanelArtPage * page = &gArtPages[gArtPageCount - 1];

    if ((page->itemCount & 63) == 0) {
        tArtItem * grown = realloc(page->items, (page->itemCount + 64) * sizeof(tArtItem));

        if (grown == NULL) {
            return false;
        }
        page->items = grown;
    }
    page->items[page->itemCount++] = *item;
    return true;
}

void panel_art_load(const char * configFile) {
    char     folder[ART_PATH_LEN];
    char     path[ART_PATH_LEN + 16];
    char     line[ART_LINE_LEN];
    tArtWhen when[ART_MAX_WHEN];
    uint32_t whenCount = 0;
    uint32_t dropped   = 0;
    bool     inPage    = false;

    panel_art_unload();

    if (!art_folder(configFile, folder, sizeof(folder))) {
        return;
    }
    snprintf(path, sizeof(path), "%s/panel.txt", folder);
    FILE *   file      = fopen(path, "r");

    if (file == NULL) {
        return;   // the usual case: this device has none
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        char *   words[ART_MAX_WORDS];
        uint32_t count = split_words(line, words, ART_MAX_WORDS);

        if (count == 0) {
            continue;
        }

        if ((strcmp(words[0], "page") == 0) && (count == 4)) {
            inPage    = add_page(words[1], atof(words[2]), atof(words[3]));
            whenCount = 0;
        } else if ((strcmp(words[0], "switch") == 0) && (count == 2)) {
            snprintf(gSwitchName, sizeof(gSwitchName), "%s", words[1]);
        } else if (strcmp(words[0], "when") == 0) {
            // "when" alone ends it
            whenCount = 0;

            for (uint32_t i = 1; ((i + 2) < count) && (whenCount < ART_MAX_WHEN); i += 3) {
                when[whenCount++] = (tArtWhen){
                    find_panel_dial_anywhere(synth_panel_config(), words[i]), (uint32_t)atoi(words[i + 1]), (uint32_t)atoi(words[i + 2])
                };
            }
        } else if (inPage) {
            tArtItem item = {0};

            if (parse_item(synth_panel_config(), words, count, &item)) {
                memcpy(item.when, when, sizeof(when[0]) * whenCount);
                item.whenCount = whenCount;
                add_item(&item);
            } else {
                dropped++;
            }
        }
    }
    fclose(file);

    for (uint32_t i = 0; i < gArtPageCount; i++) {
        trim_labels(&gArtPages[i]);
    }

    if (dropped > 0) {
        LOG_ERROR("Panel: %u lines of '%s' not used\n", (unsigned)dropped, path);
    }
}

uint32_t panel_art_page_count(void) {
    return gArtPageCount;
}

const char * panel_art_page_name(uint32_t index) {
    return gArtPages[index].name;
}

const char * panel_art_switch_name(void) {
    return gSwitchName;
}

static const tPanelSection * section_of(const tPanelDial * dial) {
    tPanelConfig * config = synth_panel_config();

    for (uint32_t s = 0; s < config->sectionCount; s++) {
        const tPanelSection * section = &config->sections[s];

        if ((dial >= section->dials) && (dial < (section->dials + section->dialCount))) {
            return section;
        }
    }

    return NULL;
}

const tPanelArtPage * panel_art_find(const char * page, int32_t variant, tPanelArtShown shown) {
    for (uint32_t p = 0; p < gArtPageCount; p++) {
        const tPanelArtPage * art = &gArtPages[p];

        for (uint32_t i = 0; (strcmp(art->name, page) == 0) && (i < art->itemCount); i++) {
            if (art->items[i].dial == NULL) {
                continue;
            }
            const tPanelSection * section = section_of(art->items[i].dial);

            if ((section != NULL) && shown(section, variant)) {
                return art;
            }
            break;   // one engine's page: its first dial speaks for all of it
        }
    }

    return NULL;
}

// A label that runs into the control on its right stops short of it.
static void trim_labels(tPanelArtPage * page) {
    for (uint32_t i = 0; i < page->itemCount; i++) {
        tRectangle * a = &page->items[i].rect;

        for (uint32_t j = 0; (page->items[i].type == eArtText) && (j < page->itemCount); j++) {
            const tRectangle * b      = &page->items[j].rect;
            double             middle = a->coord.y + (a->size.h / 2.0);

            if ((page->items[j].dial != NULL) && (middle > b->coord.y) && (middle < b->coord.y + b->size.h) && (b->coord.x > a->coord.x + (a->size.w / 2.0)) && (b->coord.x - 2.0 < a->coord.x + a->size.w)) {
                a->size.w = b->coord.x - 2.0 - a->coord.x;
            }
        }
    }
}

static bool item_holds(const tArtItem * item) {
    for (uint32_t w = 0; w < item->whenCount; w++) {
        const tArtWhen * when  = &item->when[w];
        uint32_t         value = (when->dial != NULL) ? get_panel_dial_value(when->dial) : 0;

        if ((when->dial == NULL) || (value < when->from) || (value > when->to)) {
            return false;
        }
    }

    return true;
}

static double dial_share(const tPanelDial * dial) {
    uint32_t max = (dial != NULL) ? synth_dial_max(dial) : 0;

    return (max > 1) ? ((double)get_panel_dial_value(dial) / (double)(max - 1)) : 0.0;
}

// As large as `height`, or as fits the width.
static void draw_text(tRectangle rect, double height, double align, tRgb colour, const char * text) {
    double width = get_text_width(text, height, eNoCache);

    if (width > rect.size.w) {
        height *= rect.size.w / width;
        width   = rect.size.w;
    }
    set_rgb_colour(colour);
    render_text(mainArea, (tRectangle){{rect.coord.x + ((rect.size.w - width) * align), rect.coord.y + ((rect.size.h - height) / 2.0)}, {width, height}}, text);
}

// -1 to 1 over a dial that goes both ways.
static double dial_swing(const tPanelDial * dial) {
    return (dial != NULL) ? ((dial_share(dial) * 2.0) - 1.0) : 0.0;
}

static uint32_t point_value(const tArtItem * item, uint32_t point) {
    return ((point < item->pointCount) && (item->point[point] != NULL)) ? get_panel_dial_value(item->point[point]) : 0;
}

static tCoord place(tRectangle rect, double x, double y) {
    return (tCoord){
        rect.coord.x + (rect.size.w * fmin(fmax(x, 0.0), 1.0)), rect.coord.y + (rect.size.h * (1.0 - fmin(fmax(y, 0.0), 1.0)))
    };
}

static const tRgb kCurve = {0.10, 0.25, 0.75};
static const tRgb kPoint = {0.80, 0.10, 0.10};
static const tRgb kDim   = {0.60, 0.60, 0.60};

static const tRgb kFill  = {0.80, 0.86, 0.95};

#define CURVE_WIDTH    1.8

static void draw_outline(tRectangle rect, tRgb colour) {
    tCoord a = rect.coord;
    tCoord c = {rect.coord.x + rect.size.w, rect.coord.y + rect.size.h};

    set_rgb_colour(colour);
    render_line(mainArea, a, (tCoord){c.x, a.y}, 1.0);
    render_line(mainArea, (tCoord){c.x, a.y}, c, 1.0);
    render_line(mainArea, c, (tCoord){a.x, c.y}, 1.0);
    render_line(mainArea, (tCoord){a.x, c.y}, a, 1.0);
}

static void draw_graph_back(tRectangle rect) {
    set_rgb_colour((tRgb){0.95, 0.95, 0.96});
    render_rectangle(mainArea, rect);
}

// Over the fill and under the curve.
static void draw_graph_grid(tRectangle rect, bool middle) {
    set_rgb_colour((tRgb){0.86, 0.86, 0.88});

    for (uint32_t i = 1; i < 4; i++) {
        render_line(mainArea, place(rect, (double)i / 4.0, 0.0), place(rect, (double)i / 4.0, 1.0), 0.5);
        render_line(mainArea, place(rect, 0.0, (double)i / 4.0), place(rect, 1.0, (double)i / 4.0), 0.5);
    }

    if (middle) {
        set_rgb_colour((tRgb){0.65, 0.65, 0.68});
        render_line(mainArea, place(rect, 0.0, 0.5), place(rect, 1.0, 0.5), 1.0);
    }
    draw_outline(rect, (tRgb){0.70, 0.70, 0.72});
}

// From the curve to the line `base` up the graph, in slices.
static void fill_under(tRectangle rect, tCoord from, tCoord to, double base) {
    double level  = rect.coord.y + (rect.size.h * (1.0 - base));
    double width  = to.x - from.x;
    int    slices = (int)fmax(ceil(width), 1.0);

    set_rgb_colour(kFill);

    for (int i = 0; (width > 0.0) && (i < slices); i++) {
        double y = from.y + ((to.y - from.y) * (((double)i + 0.5) / (double)slices));

        render_rectangle(mainArea, (tRectangle){{from.x + (width * (double)i / (double)slices), fmin(y, level)}, {width / (double)slices, fabs(level - y)}});
    }
}

#define POINT_SPARE    0.02    // What a stage keeps of the width at time 0

// Where the point is, across the graph: 0 to 1.
static double envelope_x(const tArtItem * item, uint32_t point) {
    uint32_t points = item->pointCount / 2;
    double   x      = 0.0;

    for (uint32_t i = 1; i <= point; i++) {
        const tPanelDial * time = item->point[i * 2];

        x += POINT_SPARE + (((time != NULL) ? dial_share(time) : 0.5) * ((1.0 / ((double)points - 1.5)) - POINT_SPARE));
    }

    return x;
}

static void set_share(tPanelDial * dial, double share) {
    uint32_t value = (uint32_t)lround(fmin(fmax(share, 0.0), 1.0) * (double)(synth_dial_max(dial) - 1));

    if (value != get_panel_dial_value(dial)) {
        synth_set_panel_dial_value(dial, value);
        synthlib_request_redraw();
    }
}

static void drag_point(tCoord coord) {
    const tArtItem * item  = gHeldPoint.item;
    uint32_t         point = gHeldPoint.point;
    tPanelDial *     time  = item->point[point * 2];
    tPanelDial *     level = item->point[(point * 2) + 1];

    if (level != NULL) {
        set_share(level, 1.0 - ((coord.y - gHeldPoint.rect.coord.y) / gHeldPoint.rect.size.h));
    }

    if ((time != NULL) && (point > 0)) {
        double stage = ((coord.x - gHeldPoint.rect.coord.x) / gHeldPoint.rect.size.w) - envelope_x(item, point - 1) - POINT_SPARE;

        set_share(time, stage / ((1.0 / ((double)(item->pointCount / 2) - 1.5)) - POINT_SPARE));
    }
}

static void point_click_handler(tCoord coord, eClickPhase phase, void * userData) {
    (void)coord;

    if (phase == eClickPress) {
        gHeldPoint = *(const tHeldPoint *)userData;
    }
}

// Pairs of a time and the level it reaches; "-" for a time is the sustain.
static void draw_envelope(const tArtItem * item, tRectangle rect) {
    uint32_t points = item->pointCount / 2;
    tCoord   last   = {0.0, 0.0};
    bool     signs  = (points > 0) && (item->point[1] != NULL) && (item->point[1]->storageOffset < 0);
    double   half   = fmax(rect.size.h * 0.03, 2.0);

    draw_graph_back(rect);

    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; i < points; i++) {
            const tPanelDial * level = item->point[(i * 2) + 1];
            tCoord             at    = place(rect, envelope_x(item, i), (level != NULL) ? dial_share(level) : (signs ? 0.5 : 0.0));

            if ((i > 0) && (pass == 0)) {
                fill_under(rect, last, at, signs ? 0.5 : 0.0);
            } else if (i > 0) {
                set_rgb_colour(kCurve);
                render_line(mainArea, last, at, CURVE_WIDTH);
            }
            last = at;
        }

        if (pass == 0) {
            draw_graph_grid(rect, signs);
        }
    }

    for (uint32_t i = 0; i < points; i++) {
        const tPanelDial * level = item->point[(i * 2) + 1];
        tCoord             at    = place(rect, envelope_x(item, i), (level != NULL) ? dial_share(level) : (signs ? 0.5 : 0.0));
        tHeldPoint         held  = {item, i, rect};

        if ((level == NULL) && (item->point[i * 2] == NULL)) {
            continue;
        }
        set_rgb_colour(kPoint);
        render_rectangle(mainArea, (tRectangle){{at.x - half, at.y - half}, {half * 2.0, half * 2.0}});
        register_click_region_copy((tRectangle){{at.x - (half * 2.5), at.y - (half * 2.5)}, {half * 5.0, half * 5.0}}, eClickLayerPanel, point_click_handler, &held, sizeof(held));
    }
}

// The wave named by a dial, -1 to 1, at `phase` cycles.
static double lfo_wave(const char * name, double phase, double shape) {
    static const double kRandom[8] = {0.4, -0.7, 0.9, -0.2, -0.95, 0.6, 0.1, -0.5};
    double              cycle      = floor(phase);
    double              t          = phase - cycle;
    double              triangle   = (t < 0.25) ? (4.0 * t) : ((t < 0.75) ? (2.0 - (4.0 * t)) : ((4.0 * t) - 4.0));
    double              steps      = (strchr(name, '-') != NULL) ? atof(strchr(name, '-') + 1) : 0.0;
    double              out        = triangle;

    if (strncmp(name, "Random", 6) == 0) {
        double   at   = (phase * 4.0) + 8.0;
        uint32_t step = (uint32_t)at;
        double   part = (strstr(name, "ont)") != NULL) ? (at - floor(at)) : 0.0;

        return kRandom[step & 7] + ((kRandom[(step + 1) & 7] - kRandom[step & 7]) * part);
    }

    if (strstr(name, "Sine") != NULL) {
        out = sin(2.0 * M_PI * t);
    } else if (strstr(name, "Square") != NULL) {
        return (t < 0.5) ? 1.0 : -1.0;
    } else if (strstr(name, "Guitar") != NULL) {
        out = fmax(sin(2.0 * M_PI * t), 0.0);
    } else if (strstr(name, "Saw Up") != NULL) {
        out = (2.0 * t) - 1.0;
    } else if (strstr(name, "Saw") != NULL) {
        out = 1.0 - (2.0 * t);
    }

    if (steps > 1.0) {
        double part = floor(t * steps) / steps;

        out = (strstr(name, "Saw") != NULL) ? (1.0 - ((2.0 * part * steps) / (steps - 1.0))) : (1.0 - fabs((4.0 * part) - 2.0));
    } else if (strstr(name, "Exp") != NULL) {
        out = (pow((out + 1.0) / 2.0, 2.5) * 2.0) - 1.0;
    }
    return copysign(pow(fabs(out), pow(3.0, -shape)), out);
}

// Two cycles: waveform, start phase, shape.
static void draw_lfo(const tArtItem * item, tRectangle rect) {
    const tPanelDial * wave  = item->point[0];
    uint32_t           index = point_value(item, 0);
    const char *       name  = ((wave != NULL) && (wave->names != NULL) && (index < wave->nameCount)) ? wave->names[index] : "Triangle";
    tCoord             last  = {0.0, 0.0};

    draw_graph_back(rect);

    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; i <= 200; i++) {
            double x  = (double)i / 200.0;
            tCoord at = place(rect, x, 0.5 + (0.45 * lfo_wave(name, (x * 2.0) + (dial_swing(item->point[1]) / 2.0) + 1.0, dial_swing(item->point[2]))));

            if ((i > 0) && (pass == 0)) {
                fill_under(rect, last, at, 0.5);
            } else if (i > 0) {
                set_rgb_colour(kCurve);
                render_line(mainArea, last, at, CURVE_WIDTH);
            }
            last = at;
        }

        if (pass == 0) {
            draw_graph_grid(rect, true);
        }
    }
}

// Low, centre and high keys, then the slopes of the four parts from the left; up is away from the centre.
static void draw_track(const tArtItem * item, tRectangle rect) {
    double keys[5]  = {0.0, (double)point_value(item, 0) / 127.0, (double)point_value(item, 1) / 127.0, (double)point_value(item, 2) / 127.0, 1.0};
    double level[5] = {0.0};

    level[1] = (keys[2] - keys[1]) * dial_swing(item->point[4]) * 2.5;
    level[0] = level[1] + ((keys[1] - keys[0]) * dial_swing(item->point[3]) * 2.5);
    level[3] = (keys[3] - keys[2]) * dial_swing(item->point[5]) * 2.5;
    level[4] = level[3] + ((keys[4] - keys[3]) * dial_swing(item->point[6]) * 2.5);

    draw_graph_back(rect);
    draw_graph_grid(rect, true);
    render_clip_begin(rect);
    set_rgb_colour(kCurve);

    for (uint32_t i = 0; i < 4; i++) {
        render_line(mainArea, (tCoord){rect.coord.x + (rect.size.w * keys[i]), rect.coord.y + (rect.size.h * (0.5 - (level[i] / 2.0)))},
                    (tCoord){rect.coord.x + (rect.size.w * keys[i + 1]), rect.coord.y + (rect.size.h * (0.5 - (level[i + 1] / 2.0)))}, CURVE_WIDTH);
    }

    render_clip_end();
}

static void draw_slope(const tArtItem * item, tRectangle rect) {
    double swing = dial_swing(item->point[0]);

    draw_graph_back(rect);
    draw_graph_grid(rect, true);
    set_rgb_colour(kCurve);
    render_line(mainArea, place(rect, 0.0, 0.5 - (swing / 2.0)), place(rect, 1.0, 0.5 + (swing / 2.0)), CURVE_WIDTH);
}

// How much of its low, high and band outputs and of its input each filter type adds up, by type
// and, for the Multi type, by mode. The last mode is set by hand: drawn as All On.
static const double kFilterMix[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {1, 1, 0, 0}};
static const double kMultiMix[22][4] = {
    {1,  0, 0, 0}, { 0, 1, 0, 0}, { 0, 0,  1, 0}, {1, 1, 0, 0}, {1, 0,  1, 0}, {1,  0, -1, 0}, {1, -1,  0, 0}, { 0, 1, 1, 0},
    {0, -1, 1, 0}, { 1, 0, 0, 1}, {-1, 0,  0, 1}, {0, 0, 1, 1}, {0, 0, -1, 1}, {1, -1,  0, 1}, {1,  0, -1, 1}, {-1, 0, 1, 1},
    {0, -1, 1, 1}, {-1, 1, 0, 1}, { 0, 1, -1, 1}, {1, 1, 1, 0}, {1, 1,  1, 1}, {1,  1,  1, 1}
};

static double filter_gain(uint32_t kind, uint32_t mode, double x, double cutoff, double resonance) {
    const double * mix   = (kind < 4) ? kFilterMix[kind] : kMultiMix[(mode < 22) ? mode : 21];
    double         w     = pow(2.0, (x - cutoff) * 10.0);
    double         q     = 0.7 * pow(20.0, resonance);
    double         real  = 1.0 - (w * w);
    double         side  = w / q;
    double         under = (real * real) + (side * side);
    double         topRe = mix[0] - (mix[1] * w * w) + (mix[3] * real);
    double         topIm = (mix[2] + mix[3]) * side;

    return sqrt(((topRe * topRe) + (topIm * topIm)) / under);
}

// Routing (single, serial, parallel, four-pole), then each filter's type, cutoff and resonance, then their Multi modes.
static void draw_response(const tArtItem * item, tRectangle rect) {
    const uint32_t steps   = 200;
    uint32_t       routing = point_value(item, 0);
    double         wide    = rect.size.w / (double)steps;
    tCoord         last    = {0.0, 0.0};

    draw_graph_back(rect);

    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t i = 0; i <= steps; i++) {
            double x    = (double)i / (double)steps;
            double a    = filter_gain(point_value(item, 1), point_value(item, 7), x, dial_share(item->point[2]), dial_share(item->point[3]));
            double b    = filter_gain(point_value(item, 4), point_value(item, 8), x, dial_share(item->point[5]), dial_share(item->point[6]));
            double both = a * filter_gain(point_value(item, 1), point_value(item, 7), x, dial_share(item->point[2]), 0.0);
            double gain = (routing == 1) ? (a * b) : ((routing == 2) ? ((a + b) / 2.0) : ((routing == 3) ? both : a));
            tCoord at   = place(rect, x, ((20.0 * log10(fmax(gain, 0.0001))) + 48.0) / 78.0);

            if ((pass == 0) && (i < steps)) {
                set_rgb_colour(kFill);
                render_rectangle(mainArea, (tRectangle){at, {wide, rect.coord.y + rect.size.h - at.y}});
            } else if ((pass == 1) && (i > 0)) {
                set_rgb_colour(kCurve);
                render_line(mainArea, last, at, CURVE_WIDTH);
            }
            last = at;
        }

        // An octave across, 12 dB up
        set_rgb_colour((tRgb){0.80, 0.80, 0.80});

        for (uint32_t i = 1; (pass == 0) && (i < 10); i++) {
            render_line(mainArea, place(rect, (double)i / 10.0, 0.0), place(rect, (double)i / 10.0, 1.0), 0.5);
        }

        for (uint32_t i = 1; (pass == 0) && (i < 7); i++) {
            render_line(mainArea, place(rect, 0.0, (double)i * 12.0 / 78.0), place(rect, 1.0, (double)i * 12.0 / 78.0), 0.5);
        }
    }

    draw_outline(rect, (tRgb){0.70, 0.70, 0.72});
}

// All 128 notes, C-1 on.
static void draw_keys(tRectangle rect) {
    double white = rect.size.w / 75.0;

    set_rgb_colour((tRgb)RGB_WHITE);
    render_rectangle_with_border(mainArea, rect);
    set_rgb_colour((tRgb)RGB_BLACK);

    for (uint32_t i = 1; i < 75; i++) {
        double x     = rect.coord.x + (white * (double)i);
        bool   sharp = ((i % 7) != 0) && ((i % 7) != 3);

        render_line(mainArea, (tCoord){x, rect.coord.y}, (tCoord){x, rect.coord.y + rect.size.h}, 0.5);

        if (sharp) {
            render_rectangle(mainArea, (tRectangle){{x - (white * 0.3), rect.coord.y}, {white * 0.6, rect.size.h * 0.6}});
        }
    }
}

static bool stacked(tRectangle rect) {
    return rect.size.h > rect.size.w;
}

static uint32_t choice_count(const tPanelDial * dial) {
    return (dial->nameCount > 0) ? dial->nameCount : synth_dial_max(dial);
}

static void choice_click_handler(tCoord coord, eClickPhase phase, void * userData) {
    tPanelDial * dial  = userData;

    if (phase != eClickPress) {
        return;
    }
    tRectangle   rect  = dial->rect;
    uint32_t     count = choice_count(dial);
    double       share = stacked(rect) ? ((coord.y - rect.coord.y) / rect.size.h) : ((coord.x - rect.coord.x) / rect.size.w);
    uint32_t     value = (uint32_t)fmin(fmax(share, 0.0) * (double)count, (double)(count - 1));

    if (value < synth_dial_max(dial)) {
        synth_set_panel_dial_value(dial, value);
        synthlib_request_redraw();
    }
}

// The length of the part that moves.
static double grip_length(const tArtItem * item, tRectangle rect, double scale) {
    return (item->type == eArtDrawbar) ? (rect.size.h * 0.26) : fmin(10.0 * scale, (stacked(rect) ? rect.size.h : rect.size.w) / 5.0);
}

// A slider or drawbar goes where the pointer is.
void panel_art_drag(tCoord coord) {
    if (gHeldPoint.item != NULL) {
        drag_point(coord);
        return;
    }
    const tArtItem * item  = gHeldFader;
    tPanelDial *     dial  = item->dial;
    tRectangle       rect  = dial->rect;
    double           grip  = grip_length(item, rect, gScale);
    double           share = stacked(rect) ? ((coord.y - rect.coord.y - (grip / 2.0)) / (rect.size.h - grip)) : ((coord.x - rect.coord.x - (grip / 2.0)) / (rect.size.w - grip));

    if ((item->type == eArtSlider) && stacked(rect)) {
        share = 1.0 - share;
    }
    uint32_t         value = (uint32_t)lround(fmin(fmax(share, 0.0), 1.0) * (double)(synth_dial_max(dial) - 1));

    if (value != get_panel_dial_value(dial)) {
        synth_set_panel_dial_value(dial, value);
        synthlib_request_redraw();
    }
}

bool panel_art_dragging(void) {
    return (gHeldFader != NULL) || (gHeldPoint.item != NULL);
}

void panel_art_release(void) {
    gHeldFader      = NULL;
    gHeldPoint.item = NULL;
}

static void fader_click_handler(tCoord coord, eClickPhase phase, void * userData) {
    if (phase == eClickPress) {
        gHeldFader = userData;
        panel_art_drag(coord);
    }
}

// One part to a value, side by side or stacked: its name in a box, or a dot for a name written beside it.
static void draw_choice(const tPanelDial * dial, bool dots, tRectangle rect, uint32_t value, double scale, bool disabled) {
    uint32_t count = choice_count(dial);

    for (uint32_t i = 0; i < count; i++) {
        bool       down = stacked(rect);
        tSize      size = down ? (tSize){
            rect.size.w, rect.size.h / (double)count
        }
                                                                                   : (tSize){
            rect.size.w / (double)count, rect.size.h
        };
        tRectangle at   = {{rect.coord.x + (down ? 0.0 : (size.w * (double)i)), rect.coord.y + (down ? (size.h * (double)i) : 0.0)}, size};
        bool       lit  = i == value;

        if (dots) {
            tCoord middle = {at.coord.x + (size.w / 2.0), at.coord.y + (size.h / 2.0)};
            double radius = fmin(fmin(size.w, size.h) / 2.0, 6.0 * scale);

            set_rgb_colour((tRgb){0.35, 0.35, 0.35});
            render_circle_part(mainArea, middle, radius, 24, 0, 24);
            set_rgb_colour((tRgb)RGB_WHITE);
            render_circle_part(mainArea, middle, radius * 0.8, 24, 0, 24);

            if (lit) {
                set_rgb_colour(disabled ? kDim : dial->colour);
                render_circle_part(mainArea, middle, radius * 0.5, 24, 0, 24);
            }
        } else {
            set_rgb_colour(lit ? (tRgb){0.35, 0.35, 0.35}
                                                          : (tRgb){0.85, 0.85, 0.85});
            render_rectangle(mainArea, (tRectangle){at.coord, {size.w - scale, size.h - (down ? scale : 0.0)}});
            draw_text(at, fmin(size.h, 11.0 * scale), 0.5, lit ? (tRgb)RGB_WHITE : (disabled ? kDim : (tRgb)RGB_BLACK), (i < dial->nameCount) ? dial->names[i] : "-");
        }
    }
}

// Pulled down for more, with the numbers it has uncovered above it.
static void draw_drawbar(const tArtItem * item, tRectangle rect, uint32_t value, double scale) {
    uint32_t top  = synth_dial_max(item->dial) - 1;
    double   grip = grip_length(item, rect, scale);
    double   step = (rect.size.h - grip) / (double)((top > 0) ? top : 1);
    double   down = step * (double)value;
    char     text[8];

    set_rgb_colour((tRgb){0.12, 0.12, 0.12});
    render_rectangle(mainArea, (tRectangle){{rect.coord.x + (rect.size.w * 0.25), rect.coord.y}, {rect.size.w * 0.5, down + (grip / 2.0)}});

    for (uint32_t i = 0; i < value; i++) {
        snprintf(text, sizeof(text), "%u", (unsigned)(value - i));
        draw_text((tRectangle){{rect.coord.x + (rect.size.w * 0.25), rect.coord.y + (step * (double)i)}, {rect.size.w * 0.5, step}}, fmin(step, 10.0 * scale), 0.5, (tRgb)RGB_WHITE, text);
    }

    render_panel_shaded(mainArea, (tRectangle){{rect.coord.x + (rect.size.w * 0.12), rect.coord.y + down}, {rect.size.w * 0.76, grip}}, item->colour);
}

static void draw_switch(tRgb colour, tRectangle rect, bool on, double scale) {
    double     side = fmin(fmin(rect.size.w, rect.size.h), 13.0 * scale);
    tRectangle box  = {{rect.coord.x + ((rect.size.w - side) / 2.0), rect.coord.y + ((rect.size.h - side) / 2.0)}, {side, side}};

    set_rgb_colour((tRgb)RGB_WHITE);
    render_rectangle_with_border(mainArea, box);

    if (on) {
        set_rgb_colour(colour);
        render_rectangle(mainArea, (tRectangle){{box.coord.x + (side * 0.22), box.coord.y + (side * 0.22)}, {side * 0.56, side * 0.56}});
    }
}

static void draw_fader(const tArtItem * item, tRectangle rect, double share, tRgb colour, double scale) {
    bool   upright = stacked(rect);
    double grip    = grip_length(item, rect, scale);

    set_rgb_colour((tRgb){0.85, 0.85, 0.85});
    render_rectangle(mainArea, rect);
    set_rgb_colour(colour);
    render_rectangle(mainArea, upright ? (tRectangle){{rect.coord.x, rect.coord.y + ((rect.size.h - grip) * (1.0 - share))}, {rect.size.w, grip}}
                                       : (tRectangle){{rect.coord.x + ((rect.size.w - grip) * share), rect.coord.y}, {grip, rect.size.h}});
}

static void draw_plain(const tArtItem * item, tRectangle rect) {
    switch (item->type) {
        case eArtFill:
            set_rgb_colour(item->colour);
            render_rectangle(mainArea, rect);
            break;

        case eArtFrame:
        case eArtLine:
        {
            tCoord a = rect.coord;
            tCoord c = {rect.coord.x + rect.size.w, rect.coord.y + rect.size.h};

            set_rgb_colour(item->colour);

            if (item->type == eArtLine) {
                render_line(mainArea, a, (rect.size.w > rect.size.h) ? (tCoord){c.x, a.y}
                                                                                          : (tCoord){a.x, c.y}, 1.0);
                break;
            }
            draw_outline(rect, item->colour);
            break;
        }

        case eArtKeys:
            draw_keys(rect);
            break;

        case eArtEnvelope:
            draw_envelope(item, rect);
            break;

        case eArtLfo:
            draw_lfo(item, rect);
            break;

        case eArtTrack:
            draw_track(item, rect);
            break;

        case eArtSlope:
            draw_slope(item, rect);
            break;

        case eArtResponse:
            draw_response(item, rect);
            break;

        default:
            break;
    }
}

// Its text in a box: a list's with an arrow, a number's with a bar as long as its place in the range.
static void draw_value(tPanelConfig * config, const tPanelDial * dial, tRectangle rect, uint32_t value, double scale, bool disabled) {
    char   text[64];
    bool   list  = (dial->nameCount > 2) && (rect.size.w > (40.0 * scale));
    double arrow = list ? (5.0 * scale) : 0.0;
    double share = dial_share(dial);

    set_rgb_colour(disabled ? (tRgb){0.93, 0.93, 0.93}
                                         : (tRgb){0.85, 0.85, 0.85});
    render_rectangle(mainArea, rect);

    if ((dial->nameCount == 0) && !disabled) {
        double from = (dial->storageOffset < 0) ? 0.5 : 0.0;

        set_rgb_colour((tRgb){0.45, 0.58, 0.80});
        render_rectangle(mainArea, (tRectangle){{rect.coord.x + (rect.size.w * fmin(from, share)), rect.coord.y + rect.size.h - (1.5 * scale)}, {rect.size.w * fabs(share - from), 1.5 * scale}});
    }

    if (list) {
        set_rgb_colour(disabled ? kDim : (tRgb){0.40, 0.40, 0.40});
        render_triangle(mainArea, (tTriangle){{rect.coord.x + rect.size.w - (arrow * 1.5), rect.coord.y + ((rect.size.h - (arrow * 0.6)) / 2.0)}, {arrow, 0.0}, {arrow / 2.0, arrow * 0.6}});
    }
    panel_dial_value_text(config, dial, value, text, sizeof(text));
    draw_text((tRectangle){{rect.coord.x + (2.0 * scale), rect.coord.y}, {rect.size.w - (4.0 * scale) - (arrow * 1.5), rect.size.h}}, fmin(rect.size.h, 11.0 * scale), 0.5, disabled ? kDim : (tRgb)RGB_BLACK, text);
}

static void draw_item(tPanelConfig * config, const tArtItem * item, tRectangle rect, double scale) {
    tPanelDial * dial     = item->dial;

    if (item->type == eArtText) {
        draw_text(rect, fmin(rect.size.h, 11.0 * scale), item->align, item->colour, item->text);
        return;
    }

    if (dial == NULL) {
        draw_plain(item, rect);
        return;
    }
    uint32_t     value    = get_panel_dial_value(dial);
    bool         disabled = panel_dial_is_disabled(dial, config);
    bool         choice   = (item->type == eArtSegments) || (item->type == eArtRadio);

    switch (item->type) {
        case eArtKnob:
            render_dial(mainArea, rect, value, synth_dial_max(dial), 0, disabled ? kDim : dial->colour);
            break;

        case eArtSwitch:
            draw_switch(disabled ? kDim : dial->colour, rect, value != 0, scale);
            break;

        case eArtSlider:
            draw_fader(item, rect, dial_share(dial), disabled ? kDim : (tRgb)RGB_BLACK, scale);
            break;

        case eArtDrawbar:
            draw_drawbar(item, rect, value, scale);
            break;

        case eArtSegments:
        case eArtRadio:
            draw_choice(dial, item->type == eArtRadio, rect, value, scale, disabled);
            break;

        default:
            draw_value(config, dial, rect, value, scale, disabled);
            break;
    }
    dial->rect = rect;
    panel_help_tip(rect, config, NULL, dial, value);

    if (!disabled && !dial->readOnly) {
        if ((item->type == eArtSlider) || (item->type == eArtDrawbar)) {
            register_click_region(rect, eClickLayerPanel, fader_click_handler, (void *)item);
        } else {
            register_click_region(rect, eClickLayerPanel, choice ? choice_click_handler : panel_dial_press_click_handler, dial);
        }
    }
}

void panel_art_render(tPanelConfig * config, const tPanelArtPage * page, tRectangle area) {
    double width  = 0.0;
    double height = 0.0;

    // One scale for every page, the one the largest needs, so text and dials are the same size on all of them
    for (uint32_t i = 0; i < gArtPageCount; i++) {
        width  = fmax(width, gArtPages[i].width);
        height = fmax(height, gArtPages[i].height);
    }

    double scale  = fmin(area.size.w / width, area.size.h / height);
    double left   = area.coord.x + ((area.size.w - (page->width * scale)) / 2.0);

    if (scale <= 0.0) {
        return;
    }
    gScale = scale;

    for (uint32_t i = 0; i < page->itemCount; i++) {
        const tArtItem * item = &page->items[i];

        if (item_holds(item)) {
            draw_item(config, item, (tRectangle){{left + (item->rect.coord.x * scale), area.coord.y + (item->rect.coord.y * scale)}, {item->rect.size.w * scale, item->rect.size.h * scale}}, scale);
        }
    }
}

#ifdef __cplusplus
}
#endif
