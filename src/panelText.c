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
// Notes: Docs/code-notes/panelConfig.h.md §87 - "text" in a layout.

#define GL_SILENCE_DEPRECATION    1
#include <GLFW/glfw3.h>

#include <stdio.h>
#include <string.h>

#include "defs.h"
#include "synthlibDefs.h"
#include "types.h"
#include "tooltip.h"
#include "utilsGraphics.h"
#include "geometry.h"
#include "synthlibHost.h"
#include "synthlibGlobals.h"
#include "alertDialog.h"
#include "globalVars.h"
#include "panelConfig.h"
#include "synthGraphics.h"
#include "synthComms.h"
#include "objectStore.h"
#include "panelText.h"

#define TEXT_H     12.0
#define LINE_H     17.0
#define LABEL_H    18.0
#define INSET      5.0

static struct {
    tPanelSection * section;         // whose field is being typed in, NULL = none
    int32_t         block;
    int32_t         offset;          // where its words were when that began
    char            text[PANEL_MAX_TEXT + 1];
    uint32_t        cursor;
    tRectangle      done;
    tRectangle      cancel;
} gEdit;

typedef struct {
    uint32_t from;
    uint32_t length;
} tLine;

static int32_t text_offset(const tPanelSection * section) {
    return section->text.offset + synth_section_delta(section);
}

static bool editing(const tPanelSection * section) {
    return (gEdit.section == section) && (gEdit.offset == text_offset(section));
}

// False before the dump has come
static bool read_text(const tPanelSection * section, char * out) {
    int32_t block = synth_shown_block(section);
    int32_t at    = text_offset(section);

    if (synth_dump_byte(block, at) < 0) {
        out[0] = '\0';
        return false;
    }

    for (uint32_t i = 0; i < section->text.length; i++) {
        int32_t c = synth_dump_byte(block, at + (int32_t)i);

        out[i]     = (char)((c == '\n') ? '\n' : (c <= 0) ? 0 : ((c >= 0x20) && (c < 0x7F)) ? c : '?');
        out[i + 1] = '\0';

        if (c <= 0) {
            break;
        }
    }

    return true;
}

static double width_of(const char * text, uint32_t length) {
    char piece[PANEL_MAX_TEXT + 1];

    snprintf(piece, sizeof(piece), "%.*s", (int)length, text);
    return get_text_width(piece, TEXT_H, eNoCache);
}

// Where the lines break: at a space where there is one, and after a new line. At least one line.
static uint32_t break_lines(const char * text, double width, tLine * lines, uint32_t most) {
    uint32_t count  = 0;
    uint32_t from   = 0;
    uint32_t length = (uint32_t)strlen(text);

    while (count < most) {
        uint32_t n     = 0;
        uint32_t space = 0;

        while ((from + n < length) && (text[from + n] != '\n') && (width_of(text + from, n + 1) <= width)) {
            space = (text[from + n] == ' ') ? n + 1 : space;
            n++;
        }
        bool     ends  = (from + n >= length) || (text[from + n] == '\n');

        n                     = (!ends && (space > 0)) ? space : (n > 0) || ends ? n : 1;
        lines[count].from     = from;
        lines[count++].length = n;
        from                 += n + (((from + n < length) && (text[from + n] == '\n')) ? 1 : 0);

        if (from >= length) {
            break;
        }
    }
    return count;
}

static void end_edit(bool keep) {
    tPanelSection *      section = gEdit.section;
    const tStoreObject * object  = section ? object_store_of_block(gEdit.block) : NULL;
    char                 was[PANEL_MAX_TEXT + 1];

    gEdit.section = NULL;
    synthlib_request_redraw();

    if (!keep || !section || (gEdit.offset != text_offset(section)) || !read_text(section, was) || (strcmp(was, gEdit.text) == 0)) {
        return;
    }

    if (!object || !object_store_write(object, (uint32_t)gEdit.offset, section->text.length, gEdit.text)) {
        show_alert(section->text.label, "The instrument is still busy with the last change. Please try again in a moment.");
    }
}

