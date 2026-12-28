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
// Notes: Docs/code-notes/fileServer.md - "// notes §k" refers there.

#define GL_SILENCE_DEPRECATION    1
#include <GLFW/glfw3.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "defs.h"
#include "synthlibDefs.h"
#include "types.h"
#include "utilsGraphics.h"
#include "geometry.h"
#include "synthlibHost.h"
#include "synthlibGlobals.h"
#include "alertDialog.h"
#include "fileBrowser.h"
#include "prefs.h"
#include "globalVars.h"
#include "panelConfig.h"
#include "synthGraphics.h"
#include "graphics.h"
#include "fileServer.h"
#include "fileServerWindow.h"
#include "loginStore.h"

#define LAYER           (SYNTHLIB_POPUP_LAYER_BROWSERS - 50)      // the file browser and the alerts open in front of it
#define ROWS            16
#define PANEL_W         760.0
#define TITLE_H         26.0
#define PAD             10.0
#define TEXT_H          STANDARD_TEXT_HEIGHT
#define ROW_H           (TEXT_H + 6.0)
#define FIELD_H         (TEXT_H + 6.0)
#define TICK_W          20.0
#define DATE_W          110.0
#define SIZE_W          90.0
#define DOUBLE_CLICK    0.4
#define FIELD_MAX       256

typedef enum {
    eFieldNone = 0,
    eFieldAddress,
    eFieldUser,
    eFieldPassword,
    eFieldName,
    eFieldCount
} eField;

// Everything that can be pressed, rows of the list apart
typedef enum {
    eThingNone = 0,
    eThingAddress,
    eThingUser,
    eThingPassword,
    eThingName,
    eThingConnect,
    eThingRemember,
    eThingUp,
    eThingRefresh,
    eThingSendFile,
    eThingSendFolder,
    eThingMultisample,
    eThingFetch,
    eThingNewFolder,
    eThingRename,
    eThingDelete,
    eThingCloseButton,
    eThingStop,
    eThingOk,
    eThingCancel,
    eThingMiddleC,
    eThingCloseBox,
    eThingRow,
    eThingCount
} eThing;

typedef enum {
    eNamingNothing = 0,
    eNamingFolder,
    eNamingRename,
    eNamingMultisample
} eNaming;

static struct {
    bool         active;
    tRectangle   panel;
    char         text[eFieldCount][FIELD_MAX];
    uint32_t     cursor[eFieldCount];
    eField       focus;
    bool         remember;
    bool         kept;                        // the system keeps a password for this address and name
    tServerState state;
    uint32_t     serial;
    tFtpEntry *  entries;
    bool *       ticked;
    uint32_t     count;
    double       scroll;
    eThing       pressed, hover;
    uint32_t     pressedRow;
    uint32_t     clickedRow;
    double       clickedAt;
    eNaming      naming;
    char         subject[FTP_PATH_LEN];       // what is being named: an entry, or a path on this computer
    bool         fromFolder;                  // the multisample comes from a folder of WAV files
    bool         middleCIsC3;
    char         sending[FTP_PATH_LEN];       // waits for the yes to replace
} gWin = {.clickedRow = UINT32_MAX};

// ── What the layout says ──────────────────────────────────────────────────────

static const tFileServer * described(void) {
    return &synth_panel_config()->fileServer;
}

static const char * pref_key(const char * what) {
    static char key[PANEL_LABEL_LEN + 32];

    snprintf(key, sizeof(key), "fileServer.%s.%s", synth_panel_config()->deviceName, what);

    for (char * c = key; *c != '\0'; c++) {
        *c = ((*c == ' ') || (*c == '=')) ? '_' : *c;
    }

    return key;
}

// ── The list ──────────────────────────────────────────────────────────────────

static uint32_t ticked_count(void) {
    uint32_t n = 0;

    for (uint32_t i = 0; i < gWin.count; i++) {
        n += gWin.ticked[i] ? 1 : 0;
    }

    return n;
}

static bool ticked_protected(void) {
    for (uint32_t i = 0; i < gWin.count; i++) {
        char path[FTP_PATH_LEN + FTP_NAME_LEN + 2];

        snprintf(path, sizeof(path), "%s/%s", gWin.state.folder, gWin.entries[i].name);

        if (gWin.ticked[i] && file_server_protected(path)) {
            return true;
        }
    }

    return false;
}

static uint32_t first_ticked(void) {
    for (uint32_t i = 0; i < gWin.count; i++) {
        if (gWin.ticked[i]) {
            return i;
        }
    }

    return UINT32_MAX;
}

static void look_for_kept(void) {
    gWin.kept = login_store_keeps() && login_store_has(gWin.text[eFieldAddress], gWin.text[eFieldUser]);
}

static void take_state(void) {
    bool wasBusy = gWin.state.busy;

    file_server_state(&gWin.state);

    if (gWin.state.serial != gWin.serial) {
        free(gWin.entries);
        free(gWin.ticked);
        gWin.serial     = gWin.state.serial;
        gWin.entries    = file_server_entries(&gWin.count);
        gWin.ticked     = calloc(gWin.count + 1, sizeof(bool));
        gWin.count      = (gWin.ticked != NULL) ? gWin.count : 0;
        gWin.scroll     = 0.0;
        gWin.clickedRow = UINT32_MAX;
    }

    if (wasBusy && !gWin.state.busy) {
        look_for_kept();

        if (gWin.state.connected && (gWin.text[eFieldPassword][0] != '\0')) {   // it has done its work
            memset(gWin.text[eFieldPassword], 0, FIELD_MAX);
            gWin.cursor[eFieldPassword] = 0;
        }

        if (gWin.state.connected && (gWin.text[eFieldUser][0] == '\0')) {
            snprintf(gWin.text[eFieldUser], FIELD_MAX, "%s", gWin.state.user);
            gWin.cursor[eFieldUser] = (uint32_t)strlen(gWin.text[eFieldUser]);
        }
    }
}

