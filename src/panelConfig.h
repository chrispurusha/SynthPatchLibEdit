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
// Notes: Docs/code-notes/panelConfig.h.md - "// notes §k" refers there.

// notes §1

#ifndef __PANEL_CONFIG_H__
#define __PANEL_CONFIG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "controlHelp.h"
#include "geometry.h"
#include "waveTable.h"
#include "soundLibrary.h"

#define PANEL_ID_LEN               24 // raised from 16 2026-07-13 — discovered via the backdoor DUMP command (graphics.cpp): 19 real Z1 Amp/EG/LFO dial ids (e.g. "ampegnodetimemodsrc", 19 chars) silently truncated to 15+NUL on load (parse_dial_line()'s strncpy() in panelConfig.c has no length check/warning), losing up to 4 trailing characters with no error at all. No two truncated ids happened to collide this time (checked: `grep dial layouts/z1.txt | awk '{print substr($2,1,15)}' | sort | uniq -d` was empty) — pure luck, not a guarantee for any future id added to any device file. 24 gives real headroom over the current worst case (19) rather than tuning to the exact number again.
#define PANEL_LABEL_LEN            32
#define PANEL_PAGE_LEN             64 // a page is a path of up to PANEL_PAGE_LEVELS names - notes §46
#define PANEL_PAGE_LEVELS          4
#define PANEL_PAGE_SEPARATOR       '|'
#define PANEL_MAX_MODE_TABS        16
#define PANEL_MAX_PAGE_VARIANTS    16
#define PANEL_MAX_TAB_LABELS       8
#define PANEL_MAX_TAB_NAMES        256
#define PANEL_MAX_NAMES            2560 // notes §53 (was 65: each dial carried a fixed array of this many names)
#define PANEL_MAX_COLOURS          16
#define PANEL_MAX_DIALS            32
#define PANEL_MAX_SECTIONS         1024            // notes §54
#define PANEL_MAX_LIST_ITEMS       PANEL_MAX_NAMES // a list can feed a dial's names=@list
#define PANEL_MAX_BANKS            8               // notes §55
#define PANEL_MAX_DUMP_BLOCKS      8               // notes §58
#define PANEL_MAX_SELECT_BANKS     16              // notes §73
#define PANEL_MAX_DUMP_PARTS       4               // notes §65
#define PANEL_DUMP_ANY_BYTE        (-1)            // a reply pattern byte that matches anything
#define PANEL_DUMP_DEVICE_BYTE     (-2)            // a send prefix byte replaced by the device byte
#define PANEL_DUMP_COPY_BYTE       (-3)            // a send prefix byte copied from the same place in the reply
#define PANEL_MAX_LIST_GROUPS      24              // notes §78
#define PANEL_MAX_PACK             3               // notes §79
#define PANEL_MAX_WIRE             16              // notes §80
#define PANEL_MAX_FOLLOW_STEPS     16              // notes §76
#define PANEL_MAX_LISTS            160             // notes §53 (the Z1's value tables are shared lists)
#define PANEL_MAX_LIST_FROMS       4               // notes §85
#define PANEL_MAX_LIST_CHOICES     16
#define PANEL_MAX_STORE_OBJECTS    8               // notes §88
#define PANEL_MAX_STORE_BANKS      32
#define PANEL_MAX_TEXT             512             // notes §87
#define PANEL_MAX_TEXT_LINES       12
#define PANEL_DUMP_AT_BYTE         (-4)            // notes §67: a partEdit's byte number, and its value
#define PANEL_DUMP_VALUE_BYTE      (-5)
#define PANEL_DUMP_LOOSE_BYTE      (0x100)         // or'ed with a byte: sent as it stands, any byte matches
#define PANEL_MAX_PART_EDITS       8               // notes §67
#define PANEL_MAX_SOUND_HEAD       48              // notes §68
#define PANEL_MAX_SOUND_WORDS      256
#define PANEL_MAX_COLUMN_LABELS    32
#define PANEL_MAX_HELP             2048            // notes §91
#define PANEL_MAX_SCALES           320             // notes §66
#define PANEL_MAX_SCALE_POINTS     48
#define PANEL_MAX_SCALE_WORDS      6
#define PANEL_MAX_SCALE_WHEN       2

