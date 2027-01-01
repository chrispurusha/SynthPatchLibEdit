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
// Notes: Docs/code-notes/libraryPage.md - "// notes §k" refers there.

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
#include "contextMenu.h"
#include "fileBrowser.h"
#include "globalVars.h"
#include "midiComms.h"
#include "synthComms.h"
#include "synthGraphics.h"
#include "libraryPage.h"

#define UNDO_MOST       16
#define COLUMNS         4
#define ROW_H           14.0
#define ROW_TEXT        10.5
#define BUTTON_H        12.0
#define BUTTON_GAP      14.0
#define SEARCH_W        190.0
#define DRAG_START      4.0
#define PLACES_MOST     (26 * 128)
#define ALL_BANKS       (-1)
#define ANY_CATEGORY    (-1)

typedef enum {
    eDoReadBank = 0,
    eDoReadAll,
    eDoStop,
    eDoOpen,
    eDoSaveAll,
    eDoSavePicked,
    eDoCategory,
    eDoShow,
    eDoPageBefore,
    eDoPageAfter,
    eDoPickAll,
    eDoSelect,
    eDoLoad,
    eDoRename,
    eDoUp,
    eDoDown,
    eDoCopy,
    eDoPaste,
    eDoUndo,
    eDoRedo,
    eDoCount
} eDo;

typedef struct {
    const char * label;
    const char * hint;
} tDo;

static const tDo             kDo[eDoCount] = {
    [eDoReadBank]   = {"Read Bank",        "Read this bank's sounds from the instrument; nothing in the instrument changes"                        },
    [eDoReadAll]    = {"Read All",         "Read every sound from the instrument; nothing in the instrument changes"                               },
    [eDoStop]       = {"Stop",             "Stop reading; the sounds read so far stay here"                                                        },
    [eDoOpen]       = {"Open...",          "Open a file of sounds in place of the list: SysEx, or a MIDI file of SysEx"                            },
    [eDoSaveAll]    = {"Save All...",      "Save every sound in the list as one SysEx file"                                                        },
    [eDoSavePicked] = {"Save Selected...", "Save only the selected sounds as a SysEx file"                                                         },
    [eDoCategory]   = {"Category: Any",    "Show one category only"                                                                                },
    [eDoShow]       = {"Show: All",        "Show all sounds, only the changed ones, or only those held more than once"                             },
    [eDoPageBefore] = {"< Page",           "The part of the list before this one; the wheel does the same"                                         },
    [eDoPageAfter]  = {"Page >",           "The next part of the list; the wheel does the same"                                                    },
    [eDoPickAll]    = {"Select All",       "Select every sound shown, on all its pages"                                                            },
    [eDoSelect]     = {"Select on Synth",  "Select this place on the instrument: it plays what the instrument has stored there"                    },
    [eDoLoad]       = {"Load",             "Send the selected sound to the instrument's edit buffer to play and edit; nothing stored there changes"},
    [eDoRename]     = {"Rename",           "Type a new name for the selected sound, then Return; only here on this computer"                       },
    [eDoUp]         = {"Move Up",          "Move the selected sounds one place up; only here on this computer"                                     },
    [eDoDown]       = {"Move Down",        "Move the selected sounds one place down; only here on this computer"                                   },
    [eDoCopy]       = {"Copy",             "Copy the selected sounds"                                                                              },
    [eDoPaste]      = {"Paste",            "Paste over the sounds from the first selected place on; only here on this computer"                    },
    [eDoUndo]       = {"Undo",             "Take back the last change"                                                                             },
    [eDoRedo]       = {"Redo",             "Put back what Undo took away"                                                                          },
};

typedef enum {
    eShowAll = 0,
    eShowChanged,
    eShowDoubles
} eShow;

typedef enum {
    eTypeNone = 0,
    eTypeSearch,
    eTypeName
} eType;

typedef enum {
    eHoldNone = 0,
    eHoldButton,
    eHoldSound
} eHold;

static tSoundLibrary         gLibrary;                   // the list, on this computer
static tSoundLibrary         gBase;                      // as it was read or opened: what "changed" is measured from
static tSoundLibrary         gUndo[UNDO_MOST];
static tSoundLibrary         gRedo[UNDO_MOST];
static uint32_t              gUndoCount, gRedoCount;
static bool                  gUnsaved;
static char                  gFile[256];                 // the name of the file opened or saved
static bool *                gSaving;                    // places the file being written gets, NULL for all

static tSoundReader          gReader;                    // notes §2: shared with the MIDI thread, the layout held
static char                  gStatus[160];

static const tPanelLibrary * gConfig;
static int                   gBank;
static int                   gCategory = ANY_CATEGORY;
static eShow                 gShow;
static char                  gSearch[SOUND_LIBRARY_NAME + 1];
static char                  gName[SOUND_LIBRARY_NAME + 1];
static eType                 gTyping;