static void changed_on_worker(void) {
    synthlib_request_redraw();
    wake_glfw();
}

// ── Places ────────────────────────────────────────────────────────────────────

static double panel_height(void) {
    return TITLE_H + PAD + FIELD_H + PAD + ROW_H + PAD + ROW_H + PAD + ((ROWS + 1) * ROW_H) + PAD + FIELD_H + PAD + (TEXT_H + 4.0) + PAD + (TEXT_H + 4.0) + PAD;
}

static double fields_y(void) {
    return gWin.panel.coord.y + TITLE_H + PAD;
}

static double remember_y(void) {
    return fields_y() + FIELD_H + PAD;
}

static double folder_y(void) {
    return remember_y() + ROW_H + PAD;
}

static double heading_y(void) {
    return folder_y() + ROW_H + PAD;
}

static double status_y(void) {
    return heading_y() + ((ROWS + 1) * ROW_H) + PAD;
}

static double buttons_y(void) {
    return status_y() + FIELD_H + PAD;
}

static double hint_y(void) {
    return buttons_y() + TEXT_H + 4.0 + PAD;
}

static tRectangle list_rect(void) {
    return (tRectangle){{
                            gWin.panel.coord.x + PAD, heading_y() + ROW_H
                        }, {
                            PANEL_W - (2.0 * PAD), ROWS * ROW_H
                        }
    };
}

static uint32_t first_row(void) {
    double limit = (double)gWin.count - ROWS;
    double at    = fmax(0.0, fmin(gWin.scroll, limit));

    return (uint32_t)floor(at);
}

typedef struct {
    eThing       thing;
    const char * label;
    const char * hint;
} tRowButton;

static const tRowButton kRow[] = {
    {eThingSendFile,    "Send File...",        "Copies one file from this computer into the open folder"                          },
    {eThingSendFolder,  "Send Folder...",      "Copies a folder and everything in it into the open folder"                        },
    {eThingMultisample, "Make Multisample...", "Turns a folder of WAV files, or an SFZ or E4B file, into one the instrument loads"},
    {eThingFetch,       "Fetch...",            "Copies what is ticked to this computer. Nothing here is written over"             },
    {eThingNewFolder,   "New Folder",          "Makes a folder in the open one"                                                   },
    {eThingRename,      "Rename",              "Gives the ticked file or folder another name"                                     },
    {eThingDelete,      "Delete",              "Deletes what is ticked from the instrument, after asking"                         },
    {eThingRefresh,     "Refresh",             "Reads the open folder again"                                                      },
    {eThingCloseButton, "Close",               "Closes this window. A transfer going on is finished"                              },
};

#define ROW_BUTTONS    ((uint32_t)(sizeof(kRow) / sizeof(kRow[0])))

static double row_width(uint32_t i) {
    return get_text_width(kRow[i].label, TEXT_H, eNoCache) + 1.0;
}

static tRectangle place_of(eThing thing) {
    double x = gWin.panel.coord.x + PAD;
    double r = gWin.panel.coord.x + PANEL_W - PAD;

    for (uint32_t i = 0; i < ROW_BUTTONS; i++) {
        if (kRow[i].thing == thing) {
            double at = x + 2.0;

            for (uint32_t k = 0; k < i; k++) {
                at += row_width(k) + 14.0;
            }

            return (tRectangle){{
                                    (thing == eThingCloseButton) ? (r - row_width(i) - 2.0) : at, buttons_y() + 2.0
                                }, {
                                    row_width(i), TEXT_H
                                }
            };
        }
    }

    switch (thing) {
        case eThingAddress:
            return (tRectangle){{
                                    x + 50.0, fields_y()
                                }, {
                                    180.0, FIELD_H
                                }
            };

        case eThingUser:
            return (tRectangle){{
                                    x + 278.0, fields_y()
                                }, {
                                    116.0, FIELD_H
                                }
            };

        case eThingPassword:
            return (tRectangle){{
                                    x + 464.0, fields_y()
                                }, {
                                    180.0, FIELD_H
                                }
            };

        case eThingConnect:
            return (tRectangle){{
                                    r - 65.0, fields_y() + 2.0
                                }, {
                                    63.0, TEXT_H
                                }
            };

        case eThingRemember:
            return (tRectangle){{
                                    x, remember_y()
                                }, {
                                    260.0, ROW_H
                                }
            };

        case eThingUp:
            return (tRectangle){{
                                    x + 2.0, folder_y() + 2.0
                                }, {
                                    16.0, TEXT_H
                                }
            };

        case eThingStop:
            return (tRectangle){{
                                    r - 30.0, status_y() + 3.0
                                }, {
                                    28.0, TEXT_H
                                }
            };

        case eThingName:
            return (tRectangle){{
                                    x + 130.0, status_y()
                                }, {
                                    230.0, FIELD_H
                                }
            };

        case eThingMiddleC:
            return (tRectangle){{
                                    x + 376.0, status_y() + 3.0
                                }, {
                                    90.0, TEXT_H
                                }
            };

        case eThingOk:
            return (tRectangle){{
                                    r - 76.0, status_y() + 3.0
                                }, {
                                    18.0, TEXT_H
                                }
            };

        case eThingCancel:
            return (tRectangle){{
                                    r - 44.0, status_y() + 3.0
                                }, {
                                    42.0, TEXT_H
                                }
            };

        case eThingCloseBox:
            return panel_close_button_rect(gWin.panel);

        default:
            return (tRectangle){{
                                    0.0, 0.0
                                }, {
                                    0.0, 0.0
                                }
            };
    }
}