typedef enum {
    dialDisplayRaw = 0,
    dialDisplayCcNative,
    dialDisplayNames,
    // notes §2
    dialDisplaySignedHiLo,

    // notes §3
    dialDisplayNote,

    // notes §4
    dialDisplaySigned,
} tDialDisplay;

typedef struct {
    char name[PANEL_ID_LEN];
    tRgb colour;
} tPanelColour;

// A named string list not tied to any dial — e.g. a device's patch-category
// or voice-mode names, shown as plain text rather than driving a control.
typedef struct {
    char     name[PANEL_ID_LEN];
    char (*items)[PANEL_LABEL_LEN];     // on the heap
    uint32_t itemCount;
    struct {
        uint32_t first;
        char     name[PANEL_LABEL_LEN];
    }        groups[PANEL_MAX_LIST_GROUPS]; // notes §78: a menu of the list opens on these
    uint32_t groupCount;
    int32_t(*ranges)[2];                    // notes §86: the least and the most of what each item stands for, or NULL
} tPanelList;

// notes §85: some of a list's items are those of the list a byte of the dump picks
typedef struct {
    uint32_t list;
    uint32_t at;
    uint32_t span;
    int32_t  dumpOffset;
    char     prefix[8];
    int32_t  choices[PANEL_MAX_LIST_CHOICES];   // -1 = none for that value
    uint32_t choiceCount;
    int32_t  picked;                            // what is there now, -1 = nothing yet
} tListFrom;

// notes §88: something the device keeps in numbered places, to be named and stored
typedef struct {
    char     name[PANEL_LABEL_LEN];
    int32_t  dumpBlock;                         // the one holding its edit copy, -1 = the program dump
    uint8_t  object;
    uint8_t  nameObject;
    int32_t  performance;                       // its type in the performance message, -1 = none
    uint32_t nameLen;
    struct {
        char    name[PANEL_ID_LEN];
        uint8_t number;
        int32_t performanceBank;
    }        banks[PANEL_MAX_STORE_BANKS];
    uint32_t bankCount;
    uint32_t firstSize;                         // how many places the first bank has ...
    uint32_t size;                              // ... and each of the others
} tStoreObject;

// notes §66: a dial's value in its unit
typedef struct {
    char     name[PANEL_ID_LEN];
    char     unit[8];
    bool     logX;
    bool     logY;
    bool     isSigned;      // a "+" on what is above zero
    uint32_t places;        // decimals; ms and Hz choose their own
    struct {
        double at;
        double value;
    }        points[PANEL_MAX_SCALE_POINTS];
    uint32_t pointCount;
    struct {
        uint32_t at;
        char     text[12];
    }        words[PANEL_MAX_SCALE_WORDS];
    uint32_t wordCount;
} tPanelScale;

// One of a dial's scales, and the other dials' positions it holds for
typedef struct {
    uint32_t scale;
    char     whenDial[PANEL_MAX_SCALE_WHEN][PANEL_ID_LEN];
    uint32_t whenValue[PANEL_MAX_SCALE_WHEN];
} tPanelScaleUse;

// notes §5
typedef struct {
    char    page[PANEL_PAGE_LEN];
    int32_t col;
    char    label[PANEL_LABEL_LEN];
} tColumnLabel;