static uint16_t              gShown[PLACES_MOST];        // places, in the order listed
static uint32_t              gShownCount;
static bool                  gPicked[PLACES_MOST];
static bool                  gDouble[PLACES_MOST];
static int                   gLoaded   = -1;             // the place last sent to the edit buffer
static uint32_t              gAnchor;                    // a place: Shift-click selects from here
static uint32_t              gPage;
static uint32_t              gRows     = 1;
static uint8_t *             gCopied;
static uint32_t              gCopiedCount;

static tRectangle            gButtons[eDoCount];
static tRectangle            gBanks[27];
static tRectangle            gSearchRect, gListRect;
static eHold                 gHold;
static int                   gHeld     = -1;
static int                   gHover    = -1;
static tCoord                gPressed;
static bool                  gDragging;
static int                   gOver     = -1;             // the place under a drag

// ---- The list --------------------------------------------------------------------------------------------------

static uint32_t picked_count(void) {
    uint32_t count = 0;

    for (uint32_t p = 0; p < gLibrary.places; p++) {
        count += gPicked[p] ? 1 : 0;
    }

    return count;
}

static int first_picked(void) {
    for (uint32_t p = 0; p < gLibrary.places; p++) {
        if (gPicked[p]) {
            return (int)p;
        }
    }

    return -1;
}

static void pick_only(uint32_t place) {
    memset(gPicked, 0, sizeof(gPicked));
    gPicked[place] = true;
    gAnchor        = place;
}

static void load_place(int place) {
    const uint8_t * sound = (place >= 0) ? sound_library_sound(&gLibrary, (uint32_t)place) : NULL;

    if (sound == NULL) {
        return;
    }
    synth_load_sound(sound, gLibrary.format.length);
    gLoaded = place;
    synthlib_request_redraw();
}

bool library_page_can_step(void) {
    return (gLibrary.held > 0) && (gReader.state != eSoundReadRunning) && synth_can_load_sound(gLibrary.format.length);
}

// notes §6
void library_page_step(int delta) {
    int place = (gLoaded >= 0) ? gLoaded + delta : (first_picked() >= 0) ? first_picked() : 0;

    if (!library_page_can_step()) {
        return;
    }

    while ((place >= 0) && (place < (int)gLibrary.places) && (sound_library_sound(&gLibrary, (uint32_t)place) == NULL)) {
        place += (delta < 0) ? -1 : 1;
    }

    if ((place >= 0) && (place < (int)gLibrary.places)) {
        load_place(place);
        pick_only((uint32_t)place);
    }
}

static bool changed(uint32_t place) {
    const uint8_t * now  = sound_library_sound(&gLibrary, place);
    const uint8_t * then = sound_library_sound(&gBase, place);

    if ((now == NULL) || (then == NULL)) {
        return now != then;
    }
    return memcmp(now, then, (size_t)gLibrary.format.length) != 0;
}

static int by_sound(const void * a, const void * b) {
    return memcmp(&gLibrary.sounds[*(const uint16_t *)a * (size_t)gLibrary.format.length], &gLibrary.sounds[*(const uint16_t *)b * (size_t)gLibrary.format.length], (size_t)gLibrary.format.length);
}

static void find_doubles(void) {
    static uint16_t order[PLACES_MOST];
    uint32_t        count = 0;

    memset(gDouble, 0, sizeof(gDouble));

    for (uint32_t p = 0; p < gLibrary.places; p++) {
        if (gLibrary.have[p]) {
            order[count++] = (uint16_t)p;
        }
    }

    qsort(order, count, sizeof(order[0]), by_sound);

    for (uint32_t i = 1; i < count; i++) {
        if (by_sound(&order[i - 1], &order[i]) == 0) {
            gDouble[order[i - 1]] = gDouble[order[i]] = true;
        }
    }
}

static bool holds_text(const char * name, const char * wanted) {
    size_t length = strlen(wanted);

    for ( ; (length > 0) && (*name != '\0'); name++) {
        if (strncasecmp(name, wanted, length) == 0) {
            return true;
        }
    }

    return length == 0;
}

static bool filtered(void) {
    return (gCategory != ANY_CATEGORY) || (gShow != eShowAll) || (gSearch[0] != '\0');
}

static void list_sounds(void) {
    gShownCount = 0;

    if (gShow == eShowDoubles) {
        find_doubles();
    }

    for (uint32_t p = 0; p < gLibrary.places; p++) {
        char name[SOUND_LIBRARY_NAME + 1];
        bool shown = (gBank == ALL_BANKS) || ((int)(p / (uint32_t)gLibrary.format.perBank) == gBank);

        if (shown && filtered()) {
            sound_library_name(&gLibrary, p, name);
            shown = (gLibrary.have[p] || (gShow == eShowChanged))
                    && ((gCategory == ANY_CATEGORY) || (sound_library_category(&gLibrary, p) == gCategory))
                    && ((gShow != eShowChanged) || changed(p)) && ((gShow != eShowDoubles) || gDouble[p]) && holds_text(name, gSearch);
        }

        if (shown) {
            gShown[gShownCount++] = (uint16_t)p;
        }
    }
}

static void place_label(uint32_t place, char * out, size_t size) {
    snprintf(out, size, "%c%03u", 'A' + (char)(place / (uint32_t)gLibrary.format.perBank), (place % (uint32_t)gLibrary.format.perBank) + 1);
}