static bool is_button(eThing thing) {
    return (thing >= eThingConnect) && (thing <= eThingMiddleC) && (thing != eThingRemember);
}

static bool shown(eThing thing) {
    bool naming = (gWin.naming != eNamingNothing);

    switch (thing) {
        case eThingName:
        case eThingOk:
        case eThingCancel:
            return naming;

        case eThingMiddleC:
            return (gWin.naming == eNamingMultisample) && gWin.fromFolder;

        case eThingStop:
            return gWin.state.busy && !naming;

        case eThingRemember:
            return login_store_keeps();

        case eThingMultisample:
            return described()->multisamples;

        default:
            return true;
    }
}

static bool usable(eThing thing) {
    bool ready     = gWin.state.connected && !gWin.state.busy && (gWin.naming == eNamingNothing);
    bool untouched = (gWin.state.folder[0] == '\0') || (strcmp(gWin.state.folder, "/") == 0) || file_server_protected(gWin.state.folder);

    switch (thing) {
        case eThingAddress:
        case eThingUser:
        case eThingPassword:
            return !gWin.state.connected && !gWin.state.busy;

        case eThingConnect:
            return !gWin.state.busy && (gWin.naming == eNamingNothing);

        case eThingUp:
            return ready && (strcmp(gWin.state.folder, "/") != 0);

        case eThingRefresh:
            return ready;

        case eThingSendFile:
        case eThingSendFolder:
        case eThingMultisample:
        case eThingNewFolder:
            return ready && !untouched;

        case eThingFetch:
            return ready && (ticked_count() > 0);

        case eThingRename:
            return ready && !untouched && !ticked_protected() && (ticked_count() == 1);

        case eThingDelete:
            return ready && !untouched && !ticked_protected() && (ticked_count() > 0);

        default:
            return true;
    }
}

static eThing thing_at(tCoord coord, uint32_t * row) {
    for (int t = eThingNone + 1; t < eThingRow; t++) {
        tRectangle r = place_of((eThing)t);

        if (shown((eThing)t) && within_rectangle(coord, is_button((eThing)t) ? draw_button_bounds(r) : r)) {
            return (eThing)t;
        }
    }

    if (within_rectangle(coord, list_rect())) {
        *row = first_row() + (uint32_t)((coord.y - list_rect().coord.y) / ROW_H);
        return (*row < gWin.count) ? eThingRow : eThingNone;
    }
    return eThingNone;
}

static const char * hint_of(eThing thing) {
    for (uint32_t i = 0; i < ROW_BUTTONS; i++) {
        if (kRow[i].thing == thing) {
            return kRow[i].hint;
        }
    }

    switch (thing) {
        case eThingAddress:
            return described()->hint[0] != '\0' ? described()->hint : "The instrument's name or number on the network";

        case eThingUser:
        case eThingPassword:
            return "As set on the instrument. Left empty, the one kept here or in ~/.netrc is used";

        case eThingConnect:
            return gWin.state.connected ? "Ends the connection" : "Signs in and shows the instrument's folders";

        case eThingRemember:
            return "Keeps the password in the Mac's Keychain, never in this application's own files. Off forgets it";

        case eThingUp:
            return "Shows the folder this one is in";

        case eThingStop:
            return "Stops what is going on. A half-sent file is taken away again";

        case eThingMiddleC:
            return "What the file names call middle C, note 60. Click for the other";

        case eThingRow:
            return "Click to tick it, double-click a folder to open it";

        default:
            return "";
    }
}

// ── Drawing ───────────────────────────────────────────────────────────────────

static void text_at(double x, double y, tRgb colour, const char * text) {
    set_rgb_colour(colour);
    render_text(mainArea, (tRectangle){{x, y}, {BLANK_SIZE, TEXT_H}}, text);
}

// The drawn text has no letters beyond ASCII: one '?' for each, not one for each of its bytes
static void plain_text(const char * from, char * to, size_t size) {
    size_t n = 0;

    for ( ; (*from != '\0') && ((n + 1) < size); from++) {
        unsigned char c = (unsigned char)*from;

        if ((c & 0xC0) != 0x80) {
            to[n++] = ((c >= 0x20) && (c < 0x7F)) ? (char)c : '?';
        }
    }

    to[n] = '\0';
}

static double text_width(const char * text) {
    return get_text_width(text, TEXT_H, eNoCache);   // the cache goes by the pointer, and these are buffers
}