typedef struct tPanelDial {
    char                id[PANEL_ID_LEN];         // e.g. "f1cut" — looked up by find_panel_dial()
    char                label[PANEL_LABEL_LEN];   // e.g. "F1 Cut"
    char                colourName[PANEL_ID_LEN]; // as written in the file, e.g. "f1"
    tRgb                colour;                   // resolved against the section's colour table at parse time
    uint32_t            max;                      // count of valid display-space positions: 0..max-1
    tDialDisplay        display;
    char (*names)[PANEL_LABEL_LEN];               // notes §53: nameCount labels on the heap, when display == dialDisplayNames
    uint32_t            nameCount;
    int32_t             nameList;                 // the shared list they came from, -1 = none
    tPanelScaleUse *    scales;                   // notes §66: on the heap; the first that holds gives the text
    uint32_t            scaleCount;
    double              gapBefore;                // extra flow-space inserted before this dial
    tRectangle          rect;                     // populated by layout_panel_section(); used for render + hit-test

    // notes §6
    char                linkedMaxDialId[PANEL_ID_LEN];
    char                linkedMinDialId[PANEL_ID_LEN];

    // notes §7
    char                disabledUnlessDialId[PANEL_ID_LEN];
    uint32_t            disabledUnlessValue; // to disabledUnlessMax, both included
    uint32_t            disabledUnlessMax;

    // notes §8
    int32_t             storageOffset; // storage_value = display_value + storageOffset (e.g. 1-5 vs 0-4 for "type")
    int32_t             displayOffset; // dialDisplaySigned only — shown_value = display_value - displayOffset; see that enum value's own comment above. Unrelated to storageOffset: never touches the wire.
    uint32_t            paramGroup;    // SysEx parameter group
    uint32_t            paramId;       // SysEx parameter ID

    // notes §9
    bool                wireSigned;
    bool                ccShare; // notes §63: the device divides 0-127 into max equal shares

    // notes §51
    uint32_t            variantMax; // 0 = the same range on a pageVariant's tab as on its base

    // notes §10
    bool                hasKronosParam;
    uint32_t            kronosTyp;
    uint32_t            kronosSoc;
    uint32_t            kronosSub;
    uint32_t            kronosPid;
    uint32_t            kronosIdx;
    char                packDial[PANEL_MAX_PACK][PANEL_ID_LEN]; // notes §79: the dials whose values go in one number ...
    uint32_t            packShift[PANEL_MAX_PACK];              // ... and where each starts in it
    uint32_t            packCount;
    bool                local;                                  // notes §74: the editor's own, never sent
    double              namesWidth;                             // the widest of its names as drawn, 0 = not measured yet
    uint8_t             wire[PANEL_MAX_WIRE];                   // notes §80: the number sent for each value, where it is another
    uint8_t             wireCount;
    char                wireDial[PANEL_ID_LEN];                 // the last value sends this dial's own
    bool                reread;                                 // notes §81: setting it changes others, so the dump is asked for again
    uint32_t            subFrom;                                // notes §85: the value's bits from this one up travel as the SUB, 0 = none
    char                rangeOf[PANEL_ID_LEN];                  // notes §86: its range is the one that dial's item has in its list
    struct tPanelDial * rangeDial;                              // rangeOf, found once the file is read
    uint32_t            sampleKind;                             // notes §75: 0 = not a sample's number or bank
    int32_t             sampleBankOffset;                       // where its dump holds the 16-byte bank id
    bool                sampleBank;                             // this dial is the bank, not the number
    uint32_t            ccNumber;                               // MIDI CC number; 0 = not CC-controlled (send SysEx param change instead)
    // notes §11
    uint32_t            ccLsbNumber;
    uint8_t             ccMsbLatched; // last raw byte seen on ccNumber; only meaningful when ccLsbNumber != 0
    uint8_t             ccLsbLatched; // last raw byte seen on ccLsbNumber; only meaningful when ccLsbNumber != 0
    uint32_t            nativeMax;    // native/SysEx value range when paired with a CC (0 = no native pairing)
    uint32_t            value;        // live storage-space value (display_value + storageOffset); wide enough
                                      // for a 14-bit CC pair, not just a single byte
    uint8_t             nativeValue;  // live native value, if nativeMax != 0; unused otherwise

    // notes §90: an edit sent and heard as an NRPN
    bool                hasNrpn;
    uint32_t            nrpn;         // its number's high seven bits, then its low seven
    int32_t             nrpnMsb;      // the number is shared: the value's MSB is this one, its LSB the value. -1 = not shared
    uint32_t            nrpnScale;    // what is sent is the value times this
    int32_t             nrpnList;     // notes §90: the "sendList" holding what is sent for each value. -1 = the value itself
    bool                nrpnPending;
    double              nrpnSetMs;    // when it was last set here

    // notes §12
    bool                hasPendingCc;
    uint32_t            pendingRawValue;
    double              pendingSinceMs;

    // notes §13
    bool                hasPendingDumpSend;
    uint32_t            pendingDumpRawValue;
    double              pendingDumpSinceMs;

    // notes §14
    bool                dumpSendAwaitingFreshData;

    // Where this dial's value lives in a full program-dump byte buffer (a
    // different wire format from individual parameter-change messages, but
    // still just data the file describes). -1 = not present in a dump.
    int32_t  dumpOffset;
    uint32_t dumpShift;          // bits to shift right before masking (default 0)
    uint32_t dumpMask;           // mask applied after shifting (default 0xFF = whole byte)
    uint32_t dumpPart;           // notes §65: which "dumpPart" holds dumpOffset
    bool     dumpWord;           // notes §89: two bytes there, low one first, two's complement
    uint32_t dumpFirst;          // notes §69: the byte at the dial's first position ...
    uint32_t dumpStep;           // ... and how far each position moves it (0 = the byte is the position)

    // notes §68: its word in the whole-sound message, 0 = none
    uint32_t soundWord;
    uint32_t soundScale;
    bool     bySound;            // sent only in that message
    bool     valueKnown;         // heard from the instrument, or set here

    // notes §15
    uint32_t dumpBitOffset;
    uint32_t dumpBitWidth;

    // notes §16
    int32_t  dumpOffset2;
    uint32_t dumpBitOffset2;
    uint32_t dumpBitWidth2;

    // notes §17
    uint32_t dumpNativeMax;
    bool     dumpInvert;
    bool     dumpSigned;         // dumpBitWidth-bit two's complement - notes §45

    // notes §18
    double   gridCol;
    double   gridRow;

    // notes §19
    bool     noLabel;

    // notes §20
    bool     readOnly;

    // notes §21
    bool     asDial;

    // notes §22
    bool     asMenu;

    // notes §23
    int32_t  hiLoOffset;
    uint32_t hiLoCoarseScale;
    uint32_t hiLoFineScale;
} tPanelDial;