bool library_page_loaded(char * label, size_t length) {
    char name[SOUND_LIBRARY_NAME + 1];

    if (gLoaded < 0) {
        return false;
    }
    sound_library_name(&gLibrary, (uint32_t)gLoaded, name);

    if ((name[0] == '\0') || (strcmp(name, gDevice.progName) != 0)) {
        return false;                                    // another sound has come from the instrument since
    }
    place_label((uint32_t)gLoaded, label, length);
    return true;
}

static uint32_t pages(void) {
    uint32_t each = gRows * COLUMNS;

    return (gShownCount + each - 1) / each;
}

// ---- Changes, here only ----------------------------------------------------------------------------------------

static void forget_stack(tSoundLibrary * stack, uint32_t * count) {
    while (*count > 0) {
        sound_library_free(&stack[--(*count)]);
    }
}

static void push(tSoundLibrary * stack, uint32_t * count) {
    if (*count == UNDO_MOST) {
        sound_library_free(&stack[0]);
        memmove(stack, stack + 1, (UNDO_MOST - 1) * sizeof(stack[0]));
        memset(&stack[UNDO_MOST - 1], 0, sizeof(stack[0]));
        (*count)--;
    }

    if (sound_library_copy(&stack[*count], &gLibrary)) {
        (*count)++;
    }
}

static void before_change(void) {
    push(gUndo, &gUndoCount);
    forget_stack(gRedo, &gRedoCount);
    gUnsaved = true;
}

static void step_back(tSoundLibrary * from, uint32_t * fromCount, tSoundLibrary * to, uint32_t * toCount) {
    push(to, toCount);
    sound_library_copy(&gLibrary, &from[*fromCount - 1]);
    sound_library_free(&from[--(*fromCount)]);
    gUnsaved = true;
}

static bool can_move(int by) {
    int last = -1;

    for (uint32_t p = 0; p < gLibrary.places; p++) {
        last = gPicked[p] ? (int)p : last;
    }

    return (by != 0) && (last >= 0) && (first_picked() + by >= 0) && (last + by < (int)gLibrary.places);
}

// each selected sound changes places with the one it lands on, so none is lost
static void move_picked(int by) {
    static bool moved[PLACES_MOST];

    if (!can_move(by)) {
        return;
    }
    before_change();
    memset(moved, 0, sizeof(moved));

    for (int i = 0; i < (int)gLibrary.places; i++) {
        int p = (by > 0) ? ((int)gLibrary.places - 1 - i) : i;

        if (gPicked[p]) {
            sound_library_swap(&gLibrary, (uint32_t)p, (uint32_t)(p + by));
            moved[p + by] = true;
        }
    }

    memcpy(gPicked, moved, sizeof(gPicked));
    gAnchor = (uint32_t)first_picked();
}

static void copy_picked(void) {
    size_t    length = (size_t)gLibrary.format.length;
    uint8_t * bytes  = (uint8_t *)malloc(picked_count() * length);

    if (bytes == NULL) {
        return;
    }
    free(gCopied);
    gCopied      = bytes;
    gCopiedCount = 0;

    for (uint32_t p = 0; p < gLibrary.places; p++) {
        const uint8_t * sound = gPicked[p] ? sound_library_sound(&gLibrary, p) : NULL;

        if (sound != NULL) {
            memcpy(&gCopied[length * gCopiedCount++], sound, length);
        }
    }
}

static void paste_copied(void) {
    uint32_t at = (uint32_t)first_picked();

    before_change();

    for (uint32_t i = 0; (i < gCopiedCount) && (at + i < gLibrary.places); i++) {
        sound_library_put(&gLibrary, at + i, &gCopied[i * (size_t)gLibrary.format.length]);
    }
}

static void stop_typing(bool keep) {
    if ((gTyping == eTypeName) && keep) {
        char was[SOUND_LIBRARY_NAME + 1];
        int  at = first_picked();

        if (at >= 0) {
            sound_library_name(&gLibrary, (uint32_t)at, was);

            if (strcmp(was, gName) != 0) {
                before_change();
                sound_library_rename(&gLibrary, (uint32_t)at, gName);
            }
        }
    }
    gTyping = eTypeNone;
}

// ---- Files -----------------------------------------------------------------------------------------------------

static bool lists_file(const char * name) {
    const char * dot = strrchr(name, '.');

    return (dot != NULL) && ((strcasecmp(dot, ".syx") == 0) || (strcasecmp(dot, ".mid") == 0));
}

static void keep_file_name(const char * path) {
    const char * slash = strrchr(path, '/');

    snprintf(gFile, sizeof(gFile), "%s", (slash != NULL) ? (slash + 1) : path);
}

static bool reading(void) {
    return gReader.state == eSoundReadRunning;
}