// The front of it (fromEnd false) or its end, with dots for the rest
static void fitted_at(double x, double y, double width, tRgb colour, const char * text, bool fromEnd) {
    char   plain[FTP_PATH_LEN], out[FTP_PATH_LEN + 4];
    size_t length = 0;

    plain_text(text, plain, sizeof(plain));
    snprintf(out, sizeof(out), "%s", plain);
    length = strlen(plain);

    for (size_t cut = 1; (cut < length) && (text_width(out) > width); cut++) {
        if (fromEnd) {
            snprintf(out, sizeof(out), "...%s", plain + cut);
        } else {
            snprintf(out, sizeof(out), "%.*s...", (int)(length - cut), plain);
        }
    }

    text_at(x, y, colour, out);
}

static void draw_field(eThing thing, eField field) {
    tRectangle   r       = place_of(thing);
    bool         focused = (gWin.focus == field) && usable(thing);
    char         show[FIELD_MAX], before[FIELD_MAX];
    const char * from    = show;
    uint32_t     cursor  = gWin.cursor[field];

    set_rgb_colour(usable(thing) ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_7);
    render_rectangle_with_border(mainArea, r);
    snprintf(show, sizeof(show), "%s", gWin.text[field]);

    if (field == eFieldPassword) {
        memset(show, '*', strlen(show));

        if ((show[0] == '\0') && !focused && (gWin.kept || gWin.state.connected)) {
            text_at(r.coord.x + 4.0, r.coord.y + 3.0, (tRgb)RGB_GREY_5, gWin.kept ? "(kept in the Keychain)" : "");
            return;
        }
    }
    snprintf(before, sizeof(before), "%.*s", (int)cursor, show);

    while ((text_width(before) > (r.size.w - 12.0)) && (before[0] != '\0')) {   // keep the cursor in sight
        memmove(before, before + 1, strlen(before));
        from++;
    }
    fitted_at(r.coord.x + 4.0, r.coord.y + 3.0, r.size.w - 8.0, (tRgb)RGB_BLACK, from, false);

    if (focused) {
        double x = r.coord.x + 4.0 + text_width(before);

        set_rgb_colour((tRgb)RGB_BLACK);
        render_line(mainArea, (tCoord){x, r.coord.y + 2.0}, (tCoord){x, r.coord.y + r.size.h - 2.0}, 1.0);
    }
}

static void draw_thing(eThing thing, const char * label, bool green) {
    if (!shown(thing)) {
        return;
    }

    if (gWin.pressed == thing) {
        draw_button_next_pressed();
    }
    draw_button(mainArea, place_of(thing), label,
                !usable(thing) ? (tRgb){0.58, 0.58, 0.60}
                                                          : (gWin.pressed == thing) ? (tRgb)RGB_GREY_7 : green ? (tRgb)RGB_GREEN_ON : (tRgb)RGB_BACKGROUND_GREY);
}

static void draw_tick(double x, double y, bool on) {
    set_rgb_colour(on ? (tRgb)RGB_GREEN_ON : (tRgb)RGB_WHITE);
    render_rectangle_with_border(mainArea, (tRectangle){{x, y}, {TEXT_H - 1.0, TEXT_H - 1.0}});
}

static void size_text(uint64_t size, char * out, size_t length) {
    if (size < 1000) {
        snprintf(out, length, "%u bytes", (unsigned)size);
    } else if (size < 1000000) {
        snprintf(out, length, "%.1f KB", (double)size / 1.0e3);
    } else if (size < 1000000000) {
        snprintf(out, length, "%.1f MB", (double)size / 1.0e6);
    } else {
        snprintf(out, length, "%.2f GB", (double)size / 1.0e9);
    }
}

static void draw_list(void) {
    tRectangle box   = list_rect();
    double     right = box.coord.x + box.size.w - LIST_SCROLLBAR_WIDTH;

    text_at(box.coord.x + TICK_W, heading_y() + 3.0, (tRgb)RGB_BLACK, "Name");
    text_at(right - DATE_W - SIZE_W, heading_y() + 3.0, (tRgb)RGB_BLACK, "Size");
    text_at(right - DATE_W, heading_y() + 3.0, (tRgb)RGB_BLACK, "Changed");
    set_rgb_colour((tRgb)RGB_WHITE);
    render_rectangle(mainArea, box);

    if (gWin.count == 0) {
        text_at(box.coord.x + TICK_W, box.coord.y + 3.0, (tRgb)RGB_GREY_5, gWin.state.connected ? "This folder is empty" : "Not connected");
        return;
    }

    for (uint32_t v = 0; (v < ROWS) && ((first_row() + v) < gWin.count); v++) {
        uint32_t          i = first_row() + v;
        const tFtpEntry * e = &gWin.entries[i];
        double            y = box.coord.y + (v * ROW_H);
        char              what[32];

        if (gWin.ticked[i] || ((gWin.pressed == eThingRow) && (gWin.pressedRow == i))) {
            set_rgb_colour(gWin.ticked[i] ? (tRgb){0.78, 0.93, 0.78}
                                                                     : (tRgb)RGB_GREY_7);
            render_rectangle(mainArea, (tRectangle){{box.coord.x, y}, {box.size.w - LIST_SCROLLBAR_WIDTH, ROW_H}});
        }
        draw_tick(box.coord.x + 4.0, y + 3.0, gWin.ticked[i]);

        if (e->folder) {
            snprintf(what, sizeof(what), "Folder");
        } else {
            size_text(e->size, what, sizeof(what));
        }
        fitted_at(box.coord.x + TICK_W, y + 3.0, box.size.w - DATE_W - SIZE_W - TICK_W - 20.0, (tRgb)RGB_BLACK, e->name, false);
        text_at(right - DATE_W - SIZE_W, y + 3.0, (tRgb)RGB_BACKGROUND_GREY, what);
        fitted_at(right - DATE_W, y + 3.0, DATE_W - 4.0, (tRgb)RGB_BACKGROUND_GREY, e->date, false);
    }

    render_list_scrollbar(box, (int32_t)gWin.count, ROWS, gWin.scroll);
}