// notes §56
#define PANEL_GRAPH_MAX_POINTS    12

typedef struct {
    double xSegments;            // a fixed x, in segments from the left, when neither dial below is named
    char   tDial[PANEL_ID_LEN];  // x moves on from the previous point by this dial's share of one segment
    char   xDial[PANEL_ID_LEN];  // x is this dial's share of the whole width
    char   yDial[PANEL_ID_LEN];  // y is this dial's share of the height
    double yConst;               // y (0..1) when no yDial
} tGraphPointSpec;

typedef struct {
    bool            present;
    bool            readOnly;
    double          width;
    double          height;
    uint32_t        segments;
    tGraphPointSpec points[PANEL_GRAPH_MAX_POINTS];
    uint32_t        pointCount;
    tRectangle      rect;        // where it was last drawn
} tPanelGraph;

// notes §60
#define PANEL_STEPS_MAX_FIELDS    4

typedef struct {
    char     dial[PANEL_ID_LEN];   // step 1's dial; step n's is the same id with its number + (n - 1) x stride
    uint32_t bits;                 // bit fields only: how many of the dial's bits are rows
} tStepsField;

typedef struct {
    bool        present;
    double      width;
    double      height;
    uint32_t    count;                             // steps
    uint32_t    stride;                            // how far each step's dial ids move on
    tStepsField bitFields[PANEL_STEPS_MAX_FIELDS]; // highest bit first, top row first
    uint32_t    bitFieldCount;
    tStepsField bars[PANEL_STEPS_MAX_FIELDS];
    uint32_t    barCount;
    char        length[PANEL_ID_LEN]; // a dial holding how many steps play; later ones are dimmed
    uint32_t    lengthAdd;            // added to its value, for one that counts from 0
    tRectangle  rect;                 // where it was last drawn
} tPanelSteps;

// notes §71
typedef struct {
    bool        present;
    tWaveFormat format;
    uint32_t    gapMs;                  // between one wave's message and the next
    char        slotName[PANEL_ID_LEN]; // what the instrument calls a slot, its number after it
} tPanelWaves;

// notes §72
typedef struct {
    bool                present;
    tSoundLibraryFormat format;
    char                categoryDial[PANEL_ID_LEN]; // the dial whose names the category byte uses, "" = none
} tPanelLibrary;