static void on_open(const char * path) {
    tSoundLibrary opened  = {0};
    uint32_t      refused = 0;

    set_file_browser_filter(NULL);

    if ((path == NULL) || (gLibrary.places == 0) || reading() || !sound_library_make(&opened, &gLibrary.format)) {
        return;
    }

    if (sound_library_read_file(path, &opened, &refused) == 0) {
        show_alert("Open Sounds", "There are no sounds for this instrument's banks in that file.");
        sound_library_free(&opened);
        return;
    }

    if (gLibrary.held > 0) {
        before_change();
    }
    sound_library_free(&gLibrary);
    gLibrary = opened;
    gLoaded  = -1;
    sound_library_copy(&gBase, &gLibrary);
    gUnsaved = false;
    keep_file_name(path);
    snprintf(gStatus, sizeof(gStatus), (refused > 0) ? "Opened %u sounds; %u in the file were damaged or for a bank this instrument does not have" : "Opened %u sounds", gLibrary.held, refused);
    synthlib_request_redraw();
}

static void on_save(const char * path) {
    char         full[1024];

    if ((path == NULL) || (gLibrary.places == 0)) {
        return;
    }
    const char * dot = strrchr(path, '.');

    snprintf(full, sizeof(full), "%s%s", path, ((dot != NULL) && (strcasecmp(dot, ".syx") == 0)) ? "" : ".syx");

    if (!sound_library_write_file(full, &gLibrary, gSaving)) {
        show_alert("Save Sounds", "The file could not be written.");
        return;
    }

    if (gSaving == NULL) {
        gUnsaved = false;
        keep_file_name(full);
    }
    snprintf(gStatus, sizeof(gStatus), "Saved %u sounds", (gSaving == NULL) ? gLibrary.held : picked_count());
    synthlib_request_redraw();
}

static void ask_to_save(bool pickedOnly) {
    static bool kept[PLACES_MOST];
    char        name[SOUND_LIBRARY_NAME + 32];

    memcpy(kept, gPicked, sizeof(kept));
    gSaving = pickedOnly ? kept : NULL;
    snprintf(name, sizeof(name), "%s", pickedOnly ? "Selected Sounds" : "All Sounds");

    if (pickedOnly && (picked_count() == 1)) {
        sound_library_name(&gLibrary, (uint32_t)first_picked(), name);
    }

    for (char * c = name; *c != '\0'; c++) {
        *c = ((*c == '/') || (*c == ':') || (*c == '\\')) ? '-' : *c;
    }

    snprintf(name + strlen(name), sizeof(name) - strlen(name), "%s.syx", (name[0] != '\0') ? "" : "Sound");
    open_file_browser_write(on_save, name);
}

// ---- Reading the instrument - notes §2 -------------------------------------------------------------------------

static void start_reading(uint32_t first, uint32_t count) {
    if (!gDevice.connected) {
        show_alert("Read Sounds", "The instrument is not connected.");
        return;
    }

    if (gLibrary.held > 0) {
        before_change();
    }
    midi_hold_layout(true);
    synth_put_off_sound_read();                          // one at a time: the page's first
    sound_reader_start(&gReader, &gLibrary.format, first, count);
    midi_hold_layout(false);
    gStatus[0] = '\0';
}

bool library_page_reading(void) {
    return reading();
}

bool library_page_hear(const uint8_t * data, uint32_t length) {
    return sound_reader_hear(&gReader, data, length);
}

void library_page_forget(void) {
    sound_reader_stop(&gReader);
    gConfig = NULL;                                      // it points into the layout about to go
}

void library_page_flush(void) {
    char     at[8];

    if (!reading()) {
        return;
    }
    uint32_t place = gReader.place;
    bool     came  = sound_reader_tick(&gReader, &gLibrary, glfwGetTime(), midi_send);

    if (came) {
        sound_library_put(&gBase, place, gReader.sound);
        gUnsaved = true;
    } else if (reading()) {
        return;
    }
    place_label(place, at, sizeof(at));

    switch (gReader.state) {
        case eSoundReadRunning:
            snprintf(gStatus, sizeof(gStatus), "Reading %u of %u: %s", gReader.place - gReader.first, gReader.end - gReader.first, at);
            break;

        case eSoundReadDone:
            snprintf(gStatus, sizeof(gStatus), "Read %u sounds. Save All keeps them in a file.", gReader.end - gReader.first);
            break;

        case eSoundReadSilent:
            snprintf(gStatus, sizeof(gStatus), "Stopped at %s: the instrument did not answer. The sounds before it are here.", at);
            break;

        default:
            snprintf(gStatus, sizeof(gStatus), "Stopped at %s: the instrument could not be reached. The sounds before it are here.", at);
            break;
    }
    synthlib_request_redraw();
}

// ---- Menus -----------------------------------------------------------------------------------------------------

static const tPanelDial * category_dial(void) {
    return ((gConfig != NULL) && (gConfig->categoryDial[0] != '\0')) ? find_panel_dial_anywhere(synth_panel_config(), gConfig->categoryDial) : NULL;
}

static const char * category_name(int32_t category) {
    const tPanelDial * dial = category_dial();

    return ((dial != NULL) && (category >= 0) && ((uint32_t)category < dial->nameCount)) ? dial->names[category] : "";
}

