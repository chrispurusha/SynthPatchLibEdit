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
// Notes: Docs/code-notes/panelConfig.c.md - "// notes §k" refers there.

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "synthlibDefs.h"
#include "utilsGraphics.h"   // draw_button_bounds()
#include "panelConfig.h"
#include "synthComms.h"      // synth_dial_max()

#define PANEL_LINE_LEN       1024
#define PANEL_MAX_TOKENS     32
// notes §1
#define PANEL_TOKEN_LEN      1024

// notes §16: a layout is hand-written, so its numbers are held to a range no sum here can overflow
#define LAYOUT_NUMBER_MAX    (1L << 20)

static int32_t layout_int(const char * text) {
    long v = strtol(text, NULL, 0);

    return (int32_t)((v > LAYOUT_NUMBER_MAX) ? LAYOUT_NUMBER_MAX : (v < -LAYOUT_NUMBER_MAX) ? -LAYOUT_NUMBER_MAX : v);
}

static uint32_t layout_count_to(const char * text, uint32_t most) {
    int32_t v = layout_int(text);

    return (v < 0) ? 0 : ((uint32_t)v > most) ? most : (uint32_t)v;
}

static uint32_t layout_count(const char * text) {
    return layout_count_to(text, (uint32_t)LAYOUT_NUMBER_MAX);
}

static double layout_real(const char * text) {
    double v = strtod(text, NULL);

    return isfinite(v) ? fmin(fmax(v, -(double)LAYOUT_NUMBER_MAX), (double)LAYOUT_NUMBER_MAX) : 0.0;
}

// notes §2
static uint32_t tokenize(const char * line, char tokens[][PANEL_TOKEN_LEN], uint32_t maxTokens) {
    uint32_t count    = 0;
    uint32_t written  = 0;
    bool     inQuotes = false;
    bool     inToken  = false;

    for (const char * p = line; ; p++) {
        char c       = *p;

        if ((c == '#') && !inQuotes) {
            break;
        }

        if (c == '"') {
            inQuotes = !inQuotes;
            inToken  = true;
            continue;
        }
        bool atEnd   = (c == '\0');
        bool isSpace = (c == ' ') || (c == '\t') || atEnd;

        if (atEnd || (isSpace && !inQuotes)) {   // the end closes a quote left open
            if (inToken) {
                tokens[count][written] = '\0';
                count++;
                written                = 0;
                inToken                = false;
            }

            if (atEnd || (count >= maxTokens)) {
                break;
            }
            continue;
        }

        if (count >= maxTokens) {
            break;
        }
        inToken = true;

        if (written < (PANEL_TOKEN_LEN - 1)) {
            tokens[count][written++] = c;
        }
    }

    return count;
}

static void join_tokens(char tokens[][PANEL_TOKEN_LEN], uint32_t from, uint32_t count, char * out, size_t outMax) {
    out[0] = '\0';

    for (uint32_t i = from; i < count; i++) {
        if (i > from) {
            strncat(out, " ", outMax - strlen(out) - 1);
        }
        strncat(out, tokens[i], outMax - strlen(out) - 1);
    }
}

static bool split_kv(const char * token, char * key, size_t keyMax, char * val, size_t valMax) {
    const char * eq     = strchr(token, '=');

    if (!eq) {
        return false;
    }
    size_t       keyLen = (size_t)(eq - token);

    if (keyLen >= keyMax) {
        keyLen = keyMax - 1;
    }
    memcpy(key, token, keyLen);
    key[keyLen]     = '\0';

    strncpy(val, eq + 1, valMax - 1);
    val[valMax - 1] = '\0';
    return true;
}

static uint32_t split_csv(const char * value, char names[][PANEL_LABEL_LEN], uint32_t maxNames) {
    uint32_t     count = 0;
    const char * p     = value;

    while (*p && (count < maxNames)) {
        const char * start = p;

        while (*p && (*p != ',')) {
            p++;
        }
        size_t       len   = (size_t)(p - start);

        if (len >= PANEL_LABEL_LEN) {
            len = PANEL_LABEL_LEN - 1;
        }
        memcpy(names[count], start, len);
        names[count][len] = '\0';
        count++;

        if (*p == ',') {
            p++;

            if ((*p == '\0') && (count < maxNames)) {
                names[count++][0] = '\0';    // an empty one at the end counts too
            }
        }
    }
    return count;
}

// "Program | EXi 1 | LFO 1/2" -> "Program|EXi 1|LFO 1/2": the spaces either side of a separator are layout only.
static void normalise_page_path(char * page) {
    char * out = page;

    for (const char * in = page; *in != '\0'; in++) {
        if (*in == PANEL_PAGE_SEPARATOR) {
            while ((out > page) && (out[-1] == ' ')) {
                out--;
            }
            *out++ = *in;

            while (in[1] == ' ') {
                in++;
            }
        } else {
            *out++ = *in;
        }
    }

    *out = '\0';
}

static int32_t find_list_index(const tPanelConfig * config, const char * name) {
    for (uint32_t i = 0; i < config->listCount; i++) {
        if (strcmp(config->lists[i].name, name) == 0) {
            return (int32_t)i;
        }
    }

    return -1;
}

static uint32_t copy_list_items(const tPanelConfig * config, const char * listName, char names[][PANEL_LABEL_LEN], uint32_t maxNames) {
    int32_t  index = find_list_index(config, listName);
    uint32_t count = 0;

    if (index >= 0) {
        const tPanelList * list = &config->lists[index];

        count = (list->itemCount < maxNames) ? list->itemCount : maxNames;
        memcpy(names, list->items, (size_t)count * PANEL_LABEL_LEN);
    }
    return count;
}

// ── Lists that follow the dump, and what they stand for - panelConfig.h notes §85, §86 ──
static void parse_list_ranges(tPanelConfig * config, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    int32_t      index = (tokenCount == 4) ? find_list_index(config, tokens[1]) : -1;

    if (index < 0) {
        LOG_ERROR("panelConfig line %u: expected 'listRanges <list> <first item> <least>:<most>,...' after the list\n", lineNo);
        return;
    }
    tPanelList * list  = &config->lists[index];
    uint32_t     at    = layout_count(tokens[2]);

    if (list->ranges == NULL) {
        list->ranges = calloc(list->itemCount + 1, sizeof(list->ranges[0]));
    }

    for (char * item = strtok(tokens[3], ","); item && (list->ranges != NULL); item = strtok(NULL, ","), at++) {
        char * colon = strchr(item, ':');

        if (!colon || (at >= list->itemCount)) {
            LOG_ERROR("panelConfig line %u: range '%s' has no ':', or no item in '%s'\n", lineNo, item, list->name);
            return;
        }
        list->ranges[at][0] = layout_int(item);
        list->ranges[at][1] = layout_int(colon + 1);
    }
}

static void parse_list_from(tPanelConfig * config, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    int32_t      index = (tokenCount == 6) ? find_list_index(config, tokens[1]) : -1;

    if ((index < 0) || (config->listFromCount >= PANEL_MAX_LIST_FROMS)) {
        LOG_ERROR("panelConfig line %u: expected 'listFrom <list> <first item> <dump offset> <prefix> <list>,...' (max %u)\n", lineNo, (unsigned)PANEL_MAX_LIST_FROMS);
        return;
    }
    tPanelList * list  = &config->lists[index];
    tListFrom *  from  = &config->listFroms[config->listFromCount];

    memset(from, 0, sizeof(*from));
    from->list       = (uint32_t)index;
    from->at         = layout_count(tokens[2]);
    from->dumpOffset = layout_int(tokens[3]);
    from->picked     = -1;
    strncpy(from->prefix, tokens[4], sizeof(from->prefix) - 1);

    for (char * item = strtok(tokens[5], ","); item && (from->choiceCount < PANEL_MAX_LIST_CHOICES); item = strtok(NULL, ",")) {
        int32_t choice = (strcmp(item, "-") != 0) ? find_list_index(config, item) : -1;

        if ((choice < 0) && (strcmp(item, "-") != 0)) {
            LOG_ERROR("panelConfig line %u: unknown list '%s'\n", lineNo, item);
        }

        if ((choice >= 0) && (config->lists[choice].itemCount > from->span)) {
            from->span = config->lists[choice].itemCount;
        }
        from->choices[from->choiceCount++] = choice;
    }

    uint32_t need = from->at + from->span;

    if (need > list->itemCount) {
        void * items = realloc(list->items, (size_t)need * PANEL_LABEL_LEN);

        list->items         = (items != NULL) ? items : list->items;
        int32_t(*ranges)[2] = (items != NULL) ? realloc(list->ranges, (size_t)(need + 1) * sizeof(list->ranges[0])) : NULL;

        if (ranges == NULL) {
            return;
        }

        if (list->ranges == NULL) {
            memset(ranges, 0, (size_t)(need + 1) * sizeof(ranges[0]));
        } else {
            memset(ranges + list->itemCount, 0, (size_t)(need + 1 - list->itemCount) * sizeof(ranges[0]));
        }
        list->ranges        = ranges;
        memset(list->items + list->itemCount, 0, (size_t)(need - list->itemCount) * PANEL_LABEL_LEN);
        list->itemCount     = need;
    }
    config->listFromCount++;
}

static void refill_dial_names(tPanelConfig * config, uint32_t index) {
    const tPanelList * list = &config->lists[index];

    for (uint32_t s = 0; s < config->sectionCount; s++) {
        for (uint32_t d = 0; d < config->sections[s].dialCount; d++) {
            tPanelDial * dial = &config->sections[s].dials[d];

            if ((dial->nameList == (int32_t)index) && dial->names && !dial->sampleBank) {
                memcpy(dial->names, list->items, (size_t)((dial->nameCount < list->itemCount) ? dial->nameCount : list->itemCount) * PANEL_LABEL_LEN);
                dial->namesWidth = 0.0;
            }
        }
    }
}

bool panel_lists_follow_dump(tPanelConfig * config, const uint8_t * dump, uint32_t length) {
    bool changed = false;

    for (uint32_t i = 0; i < config->listFromCount; i++) {
        tListFrom *        from   = &config->listFroms[i];
        tPanelList *       list   = &config->lists[from->list];
        int32_t            pick   = ((from->dumpOffset >= 0) && ((uint32_t)from->dumpOffset < length)) ? dump[from->dumpOffset] : -1;
        const tPanelList * source = NULL;

        if ((pick < 0) || (pick == from->picked)) {
            continue;
        }

        if ((pick < (int32_t)from->choiceCount) && (from->choices[pick] >= 0)) {
            source = &config->lists[from->choices[pick]];
        }

        for (uint32_t n = 0; n < from->span; n++) {
            char * item = list->items[from->at + n];
            bool   has  = (source != NULL) && (n < source->itemCount) && (source->items[n][0] != '\0');

            item[0]                       = '\0';
            list->ranges[from->at + n][0] = (has && source->ranges) ? source->ranges[n][0] : 0;
            list->ranges[from->at + n][1] = (has && source->ranges) ? source->ranges[n][1] : 0;

            if (has) {
                snprintf(item, PANEL_LABEL_LEN, "%s%.*s", from->prefix, (int)(PANEL_LABEL_LEN - 1 - strlen(from->prefix)), source->items[n]);
            }
        }

        from->picked = pick;
        refill_dial_names(config, from->list);
        changed      = true;
    }

    return changed;
}

void panel_dials_follow_ranges(tPanelConfig * config) {
    for (uint32_t s = 0; s < config->sectionCount; s++) {
        for (uint32_t d = 0; d < config->sections[s].dialCount; d++) {
            tPanelDial *       dial  = &config->sections[s].dials[d];

            if (dial->rangeDial == NULL) {
                continue;
            }
            const tPanelList * list  = &config->lists[dial->rangeDial->nameList];
            uint32_t           item  = get_panel_dial_value(dial->rangeDial);
            int32_t            least = (list->ranges && (item < list->itemCount)) ? list->ranges[item][0] : 0;
            int32_t            most  = (list->ranges && (item < list->itemCount)) ? list->ranges[item][1] : 0;

            if (most <= least) {
                least = -99;
                most  = 99;
            }
            dial->storageOffset = least;
            dial->displayOffset = -least;
            dial->max           = (uint32_t)(most - least) + 1;
        }
    }
}

// ── "text", "storeObject" - panelConfig.h notes §87, §88 ──────────────────────
static void parse_text_field(tPanelSection * section, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    if (!section || (tokenCount != 8) || section->text.present) {
        LOG_ERROR("panelConfig line %u: expected 'text <label> <dump offset> <length> <col> <row> <columns> <lines>', one to a section\n", lineNo);
        return;
    }
    snprintf(section->text.label, sizeof(section->text.label), "%s", tokens[1]);
    section->text.present = true;
    section->text.offset  = layout_int(tokens[2]);
    section->text.length  = layout_count_to(tokens[3], PANEL_MAX_TEXT);
    section->text.col     = layout_real(tokens[4]);
    section->text.row     = layout_real(tokens[5]);
    section->text.columns = layout_real(tokens[6]);
    section->text.lines   = layout_count_to(tokens[7], PANEL_MAX_TEXT_LINES);
}