static void draw_status(void) {
    static const char *const kWhat[] = {"", "New folder's name", "New name", "Multisample's name"};
    double                   x       = gWin.panel.coord.x + PAD;
    double                   width   = PANEL_W - (2.0 * PAD) - (gWin.state.busy ? 60.0 : 0.0);

    if (gWin.naming != eNamingNothing) {
        text_at(x, status_y() + 3.0, (tRgb)RGB_BLACK, kWhat[gWin.naming]);
        draw_field(eThingName, eFieldName);
        draw_thing(eThingMiddleC, gWin.middleCIsC3 ? "Middle C is C3" : "Middle C is C4", false);
        draw_thing(eThingOk, "OK", true);
        draw_thing(eThingCancel, "Cancel", false);
        return;
    }

    if (gWin.state.busy && (gWin.state.total > 0)) {
        double part = fmin(1.0, (double)gWin.state.done / (double)gWin.state.total);
        char   line[400], done[32], total[32];

        size_text(gWin.state.done, done, sizeof(done));
        size_text(gWin.state.total, total, sizeof(total));
        snprintf(line, sizeof(line), "%s of %s   %s", done, total, gWin.state.status);
        set_rgb_colour((tRgb)RGB_GREY_7);
        render_rectangle(mainArea, (tRectangle){{x, status_y()}, {width, FIELD_H}});
        set_rgb_colour((tRgb){0.45, 0.80, 0.45});
        render_rectangle(mainArea, (tRectangle){{x, status_y()}, {width * part, FIELD_H}});
        fitted_at(x + 4.0, status_y() + 3.0, width - 8.0, (tRgb)RGB_BLACK, line, false);
    } else {
        fitted_at(x, status_y() + 3.0, width, gWin.state.failed ? (tRgb){0.55, 0.0, 0.0}
                                                                                         : (tRgb)RGB_BLACK, gWin.state.status, false);
    }
    draw_thing(eThingStop, "Stop", false);
}

static void render_window(void) {
    double renderW = get_render_width() / gGlobalGuiScale;
    double renderH = get_render_height() / gGlobalGuiScale;
    double x       = 0.0;
    char   title[PANEL_LABEL_LEN + 32];

    if (!gWin.active) {
        return;
    }
    take_state();
    gWin.panel = (tRectangle){{
                                  (renderW - PANEL_W) / 2.0, (renderH - panel_height()) / 2.0
                              }, {
                                  PANEL_W, panel_height()
                              }
    };
    x          = gWin.panel.coord.x + PAD;

    set_rgb_colour((tRgb)RGB_GREY_2);
    render_rectangle(mainArea, (tRectangle){{0.0, 0.0}, {renderW, renderH}});
    snprintf(title, sizeof(title), "Samples and Files - %s", synth_panel_config()->deviceName);
    draw_panel_chrome(mainArea, gWin.panel, TITLE_H, title);
    draw_panel_close_button(mainArea, gWin.panel, gWin.pressed == eThingCloseBox);

    text_at(x, fields_y() + 3.0, (tRgb)RGB_BLACK, "Address");
    draw_field(eThingAddress, eFieldAddress);
    text_at(x + 240.0, fields_y() + 3.0, (tRgb)RGB_BLACK, "Name");
    draw_field(eThingUser, eFieldUser);
    text_at(x + 404.0, fields_y() + 3.0, (tRgb)RGB_BLACK, "Password");
    draw_field(eThingPassword, eFieldPassword);
    draw_thing(eThingConnect, gWin.state.connected ? "Disconnect" : "Connect", !gWin.state.connected);

    if (shown(eThingRemember)) {
        draw_tick(x + 2.0, remember_y() + 3.0, gWin.remember);
        text_at(x + TICK_W, remember_y() + 3.0, (tRgb)RGB_BLACK, "Keep the password in the Keychain");
    }
    draw_thing(eThingUp, "Up", false);
    fitted_at(x + 34.0, folder_y() + 3.0, PANEL_W - (2.0 * PAD) - 38.0, (tRgb)RGB_BLACK, gWin.state.connected ? gWin.state.folder : "", true);

    draw_list();
    draw_status();

    for (uint32_t i = 0; i < ROW_BUTTONS; i++) {
        draw_thing(kRow[i].thing, kRow[i].label, kRow[i].thing == eThingCloseButton);
    }

    fitted_at(x, hint_y(), PANEL_W - (2.0 * PAD), (tRgb)RGB_GREY_2, hint_of(gWin.hover), false);
}

// ── Doing ─────────────────────────────────────────────────────────────────────

static void set_text(eField field, const char * text) {
    snprintf(gWin.text[field], FIELD_MAX, "%s", text);
    gWin.cursor[field] = (uint32_t)strlen(gWin.text[field]);
}

static const char * leaf_of(const char * path) {
    const char * leaf = path;

    for (const char * c = path; *c != '\0'; c++) {
        if (((*c == '/') || (*c == '\\')) && (c[1] != '\0')) {
            leaf = c + 1;
        }
    }

    return leaf;
}