static void draw_edit_button(tRectangle * rect, double x, double y, const char * label, tRgb colour) {
    *rect = (tRectangle){{
                             x, y
                         }, {
                             get_text_width(label, TEXT_H, eNoCache), TEXT_H
                         }
    };
    draw_button(mainArea, *rect, label, colour);
}

void panel_text_render(tArea area, tPanelSection * section, tCoord origin, double colWidth, double rowHeight) {
    char       text[PANEL_MAX_TEXT + 1];
    tLine      lines[PANEL_MAX_TEXT + 1];
    bool       known  = read_text(section, text);
    bool       typing = editing(section);
    double     x      = origin.x + (section->text.col * colWidth);
    double     y      = origin.y + (section->text.row * rowHeight);
    tRectangle box    = {{x, y + LABEL_H}, {section->text.columns * colWidth, (section->text.lines * LINE_H) + (2.0 * INSET)}};
    uint32_t   first  = 0;
    uint32_t   count  = 0;

    if ((gEdit.section == section) && !typing) {
        gEdit.section = NULL;    // another slot shows now
    }

    if (typing) {
        snprintf(text, sizeof(text), "%s", gEdit.text);
    }
    set_rgb_colour((tRgb)RGB_GREY_7);
    render_text(area, (tRectangle){{x, y}, {BLANK_SIZE, TEXT_H}}, section->text.label);
    set_rgb_colour(typing ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_7);
    render_rectangle_with_border(area, box);
    section->text.box = box;

    if (tooltip_wanted(box)) {
        char tip[PANEL_LABEL_LEN + 96];

        snprintf(tip, sizeof(tip), "%s\nYour own words, kept in the instrument with the rest. Click to write here.", section->text.label);
        tooltip_at(box, tip);
    }

    if (!known) {
        return;
    }
    count             = break_lines(text, box.size.w - (2.0 * INSET), lines, PANEL_MAX_TEXT + 1);

    if (typing) {
        uint32_t at = 0;

        while ((at + 1 < count) && (gEdit.cursor >= lines[at + 1].from)) {
            at++;
        }
        first = (at >= section->text.lines) ? at + 1 - section->text.lines : 0;
        double   cx = box.coord.x + INSET + width_of(text + lines[at].from, gEdit.cursor - lines[at].from);
        double   cy = box.coord.y + INSET + ((at - first) * LINE_H);

        set_rgb_colour((tRgb)RGB_BLACK);
        render_line(area, (tCoord){cx, cy - 1.0}, (tCoord){cx, cy + TEXT_H + 2.0}, 1.0);
        draw_edit_button(&gEdit.done, box.coord.x + box.size.w + 16.0, box.coord.y + 4.0, "Done", (tRgb)RGB_GREEN_ON);
        draw_edit_button(&gEdit.cancel, gEdit.done.coord.x + gEdit.done.size.w + 16.0, box.coord.y + 4.0, "Cancel", (tRgb)RGB_BACKGROUND_GREY);
        tooltip_at(draw_button_bounds(gEdit.done), "Done\nKeeps what you have written and sends it to the instrument.");
        tooltip_at(draw_button_bounds(gEdit.cancel), "Cancel\nLeaves the text as it was.");
    }
    set_rgb_colour((tRgb)RGB_BLACK);

    for (uint32_t i = first; (i < count) && (i < first + section->text.lines); i++) {
        char piece[PANEL_MAX_TEXT + 1];

        snprintf(piece, sizeof(piece), "%.*s", (int)lines[i].length, text + lines[i].from);
        render_text(area, (tRectangle){{box.coord.x + INSET, box.coord.y + INSET + ((i - first) * LINE_H)}, {BLANK_SIZE, TEXT_H}}, piece);
    }

    if (!typing && (text[0] == '\0')) {
        set_rgb_colour((tRgb)RGB_GREY_5);
        render_text(area, (tRectangle){{box.coord.x + INSET, box.coord.y + INSET}, {BLANK_SIZE, TEXT_H}}, "Click to write here");
    }
}