static void choose_category(int index) {
    gCategory = index;
    gPage     = 0;
    synthlib_request_redraw();
}

static void choose_show(int index) {
    gShow = (eShow)index;
    gPage = 0;
    synthlib_request_redraw();
}

static void open_category_menu(tCoord at) {
    static tMenuItem   items[PANEL_MAX_NAMES + 2];
    const tPanelDial * dial  = category_dial();
    uint32_t           count = 0;

    items[count++] = (tMenuItem){
        "Any", (tRgb)RGB_GREY_3, choose_category, ANY_CATEGORY, NULL, 0, 0.0
    };

    for (uint32_t i = 0; (dial != NULL) && (i < dial->nameCount) && (i < PANEL_MAX_NAMES); i++) {
        items[count++] = (tMenuItem){
            dial->names[i], (tRgb)RGB_GREY_3, choose_category, i, NULL, 0, 0.0
        };
    }

    items[count]   = (tMenuItem){
        NULL, (tRgb)RGB_BLACK, NULL, 0, NULL, 0, 0.0
    };
    open_context_menu(at, items, 0, 0.0);
}

static const char *const kShow[] = {"All", "Changed", "Doubles"};

static void open_show_menu(tCoord at) {
    static tMenuItem items[4];

    for (uint32_t i = 0; i < 3; i++) {
        items[i] = (tMenuItem){
            (char *)kShow[i], (tRgb)RGB_GREY_3, choose_show, i, NULL, 0, 0.0
        };
    }

    items[3] = (tMenuItem){
        NULL, (tRgb)RGB_BLACK, NULL, 0, NULL, 0, 0.0
    };
    open_context_menu(at, items, 0, 0.0);
}

// ---- Drawing ---------------------------------------------------------------------------------------------------

static bool offered(int which) {
    bool busy = reading();

    switch (which) {
        case eDoStop:
            return busy;

        case eDoReadBank:
            return !busy && (gBank != ALL_BANKS);

        case eDoReadAll:
        case eDoOpen:
            return !busy;

        case eDoSaveAll:
            return !busy && (gLibrary.held > 0);

        case eDoSavePicked:
        case eDoCopy:
            return !busy && (picked_count() > 0) && (gLibrary.held > 0);

        case eDoSelect:
            return !busy && gDevice.connected && (picked_count() == 1);

        case eDoLoad:
            return !busy && (picked_count() == 1) && synth_can_load_sound(gLibrary.format.length)
                   && (sound_library_sound(&gLibrary, (uint32_t)first_picked()) != NULL);

        case eDoRename:
            return !busy && (picked_count() == 1) && (sound_library_sound(&gLibrary, (uint32_t)first_picked()) != NULL);

        case eDoUp:
            return !busy && can_move(-1);

        case eDoDown:
            return !busy && can_move(1);

        case eDoPaste:
            return !busy && (gCopiedCount > 0) && (picked_count() > 0);

        case eDoUndo:
            return !busy && (gUndoCount > 0);

        case eDoRedo:
            return !busy && (gRedoCount > 0);

        case eDoPageBefore:
            return gPage > 0;

        case eDoPageAfter:
            return gPage + 1 < pages();

        case eDoCategory:
            return category_dial() != NULL;

        default:
            return true;
    }
}

static void text_at(tArea area, double x, double y, double height, tRgb colour, const char * text) {
    set_rgb_colour(colour);
    render_text(area, (tRectangle){{x, y}, {BLANK_SIZE, height}}, text);
}

static double button_row(tArea area, double x, double y, int from, int to) {
    for (int i = from; i <= to; i++) {
        char       label[64];

        bool       absent = ((i == eDoSelect) && ((int32_t)synth_panel_config()->bankCount < gLibrary.format.banks))
                            || ((i == eDoLoad) && !synth_panel_config()->partsDump);

        if (absent) {
            gButtons[i] = (tRectangle){
                0
            };                                           // its layout has no "bankSelect" for them
            continue;
        }
        snprintf(label, sizeof(label), "%s", kDo[i].label);

        if (i == eDoShow) {
            snprintf(label, sizeof(label), "Show: %s", kShow[gShow]);
        } else if ((i == eDoCategory) && (gCategory != ANY_CATEGORY)) {
            snprintf(label, sizeof(label), "Category: %s", category_name(gCategory));
        }
        tRectangle rect   = {{x, y}, {get_text_width(label, BUTTON_H, eNoCache), BUTTON_H}};
        tRgb       face   = offered(i) ? (tRgb)RGB_GREY_7 : (tRgb)RGB_GREY_3;

        draw_button(area, rect, label, ((gHold == eHoldButton) && (gHeld == i)) ? synthlib_button_held_colour(face) : face);
        gButtons[i] = draw_button_bounds(rect);

        if (tooltip_wanted(gButtons[i])) {
            char tip[200];

            snprintf(tip, sizeof(tip), "%s\n%s", label, kDo[i].hint);
            tooltip_at(gButtons[i], tip);
        }
        x          += rect.size.w + BUTTON_GAP;
    }

    return x;
}