static int32_t find_dump_block(const tPanelConfig * config, const char * name) {
    for (uint32_t b = 0; b < config->dumpBlockCount; b++) {
        if (strcmp(config->dumpBlocks[b].name, name) == 0) {
            return (int32_t)b;
        }
    }

    return -1;
}

static void parse_store_banks(tStoreObject * object, char * spec, uint32_t lineNo) {
    for (char * item = strtok(spec, ","); item; item = strtok(NULL, ",")) {
        char * number = strchr(item, ':');

        if (!number || (object->bankCount >= PANEL_MAX_STORE_BANKS)) {
            LOG_ERROR("panelConfig line %u: bank '%s' has no ':', or there are more than %u\n", lineNo, item, (unsigned)PANEL_MAX_STORE_BANKS);
            return;
        }
        char * heard  = strchr(number + 1, ':');

        snprintf(object->banks[object->bankCount].name, sizeof(object->banks[0].name), "%.*s", (int)(number - item), item);
        object->banks[object->bankCount].number            = (uint8_t)strtoul(number + 1, NULL, 16);
        object->banks[object->bankCount++].performanceBank = heard ? layout_int(heard + 1) : -1;
    }
}

static void parse_store_object(tPanelConfig * config, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    int32_t        block  = ((tokenCount >= 6) && (strcmp(tokens[2], "-") != 0)) ? find_dump_block(config, tokens[2]) : -1;

    if (  (tokenCount < 6) || (config->storeObjectCount >= PANEL_MAX_STORE_OBJECTS)
       || ((block < 0) && (strcmp(tokens[2], "-") != 0))) {
        LOG_ERROR("panelConfig line %u: expected 'storeObject <name> <dump block or -> <object> <name object> <name length> ...', after the block\n", lineNo);
        return;
    }
    tStoreObject * object = &config->storeObjects[config->storeObjectCount++];

    snprintf(object->name, sizeof(object->name), "%s", tokens[1]);
    object->dumpBlock   = block;
    object->object      = (uint8_t)strtoul(tokens[3], NULL, 16);
    object->nameObject  = (uint8_t)strtoul(tokens[4], NULL, 16);
    object->nameLen     = layout_count(tokens[5]);
    object->performance = -1;

    for (uint32_t t = 6; t < tokenCount; t++) {
        char key[32];
        char val[PANEL_TOKEN_LEN];

        if (!split_kv(tokens[t], key, sizeof(key), val, sizeof(val))) {
            LOG_ERROR("panelConfig line %u: expected key=value in storeObject, got '%s'\n", lineNo, tokens[t]);
        } else if (strcmp(key, "banks") == 0) {
            parse_store_banks(object, val, lineNo);
        } else if (strcmp(key, "slots") == 0) {
            char * comma = strchr(val, ',');

            object->firstSize = layout_count(val);
            object->size      = comma ? layout_count(comma + 1) : object->firstSize;
        } else if (strcmp(key, "performance") == 0) {
            object->performance = layout_int(val);
        } else {
            LOG_ERROR("panelConfig line %u: unknown storeObject attribute '%s'\n", lineNo, key);
        }
    }
}

static bool find_section_colour(tPanelSection * section, const char * name, tRgb * outColour) {
    for (uint32_t i = 0; i < section->colourCount; i++) {
        if (strcmp(section->colours[i].name, name) == 0) {
            *outColour = section->colours[i].colour;
            return true;
        }
    }

    // notes §15
    static const struct {
        const char * name;
        tRgb         colour;
    } kShared[] = {{"plugin", RGB_SECTION_PLUGIN}, {"output", RGB_SECTION_OUTPUT}, {"play", RGB_SECTION_PLAY}, {"control", RGB_SECTION_CONTROL}};

    for (size_t i = 0; i < sizeof(kShared) / sizeof(kShared[0]); i++) {
        if (strcmp(kShared[i].name, name) == 0) {
            *outColour = kShared[i].colour;
            return true;
        }
    }

    return false;
}

// ── "scale <name> <unit> key=value ..." - panelConfig.h notes §66 ──────────────
static int32_t find_scale_index(const tPanelConfig * config, const char * name) {
    for (uint32_t i = 0; i < config->scaleCount; i++) {
        if (strcmp(config->scales[i].name, name) == 0) {
            return (int32_t)i;
        }
    }

    return -1;
}

static void parse_scale_points(tPanelScale * scale, char * spec, uint32_t lineNo) {
    for (char * item = strtok(spec, ","); item; item = strtok(NULL, ",")) {
        char * colon = strchr(item, ':');

        if (!colon || (scale->pointCount >= PANEL_MAX_SCALE_POINTS)) {
            LOG_ERROR("panelConfig line %u: scale point '%s' has no ':', or there are more than %u\n", lineNo, item, (unsigned)PANEL_MAX_SCALE_POINTS);
            continue;
        }
        double at    = layout_real(item);

        if ((scale->pointCount > 0) && (at <= scale->points[scale->pointCount - 1].at)) {
            LOG_ERROR("panelConfig line %u: scale point '%s' is not above the one before\n", lineNo, item);
            continue;
        }
        scale->points[scale->pointCount].at      = at;
        scale->points[scale->pointCount++].value = layout_real(colon + 1);
    }
}

static void parse_scale_words(tPanelScale * scale, char * spec, uint32_t lineNo) {
    for (char * item = strtok(spec, ","); item; item = strtok(NULL, ",")) {
        char * colon = strchr(item, ':');

        if (!colon || (scale->wordCount >= PANEL_MAX_SCALE_WORDS)) {
            LOG_ERROR("panelConfig line %u: scale text '%s' has no ':', or there are more than %u\n", lineNo, item, (unsigned)PANEL_MAX_SCALE_WORDS);
            continue;
        }
        scale->words[scale->wordCount].at = layout_count(item);
        snprintf(scale->words[scale->wordCount].text, sizeof(scale->words[0].text), "%s", colon + 1);
        scale->wordCount++;
    }
}

static void parse_scale_line(tPanelConfig * config, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    if ((tokenCount < 4) || (config->scaleCount >= PANEL_MAX_SCALES)) {
        LOG_ERROR("panelConfig line %u: expected 'scale <name> <unit> points=...', and at most %u of them\n", lineNo, (unsigned)PANEL_MAX_SCALES);
        return;
    }
    tPanelScale * scale = &config->scales[config->scaleCount++];

    snprintf(scale->name, sizeof(scale->name), "%s", tokens[1]);
    snprintf(scale->unit, sizeof(scale->unit), "%s", tokens[2]);

    for (uint32_t i = 3; i < tokenCount; i++) {
        char key[32];
        char val[PANEL_TOKEN_LEN];

        if (!split_kv(tokens[i], key, sizeof(key), val, sizeof(val))) {
            LOG_ERROR("panelConfig line %u: expected key=value in scale, got '%s'\n", lineNo, tokens[i]);
        } else if (strcmp(key, "points") == 0) {
            parse_scale_points(scale, val, lineNo);
        } else if (strcmp(key, "text") == 0) {
            parse_scale_words(scale, val, lineNo);
        } else if (strcmp(key, "logX") == 0) {
            scale->logX = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "logY") == 0) {
            scale->logY = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "signed") == 0) {
            scale->isSigned = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "places") == 0) {
            scale->places = layout_count_to(val, 6);
        } else {
            LOG_ERROR("panelConfig line %u: unknown scale key '%s'\n", lineNo, key);
        }
    }
}

// "NAME,NAME@dial:value,NAME@dial:value+dial:value"
static void parse_scale_uses(const tPanelConfig * config, tPanelDial * dial, char * spec, uint32_t lineNo) {
    uint32_t count = 1;

    for (const char * c = spec; *c; c++) {
        count += (*c == ',') ? 1 : 0;
    }

    free(dial->scales);
    dial->scales     = calloc(count, sizeof(tPanelScaleUse));
    dial->scaleCount = 0;

    if (!dial->scales) {
        return;
    }

    for (char * item = strtok(spec, ","); item; item = strtok(NULL, ",")) {
        tPanelScaleUse * use   = &dial->scales[dial->scaleCount];
        char *           when  = strchr(item, '@');

        if (when) {
            *when++ = '\0';
        }
        int32_t          index = find_scale_index(config, item);

        if (index < 0) {
            LOG_ERROR("panelConfig line %u: unknown scale '%s'\n", lineNo, item);
            continue;
        }
        use->scale = (uint32_t)index;

        for (uint32_t w = 0; when && (w < PANEL_MAX_SCALE_WHEN); w++) {
            char * next  = strchr(when, '+');

            if (next) {
                *next++ = '\0';
            }
            char * colon = strchr(when, ':');

            if (colon) {
                *colon            = '\0';
                snprintf(use->whenDial[w], sizeof(use->whenDial[w]), "%s", when);
                use->whenValue[w] = layout_count(colon + 1);
            } else {
                LOG_ERROR("panelConfig line %u: scale condition '%s' has no ':'\n", lineNo, when);
            }
            when = next;
        }

        dial->scaleCount++;
    }
}