static void connect_now(void) {
    if (gWin.text[eFieldAddress][0] == '\0') {
        return;
    }
    prefs_set_string(pref_key("address"), gWin.text[eFieldAddress]);
    prefs_set_string(pref_key("user"), gWin.text[eFieldUser]);
    gWin.focus = eFieldNone;
    file_server_connect(gWin.text[eFieldAddress], gWin.text[eFieldUser], gWin.text[eFieldPassword], gWin.remember);
}

static void replace_answer(bool yes) {
    if (yes) {
        file_server_send(gWin.sending, true);
    }
}

static void send_chosen(const char * path) {
    const char * leaf = NULL;

    set_file_browser_filter(NULL);

    if (path == NULL) {
        return;
    }
    snprintf(gWin.sending, sizeof(gWin.sending), "%s", path);
    leaf = leaf_of(gWin.sending);

    for (uint32_t i = 0; i < gWin.count; i++) {
        if (strcmp(gWin.entries[i].name, leaf) == 0) {
            char message[FTP_NAME_LEN + 200], plain[80];

            plain_text(leaf, plain, sizeof(plain));
            snprintf(message, sizeof(message), gWin.entries[i].folder ? "The instrument has a folder %s here. Files of the same names in it will be replaced, the others stay."
                                                                      : "The instrument has a file %s here. Replace it?", plain);
            show_confirm("Replace", message, "Replace", replace_answer);
            return;
        }
    }

    file_server_send(gWin.sending, false);
}

static void start_naming(eNaming what, const char * subject, const char * proposed) {
    gWin.naming = what;
    snprintf(gWin.subject, sizeof(gWin.subject), "%s", subject);
    set_text(eFieldName, proposed);
    gWin.focus  = eFieldName;
}

static void multisample_chosen(const char * path) {
    char stem[FTP_PATH_LEN], name[25];

    set_file_browser_filter(NULL);

    if (path == NULL) {
        return;
    }
    snprintf(stem, sizeof(stem), "%s", leaf_of(path));

    if (!gWin.fromFolder && (strrchr(stem, '.') != NULL)) {
        *strrchr(stem, '.') = '\0';
    }

    for (size_t n = strlen(stem); (n > 0) && ((stem[n - 1] == '/') || (stem[n - 1] == '\\')); n--) {
        stem[n - 1] = '\0';
    }

    korg_samples_clean_name(stem, name);
    start_naming(eNamingMultisample, path, name);
}

static void multisample_from(int choice) {
    gWin.fromFolder = (choice == 0);

    if (choice == 0) {
        open_file_browser_folder(multisample_chosen, "Folder of WAV Files");
    } else if (choice == 1) {
        set_file_browser_filter(korg_samples_source);
        open_file_browser_read(multisample_chosen);
    }
}

// The ticked names, as the worker takes them; the caller frees it
static char(*ticked_names(uint32_t * count))[FTP_NAME_LEN] {
    char(*names)[FTP_NAME_LEN] = malloc((gWin.count + 1) * sizeof(*names));

    *count                     = 0;

    for (uint32_t i = 0; (names != NULL) && (i < gWin.count); i++) {
        if (gWin.ticked[i]) {
            snprintf(names[(*count)++], FTP_NAME_LEN, "%s", gWin.entries[i].name);
        }
    }

    return names;
}

static void fetch_chosen(const char * path) {
    uint32_t count = 0;

    char(*names)[FTP_NAME_LEN] = (path != NULL) ? ticked_names(&count) : NULL;

    if (names != NULL) {
        file_server_fetch((const char(*)[FTP_NAME_LEN]) names, count, path);
        free(names);
    }
}

static void delete_answer(bool yes) {
    uint32_t count = 0;

    char(*names)[FTP_NAME_LEN] = yes ? ticked_names(&count) : NULL;

    if (names != NULL) {
        file_server_delete((const char(*)[FTP_NAME_LEN]) names, count);
        free(names);
    }
}

static void ask_delete(void) {
    char     message[400], plain[80];
    uint32_t i       = first_ticked();
    uint32_t count   = ticked_count();
    bool     folders = false;

    for (uint32_t k = 0; k < gWin.count; k++) {
        folders = folders || (gWin.ticked[k] && gWin.entries[k].folder);
    }

    if (i == UINT32_MAX) {
        return;
    }
    plain_text(gWin.entries[i].name, plain, sizeof(plain));

    if (count == 1) {
        snprintf(message, sizeof(message), "Delete %s%s from the instrument? This cannot be undone.", plain, folders ? " and everything in it" : "");
    } else {
        snprintf(message, sizeof(message), "Delete %s and %u more%s from the instrument? This cannot be undone.", plain, (unsigned)(count - 1),
                 folders ? ", with everything in the folders," : "");
    }
    show_confirm("Delete", message, "Delete", delete_answer);
}

static void name_given(void) {
    const char *     name = gWin.text[eFieldName];
    eNaming          what = gWin.naming;
    tKorgSamplesWant want = {.middleCIsC3 = gWin.middleCIsC3};

    if (name[0] == '\0') {
        return;
    }
    gWin.naming = eNamingNothing;
    gWin.focus  = eFieldNone;

    if (what == eNamingFolder) {
        file_server_make_folder(name);
    } else if (what == eNamingRename) {
        if (strcmp(name, gWin.subject) != 0) {
            file_server_rename(gWin.subject, name);
        }
    } else if (what == eNamingMultisample) {
        korg_samples_clean_name(name, want.name);
        file_server_send_multisample(gWin.subject, &want);
    }
}