static double bank_row(tArea area, double x, double y) {
    for (int b = 0; b <= gLibrary.format.banks; b++) {
        int        bank = (b == gLibrary.format.banks) ? ALL_BANKS : b;
        char       label[8];

        snprintf(label, sizeof(label), (bank == ALL_BANKS) ? "All" : "%c", 'A' + b);
        tRectangle rect = {{x, y}, {(bank == ALL_BANKS) ? 24.0 : 16.0, BUTTON_H}};

        draw_button(area, rect, label, (bank == gBank) ? (tRgb){0.95, 0.72, 0.25}
                                                               : (tRgb)RGB_GREY_7);
        gBanks[b] = draw_button_bounds(rect);
        tooltip_at(gBanks[b], (bank == ALL_BANKS) ? "All banks\nShows the sounds of every bank in one list." : "Bank\nShows the sounds of this bank.");
        x        += rect.size.w + 12.0;
    }

    return x;
}

static tRectangle row_box(uint32_t index) {
    double wide = gListRect.size.w / COLUMNS;

    return (tRectangle){{
                            gListRect.coord.x + ((index / gRows) * wide), gListRect.coord.y + ((index % gRows) * ROW_H)
                        }, {
                            wide - 6.0, ROW_H - 1.0
                        }
    };
}

static void draw_sound(tArea area, uint32_t place, tRectangle box) {
    char   label[8];
    char   name[SOUND_LIBRARY_NAME + 2];
    bool   naming = (gTyping == eTypeName) && gPicked[place];
    double y      = box.coord.y + 1.0;

    set_rgb_colour(((int)place == gOver) && gDragging ? (tRgb){0.42, 0.34, 0.14}
                                                                  : gPicked[place] ? (tRgb){0.18, 0.30, 0.42}
                                                                                                         : (tRgb)RGB_GREY_2);
    render_rectangle(area, box);

    if (changed(place)) {
        set_rgb_colour((tRgb){0.95, 0.60, 0.20});
        render_rectangle(area, (tRectangle){box.coord, {3.0, box.size.h}});
    }
    place_label(place, label, sizeof(label));
    text_at(area, box.coord.x + 6.0, y, ROW_TEXT, (tRgb)RGB_GREY_5, label);

    if (!gLibrary.have[place]) {
        text_at(area, box.coord.x + 38.0, y, ROW_TEXT, (tRgb)RGB_GREY_3, "-");
        return;
    }

    if (naming) {
        snprintf(name, sizeof(name), "%s|", gName);
    } else {
        sound_library_name(&gLibrary, place, name);
    }
    text_at(area, box.coord.x + 38.0, y, ROW_TEXT, naming ? (tRgb)RGB_GREEN_ON : gPicked[place] ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_7, (name[0] != '\0') ? name : "(no name)");
    const char * category = category_name(sound_library_category(&gLibrary, place));

    text_at(area, box.coord.x + box.size.w - 4.0 - get_text_width(category, ROW_TEXT, eNoCache), y, ROW_TEXT, (tRgb)RGB_GREY_5, category);
}

static void draw_search(tArea area, double x, double y) {
    char text[SOUND_LIBRARY_NAME + 16];

    gSearchRect = (tRectangle){{
                                   x, y - 2.0
                               }, {
                                   SEARCH_W, BUTTON_H + 5.0
                               }
    };
    set_rgb_colour((gTyping == eTypeSearch) ? (tRgb){0.18, 0.30, 0.42}
                                                        : (tRgb)RGB_GREY_2);
    render_rectangle(area, gSearchRect);
    snprintf(text, sizeof(text), "%s%s", gSearch, (gTyping == eTypeSearch) ? "|" : "");
    text_at(area, x + 5.0, y, 11.0, (gSearch[0] != '\0') ? (tRgb)RGB_WHITE : (tRgb)RGB_GREY_5, (text[0] != '\0') ? text : "Search names");
    tooltip_at(gSearchRect, "Search names\nShows only the sounds with what you type here in their names.");
}

static void start_afresh(const tPanelLibrary * library) {
    if ((gLibrary.places > 0) && (memcmp(&gLibrary.format, &library->format, sizeof(library->format)) == 0)) {
        return;
    }
    sound_library_make(&gLibrary, &library->format);     // another instrument: nothing of the last one's stays
    sound_library_make(&gBase, &library->format);
    forget_stack(gUndo, &gUndoCount);
    forget_stack(gRedo, &gRedoCount);
    free(gCopied);
    memset(gPicked, 0, sizeof(gPicked));
    gCopied      = NULL;
    gCopiedCount = 0;
    gLoaded      = -1;
    gUnsaved     = false;
    gBank        = 0;
    gCategory    = ANY_CATEGORY;
    gShow        = eShowAll;
    gPage        = 0;
    gFile[0]     = '\0';
    gStatus[0]   = '\0';
    gSearch[0]   = '\0';
    gTyping      = eTypeNone;
}