// ── "dial <id> key=value ..." ────────────────────────────────────────────────
static void parse_dial_line(const tPanelConfig * config, tPanelSection * section, double * pendingGap, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    if (tokenCount < 2) {
        LOG_ERROR("panelConfig line %u: 'dial' with no id\n", lineNo);
        return;
    }

    if (section->dialCount >= PANEL_MAX_DIALS) {
        LOG_ERROR("panelConfig line %u: too many dials in section (max %u)\n", lineNo, (unsigned)PANEL_MAX_DIALS);
        return;
    }
    tPanelDial * dial = &section->dials[section->dialCount++];

    memset(dial, 0, sizeof(*dial));
    strncpy(dial->id, tokens[1], sizeof(dial->id) - 1);
    dial->gapBefore   = *pendingGap;
    *pendingGap       = 0.0;
    dial->dumpOffset  = -1;               // not present in a program dump unless "dumpOffset=" says otherwise
    dial->dumpMask    = 0xFF;             // whole byte by default
    dial->nameList    = -1;
    dial->nrpnMsb     = -1;
    dial->nrpnList    = -1;
    dial->nrpnScale   = 1;
    dial->dumpOffset2 = -1;               // no second bit-location chunk unless "dumpOffset2=" says otherwise
    dial->gridCol     = -1.0;             // not grid-positioned unless "col=" says otherwise
    dial->gridRow     = -1.0;
    dial->colour      = (tRgb)RGB_GREY_7; // neutral, matches an off toggle — overwritten below if "color=" says otherwise; a names= dial with no color= would otherwise render/menu as unset black (see voyager.txt's own notes on this)

    for (uint32_t i = 2; i < tokenCount; i++) {
        char key[32];
        char val[PANEL_TOKEN_LEN];

        if (!split_kv(tokens[i], key, sizeof(key), val, sizeof(val))) {
            LOG_ERROR("panelConfig line %u: expected key=value, got '%s'\n", lineNo, tokens[i]);
            continue;
        }

        if (strcmp(key, "label") == 0) {
            strncpy(dial->label, val, sizeof(dial->label) - 1);
        } else if (strcmp(key, "color") == 0) {
            strncpy(dial->colourName, val, sizeof(dial->colourName) - 1);

            if (!find_section_colour(section, val, &dial->colour)) {
                LOG_ERROR("panelConfig line %u: unknown colour '%s'\n", lineNo, val);
            }
        } else if (strcmp(key, "max") == 0) {
            dial->max = layout_count(val);

            if (dial->max < 2) {
                LOG_ERROR("panelConfig line %u: max=%s, a dial needs at least two positions\n", lineNo, val);
                dial->max = 2;
            }
        } else if (strcmp(key, "variantMax") == 0) {
            dial->variantMax = layout_count(val);
        } else if (strcmp(key, "names") == 0) {
            static char names[PANEL_MAX_NAMES][PANEL_LABEL_LEN];

            if (val[0] == '@') {
                // notes §9
                dial->nameCount = copy_list_items(config, val + 1, names, PANEL_MAX_NAMES);
                dial->nameList  = find_list_index(config, val + 1);

                if (dial->nameCount == 0) {
                    LOG_ERROR("panelConfig line %u: unknown or empty list '%s'\n", lineNo, val + 1);
                }
            } else {
                dial->nameCount = split_csv(val, names, PANEL_MAX_NAMES);
            }
            // notes §11
            free(dial->names);
            dial->names   = (dial->nameCount > 0) ? malloc((size_t)dial->nameCount * PANEL_LABEL_LEN) : NULL;

            if (dial->names) {
                memcpy(dial->names, names, (size_t)dial->nameCount * PANEL_LABEL_LEN);
            } else {
                dial->nameCount = 0;
            }
            dial->display = dialDisplayNames;
        } else if (strcmp(key, "display") == 0) {
            if (strcmp(val, "raw") == 0) {
                dial->display = dialDisplayRaw;
            } else if (strcmp(val, "ccnative") == 0) {
                dial->display = dialDisplayCcNative;
            } else if (strcmp(val, "hiLo") == 0) {
                dial->display = dialDisplaySignedHiLo;
            } else if (strcmp(val, "note") == 0) {
                dial->display = dialDisplayNote;
            } else if (strcmp(val, "signed") == 0) {
                dial->display = dialDisplaySigned;
            } else {
                LOG_ERROR("panelConfig line %u: unknown display '%s'\n", lineNo, val);
            }
        } else if (strcmp(key, "offset") == 0) {
            dial->storageOffset = layout_int(val);
            dial->value         = (uint32_t)dial->storageOffset;   // display 0 until the device says otherwise
        } else if (strcmp(key, "displayOffset") == 0) {
            dial->displayOffset = layout_int(val);
        } else if (strcmp(key, "group") == 0) {
            dial->paramGroup = layout_count(val);
        } else if (strcmp(key, "param") == 0) {
            dial->paramId = layout_count(val);
        } else if (strcmp(key, "typ") == 0) {
            dial->kronosTyp      = layout_count(val);
            dial->hasKronosParam = true; // typ= is the one attribute of the five that marks this a Kronos-param dial at all — see hasKronosParam's own comment, panelConfig.h
        } else if (strcmp(key, "soc") == 0) {
            dial->kronosSoc = layout_count(val);
        } else if (strcmp(key, "sub") == 0) {
            dial->kronosSub = layout_count(val);
        } else if (strcmp(key, "pid") == 0) {
            dial->kronosPid = layout_count(val);
        } else if (strcmp(key, "idx") == 0) {
            dial->kronosIdx = layout_count(val);
        } else if (strcmp(key, "pack") == 0) {
            char * next = val;

            while ((next != NULL) && (dial->packCount < PANEL_MAX_PACK)) {
                char * colon = strchr(next, ':');

                if (!colon) {
                    LOG_ERROR("panelConfig line %u: expected 'pack=<dial>:<first bit>,...'\n", lineNo);
                    break;
                }
                snprintf(dial->packDial[dial->packCount], PANEL_ID_LEN, "%.*s", (int)(colon - next), next);
                dial->packShift[dial->packCount++] = (uint32_t)strtoul(colon + 1, NULL, 10);
                next                               = strchr(colon, ',');
                next                               = (next != NULL) ? next + 1 : NULL;
            }
        } else if (strcmp(key, "local") == 0) {
            dial->local = (layout_count(val) != 0);
        } else if (strcmp(key, "wire") == 0) {
            for (char * item = val; (item != NULL) && (dial->wireCount < PANEL_MAX_WIRE);) {
                char * comma = strchr(item, ',');

                if (comma != NULL) {
                    *comma = '\0';
                }

                if (isdigit((unsigned char)item[0])) {
                    dial->wire[dial->wireCount] = (uint8_t)layout_count(item);
                } else {
                    strncpy(dial->wireDial, item, sizeof(dial->wireDial) - 1);
                }
                dial->wireCount++;
                item = (comma != NULL) ? comma + 1 : NULL;
            }
        } else if (strcmp(key, "subFrom") == 0) {
            dial->subFrom = layout_count_to(val, 15);
        } else if (strcmp(key, "rangeOf") == 0) {
            strncpy(dial->rangeOf, val, sizeof(dial->rangeOf) - 1);
        } else if (strcmp(key, "reread") == 0) {
            dial->reread = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "sampleKind") == 0) {
            dial->sampleKind = layout_count(val);
        } else if (strcmp(key, "sampleBankOffset") == 0) {
            dial->sampleBankOffset = layout_int(val);
        } else if (strcmp(key, "sampleBank") == 0) {
            dial->sampleBank = (layout_count(val) != 0);
            free(dial->names);
            dial->names      = NULL;
            dial->nameCount  = 0;
            dial->display    = dialDisplayNames;
            dial->asMenu     = true;
        } else if (strcmp(key, "cc") == 0) {
            dial->ccNumber = layout_count(val);
        } else if (strcmp(key, "ccLsb") == 0) {
            dial->ccLsbNumber = layout_count(val);
        } else if (strcmp(key, "nativeMax") == 0) {
            dial->nativeMax = layout_count(val);
        } else if (strcmp(key, "dumpOffset") == 0) {
            dial->dumpOffset = layout_int(val);
        } else if (strcmp(key, "dumpPart") == 0) {
            dial->dumpPart = layout_count(val);
        } else if (strcmp(key, "dumpWord") == 0) {
            dial->dumpWord = (layout_count(val) != 0);
        } else if (strcmp(key, "nrpn") == 0) {
            dial->hasNrpn = true;
            dial->nrpn    = layout_count_to(val, 0x3FFF);
        } else if (strcmp(key, "nrpnMsb") == 0) {
            dial->nrpnMsb = (int32_t)layout_count_to(val, 127);
        } else if (strcmp(key, "nrpnList") == 0) {
            for (uint32_t i = 0; i < config->sendListCount; i++) {
                if (strcmp(config->sendLists[i].name, val) == 0) {
                    dial->nrpnList = (int32_t)i;
                }
            }
        } else if (strcmp(key, "nrpnScale") == 0) {
            dial->nrpnScale = layout_count_to(val, 1024);
        } else if (strcmp(key, "dumpFirst") == 0) {
            dial->dumpFirst = layout_count(val);
        } else if (strcmp(key, "dumpStep") == 0) {
            dial->dumpStep = layout_count(val);
        } else if (strcmp(key, "dumpShift") == 0) {
            dial->dumpShift = layout_count_to(val, 31);
        } else if (strcmp(key, "dumpMask") == 0) {
            dial->dumpMask = layout_count(val);
        } else if (strcmp(key, "dumpBitOffset") == 0) {
            dial->dumpBitOffset = layout_count(val);
        } else if (strcmp(key, "dumpBitWidth") == 0) {
            dial->dumpBitWidth = layout_count_to(val, 16);
        } else if (strcmp(key, "dumpOffset2") == 0) {
            dial->dumpOffset2 = layout_int(val);
        } else if (strcmp(key, "dumpBitOffset2") == 0) {
            dial->dumpBitOffset2 = layout_count(val);
        } else if (strcmp(key, "dumpBitWidth2") == 0) {
            dial->dumpBitWidth2 = layout_count_to(val, 16);
        } else if (strcmp(key, "dumpNativeMax") == 0) {
            dial->dumpNativeMax = layout_count(val);
        } else if (strcmp(key, "dumpInvert") == 0) {
            dial->dumpInvert = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "dumpSigned") == 0) {
            dial->dumpSigned = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "col") == 0) {
            dial->gridCol = layout_real(val);
        } else if (strcmp(key, "row") == 0) {
            dial->gridRow = layout_real(val);
        } else if (strcmp(key, "noLabel") == 0) {
            dial->noLabel = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "readOnly") == 0) {
            dial->readOnly = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "asDial") == 0) {
            dial->asDial = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "asMenu") == 0) {
            dial->asMenu = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "soundWord") == 0) {
            dial->soundWord = layout_count(val);
        } else if (strcmp(key, "soundScale") == 0) {
            dial->soundScale = layout_count(val);
        } else if (strcmp(key, "bySound") == 0) {
            dial->bySound = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "ccShare") == 0) {
            dial->ccShare = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "wireSigned") == 0) {
            dial->wireSigned = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "linkedMaxDial") == 0) {
            strncpy(dial->linkedMaxDialId, val, sizeof(dial->linkedMaxDialId) - 1);
        } else if (strcmp(key, "linkedMinDial") == 0) {
            strncpy(dial->linkedMinDialId, val, sizeof(dial->linkedMinDialId) - 1);
        } else if (strcmp(key, "disableUnless") == 0) {
            // notes §3
            const char * colon = strchr(val, ':');

            if (colon) {
                size_t       idLen = (size_t)(colon - val);

                if (idLen >= sizeof(dial->disabledUnlessDialId)) {
                    idLen = sizeof(dial->disabledUnlessDialId) - 1;
                }
                memcpy(dial->disabledUnlessDialId, val, idLen);
                dial->disabledUnlessDialId[idLen] = '\0';
                const char * dash  = NULL;

                dial->disabledUnlessValue         = layout_count(colon + 1);
                dash                              = strchr(colon + 1, '-');
                dial->disabledUnlessMax           = dash ? layout_count(dash + 1) : dial->disabledUnlessValue;
            } else {
                LOG_ERROR("panelConfig line %u: disableUnless missing ':<value>' — '%s'\n", lineNo, val);
            }
        } else if (strcmp(key, "scale") == 0) {
            parse_scale_uses(config, dial, val, lineNo);
        } else if (strcmp(key, "hiLoOffset") == 0) {
            dial->hiLoOffset = layout_int(val);
        } else if (strcmp(key, "hiLoCoarseScale") == 0) {
            dial->hiLoCoarseScale = layout_count(val);
        } else if (strcmp(key, "hiLoFineScale") == 0) {
            dial->hiLoFineScale = layout_count(val);
        } else {
            LOG_ERROR("panelConfig line %u: unknown dial attribute '%s'\n", lineNo, key);
        }
    }
}

// ── "color <name> <r> <g> <b>" ───────────────────────────────────────────────
// notes §13
static void parse_graph_points(tPanelGraph * graph, const char * spec, uint32_t lineNo) {
    char         item[PANEL_TOKEN_LEN];
    const char * p = spec;

    graph->pointCount = 0;

    while (*p && (graph->pointCount < PANEL_GRAPH_MAX_POINTS)) {
        tGraphPointSpec * point = &graph->points[graph->pointCount++];
        const char *      end   = strchr(p, ';');
        size_t            len   = end ? (size_t)(end - p) : strlen(p);

        memset(point, 0, sizeof(*point));
        snprintf(item, sizeof(item), "%.*s", (int)len, p);

        for (char * part = strtok(item, ","); part; part = strtok(NULL, ",")) {
            char *       eq  = strchr(part, '=');

            if (!eq) {
                LOG_ERROR("panelConfig line %u: graph point part '%s' has no '='\n", lineNo, part);
                continue;
            }
            *eq = '\0';
            const char * val = eq + 1;
            bool         num = (*val == '-') || (*val == '.') || ((*val >= '0') && (*val <= '9'));

            if (strcmp(part, "x") == 0) {
                point->xSegments = layout_real(val);
            } else if (strcmp(part, "t") == 0) {
                strncpy(point->tDial, val, sizeof(point->tDial) - 1);
            } else if (strcmp(part, "X") == 0) {
                strncpy(point->xDial, val, sizeof(point->xDial) - 1);
            } else if ((strcmp(part, "y") == 0) && num) {
                point->yConst = layout_real(val);
            } else if (strcmp(part, "y") == 0) {
                strncpy(point->yDial, val, sizeof(point->yDial) - 1);
            } else {
                LOG_ERROR("panelConfig line %u: unknown graph point part '%s'\n", lineNo, part);
            }
        }

        p += len + (end ? 1 : 0);
    }
}

// panelConfig.h notes §60: "a33:2,a34:8" - a dial id, and for bit fields how many bits
static uint32_t parse_steps_fields(tStepsField * fields, const char * spec, bool withBits, uint32_t lineNo) {
    char     item[PANEL_TOKEN_LEN];
    uint32_t count = 0;

    snprintf(item, sizeof(item), "%s", spec);

    for (char * part = strtok(item, ","); part && (count < PANEL_STEPS_MAX_FIELDS); part = strtok(NULL, ",")) {
        tStepsField * field = &fields[count++];
        char *        colon = strchr(part, ':');

        memset(field, 0, sizeof(*field));

        if (colon) {
            *colon      = '\0';
            field->bits = layout_count(colon + 1);
        }
        strncpy(field->dial, part, sizeof(field->dial) - 1);

        if (withBits && (field->bits == 0)) {
            LOG_ERROR("panelConfig line %u: steps bit field '%s' needs ':<bits>'\n", lineNo, part);
        }
    }

    return count;
}

static void parse_steps_line(tPanelSteps * steps, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    steps->present = true;
    steps->width   = 720.0;
    steps->height  = 240.0;
    steps->count   = 16;
    steps->stride  = 1;

    for (uint32_t i = 1; i < tokenCount; i++) {
        char key[64];
        char val[PANEL_TOKEN_LEN];

        if (!split_kv(tokens[i], key, sizeof(key), val, sizeof(val))) {
            LOG_ERROR("panelConfig line %u: expected key=value in steps, got '%s'\n", lineNo, tokens[i]);
            continue;
        }

        if (strcmp(key, "width") == 0) {
            steps->width = layout_real(val);
        } else if (strcmp(key, "height") == 0) {
            steps->height = layout_real(val);
        } else if (strcmp(key, "count") == 0) {
            steps->count = layout_count(val);
        } else if (strcmp(key, "stride") == 0) {
            steps->stride = layout_count(val);
        } else if (strcmp(key, "bits") == 0) {
            steps->bitFieldCount = parse_steps_fields(steps->bitFields, val, true, lineNo);
        } else if (strcmp(key, "bars") == 0) {
            steps->barCount = parse_steps_fields(steps->bars, val, false, lineNo);
        } else if (strcmp(key, "length") == 0) {
            strncpy(steps->length, val, sizeof(steps->length) - 1);
        } else if (strcmp(key, "lengthAdd") == 0) {
            steps->lengthAdd = layout_count(val);
        } else {
            LOG_ERROR("panelConfig line %u: unknown steps key '%s'\n", lineNo, key);
        }
    }

    if (steps->count == 0) {
        steps->count = 1;
    }
}