static void close_window(void) {
    gWin.active                 = false;
    gWin.naming                 = eNamingNothing;
    gWin.focus                  = eFieldNone;
    memset(gWin.text[eFieldPassword], 0, FIELD_MAX);
    gWin.cursor[eFieldPassword] = 0;
}

static void do_thing(eThing thing) {
    uint32_t row = first_ticked();

    if (!usable(thing)) {
        return;
    }

    switch (thing) {
        case eThingConnect:

            if (gWin.state.connected) {
                file_server_disconnect();
            } else {
                connect_now();
            }
            break;

        case eThingRemember:
            gWin.remember = !gWin.remember;
            prefs_set_int(pref_key("remember"), gWin.remember ? 1 : 0);

            if (!gWin.remember && gWin.kept) {
                login_store_forget(gWin.text[eFieldAddress], gWin.text[eFieldUser]);
                look_for_kept();
            }
            break;

        case eThingUp:
            file_server_up();
            break;

        case eThingRefresh:
            file_server_open(gWin.state.folder);
            break;

        case eThingSendFile:
            set_file_browser_filter(NULL);
            open_file_browser_read(send_chosen);
            break;

        case eThingSendFolder:
            open_file_browser_folder(send_chosen, "Folder to Send");
            break;

        case eThingMultisample:
            show_choice("Make Multisample", "A folder of WAV files is laid over the keys by the notes in their names. An SFZ, E4B or EXB file brings its own keys.",
                        "WAV Folder...", "SFZ or Bank File...", NULL, multisample_from);
            break;

        case eThingFetch:
            open_file_browser_folder(fetch_chosen, "Folder to Fetch Into");
            break;

        case eThingNewFolder:
            start_naming(eNamingFolder, "", "");
            break;

        case eThingRename:

            if (row != UINT32_MAX) {
                start_naming(eNamingRename, gWin.entries[row].name, gWin.entries[row].name);
            }
            break;

        case eThingDelete:
            ask_delete();
            break;

        case eThingStop:
            file_server_stop();
            break;

        case eThingOk:
            name_given();
            break;

        case eThingCancel:
            gWin.naming      = eNamingNothing;
            gWin.focus       = eFieldNone;
            break;

        case eThingMiddleC:
            gWin.middleCIsC3 = !gWin.middleCIsC3;
            break;

        case eThingCloseButton:
        case eThingCloseBox:
            close_window();
            break;

        default:
            break;
    }
}

static void click_row(uint32_t row) {
    bool twice = (gWin.clickedRow == row) && ((glfwGetTime() - gWin.clickedAt) < DOUBLE_CLICK);

    gWin.clickedRow = row;
    gWin.clickedAt  = glfwGetTime();

    if ((row >= gWin.count) || gWin.state.busy || (gWin.naming != eNamingNothing)) {
        return;
    }

    if (twice && gWin.entries[row].folder) {
        file_server_open_named(gWin.entries[row].name);
    } else {
        gWin.ticked[row] = !gWin.ticked[row];
    }
}

// ── Input ─────────────────────────────────────────────────────────────────────

static bool window_active(void) {
    return gWin.active;
}

static eField field_of(eThing thing) {
    return ((thing >= eThingAddress) && (thing <= eThingName) && usable(thing)) ? (eField)(eFieldAddress + (thing - eThingAddress)) : eFieldNone;
}

static void place_cursor(eThing thing, tCoord coord) {
    eField field = field_of(thing);
    double x     = coord.x - place_of(thing).coord.x - 4.0;
    char   before[FIELD_MAX];

    if (gWin.focus != field) {
        look_for_kept();
    }

    if (field != eFieldNone) {
        uint32_t n = (uint32_t)strlen(gWin.text[field]);

        gWin.cursor[field] = n;

        for (uint32_t i = 0; i < n; i++) {
            snprintf(before, sizeof(before), "%.*s", (int)(i + 1), gWin.text[field]);

            if (field == eFieldPassword) {
                memset(before, '*', i + 1);
            }

            if (text_width(before) > x) {
                gWin.cursor[field] = i;
                break;
            }
        }
    }

    if ((field != eFieldNone) || (gWin.naming == eNamingNothing)) {
        gWin.focus = field;
    }
}

static bool window_mouse(tCoord coord, tMouseButton button) {
    uint32_t row   = 0;
    eThing   thing = eThingNone;

    if (!gWin.active) {
        return false;
    }
    take_state();
    thing = thing_at(coord, &row);
    synthlib_request_redraw();

    if (button == mouseButtonLeftDown) {
        if (list_scrollbar_mouse_down(list_rect(), (int32_t)gWin.count, ROWS, gWin.scroll, coord)) {
            gWin.pressed = eThingNone;
            return true;
        }
        gWin.pressed    = (thing == eThingRow) || usable(thing) ? thing : eThingNone;
        gWin.pressedRow = row;
        place_cursor(thing, coord);
    } else if (button == mouseButtonLeftUp) {
        eThing was = gWin.pressed;

        gWin.pressed = eThingNone;

        if (list_scrollbar_dragging()) {
            list_scrollbar_mouse_up();
        } else if ((was == thing) && (thing == eThingRow)) {
            if (row == gWin.pressedRow) {
                click_row(row);
            }
        } else if ((was == thing) && (thing != eThingNone)) {
            do_thing(thing);
        }
    }
    return true;
}