static void place_cursor(const tPanelSection * section, tCoord at) {
    tLine    lines[PANEL_MAX_TEXT + 1];
    double   across = at.x - section->text.box.coord.x - INSET;
    int32_t  row    = (int32_t)((at.y - section->text.box.coord.y - INSET) / LINE_H);
    uint32_t count  = break_lines(gEdit.text, section->text.box.size.w - (2.0 * INSET), lines, PANEL_MAX_TEXT + 1);
    uint32_t line   = (row < 0) ? 0 : ((uint32_t)row < count) ? (uint32_t)row : count - 1;
    uint32_t n      = 0;

    while ((n < lines[line].length) && (width_of(gEdit.text + lines[line].from, n + 1) <= across + 3.0)) {
        n++;
    }
    gEdit.cursor = lines[line].from + n;
}

bool panel_text_press(tPanelSection ** sections, uint32_t count, tCoord at) {
    if (gEdit.section && within_rectangle(at, draw_button_bounds(gEdit.done))) {
        end_edit(true);
        return true;
    }

    if (gEdit.section && within_rectangle(at, draw_button_bounds(gEdit.cancel))) {
        end_edit(false);
        return true;
    }

    for (uint32_t s = 0; s < count; s++) {
        tPanelSection * section = sections[s];

        if (!section->text.present || !within_rectangle(at, section->text.box)) {
            continue;
        }

        if (!editing(section)) {
            char text[PANEL_MAX_TEXT + 1];

            end_edit(true);

            if (!gDevice.connected || !read_text(section, text)) {
                return true;
            }
            snprintf(gEdit.text, sizeof(gEdit.text), "%s", text);
            gEdit.section = section;
            gEdit.block   = synth_shown_block(section);
            gEdit.offset  = text_offset(section);
        }
        place_cursor(section, at);
        synthlib_request_redraw();
        return true;
    }

    end_edit(true);    // a click elsewhere keeps what was typed, as with a name
    return false;
}

bool panel_text_key(int key, int action) {
    uint32_t length = (uint32_t)strlen(gEdit.text);

    if (!gEdit.section) {
        return false;
    }

    if ((action != GLFW_PRESS) && (action != GLFW_REPEAT)) {
        return true;
    }

    if ((key == GLFW_KEY_ENTER) || (key == GLFW_KEY_KP_ENTER)) {
        end_edit(true);
    } else if (key == GLFW_KEY_ESCAPE) {
        end_edit(false);
    } else if ((key == GLFW_KEY_BACKSPACE) && (gEdit.cursor > 0)) {
        memmove(&gEdit.text[gEdit.cursor - 1], &gEdit.text[gEdit.cursor], length - gEdit.cursor + 1);
        gEdit.cursor--;
    } else if ((key == GLFW_KEY_DELETE) && (gEdit.cursor < length)) {
        memmove(&gEdit.text[gEdit.cursor], &gEdit.text[gEdit.cursor + 1], length - gEdit.cursor);
    } else if ((key == GLFW_KEY_LEFT) && (gEdit.cursor > 0)) {
        gEdit.cursor--;
    } else if ((key == GLFW_KEY_RIGHT) && (gEdit.cursor < length)) {
        gEdit.cursor++;
    } else if (key == GLFW_KEY_HOME) {
        gEdit.cursor = 0;
    } else if (key == GLFW_KEY_END) {
        gEdit.cursor = length;
    }
    synthlib_request_redraw();
    return true;
}

bool panel_text_char(unsigned int codepoint) {
    uint32_t length = (uint32_t)strlen(gEdit.text);

    if (!gEdit.section) {
        return false;
    }

    if ((codepoint >= 0x20) && (codepoint < 0x7F) && (length < gEdit.section->text.length)) {
        memmove(&gEdit.text[gEdit.cursor + 1], &gEdit.text[gEdit.cursor], length - gEdit.cursor + 1);
        gEdit.text[gEdit.cursor++] = (char)codepoint;
        synthlib_request_redraw();
    }
    return true;
}

void panel_text_forget(void) {
    gEdit.section = NULL;
}