static bool parse_waves_head(tWaveFormat * format, const char * spec) {
    char   copy[PANEL_TOKEN_LEN];
    char * save = NULL;

    format->deviceAt = format->slotAt = format->waveAt = -1;
    snprintf(copy, sizeof(copy), "%s", spec);

    for (char * part = strtok_r(copy, " ", &save); part != NULL; part = strtok_r(NULL, " ", &save)) {
        int32_t at = (int32_t)format->headLen;

        if (at >= WAVE_TABLE_HEAD) {
            return false;
        }

        if (strcmp(part, "slot") == 0) {
            format->slotAt = at;
        } else if (strcmp(part, "wave") == 0) {
            format->waveAt = at;
        } else if (strncmp(part, "any:", 4) == 0) {
            format->deviceAt = at;
            format->head[at] = (uint8_t)strtoul(part + 4, NULL, 16);
        } else {
            format->head[at] = (uint8_t)strtoul(part, NULL, 16);
        }
        format->headLen++;
    }

    return (format->headLen > 1) && (format->head[0] == 0xF0) && (format->waveAt >= 0);
}

// notes §71
static void parse_waves_line(tPanelWaves * waves, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    bool headed = false;

    waves->gapMs        = 150;
    waves->format.slots = 1;
    strcpy(waves->slotName, "Slot");

    for (uint32_t i = 1; i < tokenCount; i++) {
        char key[64];
        char val[PANEL_TOKEN_LEN];

        if (!split_kv(tokens[i], key, sizeof(key), val, sizeof(val))) {
            LOG_ERROR("panelConfig line %u: expected key=value in waves, got '%s'\n", lineNo, tokens[i]);
            continue;
        }

        if (strcmp(key, "head") == 0) {
            headed = parse_waves_head(&waves->format, val);
        } else if (strcmp(key, "slotFirst") == 0) {
            waves->format.slotFirst = layout_count(val);
        } else if (strcmp(key, "slots") == 0) {
            waves->format.slots = layout_count(val);
        } else if (strcmp(key, "slotName") == 0) {
            snprintf(waves->slotName, sizeof(waves->slotName), "%s", val);
        } else if (strcmp(key, "nameLen") == 0) {
            waves->format.nameLen = layout_count(val);
        } else if (strcmp(key, "tail") == 0) {
            waves->format.tail = layout_count(val);
        } else if (strcmp(key, "sumFrom") == 0) {
            waves->format.sumFrom = layout_count(val);
        } else if (strcmp(key, "gapMs") == 0) {
            waves->gapMs = layout_count(val);
        } else {
            LOG_ERROR("panelConfig line %u: unknown waves key '%s'\n", lineNo, key);
        }
    }

    waves->present = headed && (waves->format.nameLen <= WAVE_TABLE_NAME) && (waves->format.tail <= 8) && (waves->format.slots >= 1) && (waves->format.slots <= 128);

    if (!waves->present) {
        LOG_ERROR("panelConfig line %u: 'waves' needs head=\"F0 ... slot wave ...\" and sizes that fit\n", lineNo);
    }
}

// "bank" and "place" stand where they go, "*" for any byte, "any:7F" for one sent so and matching any
static int32_t parse_library_head(int32_t * head, int32_t * bankAt, int32_t * placeAt, const char * spec) {
    char    copy[PANEL_TOKEN_LEN];
    char *  save   = NULL;
    int32_t length = 0;

    *bankAt = *placeAt = -1;
    snprintf(copy, sizeof(copy), "%s", spec);

    for (char * part = strtok_r(copy, " ", &save); part != NULL; part = strtok_r(NULL, " ", &save)) {
        if (length == SOUND_LIBRARY_HEAD) {
            return 0;
        }

        if (strcmp(part, "bank") == 0) {
            *bankAt = length;
        } else if (strcmp(part, "place") == 0) {
            *placeAt = length;
        } else if (strcmp(part, "*") == 0) {
            head[length] = SOUND_LIBRARY_ANY;
        } else if (strncmp(part, "any:", 4) == 0) {
            head[length] = SOUND_LIBRARY_ANY | (int32_t)(strtoul(part + 4, NULL, 16) & 0x7F);
        } else {
            head[length] = (int32_t)(strtoul(part, NULL, 16) & 0xFF);
        }
        length++;
    }

    return length;
}

// notes §90: more of the same name add to it
static void parse_send_list(tPanelConfig * config, const char * name, const char * values) {
    tSendList * list = NULL;

    for (uint32_t i = 0; i < config->sendListCount; i++) {
        if (strcmp(config->sendLists[i].name, name) == 0) {
            list = &config->sendLists[i];
        }
    }

    if (list == NULL) {
        if (config->sendListCount >= PANEL_MAX_SEND_LISTS) {
            LOG_ERROR("panelConfig: too many 'sendList's, %s left out\n", name);
            return;
        }
        list = &config->sendLists[config->sendListCount++];
        snprintf(list->name, sizeof(list->name), "%s", name);
    }

    for (const char * at = values; (at != NULL) && (*at != '\0') && (list->count < PANEL_SEND_LIST_LEN); at = strchr(at, ',')) {
        at                         += (*at == ',') ? 1 : 0;
        list->values[list->count++] = (uint16_t)(strtoul(at, NULL, 16) & 0x3FFF);
    }
}

// notes §89: "bank", "place", "at" and "count" stand where they go
static void parse_chunk_message(tChunkMessage * message, const char * spec) {
    char   copy[PANEL_TOKEN_LEN];
    char * save = NULL;

    memset(message, 0, sizeof(*message));
    message->bankAt = message->placeAt = message->atAt = message->countAt = -1;
    snprintf(copy, sizeof(copy), "%s", spec);

    for (char * part = strtok_r(copy, " ", &save); (part != NULL) && (message->length < SOUND_LIBRARY_SHORT); part = strtok_r(NULL, " ", &save)) {
        if (strcmp(part, "bank") == 0) {
            message->bankAt = message->length;
        } else if (strcmp(part, "place") == 0) {
            message->placeAt = message->length;
        } else if (strcmp(part, "at") == 0) {
            message->atAt = message->length;
        } else if (strcmp(part, "count") == 0) {
            message->countAt = message->length;
        } else {
            message->bytes[message->length] = (uint8_t)strtoul(part, NULL, 16);
        }
        message->length++;
    }
}

static bool parse_chunked_key(tChunkedFormat * chunked, const char * key, const char * val) {
    if (strcmp(key, "wrap") == 0) {
        tChunkMessage head;

        parse_chunk_message(&head, val);
        chunked->present    = true;
        chunked->headLength = head.length;
        memcpy(chunked->head, head.bytes, sizeof(chunked->head));
    } else if (strcmp(key, "open") == 0) {
        parse_chunk_message(&chunked->open, val);
    } else if (strcmp(key, "opened") == 0) {
        parse_chunk_message(&chunked->opened, val);
    } else if (strcmp(key, "ask") == 0) {
        parse_chunk_message(&chunked->request, val);
    } else if (strcmp(key, "chunk") == 0) {
        parse_chunk_message(&chunked->chunk, val);
    } else if (strcmp(key, "ack") == 0) {
        parse_chunk_message(&chunked->ack, val);
    } else if (strcmp(key, "close") == 0) {
        parse_chunk_message(&chunked->close, val);
    } else if (strcmp(key, "placeBytes") == 0) {
        chunked->slotIn = -1;
        sscanf(val, "%d %d %d", &chunked->bankIn, &chunked->placeIn, &chunked->slotIn);
    } else {
        return false;
    }
    return true;
}

// notes §72
static void parse_library_line(tPanelLibrary * library, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    tSoundLibraryFormat * format = &library->format;

    format->sumFrom    = 1;
    format->sumAny     = -1;
    format->banks      = 1;
    format->perBank    = 128;
    format->gapMs      = 50;
    format->categoryAt = -1;

    for (uint32_t i = 1; i < tokenCount; i++) {
        char key[64];
        char val[PANEL_TOKEN_LEN];

        if (!split_kv(tokens[i], key, sizeof(key), val, sizeof(val))) {
            LOG_ERROR("panelConfig line %u: expected key=value in library, got '%s'\n", lineNo, tokens[i]);
            continue;
        }

        if (strcmp(key, "request") == 0) {
            format->requestLength = parse_library_head(format->request, &format->requestBankAt, &format->requestPlaceAt, val);
        } else if (strcmp(key, "reply") == 0) {
            format->replyLength = parse_library_head(format->reply, &format->replyBankAt, &format->replyPlaceAt, val);
        } else if (strcmp(key, "length") == 0) {
            format->length = (int32_t)layout_count(val);
        } else if (strcmp(key, "sumFrom") == 0) {
            format->sumFrom = (int32_t)layout_count(val);
        } else if (strcmp(key, "sumAny") == 0) {
            format->sumAny = (int32_t)layout_count(val);
        } else if (strcmp(key, "banks") == 0) {
            format->banks = (int32_t)layout_count(val);
        } else if (strcmp(key, "perBank") == 0) {
            format->perBank = (int32_t)layout_count(val);
        } else if (strcmp(key, "nameAt") == 0) {
            format->nameAt = (int32_t)layout_count(val);
        } else if (strcmp(key, "nameLen") == 0) {
            format->nameLength = (int32_t)layout_count(val);
        } else if (strcmp(key, "categoryAt") == 0) {
            format->categoryAt = (int32_t)layout_count(val);
        } else if (strcmp(key, "gapMs") == 0) {
            format->gapMs = (int32_t)layout_count(val);
        } else if (parse_chunked_key(&format->chunked, key, val)) {
            continue;
        } else if (strcmp(key, "categoryDial") == 0) {
            snprintf(library->categoryDial, sizeof(library->categoryDial), "%s", val);
        } else {
            LOG_ERROR("panelConfig line %u: unknown library key '%s'\n", lineNo, key);
        }
    }

    library->present = sound_library_format_fits(format);

    if (!library->present) {
        LOG_ERROR("panelConfig line %u: 'library' needs request=\"F0 ... bank place F7\", reply=\"F0 ... bank place\" and sizes that fit\n", lineNo);
    }
}

static void parse_graph_line(tPanelGraph * graph, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    graph->present  = true;
    graph->width    = 400.0;
    graph->height   = 100.0;
    graph->segments = 1;

    for (uint32_t i = 1; i < tokenCount; i++) {
        char key[64];
        char val[PANEL_TOKEN_LEN];

        if (!split_kv(tokens[i], key, sizeof(key), val, sizeof(val))) {
            LOG_ERROR("panelConfig line %u: expected key=value in graph, got '%s'\n", lineNo, tokens[i]);
            continue;
        }

        if (strcmp(key, "width") == 0) {
            graph->width = layout_real(val);
        } else if (strcmp(key, "height") == 0) {
            graph->height = layout_real(val);
        } else if (strcmp(key, "segments") == 0) {
            graph->segments = layout_count(val);
        } else if (strcmp(key, "readOnly") == 0) {
            graph->readOnly = (strtoul(val, NULL, 0) != 0);
        } else if (strcmp(key, "points") == 0) {
            parse_graph_points(graph, val, lineNo);
        } else {
            LOG_ERROR("panelConfig line %u: unknown graph key '%s'\n", lineNo, key);
        }
    }

    if (graph->segments == 0) {
        graph->segments = 1;
    }
}

static void parse_colour_line(tPanelSection * section, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    if (tokenCount < 5) {
        LOG_ERROR("panelConfig line %u: expected 'color <name> <r> <g> <b>'\n", lineNo);
        return;
    }

    if (section->colourCount >= PANEL_MAX_COLOURS) {
        LOG_ERROR("panelConfig line %u: too many colours in section (max %u)\n", lineNo, (unsigned)PANEL_MAX_COLOURS);
        return;
    }
    tPanelColour * colour = &section->colours[section->colourCount++];

    strncpy(colour->name, tokens[1], sizeof(colour->name) - 1);
    colour->colour.red   = layout_real(tokens[2]);
    colour->colour.green = layout_real(tokens[3]);
    colour->colour.blue  = layout_real(tokens[4]);
}

// notes §67 of panelConfig.h: partEdit part=<n> from=<n> to=<n> [ccIn=1] send <bytes, dev, at, val, any:XX>
static void parse_part_edit_line(tPanelConfig * config, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    if (config->partEditCount >= PANEL_MAX_PART_EDITS) {
        LOG_ERROR("panelConfig line %u: too many partEdit lines (max %u)\n", lineNo, (unsigned)PANEL_MAX_PART_EDITS);
        return;
    }
    uint32_t at      = config->partEditCount++;
    bool     sending = false;

    for (uint32_t t = 1; t < tokenCount; t++) {
        const char * k       = tokens[t];
        char         key[32] = "";
        char         val[PANEL_TOKEN_LEN];

        if (strcmp(k, "send") == 0) {
            sending = true;
        } else if (sending && (config->partEdits[at].sendLen < 16)) {
            config->partEdits[at].send[config->partEdits[at].sendLen++] = (strcmp(k, "dev") == 0) ? PANEL_DUMP_DEVICE_BYTE
                                                                          : (strcmp(k, "at") == 0) ? PANEL_DUMP_AT_BYTE
                                                                          : (strcmp(k, "val") == 0) ? PANEL_DUMP_VALUE_BYTE
                                                                          : (strncmp(k, "any:", 4) == 0) ? (int16_t)(PANEL_DUMP_LOOSE_BYTE | (strtoul(k + 4, NULL, 16) & 0x7F))
                                                                          : (int16_t)strtoul(k, NULL, 16);
        } else if (!sending && split_kv(k, key, sizeof(key), val, sizeof(val)) && (strcmp(key, "part") == 0)) {
            config->partEdits[at].part = layout_count(val);
        } else if (!sending && (strcmp(key, "from") == 0)) {
            config->partEdits[at].from = layout_count(val);
        } else if (!sending && (strcmp(key, "to") == 0)) {
            config->partEdits[at].to = layout_count(val);
        } else if (!sending && (strcmp(key, "ccIn") == 0)) {
            config->partEdits[at].ccIn = (strtoul(val, NULL, 0) != 0);
        } else {
            LOG_ERROR("panelConfig line %u: partEdit cannot read '%s'\n", lineNo, k);
        }
    }
}