typedef struct {
    char     page[PANEL_PAGE_LEN];
    char     section[PANEL_ID_LEN];
    char     title[PANEL_LABEL_LEN * 2]; // notes §61: drawn above the dials, underlined; "" = none
    double   dialSize;
    double   spacing;
    int32_t  showIfOffset;       // notes §49: shown only while this dump byte (-1 = always) ...
    uint32_t showIfValue;        // ... holds this value ...
    uint32_t showIfValueMax;     // ... or one up to this
    int32_t  showIfBitsOffset;   // notes §84: and only while the bits here (-1 = always) ...
    uint32_t showIfBitsShift;
    uint32_t showIfBitsWidth;
    uint32_t showIfBitsMin;      // ... hold a value from this ...
    uint32_t showIfBitsMax;      // ... to this
    int32_t  showIfDumpMin;      // notes §59: shown only while its dump is this many bytes (-1 = any size) ...
    int32_t  showIfDumpMax;      // ... up to this many
    // notes §52
    bool     hasVariantParamDelta;
    int32_t  variantParamDelta;
    bool     hidden;             // true: not a rendered control/page-tab target, just named
                                 // device state (e.g. program category, voice mode, unison) —
                                 // shown as plain "label: value" text instead of a dial widget.
                                 // Still parsed/bound/dump-scanned exactly like any other section.
    tPanelColour  colours[PANEL_MAX_COLOURS];
    uint32_t      colourCount;
    tPanelDial    dials[PANEL_MAX_DIALS];
    uint32_t      dialCount;
    tPanelGraph   graph;                            // notes §56
    tPanelSteps   steps;                            // notes §60
    tPanelWaves   waves;                            // notes §71
    tPanelLibrary library;                          // notes §72
    int32_t       dumpBlock;                        // notes §58: the dump block its dials read from, -1 = the program dump
    char          followDial[PANEL_ID_LEN];         // notes §74: its dials move on with this one's value ...
    int32_t       followStride;                     // ... by this many dump bytes a step
    int32_t       followAt[PANEL_MAX_FOLLOW_STEPS]; // notes §76: or to these, when the steps are not even
    uint32_t      followAtCount;
    uint8_t       message;                          // notes §82: the function that sets its dials, 0 = the usual one
    char          followPart;                       // which part of the address moves: t typ, c soc, s sub, i idx
    tPanelDial *  followed;                         // followDial, found once the file is read
    bool          everyPage;                        // shown above every page under its own
    char          titleBase[PANEL_LABEL_LEN];
    int32_t       titleNameOffset;                  // the title ends with the name the dump holds here, -1 = none
    uint32_t      titleNameLen;
    struct {                                        // notes §87: words in the dump, to be typed over
        bool       present;
        char       label[PANEL_LABEL_LEN];
        int32_t    offset;
        uint32_t   length;
        double     col;
        double     row;
        double     columns;
        uint32_t   lines;
        tRectangle box;                             // as last drawn
    } text;
} tPanelSection;

typedef struct {
    uint32_t mode;
    char     tab[PANEL_ID_LEN];
} tModeTab;

// notes §48
typedef struct {
    char    variant[PANEL_PAGE_LEN]; // e.g. "Prog|EXi 2"
    char    base[PANEL_PAGE_LEN];    // e.g. "Prog|EXi 1"
    int32_t typDelta;
    int32_t dumpDelta;
    int32_t paramDelta;   // notes §48: Korg Parameter Change ID shift (e.g. +2048, the next ExID slot)
    int32_t dumpBlock;    // notes §77: the dump block the variant's dials read from, -1 = the base's own
    int32_t showIfOffset; // notes §57: the variant's tab shows only while this dump byte (-1 = always) ...
    int32_t showIfMin;    // ... is within min..max
    int32_t showIfMax;
} tPageVariant;