bool file_server_window_pointer(tCoord coord) {
    uint32_t row   = 0;
    eThing   thing = eThingNone;

    if (!gWin.active || file_browser_active() || alert_dialog_active()) {
        return false;
    }

    if (list_scrollbar_dragging()) {
        gWin.scroll = list_scrollbar_mouse_drag(coord);
        synthlib_request_redraw();
        return true;
    }
    thing = thing_at(coord, &row);

    if (thing != gWin.hover) {
        gWin.hover = thing;
        synthlib_request_redraw();
    }
    return true;
}

static void put_character(unsigned int c) {
    char *     text   = gWin.text[gWin.focus];
    uint32_t * cursor = &gWin.cursor[gWin.focus];
    size_t     length = strlen(text);

    if (  (gWin.focus == eFieldNone) || (c < 0x20) || (c > 0x7E) || ((length + 1) >= FIELD_MAX)
       || ((gWin.naming == eNamingMultisample) && (gWin.focus == eFieldName) && (length >= 24))) {
        return;
    }
    memmove(&text[*cursor + 1], &text[*cursor], length - *cursor + 1);
    text[(*cursor)++] = (char)c;
}

static void next_field(bool back) {
    static const eField kOrder[] = {eFieldAddress, eFieldUser, eFieldPassword};
    int                 at       = back ? 0 : 2;

    if ((gWin.naming != eNamingNothing) || gWin.state.connected) {
        return;
    }

    for (int i = 0; i < 3; i++) {
        at = (kOrder[i] == gWin.focus) ? i : at;
    }

    gWin.focus              = kOrder[(at + (back ? 2 : 1)) % 3];
    gWin.cursor[gWin.focus] = (uint32_t)strlen(gWin.text[gWin.focus]);
    look_for_kept();
}

static bool window_key(int key, int mods, int action) {
    if (!gWin.active) {
        return false;
    }

    if ((action != GLFW_PRESS) && (action != GLFW_REPEAT)) {
        return true;
    }

    if (key == GLFW_KEY_ESCAPE) {
        if (gWin.naming != eNamingNothing) {
            do_thing(eThingCancel);
        } else {
            close_window();
        }
        return true;
    }

    if (gWin.focus == eFieldNone) {
        return true;
    }
    char *     text   = gWin.text[gWin.focus];
    uint32_t * cursor = &gWin.cursor[gWin.focus];
    size_t     length = strlen(text);

    switch (key) {
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER:

            if (gWin.naming != eNamingNothing) {
                name_given();
            } else if (!gWin.state.connected) {
                do_thing(eThingConnect);
            }
            break;

        case GLFW_KEY_TAB:
            next_field((mods & GLFW_MOD_SHIFT) != 0);
            break;

        case GLFW_KEY_BACKSPACE:

            if (*cursor > 0) {
                memmove(&text[*cursor - 1], &text[*cursor], length - *cursor + 1);
                (*cursor)--;
            }
            break;

        case GLFW_KEY_DELETE:

            if (*cursor < length) {
                memmove(&text[*cursor], &text[*cursor + 1], length - *cursor);
            }
            break;

        case GLFW_KEY_LEFT:
            *cursor -= (*cursor > 0) ? 1 : 0;
            break;

        case GLFW_KEY_RIGHT:
            *cursor += (*cursor < length) ? 1 : 0;
            break;

        case GLFW_KEY_HOME:
            *cursor  = 0;
            break;

        case GLFW_KEY_END:
            *cursor  = (uint32_t)length;
            break;

        case GLFW_KEY_V:

            if ((mods & (GLFW_MOD_SUPER | GLFW_MOD_CONTROL)) != 0) {
                for (const char * c = glfwGetClipboardString(NULL); (c != NULL) && (*c != '\0'); c++) {
                    put_character((unsigned char)*c);
                }
            }
            break;

        default:
            break;
    }
    return true;
}

static bool window_scroll(double yDelta) {
    if (!gWin.active) {
        return false;
    }
    gWin.scroll = fmax(0.0, fmin(gWin.scroll - yDelta, (double)gWin.count - ROWS));
    synthlib_request_redraw();
    return true;
}

static bool window_character(unsigned int codepoint) {
    if (!gWin.active) {
        return false;
    }
    put_character(codepoint);
    return true;
}

static const tSynthLibPopup kPopup = {
    "fileServer", LAYER, true, window_active, render_window, NULL, window_mouse, window_key, window_scroll, window_character
};

const tSynthLibPopup * file_server_window_popup(void) {
    return &kPopup;
}

void file_server_window_open(void) {
    if (!described()->present) {
        return;
    }
    file_server_on_change(changed_on_worker);
    file_server_protect(described()->protect);
    take_state();

    if (!gWin.state.connected) {
        set_text(eFieldAddress, prefs_get_string(pref_key("address"), described()->address));
        set_text(eFieldUser, prefs_get_string(pref_key("user"), ""));
    }
    gWin.remember = login_store_keeps() && (prefs_get_int(pref_key("remember"), 1) != 0);
    gWin.pressed  = eThingNone;
    gWin.hover    = eThingNone;
    look_for_kept();
    gWin.focus    = gWin.state.connected ? eFieldNone : (gWin.text[eFieldUser][0] == '\0') ? eFieldUser : gWin.kept ? eFieldNone : eFieldPassword;
    gWin.active   = true;
    synthlib_request_redraw();
}