// panelConfig.h notes §91: help <places, or - for any> <labels> <words, "" for none>
static void parse_help_line(tPanelConfig * config, char tokens[][PANEL_TOKEN_LEN], uint32_t tokenCount, uint32_t lineNo) {
    bool            any   = (strcmp(tokens[1], "-") == 0);
    tSynthLibHelp * grown = NULL;

    if ((tokenCount != 4) || (tokens[1][0] == '\0') || (tokens[2][0] == '\0')) {
        LOG_ERROR("panelConfig line %u: expected 'help <places or -> <labels> <words>', each in quotes if it has spaces\n", lineNo);
        return;
    }

    if (config->helpCount >= PANEL_MAX_HELP) {
        LOG_ERROR("panelConfig line %u: too many help lines (max %u)\n", lineNo, (unsigned)PANEL_MAX_HELP);
        return;
    }

    if ((config->helpCount % 64) == 0) {
        grown        = realloc(config->help, (config->helpCount + 64) * sizeof(*grown));

        if (grown == NULL) {
            return;
        }
        config->help = grown;
    }
    config->help[config->helpCount++] = (tSynthLibHelp){
        any ? NULL : strdup(tokens[1]), strdup(tokens[2]), (tokens[3][0] != '\0') ? strdup(tokens[3]) : NULL
    };
}