// notes §58
typedef struct {
    char     name[PANEL_ID_LEN];
    uint8_t  request[16];   // after the SysEx header, without F7
    uint32_t requestLen;
    int32_t  replyFunc;
    int32_t  replySub;
    uint32_t replySkip;                // notes §73: bytes between the reply's sub byte and its data
    bool     onShow;                   // asked for when a page reading it first shows, not at connect
    uint32_t editFunc;                 // the message that edits it, 0 = the program's own ...
    char     editOrder[4];             // ... and its address bytes: t = typ, s = sub, p = pid
    uint32_t selectFunc;               // the message that picks which object it holds, 0 = none ...
    uint32_t selectSub;
    char     selectBank[PANEL_ID_LEN]; // ... from these two local dials
    char     selectNumber[PANEL_ID_LEN];
    uint32_t selectSizes[PANEL_MAX_SELECT_BANKS];
    uint32_t selectBankCount;
} tDumpBlock;

// notes §55
typedef struct {
    char    name[8];       // shown before the program number, e.g. "A" -> "A042"
    int32_t msb;           // Bank Select CC0 value, -1 = not sent
    int32_t lsb;           // Bank Select CC32 value, -1 = not sent
    int32_t declaredMsb;   // the layout's own values, kept when the device's map replaces msb/lsb
    int32_t declaredLsb;
    int32_t msbDumpOffset; // where bankMapReply finds the device's own values, -1 = not there
    int32_t lsbDumpOffset;
} tBankSelect;

// notes §50
typedef struct {
    char     tab[PANEL_PAGE_LEN];
    int32_t  dumpOffset;
    char     names[PANEL_MAX_TAB_NAMES][PANEL_LABEL_LEN];
    uint32_t nameCount;
} tTabLabel;

// notes §83
typedef struct {
    bool present;
    bool multisamples;                     // the instrument takes Korg's multisample files
    char address[64];                      // where it is unless told otherwise
    char protect[PANEL_LABEL_LEN * 2];     // a folder of its own, left alone
    char hint[160];
} tFileServer;

#define PANEL_MAX_SEND_LISTS    4
#define PANEL_SEND_LIST_LEN     512

// notes §90
typedef struct {
    char     name[PANEL_ID_LEN];
    uint16_t values[PANEL_SEND_LIST_LEN];
    uint32_t count;
} tSendList;

