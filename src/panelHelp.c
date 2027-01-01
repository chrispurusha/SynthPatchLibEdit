/*
 * SynthPatchLibEdit - what each control does, for its tooltip.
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

// Notes: Docs/code-notes/panelHelp.md - "// notes §k" refers there.

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "panelHelp.h"
#include "controlHelp.h"
#include "synthGraphics.h"
#include "tooltip.h"

#define PLACES_MOST    (PANEL_PAGE_LEVELS + 4)

// notes §2: the names a dial goes by the words of, nearest first
typedef struct {
    char     name[PLACES_MOST][PANEL_PAGE_LEN];
    uint32_t count;
} tPlaces;

// notes §3: for an instrument rather than a plug-in, and what most of them have
// *INDENT-OFF*
static const tSynthLibHelp kHardware[] = {
    {"MIX*|LEVELS",                  "Ext|External|Ext In|Audio In", "How much of the sound coming into the instrument is mixed in."},
    {"*LFO*",                        "Sync|Clock|Tempo|BPM Sync|Clock Sync|LFO Sync|Tempo Sync|MIDI Sync", "Keeps it in step with the tempo instead of running at its own speed."},
    {"*LFO*",                        "Cutoff|Cutoff #", "How far this LFO opens and closes the filter. Below zero moves it the other way."},
    {"*ENV*|*EG*|*ENVELOPE*",        "BPM Sync|Sync|Tempo Sync", "On counts its times in beats of the tempo instead of in seconds."},
    {"*ARP*",                        "On|Arp|Active|Run|Arpeggiator", "Plays the keys you hold one after another."},
    {"*SEQ*",                        "Run|On|Play", "Starts the sequencer."},
    {"*delay*|*echo*",               "Sync|Tempo|Clock|Tempo Sync|BPM Sync|BPM", "Counts the time in beats of the tempo instead of in seconds."},
    {"*TEMPO*|*CONTROL*|*CLOCK*|*ARP*", "Tempo|BPM", "The speed in beats a minute, for when no MIDI clock comes in."},
    {NULL,                           "Category", "The kind of sound it is filed under. It does not change the sound."},
    {NULL,                           "*Mod Src|*Mod# Src|*Mod # Src", "Chooses what moves the setting it is named after: an envelope, an LFO, a wheel or the keyboard. The Int of the same name says how far."},
    {NULL,                           "*Mod Int|*Mod# Int|*Mod # Int", "How far the source chosen for it moves the setting it is named after. Below zero moves it the other way."},
    {NULL,                           "Source|* Source|Src|* Src", "Chooses what does the moving: an envelope, an LFO, a wheel, the keyboard."},
};
// *INDENT-ON*

static void add_place(tPlaces * places, const char * name, size_t length) {
    if ((length > 0) && (places->count < PLACES_MOST)) {
        snprintf(places->name[places->count++], PANEL_PAGE_LEN, "%.*s", (int)length, name);
    }
}

// Its own, or the one above it on the page that it goes on from
static const char * title_of(const tPanelConfig * config, const tPanelSection * section) {
    const tPanelSection * s = section;

    while ((s->title[0] == '\0') && (s > config->sections) && (strcmp(s[-1].page, section->page) == 0)) {
        s--;
    }
    return s->title;
}

static const char * column_of(const tPanelConfig * config, const tPanelSection * section, const tPanelDial * dial) {
    for (uint32_t i = 0; (dial->gridCol >= 0.0) && (i < config->columnLabelCount); i++) {
        if ((config->columnLabels[i].col == (int32_t)dial->gridCol) && (strcmp(config->columnLabels[i].page, section->page) == 0)) {
            return config->columnLabels[i].label;
        }
    }

    return "";
}

static const char * page_end(const tPanelSection * section) {
    const char * last = strrchr(section->page, PANEL_PAGE_SEPARATOR);

    return (last != NULL) ? (last + 1) : section->page;
}

static void find_places(const tPanelConfig * config, const tPanelSection * section, const tPanelDial * dial, tPlaces * out) {
    const char * title  = title_of(config, section);
    const char * column = column_of(config, section, dial);
    char         path[PANEL_PAGE_LEN];

    out->count = 0;
    add_place(out, title, strlen(title));
    add_place(out, column, strlen(column));

    for (const char * end = section->page + strlen(section->page); end > section->page;) {    // the page's names, last first
        const char * from = end;

        while ((from > section->page) && (from[-1] != PANEL_PAGE_SEPARATOR)) {
            from--;
        }
        add_place(out, from, (size_t)(end - from));
        end = (from > section->page) ? (from - 1) : from;
    }

    snprintf(path, sizeof(path), "%s", section->page);

    for (char * p = path; *p != '\0'; p++) {
        *p = (*p == PANEL_PAGE_SEPARATOR) ? '/' : *p;
    }

    add_place(out, path, strlen(path));
    add_place(out, section->section, strlen(section->section));
}

// notes §2: one for its place before one for any, each in the file's order
static const tSynthLibHelp * own_row(const tPanelConfig * config, const tPlaces * places, const char * label) {
    for (uint32_t i = 0; i < config->helpCount; i++) {
        const tSynthLibHelp * h = &config->help[i];

        for (uint32_t p = 0; (h->section != NULL) && (p < places->count); p++) {
            if (synthlib_help_matches(h->section, places->name[p]) && synthlib_help_matches(h->label, label)) {
                return h;
            }
        }
    }

    for (uint32_t i = 0; i < config->helpCount; i++) {
        if ((config->help[i].section == NULL) && synthlib_help_matches(config->help[i].label, label)) {
            return &config->help[i];
        }
    }

    return NULL;
}

static const char * words(const tPanelConfig * config, const tPlaces * places, const char * label) {
    const tSynthLibHelp * own  = own_row(config, places, label);
    const char *          help = NULL;

    if (own != NULL) {
        return own->help;
    }

    for (uint32_t p = 0; (help == NULL) && (p < places->count); p++) {
        help = synthlib_help_find(kHardware, sizeof(kHardware) / sizeof(kHardware[0]), NULL, places->name[p], label);
    }

    return help;
}

const char * panel_help_find(const tPanelConfig * config, const tPanelSection * section, const tPanelDial * dial) {
    tPlaces places;

    find_places(config, section, dial, &places);
    return words(config, &places, dial->label);
}

const char * panel_help_own(const tPanelConfig * config, const char * where, const char * name) {
    tPlaces               places = {.count = 0};

    add_place(&places, where, strlen(where));
    const tSynthLibHelp * own    = own_row(config, &places, name);

    return (own != NULL) ? own->help : NULL;
}

const char * panel_help_words(const tPanelConfig * config, const char * where, const char * name) {
    tPlaces places = {.count = 0};

    add_place(&places, where, strlen(where));
    return words(config, &places, name);
}

const char * panel_help_button(const tPanelConfig * config, const char * legend) {
    const char * help = panel_help_words(config, "PANEL", legend);

    return (help != NULL) ? help : synthlib_help_button(legend);
}

static const char * how_to_use(const tPanelDial * dial) {
    return panel_dial_is_binary(dial) ? "Click to switch." : panel_dial_needs_value_menu(dial) ? "Click to choose." : "Drag to turn.";
}

void panel_help_tip(tRectangle area, tPanelConfig * config, const tPanelSection * section, const tPanelDial * dial, uint32_t value) {
    char                  text[480], shown[64];

    if (!tooltip_wanted(area)) {
        return;
    }
    const tPanelSection * in    = (section != NULL) ? section : panel_section_of_dial(config, dial);

    if (in == NULL) {
        return;
    }
    const char *          help  = panel_help_find(config, in, dial);
    const char *          place = title_of(config, in);

    if (place[0] == '\0') {
        place = column_of(config, in, dial);
    }

    if (place[0] == '\0') {
        place = page_end(in);
    }
    panel_dial_value_text(config, dial, value, shown, sizeof(shown));

    if ((dial->display != dialDisplayNames) && (strstr(shown, " (") != NULL)) {
        *strstr(shown, " (") = '\0';   // the value alone, not what goes to the synth for it
    }

    if (help == NULL) {
        help = dial->readOnly ? "Shown as the instrument has it." : how_to_use(dial);
    }
    snprintf(text, sizeof(text), "%c%s%s%s: %s\n%s%s", toupper((unsigned char)place[0]), (place[0] != '\0') ? (place + 1) : "", (place[0] != '\0') ? " / " : "", dial->label, shown, help,
             dial->readOnly ? " It cannot be set from here." : (panel_dial_is_disabled(dial, config) ? " Not in use with the settings as they are." : ""));
    tooltip_at(area, text);
}