static void draw_foot(tArea area, double x, double y) {
    char text[512];

    if (gHover >= 0) {
        snprintf(text, sizeof(text), "%s", kDo[gHover].hint);
    } else if (gLibrary.held == 0) {
        snprintf(text, sizeof(text), "Read All fetches the sounds from the instrument; Open takes them from a file. Nothing stored in the instrument is changed.");
    } else {
        snprintf(text, sizeof(text), "Shift-click selects several. Drag sounds onto another place to exchange them. An orange edge marks a sound changed here. Nothing stored in the instrument is changed.");
    }
    text_at(area, x, y, 11.0, (tRgb)RGB_GREY_7, text);
}

void library_page_render(tArea area, const tPanelLibrary * library, tRectangle place) {
    double x    = place.coord.x;
    double y    = place.coord.y;
    char   text[384];

    gConfig   = library;
    start_afresh(library);

    if (gLibrary.places == 0) {
        return;
    }
    button_row(area, x, y, eDoReadBank, eDoSavePicked);
    y        += 24.0;
    double at   = bank_row(area, x, y) + 8.0;

    draw_search(area, at, y);
    button_row(area, at + SEARCH_W + 14.0, y, eDoCategory, eDoPageAfter);
    y        += 24.0;
    button_row(area, x, y, eDoPickAll, eDoRedo);
    y        += 24.0;

    double room = place.size.h - (y - place.coord.y) - 44.0;

    gRows     = (room > (ROW_H * 8.0)) ? (uint32_t)(room / ROW_H) : 8;
    gRows     = (gRows > 32) ? 32 : gRows;               // a bank of 128 on one page where there is room
    list_sounds();

    if (gPage >= pages()) {
        gPage = (pages() > 0) ? (pages() - 1) : 0;
    }
    snprintf(text, sizeof(text), "%u SOUNDS%s%s%s - %u shown", gLibrary.held, (gFile[0] != '\0') ? " - " : "", gFile, (gUnsaved && (gLibrary.held > 0)) ? " (not saved)" : "", gShownCount);

    if (pages() > 1) {
        snprintf(text + strlen(text), sizeof(text) - strlen(text), ", page %u of %u", gPage + 1, pages());
    }
    text_at(area, x, y, 11.0, (tRgb)RGB_GREY_7, text);
    text_at(area, x + get_text_width(text, 11.0, eNoCache) + 24.0, y, 11.0, (tRgb){0.95, 0.72, 0.25}, gStatus);
    y        += 16.0;
    gListRect = (tRectangle){{
                                 x, y
                             }, {
                                 place.size.w, gRows * ROW_H
                             }
    };

    for (uint32_t i = 0; (i < gRows * COLUMNS) && ((gPage * gRows * COLUMNS) + i < gShownCount); i++) {
        draw_sound(area, gShown[(gPage * gRows * COLUMNS) + i], row_box(i));
    }

    tooltip_at(gListRect, "Sounds\nShift-click selects several. A sound dragged onto another changes places with it. An orange edge marks one changed here.");
    draw_foot(area, x, y + (gRows * ROW_H) + 6.0);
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

static int shown_at(tCoord at) {
    for (uint32_t i = 0; within_rectangle(at, gListRect) && (i < gRows * COLUMNS); i++) {
        uint32_t index = (gPage * gRows * COLUMNS) + i;

        if ((index < gShownCount) && within_rectangle(at, row_box(i))) {
            return (int)index;
        }
    }

    return -1;
}

static void pick_to(uint32_t place) {
    uint32_t from = 0;
    uint32_t to   = 0;

    for (uint32_t i = 0; i < gShownCount; i++) {
        from = (gShown[i] == gAnchor) ? i : from;
        to   = (gShown[i] == place) ? i : to;
    }

    memset(gPicked, 0, sizeof(gPicked));

    for (uint32_t i = (from < to) ? from : to; i <= ((from < to) ? to : from); i++) {
        gPicked[gShown[i]] = true;
    }
}

static void action(int which, tCoord at) {
    if (!offered(which)) {
        return;
    }
    uint32_t perBank = (uint32_t)gLibrary.format.perBank;

    switch (which) {
        case eDoReadBank:
            start_reading((uint32_t)gBank * perBank, perBank);
            break;

        case eDoReadAll:
            start_reading(0, gLibrary.places);
            break;

        case eDoStop:
            midi_hold_layout(true);
            sound_reader_stop(&gReader);
            midi_hold_layout(false);
            snprintf(gStatus, sizeof(gStatus), "Stopped. The sounds read so far are here.");
            break;

        case eDoOpen:
            set_file_browser_filter(lists_file);
            open_file_browser_read(on_open);
            break;

        case eDoSaveAll:
        case eDoSavePicked:
            ask_to_save(which == eDoSavePicked);
            break;

        case eDoCategory:
            open_category_menu(at);
            break;

        case eDoShow:
            open_show_menu(at);
            break;

        case eDoPageBefore:
            gPage--;
            break;

        case eDoPageAfter:
            gPage++;
            break;

        case eDoPickAll:
            memset(gPicked, 0, sizeof(gPicked));

            for (uint32_t i = 0; i < gShownCount; i++) {
                gPicked[gShown[i]] = true;
            }

            break;

        case eDoSelect:
            synth_korg_select_program((uint8_t)((uint32_t)first_picked() / perBank), ((uint32_t)first_picked() % perBank) + 1);
            break;

        case eDoLoad:
            midi_hold_layout(true);
            load_place(first_picked());
            midi_hold_layout(false);
            break;

        case eDoRename:
            sound_library_name(&gLibrary, (uint32_t)first_picked(), gName);
            gTyping = eTypeName;
            break;

        case eDoUp:
        case eDoDown:
            move_picked((which == eDoUp) ? -1 : 1);
            break;

        case eDoCopy:
            copy_picked();
            break;

        case eDoPaste:
            paste_copied();
            break;

        case eDoUndo:
            step_back(gUndo, &gUndoCount, gRedo, &gRedoCount);
            break;

        case eDoRedo:
            step_back(gRedo, &gRedoCount, gUndo, &gUndoCount);
            break;

        default:
            break;
    }
}

bool library_page_press(tCoord at, bool extend) {
    int button = button_at(at);
    int index  = shown_at(at);

    stop_typing(true);
    synthlib_request_redraw();

    for (int b = 0; b <= gLibrary.format.banks; b++) {
        if (within_rectangle(at, gBanks[b])) {
            gBank = (b == gLibrary.format.banks) ? ALL_BANKS : b;
            gPage = 0;
            return true;
        }
    }

    if (button >= 0) {
        gHold = eHoldButton;
        gHeld = button;
    } else if (within_rectangle(at, gSearchRect)) {
        gTyping = eTypeSearch;
    } else if (index >= 0) {
        uint32_t place = gShown[index];

        if (extend) {
            pick_to(place);
            return true;
        }

        if (!gPicked[place]) {
            pick_only(place);
        }
        gHold     = eHoldSound;
        gHeld     = (int)place;
        gPressed  = at;
        gDragging = false;
    } else {
        return false;
    }

    if (button >= 0) {
        gStatus[0] = reading() ? gStatus[0] : '\0';
    }
    return true;
}

bool library_page_pointer(tCoord at) {
    int hover = button_at(at);

    if (hover != gHover) {
        gHover = hover;
        synthlib_request_redraw();
    }

    if (gHold == eHoldNone) {
        return false;
    }

    if (gHold == eHoldSound) {
        int index = shown_at(at);

        gDragging = gDragging || (hypot(at.x - gPressed.x, at.y - gPressed.y) > DRAG_START);
        gOver     = (index >= 0) ? gShown[index] : -1;
        synthlib_request_redraw();
    }
    return true;
}

void library_page_release(tCoord at) {
    eHold was     = gHold;
    int   on      = gHeld;
    bool  dragged = gDragging;
    int   index   = shown_at(at);

    gHold     = eHoldNone;
    gHeld     = -1;
    gDragging = false;
    gOver     = -1;

    if ((was == eHoldButton) && (button_at(at) == on)) {
        action(on, at);
    } else if ((was == eHoldSound) && !dragged) {
        pick_only((uint32_t)on);
    } else if ((was == eHoldSound) && (index >= 0) && !reading()) {
        move_picked((int)gShown[index] - on);
    }
    synthlib_request_redraw();
}

bool library_page_holding(void) {
    return gHold != eHoldNone;
}

void library_page_scroll(double dy) {
    if ((dy > 0.0) && (gPage > 0)) {
        gPage--;
    } else if ((dy < 0.0) && (gPage + 1 < pages())) {
        gPage++;
    }
    synthlib_request_redraw();
}

bool library_page_key(int key, int act) {
    char * text = (gTyping == eTypeSearch) ? gSearch : gName;

    if (gTyping == eTypeNone) {
        return false;
    }

    if ((act == GLFW_PRESS) || (act == GLFW_REPEAT)) {
        size_t length = strlen(text);

        if ((key == GLFW_KEY_BACKSPACE) && (length > 0)) {
            text[length - 1] = '\0';
            gPage            = (gTyping == eTypeSearch) ? 0 : gPage;
        } else if ((key == GLFW_KEY_ENTER) || (key == GLFW_KEY_KP_ENTER)) {
            stop_typing(true);
        } else if (key == GLFW_KEY_ESCAPE) {
            gSearch[0] = (gTyping == eTypeSearch) ? '\0' : gSearch[0];
            stop_typing(false);
        }
        synthlib_request_redraw();
    }
    return true;
}

bool library_page_char(unsigned int codepoint) {
    char * text   = (gTyping == eTypeSearch) ? gSearch : gName;
    size_t length = strlen(text);

    if (gTyping == eTypeNone) {
        return false;
    }

    if ((codepoint >= 0x20) && (codepoint <= 0x7E) && (length < (size_t)gLibrary.format.nameLength)) {
        text[length]     = (char)codepoint;
        text[length + 1] = '\0';
        gPage            = (gTyping == eTypeSearch) ? 0 : gPage;
        synthlib_request_redraw();
    }
    return true;
}

#ifdef __cplusplus
}
#endif