typedef struct {
    char     deviceName[PANEL_LABEL_LEN];
    char     description[128]; // one-line summary from the file's "description"
                               // notes §24
    uint8_t  manufacturerId[3];
    uint32_t manufacturerIdLen;
    uint32_t familyId;
    uint32_t memberId;
    uint32_t progNameLen;                     // count of leading dump bytes that are program-name ASCII chars
                                              // (also param IDs 1..progNameLen on the live parameter-change path)
    char     frontPanel[PANEL_ID_LEN];        // the drawn front panel this device has, "" for none - frontPanel.c
    char     scrollDialId[PANEL_ID_LEN];      // dial id (found in any section) that plain mouse-wheel
    // scroll nudges when nothing is being dragged; empty = no shortcut

    // notes §25
    bool            supportsIdentity;
    uint32_t        midiChannel;              // 1-indexed; only meaningful when !supportsIdentity
    bool            channelFixed;             // notes §64: "channelDetect no"
    // notes §26
    char            midiPortName[64];
    bool            midiPortOnly;          // midiComms.c notes §40: "midiPortOnly yes" - nothing is heard from another port

    // notes §27
    uint8_t         stateRequestSysEx[32];
    uint32_t        stateRequestSysExLen;

    // notes §28
    bool            moogStyleDump;
    uint8_t         productId;
    bool            bitstreamDump;         // notes §62
    int32_t         dumpReplyCommand;
    uint32_t        dumpPayloadAt;
    uint32_t        dumpBodyLength;

    // notes §29
    bool            supportsKorgProgramDump;

    tFileServer     fileServer;       // notes §83

    // notes §30
    int32_t         panelNameOffset;
    uint32_t        panelNameBitOffset;
    uint32_t        panelNameLen;
    int32_t         presetNameOffset;
    uint32_t        presetNameBitOffset;
    uint32_t        presetNameLen;

    // notes §31
    uint32_t        nameLineWidth;

    // notes §32
    uint32_t        presetBankCount;
    // notes §55
    tBankSelect     banks[PANEL_MAX_BANKS];
    uint32_t        bankCount;
    uint8_t         bankMapRequest[16];    // the request after the SysEx header, without F7
    uint32_t        bankMapRequestLen;
    int32_t         bankMapReplyFunc;      // -1 = no bank map to read
    int32_t         bankMapReplySub;
    int32_t         pcTransmitOffset;      // -1 = not known; else byte in the bank-map reply ...
    uint32_t        pcTransmitShift;       // ... >> shift & mask, 0 = the device sends no Program Change
    uint32_t        pcTransmitMask;
    tDumpBlock      dumpBlocks[PANEL_MAX_DUMP_BLOCKS];
    uint32_t        dumpBlockCount;
    int32_t         startupSlot;           // notes §55: the program a device powers up on (bank * 128 + program), -1 = none

    // notes §33
    double          gridColWidth;
    double          gridRowHeight;
    tPanelSection   sections[PANEL_MAX_SECTIONS];
    uint32_t        sectionCount;
    tPanelList      lists[PANEL_MAX_LISTS];
    uint32_t        listCount;
    tListFrom       listFroms[PANEL_MAX_LIST_FROMS];
    uint32_t        listFromCount;
    tStoreObject    storeObjects[PANEL_MAX_STORE_OBJECTS];
    uint32_t        storeObjectCount;
    tPanelScale     scales[PANEL_MAX_SCALES];
    uint32_t        scaleCount;
    tColumnLabel    columnLabels[PANEL_MAX_COLUMN_LABELS];
    uint32_t        columnLabelCount;
    // notes §47
    tModeTab        modeTabs[PANEL_MAX_MODE_TABS];
    uint32_t        modeTabCount;
    tPageVariant    pageVariants[PANEL_MAX_PAGE_VARIANTS];
    uint32_t        pageVariantCount;
    tTabLabel       tabLabels[PANEL_MAX_TAB_LABELS];
    uint32_t        tabLabelCount;

    // notes §65: "dumpFormat parts" - a program in one or more messages, an edit sending them all back
    bool            partsDump;
    uint32_t        firstProgram;          // notes §89: what the instrument calls a bank's first program, 0 or 1
    bool            libraryDump;           // notes §89: "dumpFormat library" - what is shown is read as the "library" line says
    tSendList       sendLists[PANEL_MAX_SEND_LISTS];
    uint32_t        sendListCount;
    tSynthLibHelp * help;                  // notes §91: the layout's own words for its controls, on the heap
    uint32_t        helpCount;
    struct {
        int16_t  reply[16];
        uint32_t replyLen;
        uint32_t dataAt;
        uint32_t length;
        int16_t  send[16];
        uint32_t sendLen;
    }        dumpParts[PANEL_MAX_DUMP_PARTS];
    uint32_t dumpPartCount;
    struct {                               // notes §67: one byte of a part as a message of its own
        uint32_t part;
        uint32_t from;
        uint32_t to;
        bool     ccIn;
        int16_t  send[16];
        uint32_t sendLen;
    }        partEdits[PANEL_MAX_PART_EDITS];
    uint32_t partEditCount;
    uint16_t controllerByte[128];    // notes §70: the byte of part 0 a controller sets, 0 = none
    // notes §68: every value in one message, for what has no controller
    uint8_t  soundHead[PANEL_MAX_SOUND_HEAD];
    uint32_t soundHeadLen;
    uint32_t soundWords;
    uint32_t soundChecksumAt;
    uint16_t soundFixed[PANEL_MAX_SOUND_WORDS];
    int32_t  dumpProgramAt;                // the reply byte holding the program number; -1 = none
    int32_t  dumpChecksumFrom;             // notes §65: a sum7 of the sent bytes from here to the data's end; -1 = none
    int32_t  stateRequestDeviceAt;         // "dev" in stateRequestSysEx; -1 = none
    int32_t  stateRequestBankAt;           // notes §65: "bank" there, the current bank's Bank Select value; -1 = none
    int32_t  dumpBankAt;                   // the reply byte holding the bank (0 = the first declared); -1 = none
} tPanelConfig;

// True if `page` is `prefix` or a page below it in the path.
bool panel_page_is_under(const char * page, const char * prefix);