static void process_line(tPanelConfig * config, tPanelSection ** currentSection, double * pendingGap, const char * line, uint32_t lineNo) {
    char         tokens[PANEL_MAX_TOKENS][PANEL_TOKEN_LEN];
    uint32_t     tokenCount = tokenize(line, tokens, PANEL_MAX_TOKENS);

    if (tokenCount == 0) {
        return; // blank line or comment-only
    }

    for (uint32_t t = tokenCount; t < PANEL_MAX_TOKENS; t++) {
        tokens[t][0] = '\0';   // a value left out reads as empty
    }

    const char * keyword    = tokens[0];

    if (strcmp(keyword, "device") == 0) {
        join_tokens(tokens, 1, tokenCount, config->deviceName, sizeof(config->deviceName));
    } else if (strcmp(keyword, "description") == 0) {
        join_tokens(tokens, 1, tokenCount, config->description, sizeof(config->description));
    } else if (strcmp(keyword, "manufacturerId") == 0) {
        // 1 value = classic single-byte ID (e.g. Korg 0x42); 3 values = an
        // "extended" ID (e.g. Novation) for manufacturers registered after
        // single-byte IDs ran out — see the tPanelConfig field comment.
        uint32_t valueCount = tokenCount - 1;

        if ((valueCount != 1) && (valueCount != 3)) {
            LOG_ERROR("panelConfig line %u: manufacturerId needs 1 or 3 byte values, got %u\n", lineNo, (unsigned)valueCount);
            valueCount = 1;
        }
        config->manufacturerIdLen = valueCount;

        for (uint32_t b = 0; b < valueCount; b++) {
            config->manufacturerId[b] = (uint8_t)strtoul(tokens[1 + b], NULL, 0);
        }
    } else if (strcmp(keyword, "familyId") == 0) {
        config->familyId = layout_count(tokens[1]);
    } else if (strcmp(keyword, "memberId") == 0) {
        config->memberId = layout_count(tokens[1]);
    } else if (strcmp(keyword, "progNameLen") == 0) {
        config->progNameLen = layout_count(tokens[1]);
    } else if (strcmp(keyword, "panelNameOffset") == 0) {
        config->panelNameOffset = layout_int(tokens[1]);
    } else if (strcmp(keyword, "panelNameBitOffset") == 0) {
        config->panelNameBitOffset = layout_count(tokens[1]);
    } else if (strcmp(keyword, "panelNameLen") == 0) {
        config->panelNameLen = layout_count(tokens[1]);
    } else if (strcmp(keyword, "presetNameOffset") == 0) {
        config->presetNameOffset = layout_int(tokens[1]);
    } else if (strcmp(keyword, "presetNameBitOffset") == 0) {
        config->presetNameBitOffset = layout_count(tokens[1]);
    } else if (strcmp(keyword, "presetNameLen") == 0) {
        config->presetNameLen = layout_count(tokens[1]);
    } else if (strcmp(keyword, "nameLineWidth") == 0) {
        config->nameLineWidth = layout_count(tokens[1]);
    } else if (strcmp(keyword, "presetBankCount") == 0) {
        config->presetBankCount = layout_count(tokens[1]);
    } else if (strcmp(keyword, "bankSelect") == 0) {
        // notes §12
        if ((tokenCount < 4) || (config->bankCount >= PANEL_MAX_BANKS)) {
            LOG_ERROR("panelConfig line %u: expected 'bankSelect <name> <msb> <lsb>' (max %u)\n", lineNo, (unsigned)PANEL_MAX_BANKS);
            return;
        }
        tBankSelect * bank = &config->banks[config->bankCount++];

        strncpy(bank->name, tokens[1], sizeof(bank->name) - 1);
        bank->msb           = layout_int(tokens[2]);
        bank->lsb           = layout_int(tokens[3]);
        bank->declaredMsb   = bank->msb;
        bank->declaredLsb   = bank->lsb;
        bank->msbDumpOffset = -1;
        bank->lsbDumpOffset = -1;
    } else if (strcmp(keyword, "bankMapRequest") == 0) {
        config->bankMapRequestLen = 0;

        for (uint32_t b = 1; (b < tokenCount) && (config->bankMapRequestLen < sizeof(config->bankMapRequest)); b++) {
            config->bankMapRequest[config->bankMapRequestLen++] = (uint8_t)strtoul(tokens[b], NULL, 16);
        }
    } else if (strcmp(keyword, "bankMapReply") == 0) {
        if (tokenCount < 3) {
            LOG_ERROR("panelConfig line %u: expected 'bankMapReply <func> <sub> <msbOffset> <lsbOffset> ...'\n", lineNo);
            return;
        }
        config->bankMapReplyFunc = (int32_t)strtol(tokens[1], NULL, 16);
        config->bankMapReplySub  = (int32_t)strtol(tokens[2], NULL, 16);

        for (uint32_t b = 0; (b < config->bankCount) && (3 + (b * 2) + 1 < tokenCount); b++) {
            config->banks[b].msbDumpOffset = layout_int(tokens[3 + (b * 2)]);
            config->banks[b].lsbDumpOffset = layout_int(tokens[4 + (b * 2)]);
        }
    } else if (strcmp(keyword, "dumpBlock") == 0) {
        // notes §14
        uint32_t     replyAt = 0;

        for (uint32_t t = 2; t < tokenCount; t++) {
            if (strcmp(tokens[t], "reply") == 0) {
                replyAt = t;
            }
        }

        if ((tokenCount < 6) || (replyAt < 3) || (replyAt + 2 >= tokenCount) || (config->dumpBlockCount >= PANEL_MAX_DUMP_BLOCKS)) {
            LOG_ERROR("panelConfig line %u: expected 'dumpBlock <name> <request bytes> reply <func> <sub>' (max %u)\n", lineNo, (unsigned)PANEL_MAX_DUMP_BLOCKS);
            return;
        }
        tDumpBlock * block   = &config->dumpBlocks[config->dumpBlockCount++];

        strncpy(block->name, tokens[1], sizeof(block->name) - 1);

        for (uint32_t t = 2; (t < replyAt) && (block->requestLen < sizeof(block->request)); t++) {
            block->request[block->requestLen++] = (uint8_t)strtoul(tokens[t], NULL, 16);
        }

        block->replyFunc = (int32_t)strtol(tokens[replyAt + 1], NULL, 16);
        block->replySub  = (int32_t)strtol(tokens[replyAt + 2], NULL, 16);

        for (uint32_t t = replyAt + 3; t < tokenCount; t++) {   // notes §73
            if (strcmp(tokens[t], "onShow") == 0) {
                block->onShow = true;
            } else if ((strcmp(tokens[t], "skip") == 0) && (t + 1 < tokenCount)) {
                block->replySkip = layout_count(tokens[++t]);
            } else if ((strcmp(tokens[t], "edit") == 0) && (t + 2 < tokenCount)) {
                block->editFunc = (uint32_t)strtoul(tokens[++t], NULL, 16);
                strncpy(block->editOrder, tokens[++t], sizeof(block->editOrder) - 1);
            } else {
                LOG_ERROR("panelConfig line %u: unknown dumpBlock option '%s'\n", lineNo, tokens[t]);
            }
        }
    } else if (strcmp(keyword, "blockSelect") == 0) {
        tDumpBlock * block = NULL;

        for (uint32_t b = 0; (b < config->dumpBlockCount) && (tokenCount > 1); b++) {
            if (strcmp(config->dumpBlocks[b].name, tokens[1]) == 0) {
                block = &config->dumpBlocks[b];
            }
        }

        if ((block == NULL) || (tokenCount < 7)) {
            LOG_ERROR("panelConfig line %u: expected 'blockSelect <dump block> <func> <sub> <bank dial> <number dial> <bank sizes>'\n", lineNo);
            return;
        }
        block->selectFunc = (uint32_t)strtoul(tokens[2], NULL, 16);
        block->selectSub  = (uint32_t)strtoul(tokens[3], NULL, 16);
        strncpy(block->selectBank, tokens[4], sizeof(block->selectBank) - 1);
        strncpy(block->selectNumber, tokens[5], sizeof(block->selectNumber) - 1);

        for (uint32_t t = 6; (t < tokenCount) && (block->selectBankCount < PANEL_MAX_SELECT_BANKS); t++) {
            block->selectSizes[block->selectBankCount++] = layout_count(tokens[t]);
        }
    } else if (strcmp(keyword, "follow") == 0) {
        if (!*currentSection || (tokenCount < 3)) {
            LOG_ERROR("panelConfig line %u: expected 'follow <dial> <dump bytes a step, or each step's place> [typ|soc|sub|idx]' inside a page\n", lineNo);
            return;
        }
        strncpy((*currentSection)->followDial, tokens[1], sizeof((*currentSection)->followDial) - 1);
        (*currentSection)->followPart = 't';

        if (strchr(tokens[2], ',') != NULL) {
            char * next = tokens[2];

            while ((next != NULL) && ((*currentSection)->followAtCount < PANEL_MAX_FOLLOW_STEPS)) {
                (*currentSection)->followAt[(*currentSection)->followAtCount++] = (int32_t)strtol(next, NULL, 10);
                next                                                            = strchr(next, ',');
                next                                                            = (next != NULL) ? next + 1 : NULL;
            }
        } else {
            (*currentSection)->followStride = layout_int(tokens[2]);
        }

        if (tokenCount > 3) {
            (*currentSection)->followPart = (strcmp(tokens[3], "soc") == 0) ? 'c' : (strcmp(tokens[3], "sub") == 0) ? 's' : (strcmp(tokens[3], "idx") == 0) ? 'i' : 't';
        }
    } else if (strcmp(keyword, "message") == 0) {
        if (*currentSection && (tokenCount > 1)) {
            (*currentSection)->message = (uint8_t)layout_count(tokens[1]);
        }
    } else if (strcmp(keyword, "everyPage") == 0) {
        if (*currentSection) {
            (*currentSection)->everyPage = true;
        }
    } else if (strcmp(keyword, "titleName") == 0) {
        if (!*currentSection || (tokenCount < 3)) {
            LOG_ERROR("panelConfig line %u: expected 'titleName <offset> <length>' inside a page\n", lineNo);
            return;
        }
        (*currentSection)->titleNameOffset = layout_int(tokens[1]);
        (*currentSection)->titleNameLen    = layout_count(tokens[2]);
    } else if (strcmp(keyword, "fromDump") == 0) {
        if (!*currentSection || (tokenCount < 2)) {
            LOG_ERROR("panelConfig line %u: expected 'fromDump <dump block>' inside a page\n", lineNo);
            return;
        }

        for (uint32_t b = 0; b < config->dumpBlockCount; b++) {
            if (strcmp(config->dumpBlocks[b].name, tokens[1]) == 0) {
                (*currentSection)->dumpBlock = (int32_t)b;
            }
        }

        if ((*currentSection)->dumpBlock < 0) {
            LOG_ERROR("panelConfig line %u: no earlier dumpBlock named '%s'\n", lineNo, tokens[1]);
        }
    } else if (strcmp(keyword, "startupProgram") == 0) {
        if (tokenCount < 3) {
            LOG_ERROR("panelConfig line %u: expected 'startupProgram <bank index> <program 0-127>'\n", lineNo);
            return;
        }
        config->startupSlot = (layout_int(tokens[1]) * 128) + layout_int(tokens[2]);
    } else if (strcmp(keyword, "programChangeTransmit") == 0) {
        if (tokenCount < 4) {
            LOG_ERROR("panelConfig line %u: expected 'programChangeTransmit <offset> <shift> <mask>'\n", lineNo);
            return;
        }
        config->pcTransmitOffset = layout_int(tokens[1]);
        config->pcTransmitShift  = layout_count_to(tokens[2], 31);
        config->pcTransmitMask   = layout_count(tokens[3]);
    } else if ((strcmp(keyword, "sendList") == 0) && (tokenCount >= 3)) {
        parse_send_list(config, tokens[1], tokens[2]);
    } else if (strcmp(keyword, "firstProgram") == 0) {
        config->firstProgram = layout_count_to(tokens[1], 1);
    } else if (strcmp(keyword, "gridColWidth") == 0) {
        config->gridColWidth = layout_real(tokens[1]);
    } else if (strcmp(keyword, "gridRowHeight") == 0) {
        config->gridRowHeight = layout_real(tokens[1]);
    } else if (strcmp(keyword, "frontPanel") == 0) {
        strncpy(config->frontPanel, tokens[1], sizeof(config->frontPanel) - 1);
    } else if (strcmp(keyword, "help") == 0) {
        parse_help_line(config, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "scrollDial") == 0) {
        strncpy(config->scrollDialId, tokens[1], sizeof(config->scrollDialId) - 1);
    } else if (strcmp(keyword, "identityQuery") == 0) {
        config->supportsIdentity = (strcmp(tokens[1], "no") != 0);
    } else if (strcmp(keyword, "channelDetect") == 0) {
        config->channelFixed = (strcmp(tokens[1], "no") == 0);
    } else if (strcmp(keyword, "fileServer") == 0) {
        config->fileServer.present = (strcmp(tokens[1], "ftp") == 0);

        for (uint32_t i = 2; i < tokenCount; i++) {
            if (strncmp(tokens[i], "address=", 8) == 0) {
                snprintf(config->fileServer.address, sizeof(config->fileServer.address), "%.63s", tokens[i] + 8);
            } else if (strncmp(tokens[i], "protect=", 8) == 0) {
                snprintf(config->fileServer.protect, sizeof(config->fileServer.protect), "%.*s", (int)sizeof(config->fileServer.protect) - 1, tokens[i] + 8);
            } else if (strcmp(tokens[i], "multisamples=korg") == 0) {
                config->fileServer.multisamples = true;
            } else {
                LOG_ERROR("panelConfig line %u: fileServer knows no %s\n", lineNo, tokens[i]);
            }
        }
    } else if (strcmp(keyword, "fileServerHint") == 0) {
        join_tokens(tokens, 1, tokenCount, config->fileServer.hint, sizeof(config->fileServer.hint));
    } else if (strcmp(keyword, "midiChannel") == 0) {
        config->midiChannel = layout_count(tokens[1]);
    } else if (strcmp(keyword, "midiPortOnly") == 0) {
        config->midiPortOnly = (strcmp(tokens[1], "yes") == 0);
    } else if (strcmp(keyword, "midiPort") == 0) {
        join_tokens(tokens, 1, tokenCount, config->midiPortName, sizeof(config->midiPortName));
    } else if (strcmp(keyword, "stateRequestSysEx") == 0) {
        uint32_t valueCount = tokenCount - 1;

        if (valueCount > (uint32_t)sizeof(config->stateRequestSysEx)) {
            LOG_ERROR("panelConfig line %u: stateRequestSysEx too long (max %u bytes)\n",
                      lineNo, (unsigned)sizeof(config->stateRequestSysEx));
            valueCount = (uint32_t)sizeof(config->stateRequestSysEx);
        }
        config->stateRequestSysExLen = valueCount;

        for (uint32_t b = 0; b < valueCount; b++) {
            if (strcmp(tokens[1 + b], "bank") == 0) {
                config->stateRequestBankAt = (int32_t)b;   // the current bank's Bank Select value, filled in when sent
            }

            if (strcmp(tokens[1 + b], "dev") == 0) {
                config->stateRequestDeviceAt = (int32_t)b;   // the device byte, filled in when sent
            }
            config->stateRequestSysEx[b] = (uint8_t)strtoul(tokens[1 + b], NULL, 0);
        }
    } else if (strcmp(keyword, "soundHead") == 0) {   // panelConfig.h notes §68: a second line goes on from the first
        for (uint32_t t = 1; (t < tokenCount) && (config->soundHeadLen < PANEL_MAX_SOUND_HEAD); t++) {
            config->soundHead[config->soundHeadLen++] = (uint8_t)strtoul(tokens[t], NULL, 0);
        }
    } else if (strcmp(keyword, "soundWords") == 0) {
        config->soundWords = layout_count(tokens[1]);

        if (config->soundWords > PANEL_MAX_SOUND_WORDS) {
            LOG_ERROR("panelConfig line %u: soundWords too many (max %u)\n", lineNo, (unsigned)PANEL_MAX_SOUND_WORDS);
            config->soundWords = 0;
        }
    } else if (strcmp(keyword, "soundChecksum") == 0) {
        config->soundChecksumAt = layout_count(tokens[1]);
    } else if (strcmp(keyword, "soundFixed") == 0) {  // "soundFixed <first> <last> <value>"
        uint32_t last = layout_count(tokens[2]);

        for (uint32_t w = layout_count(tokens[1]); (w <= last) && (w < PANEL_MAX_SOUND_WORDS); w++) {
            config->soundFixed[w] = (uint16_t)layout_count(tokens[3]);
        }
    } else if (strcmp(keyword, "dumpFormat") == 0) {
        config->moogStyleDump = (strcmp(tokens[1], "moog") == 0);
        config->bitstreamDump = (strcmp(tokens[1], "bitstream") == 0);
        config->partsDump     = (strcmp(tokens[1], "parts") == 0);
        config->libraryDump   = (strcmp(tokens[1], "library") == 0);
    } else if (strcmp(keyword, "dumpChecksum") == 0) {
        config->dumpChecksumFrom = layout_int(tokens[1]);   // "dumpChecksum <first byte>"
    } else if (strcmp(keyword, "dumpBankAt") == 0) {
        config->dumpBankAt = layout_int(tokens[1]);
    } else if (strcmp(keyword, "dumpProgramAt") == 0) {
        config->dumpProgramAt = layout_int(tokens[1]);
    } else if (strcmp(keyword, "dumpPart") == 0) {
        // panelConfig.h notes §65: dumpPart reply <bytes, * any> dataAt <n> length <n> send <bytes, dev = device byte>
        if (config->dumpPartCount >= PANEL_MAX_DUMP_PARTS) {
            LOG_ERROR("panelConfig line %u: too many dumpPart lines (max %u)\n", lineNo, (unsigned)PANEL_MAX_DUMP_PARTS);
        } else {
            uint32_t at   = config->dumpPartCount++;
            int      mode = 0;

            for (uint32_t t = 1; t < tokenCount; t++) {
                const char * k = tokens[t];

                if (strcmp(k, "reply") == 0) {
                    mode = 1;
                } else if (strcmp(k, "send") == 0) {
                    mode = 2;
                } else if ((strcmp(k, "dataAt") == 0) && (t + 1 < tokenCount)) {
                    config->dumpParts[at].dataAt = layout_count(tokens[++t]);
                    mode                         = 0;
                } else if ((strcmp(k, "length") == 0) && (t + 1 < tokenCount)) {
                    config->dumpParts[at].length = layout_count(tokens[++t]);
                    mode                         = 0;
                } else if ((mode == 1) && (config->dumpParts[at].replyLen < 16)) {
                    config->dumpParts[at].reply[config->dumpParts[at].replyLen++] = (strcmp(k, "*") == 0) ? PANEL_DUMP_ANY_BYTE : (int16_t)strtoul(k, NULL, 16);
                } else if ((mode == 2) && (config->dumpParts[at].sendLen < 16)) {
                    config->dumpParts[at].send[config->dumpParts[at].sendLen++] = (strcmp(k, "dev") == 0) ? PANEL_DUMP_DEVICE_BYTE
                                                                                  : (strcmp(k, "*") == 0) ? PANEL_DUMP_COPY_BYTE : (int16_t)strtoul(k, NULL, 16);
                } else {
                    LOG_ERROR("panelConfig line %u: dumpPart cannot read '%s'\n", lineNo, k);
                }
            }
        }
    } else if (strcmp(keyword, "controllerBytes") == 0) {   // panelConfig.h notes §70
        for (uint32_t t = 1; t < tokenCount; t++) {
            unsigned cc   = 0;
            unsigned byte = 0;

            if ((sscanf(tokens[t], "%u:%u", &cc, &byte) == 2) && (cc < 128)) {
                config->controllerByte[cc] = (uint16_t)byte;
            } else {
                LOG_ERROR("panelConfig line %u: controllerBytes cannot read '%s'\n", lineNo, tokens[t]);
            }
        }
    } else if (strcmp(keyword, "partEdit") == 0) {
        parse_part_edit_line(config, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "scale") == 0) {
        parse_scale_line(config, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "dumpReplyCommand") == 0) {
        config->dumpReplyCommand = layout_int(tokens[1]);
    } else if (strcmp(keyword, "dumpPayloadAt") == 0) {
        config->dumpPayloadAt = layout_count(tokens[1]);
    } else if (strcmp(keyword, "dumpBodyLength") == 0) {
        config->dumpBodyLength = layout_count(tokens[1]);
    } else if (strcmp(keyword, "supportsKorgProgramDump") == 0) {
        config->supportsKorgProgramDump = (strcmp(tokens[1], "no") != 0);
    } else if (strcmp(keyword, "productId") == 0) {
        config->productId = (uint8_t)strtoul(tokens[1], NULL, 0);
    } else if (strcmp(keyword, "list") == 0) {
        if (tokenCount < 3) {
            LOG_ERROR("panelConfig line %u: expected 'list <name> <items>'\n", lineNo);
            return;
        }
        // notes §10
        int32_t      index = find_list_index(config, tokens[1]);

        if (index < 0) {
            if (config->listCount >= PANEL_MAX_LISTS) {
                LOG_ERROR("panelConfig line %u: too many lists (max %u)\n", lineNo, (unsigned)PANEL_MAX_LISTS);
                return;
            }
            index = (int32_t)config->listCount++;
            strncpy(config->lists[index].name, tokens[1], sizeof(config->lists[index].name) - 1);
        }
        tPanelList * list  = &config->lists[index];

        static char  items[PANEL_MAX_LIST_ITEMS][PANEL_LABEL_LEN];
        uint32_t     more  = split_csv(tokens[2], items, PANEL_MAX_LIST_ITEMS - list->itemCount);
        void *       grown = realloc(list->items, (size_t)(list->itemCount + more) * PANEL_LABEL_LEN);

        if (!grown) {
            return;
        }
        list->items      = grown;
        memcpy(list->items + list->itemCount, items, (size_t)more * PANEL_LABEL_LEN);
        list->itemCount += more;
    } else if (strcmp(keyword, "listGroup") == 0) {
        int32_t      index = (tokenCount >= 4) ? find_list_index(config, tokens[1]) : -1;

        if ((index < 0) || (config->lists[index].groupCount >= PANEL_MAX_LIST_GROUPS)) {
            LOG_ERROR("panelConfig line %u: expected 'listGroup <list> <first item> <name>' (max %u)\n", lineNo, (unsigned)PANEL_MAX_LIST_GROUPS);
            return;
        }
        tPanelList * list  = &config->lists[index];

        list->groups[list->groupCount].first = layout_count(tokens[2]);
        join_tokens(tokens, 3, tokenCount, list->groups[list->groupCount].name, PANEL_LABEL_LEN);
        list->groupCount++;
    } else if (strcmp(keyword, "listRanges") == 0) {
        parse_list_ranges(config, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "listFrom") == 0) {
        parse_list_from(config, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "storeObject") == 0) {
        parse_store_object(config, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "text") == 0) {
        parse_text_field(*currentSection, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "page") == 0) {
        if (config->sectionCount >= PANEL_MAX_SECTIONS) {
            LOG_ERROR("panelConfig line %u: too many sections (max %u)\n", lineNo, (unsigned)PANEL_MAX_SECTIONS);
            return;
        }
        *currentSection                     = &config->sections[config->sectionCount++];
        *pendingGap                         = 0.0;
        (*currentSection)->showIfOffset     = -1;
        (*currentSection)->showIfBitsOffset = -1;
        (*currentSection)->showIfDumpMin    = -1;
        (*currentSection)->showIfDumpMax    = -1;
        (*currentSection)->dumpBlock        = -1;
        (*currentSection)->titleNameOffset  = -1;
        join_tokens(tokens, 1, tokenCount, (*currentSection)->page, sizeof((*currentSection)->page));
        normalise_page_path((*currentSection)->page);
    } else if (strcmp(keyword, "modeTab") == 0) {
        if ((tokenCount < 3) || (config->modeTabCount >= PANEL_MAX_MODE_TABS)) {
            LOG_ERROR("panelConfig line %u: expected 'modeTab <mode> <top-level tab>' (max %u)\n", lineNo, (unsigned)PANEL_MAX_MODE_TABS);
            return;
        }
        tModeTab * modeTab = &config->modeTabs[config->modeTabCount++];

        modeTab->mode = layout_count(tokens[1]);
        join_tokens(tokens, 2, tokenCount, modeTab->tab, sizeof(modeTab->tab));
    } else if (strcmp(keyword, "showIf") == 0) {
        if (!*currentSection || (tokenCount < 3)) {
            LOG_ERROR("panelConfig line %u: expected 'showIf <dumpOffset> <value> [<to value>]' inside a page\n", lineNo);
            return;
        }
        (*currentSection)->showIfOffset   = layout_int(tokens[1]);
        (*currentSection)->showIfValue    = layout_count(tokens[2]);
        (*currentSection)->showIfValueMax = (tokenCount > 3) ? layout_count(tokens[3]) : (*currentSection)->showIfValue;
    } else if (strcmp(keyword, "showIfBits") == 0) {
        if (!*currentSection || (tokenCount < 6) || (layout_count(tokens[2]) > 7) || (layout_count(tokens[3]) < 1) || (layout_count(tokens[3]) > 8)) {
            LOG_ERROR("panelConfig line %u: expected 'showIfBits <dumpOffset> <bit 0-7> <width 1-8> <min> <max>' inside a page\n", lineNo);
            return;
        }
        (*currentSection)->showIfBitsOffset = layout_int(tokens[1]);
        (*currentSection)->showIfBitsShift  = layout_count(tokens[2]);
        (*currentSection)->showIfBitsWidth  = layout_count(tokens[3]);
        (*currentSection)->showIfBitsMin    = layout_count(tokens[4]);
        (*currentSection)->showIfBitsMax    = layout_count(tokens[5]);
    } else if (strcmp(keyword, "showIfDumpSize") == 0) {
        if (!*currentSection || (tokenCount < 3)) {
            LOG_ERROR("panelConfig line %u: expected 'showIfDumpSize <min bytes> <max bytes>' inside a page\n", lineNo);
            return;
        }
        (*currentSection)->showIfDumpMin = layout_int(tokens[1]);
        (*currentSection)->showIfDumpMax = layout_int(tokens[2]);
    } else if (strcmp(keyword, "graph") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'graph' outside a section\n", lineNo);
            return;
        }
        parse_graph_line(&(*currentSection)->graph, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "steps") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'steps' outside a section\n", lineNo);
            return;
        }
        parse_steps_line(&(*currentSection)->steps, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "waves") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'waves' outside a section\n", lineNo);
            return;
        }
        parse_waves_line(&(*currentSection)->waves, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "library") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'library' outside a section\n", lineNo);
            return;
        }
        parse_library_line(&(*currentSection)->library, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "variantParamDelta") == 0) {
        if (!*currentSection || (tokenCount < 2)) {
            LOG_ERROR("panelConfig line %u: expected 'variantParamDelta <delta>' inside a page\n", lineNo);
            return;
        }
        (*currentSection)->hasVariantParamDelta = true;
        (*currentSection)->variantParamDelta    = layout_int(tokens[1]);
    } else if (strcmp(keyword, "tabLabel") == 0) {
        if ((tokenCount < 4) || (config->tabLabelCount >= PANEL_MAX_TAB_LABELS)) {
            LOG_ERROR("panelConfig line %u: expected 'tabLabel \"<tab>\" <dumpOffset> <names>' (max %u)\n", lineNo, (unsigned)PANEL_MAX_TAB_LABELS);
            return;
        }
        tTabLabel * tabLabel = &config->tabLabels[config->tabLabelCount++];

        strncpy(tabLabel->tab, tokens[1], sizeof(tabLabel->tab) - 1);
        normalise_page_path(tabLabel->tab);
        tabLabel->dumpOffset = layout_int(tokens[2]);
        tabLabel->nameCount  = split_csv(tokens[3], tabLabel->names, PANEL_MAX_TAB_NAMES);
    } else if (strcmp(keyword, "pageVariant") == 0) {
        if ((tokenCount < 5) || (config->pageVariantCount >= PANEL_MAX_PAGE_VARIANTS)) {
            LOG_ERROR("panelConfig line %u: expected 'pageVariant \"<variant>\" \"<base>\" <typDelta> <dumpDelta> [paramDelta]' (max %u)\n", lineNo, (unsigned)PANEL_MAX_PAGE_VARIANTS);
            return;
        }
        tPageVariant * variant = &config->pageVariants[config->pageVariantCount++];

        strncpy(variant->variant, tokens[1], sizeof(variant->variant) - 1);
        strncpy(variant->base, tokens[2], sizeof(variant->base) - 1);
        normalise_page_path(variant->variant);
        normalise_page_path(variant->base);
        variant->typDelta     = layout_int(tokens[3]);
        variant->dumpDelta    = layout_int(tokens[4]);
        variant->paramDelta   = (tokenCount > 5) ? layout_int(tokens[5]) : 0;
        variant->showIfOffset = -1;
        variant->dumpBlock    = -1;
    } else if (strcmp(keyword, "variantBlock") == 0) {
        char    name[PANEL_PAGE_LEN] = {0};
        int32_t block                = -1;

        if (tokenCount >= 3) {
            strncpy(name, tokens[1], sizeof(name) - 1);
            normalise_page_path(name);

            for (uint32_t b = 0; b < config->dumpBlockCount; b++) {
                block = (strcmp(config->dumpBlocks[b].name, tokens[2]) == 0) ? (int32_t)b : block;
            }
        }

        for (uint32_t v = 0; (block >= 0) && (v < config->pageVariantCount); v++) {
            if (strcmp(config->pageVariants[v].variant, name) == 0) {
                config->pageVariants[v].dumpBlock = block;
                return;
            }
        }

        LOG_ERROR("panelConfig line %u: expected 'variantBlock \"<variant>\" <dump block>', both named earlier\n", lineNo);
    } else if (strcmp(keyword, "variantShowIf") == 0) {
        tPageVariant * variant = NULL;
        char           name[PANEL_PAGE_LEN];

        if (tokenCount < 5) {
            LOG_ERROR("panelConfig line %u: expected 'variantShowIf \"<variant>\" <dumpOffset> <min> <max>'\n", lineNo);
            return;
        }
        strncpy(name, tokens[1], sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
        normalise_page_path(name);

        for (uint32_t v = 0; v < config->pageVariantCount; v++) {
            if (strcmp(config->pageVariants[v].variant, name) == 0) {
                variant = &config->pageVariants[v];
            }
        }

        if (!variant) {
            LOG_ERROR("panelConfig line %u: variantShowIf names no earlier pageVariant '%s'\n", lineNo, tokens[1]);
            return;
        }
        variant->showIfOffset  = layout_int(tokens[2]);
        variant->showIfMin     = layout_int(tokens[3]);
        variant->showIfMax     = layout_int(tokens[4]);
    } else if (strcmp(keyword, "section") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'section' with no preceding 'page'\n", lineNo);
            return;
        }
        join_tokens(tokens, 1, tokenCount, (*currentSection)->section, sizeof((*currentSection)->section));
    } else if (strcmp(keyword, "title") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'title' with no preceding 'page'\n", lineNo);
            return;
        }
        join_tokens(tokens, 1, tokenCount, (*currentSection)->title, sizeof((*currentSection)->title));
    } else if (strcmp(keyword, "dialSize") == 0) {
        if (*currentSection) {
            (*currentSection)->dialSize = layout_real(tokens[1]);
        }
    } else if (strcmp(keyword, "spacing") == 0) {
        if (*currentSection) {
            (*currentSection)->spacing = layout_real(tokens[1]);
        }
    } else if (strcmp(keyword, "hidden") == 0) {
        if (*currentSection) {
            (*currentSection)->hidden = true;
        }
    } else if (strcmp(keyword, "gap") == 0) {
        *pendingGap += layout_real(tokens[1]);
    } else if (strcmp(keyword, "color") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'color' with no preceding 'page'\n", lineNo);
            return;
        }
        parse_colour_line(*currentSection, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "dial") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'dial' with no preceding 'page'\n", lineNo);
            return;
        }
        parse_dial_line(config, *currentSection, pendingGap, tokens, tokenCount, lineNo);
    } else if (strcmp(keyword, "columnLabel") == 0) {
        if (!*currentSection) {
            LOG_ERROR("panelConfig line %u: 'columnLabel' with no preceding 'page'\n", lineNo);
            return;
        }

        if (tokenCount < 3) {
            LOG_ERROR("panelConfig line %u: expected 'columnLabel <col> <label>'\n", lineNo);
            return;
        }

        if (config->columnLabelCount >= PANEL_MAX_COLUMN_LABELS) {
            LOG_ERROR("panelConfig line %u: too many columnLabels (max %u)\n", lineNo, (unsigned)PANEL_MAX_COLUMN_LABELS);
            return;
        }
        tColumnLabel * columnLabel = &config->columnLabels[config->columnLabelCount++];

        // notes §4
        strncpy(columnLabel->page, (*currentSection)->page, sizeof(columnLabel->page) - 1);
        columnLabel->col = layout_int(tokens[1]);
        join_tokens(tokens, 2, tokenCount, columnLabel->label, sizeof(columnLabel->label));
    } else {
        LOG_ERROR("panelConfig line %u: unknown directive '%s'\n", lineNo, keyword);
    }
}