// A section with a showIfDumpSize belongs to a dump `length` bytes long (notes §59). True when it has none.
bool panel_section_fits_dump(const tPanelSection * section, uint32_t length);

// The section holding `dial`, or NULL.
tPanelSection * panel_section_of_dial(tPanelConfig * config, const tPanelDial * dial);

// The top-level page tab ("modeTab" lines) for a device-reported mode, or NULL.
const char * panel_mode_tab_name(const tPanelConfig * config, uint32_t mode);

// The device mode whose "modeTab" names this top-level tab, or -1.
int32_t panel_mode_for_tab(const tPanelConfig * config, const char * tab);

// Parses the file at `path` into `config` (which is zeroed first). Malformed
// lines are logged via LOG_ERROR and skipped rather than aborting the parse.
// Returns false only if the file couldn't be opened.
bool load_panel_config(const char * path, tPanelConfig * config);

// notes §34
void layout_panel_section(tPanelSection * section, tRectangle origin, double gridColWidth, double gridRowHeight);

// notes §35
// notes §85, §86: both with the layout held; the first true if a name changed
bool panel_lists_follow_dump(tPanelConfig * config, const uint8_t * dump, uint32_t length);
void panel_dials_follow_ranges(tPanelConfig * config);
bool panel_dial_is_toggle(const tPanelDial * dial);

// notes §36
bool panel_dial_is_binary(const tPanelDial * dial);

// notes §37
bool panel_dial_needs_value_menu(const tPanelDial * dial);

// notes §38
bool panel_dial_is_disabled(const tPanelDial * dial, tPanelConfig * config);

tPanelSection * find_panel_section(tPanelConfig * config, const char * page, const char * section);
tPanelDial * find_panel_dial(tPanelSection * section, const char * id);

// notes §39
tPanelDial * find_panel_dial_anywhere(tPanelConfig * config, const char * id);

// Looks up the dial wired to a given SysEx parameter group/ID (see the
// "group="/"param=" file attributes), or NULL if none matches.
tPanelDial * find_panel_dial_by_param(tPanelSection * section, uint32_t group, uint32_t paramId);

// notes §40
tPanelDial * find_panel_dial_by_cc(tPanelConfig * config, uint8_t cc);

// notes §41

// notes §42
tPanelDial * find_panel_dial_by_label(tPanelConfig * config, const char * label);

#define PANEL_MAX_CANDIDATES    16

// One <device>.txt found by scan_panel_configs() — just enough to present a
// choice, not a full parsed config (that only happens for whichever one gets
// picked).
typedef struct {
    char filename[64];         // e.g. "z1.txt" — relative to the scanned dir
    char deviceName[PANEL_LABEL_LEN];
    char description[128];
} tPanelConfigCandidate;

// notes §43
uint32_t scan_panel_configs(const char * dir, tPanelConfigCandidate * outCandidates, uint32_t maxCandidates);

// notes §44
tRectangle panel_dial_hit_rect(const tPanelDial * dial);

int32_t hit_test_panel_section(tPanelSection * section, tCoord point);

// Display-space value (0..max-1) — pure arithmetic on the dial's own stored
// value, no protocol knowledge.
uint32_t get_panel_dial_value(const tPanelDial * dial);
uint32_t get_panel_dial_native_value(const tPanelDial * dial);

// Looks up item `index` in the named list `listName` (device-wide, not
// section-scoped). Returns "?" if the list or index doesn't exist, rather
// than requiring every call site to bounds-check.
const char * get_panel_list_item(const tPanelConfig * config, const char * listName, uint32_t index);

// Number of items in the named list, or 0 if it doesn't exist — e.g. for
// validating/clamping a value parsed off the wire against the list it names.
uint32_t get_panel_list_count(const tPanelConfig * config, const char * listName);

// notes §66: `value` in the unit of the first of the dial's scales that holds now; false if none does.
bool panel_dial_scale_text(tPanelConfig * config, const tPanelDial * dial, uint32_t value, char * out, size_t len);

// "Off", "Rest" or "Bypass" - the positions a button is dimmed on.
bool panel_name_is_off(const char * name);

#ifdef __cplusplus
}
#endif

#endif // __PANEL_CONFIG_H__