// notes §17
static void free_panel_config(tPanelConfig * config) {
    for (uint32_t h = 0; h < config->helpCount; h++) {
        free((void *)config->help[h].section);
        free((void *)config->help[h].label);
        free((void *)config->help[h].help);
    }

    free(config->help);

    for (uint32_t s = 0; s < config->sectionCount; s++) {
        for (uint32_t d = 0; d < config->sections[s].dialCount; d++) {
            if (!config->sections[s].dials[d].sampleBank) {
                free(config->sections[s].dials[d].names);   // else sampleNames.c's own
            }
            free(config->sections[s].dials[d].scales);
        }
    }

    for (uint32_t i = 0; i < config->listCount; i++) {
        free(config->lists[i].items);
        free(config->lists[i].ranges);
    }

    memset(config, 0, sizeof(*config));
}

bool load_panel_config(const char * path, tPanelConfig * config) {
    FILE * file = fopen(path, "r");

    if (!file) {
        LOG_ERROR("panelConfig: failed to open '%s'\n", path);
        return false;
    }
    free_panel_config(config);
    config->supportsIdentity        = true;  // overridden by an explicit "identityQuery no" line
    config->supportsKorgProgramDump = true;  // overridden by an explicit "supportsKorgProgramDump no" line — see its own field comment in panelConfig.h
    config->panelNameOffset         = -1;    // overridden by an explicit "panelNameOffset" line
    config->dumpReplyCommand        = -1;
    config->dumpProgramAt           = -1;
    config->dumpChecksumFrom        = -1;
    config->stateRequestBankAt      = -1;
    config->dumpBankAt              = -1;
    config->stateRequestDeviceAt    = -1;
    config->presetNameOffset        = -1;    // overridden by an explicit "presetNameOffset" line
    config->bankMapReplyFunc        = -1;
    config->pcTransmitOffset        = -1;
    config->startupSlot             = -1;
    config->presetBankCount         = 1;     // overridden by an explicit "presetBankCount" line — see its own field comment in panelConfig.h

    tPanelSection * currentSection = NULL;
    double          pendingGap     = 0.0;
    char            line[PANEL_LINE_LEN];
    uint32_t        lineNo         = 0;

    bool            atEnd          = false;

    while (!atEnd && fgets(line, sizeof(line), file)) {
        lineNo++;

        size_t len = strlen(line);

        // notes §5
        if ((len == sizeof(line) - 1) && (line[len - 1] != '\n')) {
            LOG_ERROR("panelConfig line %u: line longer than %u bytes, truncated\n", lineNo, (unsigned)sizeof(line) - 1);
            int c;

            while (((c = fgetc(file)) != EOF) && (c != '\n')) {
            }
            atEnd = (c == EOF);
        }

        while ((len > 0) && ((line[len - 1] == '\n') || (line[len - 1] == '\r'))) {
            line[--len] = '\0';
        }
        process_line(config, &currentSection, &pendingGap, line, lineNo);
    }
    fclose(file);

    for (uint32_t s = 0; s < config->sectionCount; s++) {
        tPanelSection * section = &config->sections[s];

        section->followed = (section->followDial[0] != '\0') ? find_panel_dial_anywhere(config, section->followDial) : NULL;

        if ((section->followDial[0] != '\0') && !section->followed) {
            LOG_ERROR("panelConfig: section '%s' follows an unknown dial '%s'\n", section->section, section->followDial);
        }

        for (uint32_t d = 0; d < section->dialCount; d++) {
            tPanelDial * dial = &section->dials[d];

            dial->rangeDial = (dial->rangeOf[0] != '\0') ? find_panel_dial_anywhere(config, dial->rangeOf) : NULL;

            if ((dial->rangeOf[0] != '\0') && (!dial->rangeDial || (dial->rangeDial->nameList < 0))) {
                LOG_ERROR("panelConfig: dial '%s' takes its range from '%s', which is not a dial with a list\n", dial->id, dial->rangeOf);
                dial->rangeDial = NULL;
            }
        }
    }

    return true;
}

void layout_panel_section(tPanelSection * section, tRectangle origin, double gridColWidth, double gridRowHeight) {
    double x = origin.coord.x;

    for (uint32_t i = 0; i < section->dialCount; i++) {
        tPanelDial * dial = &section->dials[i];

        if ((dial->gridCol >= 0.0) && (gridColWidth > 0.0) && (gridRowHeight > 0.0)) {
            double row = (dial->gridRow >= 0.0) ? dial->gridRow : 0.0;

            dial->rect = (tRectangle){{
                                          origin.coord.x + (dial->gridCol * gridColWidth),
                                          origin.coord.y + (row * gridRowHeight)
                                      }, {
                                          section->dialSize, section->dialSize
                                      }
            };
            continue; // grid-positioned — doesn't touch the auto-flow x runner below
        }
        x         += dial->gapBefore;
        dial->rect = (tRectangle){{
                                      x, origin.coord.y
                                  }, {
                                      section->dialSize, section->dialSize
                                  }
        };
        x         += section->spacing;
    }
}

tPanelSection * find_panel_section(tPanelConfig * config, const char * page, const char * section) {
    for (uint32_t i = 0; i < config->sectionCount; i++) {
        if ((strcmp(config->sections[i].page, page) == 0) && (strcmp(config->sections[i].section, section) == 0)) {
            return &config->sections[i];
        }
    }

    return NULL;
}

tPanelDial * find_panel_dial(tPanelSection * section, const char * id) {
    for (uint32_t i = 0; i < section->dialCount; i++) {
        if (strcmp(section->dials[i].id, id) == 0) {
            return &section->dials[i];
        }
    }

    return NULL;
}

tPanelDial * find_panel_dial_anywhere(tPanelConfig * config, const char * id) {
    for (uint32_t s = 0; s < config->sectionCount; s++) {
        tPanelDial * dial = find_panel_dial(&config->sections[s], id);

        if (dial) {
            return dial;
        }
    }

    return NULL;
}

tPanelDial * find_panel_dial_by_param(tPanelSection * section, uint32_t group, uint32_t paramId) {
    for (uint32_t i = 0; i < section->dialCount; i++) {
        if ((section->dials[i].paramGroup == group) && (section->dials[i].paramId == paramId)) {
            return &section->dials[i];
        }
    }

    return NULL;
}

tPanelDial * find_panel_dial_by_cc(tPanelConfig * config, uint8_t cc) {
    for (uint32_t s = 0; s < config->sectionCount; s++) {
        tPanelSection * section = &config->sections[s];

        for (uint32_t i = 0; i < section->dialCount; i++) {
            if (  ((section->dials[i].ccNumber != 0) && (section->dials[i].ccNumber == cc))
               || ((section->dials[i].ccLsbNumber != 0) && (section->dials[i].ccLsbNumber == cc))) {
                return &section->dials[i];
            }
        }
    }

    return NULL;
}

// `shown` leaves out the sections of an engine not loaded: the Kronos's engines share addresses. notes §84
tPanelDial * find_panel_dial_by_label(tPanelConfig * config, const char * label) {
    for (uint32_t s = 0; s < config->sectionCount; s++) {
        tPanelSection * section = &config->sections[s];

        for (uint32_t i = 0; i < section->dialCount; i++) {
            if (strcasecmp(section->dials[i].label, label) == 0) {
                return &section->dials[i];
            }
        }
    }

    return NULL;
}

// notes §6
tRectangle panel_dial_hit_rect(const tPanelDial * dial) {
    if (dial == NULL) {
        return (tRectangle){
            {
                0.0, 0.0
            }, {
                0.0, 0.0
            }
        };
    }

    // The same condition synthGraphics.c draws on — a binary dial or one carrying a value menu is
    // drawn with draw_button(); anything else is drawn with render_dial(), exactly at its rect.
    if (panel_dial_is_binary(dial) || panel_dial_needs_value_menu(dial)) {
        return draw_button_bounds(dial->rect);
    }
    return dial->rect;
}

int32_t hit_test_panel_section(tPanelSection * section, tCoord point) {
    for (uint32_t i = 0; i < section->dialCount; i++) {
        if (within_rectangle(point, panel_dial_hit_rect(&section->dials[i]))) {
            return (int32_t)i;
        }
    }

    return -1;
}

bool panel_dial_is_toggle(const tPanelDial * dial) {
    // notes §7
    return dial
           && (dial->display == dialDisplayNames)
           && (dial->nameCount == 2)
           && (strcasecmp(dial->names[0], "Off") == 0)
           && (strcasecmp(dial->names[1], "On") == 0);
}

bool panel_dial_is_binary(const tPanelDial * dial) {
    return dial && (dial->display == dialDisplayNames) && (dial->nameCount == 2);
}

bool panel_dial_needs_value_menu(const tPanelDial * dial) {
    // notes §8
    return dial
           && (dial->display == dialDisplayNames)
           && (dial->asMenu || ((dial->nameCount > 2) && (dial->ccNumber == 0) && ((dial->dumpBitWidth > 0) || (dial->paramId != 0))))
           && !dial->asDial;
}

bool panel_dial_is_disabled(const tPanelDial * dial, tPanelConfig * config) {
    if (dial && (dial->variantMax == 1) && (synth_dial_max(dial) == 1)) {
        return true;    // notes §51: nothing to choose on this pageVariant
    }

    if (!dial || (dial->disabledUnlessDialId[0] == '\0')) {
        return false;
    }
    tPanelDial * gate  = find_panel_dial_anywhere(config, dial->disabledUnlessDialId);

    if (!gate) {
        return false;
    }
    uint32_t     value = get_panel_dial_value(gate);

    return (value < dial->disabledUnlessValue) || (value > dial->disabledUnlessMax);
}

bool panel_name_is_off(const char * name) {
    return (strcasecmp(name, "Off") == 0) || (strcasecmp(name, "Rest") == 0) || (strcasecmp(name, "Bypass") == 0);
}

// ── a dial's value in its unit - panelConfig.h notes §66 ──────────────────────
static double scale_value(const tPanelScale * scale, double v) {
    uint32_t i     = 1;

    while ((i + 1 < scale->pointCount) && (v > scale->points[i].at)) {
        i++;
    }
    double   x0    = scale->points[i - 1].at;
    double   x1    = scale->points[i].at;
    double   y0    = scale->points[i - 1].value;
    double   y1    = scale->points[i].value;
    double   share = (scale->logX && (x0 > 0.0) && (v > 0.0)) ? log(v / x0) / log(x1 / x0) : (v - x0) / (x1 - x0);

    return (scale->logY && ((y0 * y1) > 0.0)) ? y0 * pow(y1 / y0, share) : y0 + (share * (y1 - y0));
}

static void scale_format(const tPanelScale * scale, double value, char * out, size_t len) {
    const char * unit   = scale->unit;
    double       size   = fabs(value);
    int          places = (int)scale->places;

    if (strcmp(unit, "ms") == 0) {
        bool seconds = size >= 999.5;

        size   = seconds ? size / 1000.0 : size;
        unit   = seconds ? "s" : unit;
        places = seconds ? ((size < 9.995) ? 2 : 1) : ((size < 9.95) ? 1 : 0);
    } else if (strcmp(unit, "Hz") == 0) {
        bool kilo = size >= 999.5;

        size   = kilo ? size / 1000.0 : size;
        unit   = kilo ? "kHz" : unit;
        places = kilo ? 2 : (size < 0.01) ? 4 : (size < 0.9995) ? 3 : (size < 99.995) ? 2 : 0;
    }
    bool         zero   = size < (0.5 * pow(10.0, -places));

    snprintf(out, len, "%s%.*f %s", (zero || ((value > 0.0) && !scale->isSigned)) ? "" : (value > 0.0) ? "+" : "-", places, zero ? 0.0 : size, unit);
}

bool panel_dial_scale_text(tPanelConfig * config, const tPanelDial * dial, uint32_t value, char * out, size_t len) {
    for (uint32_t u = 0; u < dial->scaleCount; u++) {
        const tPanelScaleUse * use   = &dial->scales[u];
        const tPanelScale *    scale = &config->scales[use->scale];
        bool                   holds = true;

        for (uint32_t w = 0; w < PANEL_MAX_SCALE_WHEN; w++) {
            const tPanelDial * gate = (use->whenDial[w][0] != '\0') ? find_panel_dial_anywhere(config, use->whenDial[w]) : NULL;

            holds = holds && ((gate == NULL) || (get_panel_dial_value(gate) == use->whenValue[w]));
        }

        if (!holds) {
            continue;
        }

        for (uint32_t w = 0; w < scale->wordCount; w++) {
            if (scale->words[w].at == value) {
                snprintf(out, len, "%s", scale->words[w].text);
                return true;
            }
        }

        if (scale->pointCount < 2) {
            return false;
        }
        scale_format(scale, scale_value(scale, value), out, len);
        return true;
    }

    return false;
}

uint32_t get_panel_dial_value(const tPanelDial * dial) {
    if (!dial) {
        return 0;
    }
    return (uint32_t)(dial->value - dial->storageOffset);
}

uint32_t get_panel_dial_native_value(const tPanelDial * dial) {
    if (!dial) {
        return 0;
    }
    return (uint32_t)dial->nativeValue;
}

const char * get_panel_list_item(const tPanelConfig * config, const char * listName, uint32_t index) {
    for (uint32_t i = 0; i < config->listCount; i++) {
        if (strcmp(config->lists[i].name, listName) == 0) {
            return (index < config->lists[i].itemCount) ? config->lists[i].items[index] : "?";
        }
    }

    return "?";
}

uint32_t get_panel_list_count(const tPanelConfig * config, const char * listName) {
    for (uint32_t i = 0; i < config->listCount; i++) {
        if (strcmp(config->lists[i].name, listName) == 0) {
            return config->lists[i].itemCount;
        }
    }

    return 0;
}

uint32_t scan_panel_configs(const char * dir, tPanelConfigCandidate * outCandidates, uint32_t maxCandidates) {
    DIR *               dp    = opendir(dir);

    if (!dp) {
        LOG_ERROR("scan_panel_configs: couldn't open '%s'\n", dir);
        return 0;
    }
    uint32_t            count = 0;
    static tPanelConfig scratch;    // one config at a time — too big for the stack, parsed and discarded per file
    struct dirent *     entry;

    while ((count < maxCandidates) && ((entry = readdir(dp)) != NULL)) {
        size_t                  nameLen   = strlen(entry->d_name);

        if ((nameLen < 5) || (strcmp(entry->d_name + nameLen - 4, ".txt") != 0)) {
            continue;
        }
        char                    path[1152];
        snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);

        if (!load_panel_config(path, &scratch)) {
            continue;
        }
        tPanelConfigCandidate * candidate = &outCandidates[count++];

        strncpy(candidate->filename, entry->d_name, sizeof(candidate->filename) - 1);
        candidate->filename[sizeof(candidate->filename) - 1]       = '\0';
        strncpy(candidate->deviceName, scratch.deviceName, sizeof(candidate->deviceName) - 1);
        candidate->deviceName[sizeof(candidate->deviceName) - 1]   = '\0';
        strncpy(candidate->description, scratch.description, sizeof(candidate->description) - 1);
        candidate->description[sizeof(candidate->description) - 1] = '\0';
    }
    closedir(dp);
    free_panel_config(&scratch);
    return count;
}

const char * panel_mode_tab_name(const tPanelConfig * config, uint32_t mode) {
    for (uint32_t i = 0; i < config->modeTabCount; i++) {
        if (config->modeTabs[i].mode == mode) {
            return config->modeTabs[i].tab;
        }
    }

    return NULL;
}

int32_t panel_mode_for_tab(const tPanelConfig * config, const char * tab) {
    for (uint32_t i = 0; i < config->modeTabCount; i++) {
        if (strcmp(config->modeTabs[i].tab, tab) == 0) {
            return (int32_t)config->modeTabs[i].mode;
        }
    }

    return -1;
}

// panelConfig.h notes §59
bool panel_section_fits_dump(const tPanelSection * section, uint32_t length) {
    if (section->showIfDumpMin < 0) {
        return true;
    }
    return ((int32_t)length >= section->showIfDumpMin) && ((int32_t)length <= section->showIfDumpMax);
}

bool panel_page_is_under(const char * page, const char * prefix) {
    size_t len = strlen(prefix);

    return (strncmp(page, prefix, len) == 0) && ((page[len] == '\0') || (page[len] == PANEL_PAGE_SEPARATOR));
}

tPanelSection * panel_section_of_dial(tPanelConfig * config, const tPanelDial * dial) {
    for (uint32_t s = 0; s < config->sectionCount; s++) {
        tPanelSection * section = &config->sections[s];

        if ((dial >= &section->dials[0]) && (dial < &section->dials[section->dialCount])) {
            return section;
        }
    }

    return NULL;
}
