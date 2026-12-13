/*
 * AFP Browser Chooser extension resources (file type 'RDEV', creator
 * 'AFBR'). The data fork holds the PowerPC discovery bridge PEF.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Inside Macintosh IV-216 and Inside Macintosh: Devices list the Chooser
 * resources. scripts/build.sh defines PACK_FILE, ICONS_FILE, VERS_FILE,
 * MDNS_COMMIT, and SOURCE_URL.
 */
#include "Multiverse.r"

#ifndef PACK_FILE
#error "define PACK_FILE: the 68K package's flat code"
#endif
#ifndef ICONS_FILE
#error "define ICONS_FILE: the output of scripts/make-icons.py"
#endif
#ifndef VERS_FILE
#error "define VERS_FILE: the output of scripts/version.py rez"
#endif
#ifndef MDNS_COMMIT
#error "define MDNS_COMMIT: the pinned mDNSResponder commit, as a string"
#endif
#ifndef SOURCE_URL
#error "define SOURCE_URL: where AFP Browser's source is, as a string"
#endif

/* Chooser package header, then Retro68's flat code:
     $600E      BRA.S to offset 16, the first byte of the flat code
     $0001      device ID
     'PACK' $F000 (-4096)
     $0001      package version
     $0C02B800  flags:
       bit 27  uses the left button (Connect)
       bit 26  uses the right button (Refresh)
       bit 17  accepts chooserInitMsg
       bit 15  accepts fillListMsg
       bit 13  accepts selectMsg
       bit 12  accepts deselectMsg
       bit 11  accepts terminateMsg
   Bit 31 (AppleTalk device) stays clear, so the Chooser does not dim the
   icon when AppleTalk is inactive. Bit 28 (multiple selections) and bit 14
   (getSelMsg) are clear. The resource is locked: Retro68 keeps the
   package's globals in it between messages. */
data 'PACK' (-4096, "AFP Browser", purgeable, locked) {
    $"600E 0001 5041434B F000 0001 0C02B800"
    $$read(PACK_FILE)
};

resource 'STR ' (-4093, "Left button") { "Connect" };
resource 'STR ' (-4092, "Right button") { "Refresh" };
resource 'STR ' (-4091, "List label") { "AFP Servers" };

/* Connect (src/pack/connect.c). In the strings, ^0 is replaced with the
   server's name before the alert's own ^0 and ^1 are filled in. Mac OS
   Roman: \0xD2 and \0xD3 are curly double quotes, \0xC9 an ellipsis. */
resource 'STR#' (-4080, "Connect messages") {
    {
        "AFP Browser needs AppleShare Client 3.7.2 or later to connect to "
            "file servers over TCP/IP.";
        "The file server \0xD2^0\0xD3 is no longer available.";
        "The file server \0xD2^0\0xD3 did not respond.";
        "The file server \0xD2^0\0xD3 has no IPv4 address. AFP Browser can "
            "connect only over IPv4.";
        "The file server \0xD2^0\0xD3 uses a version of AFP that this Mac "
            "does not support.";
        "The file server \0xD2^0\0xD3 offers no login method that this Mac "
            "supports.";
        "Could not connect to the file server \0xD2^0\0xD3.";
        "Error code: "
    }
};

resource 'DLOG' (-4080, "Looking up server") {
    { 0, 0, 90, 340 }, dBoxProc, visible, noGoAway, 0x0, -4080, "",
    alertPositionMainScreen
};

resource 'DITL' (-4080, "Looking up server") {
    {
        { 58, 256, 78, 324 }, Button { enabled, "Cancel" };
        { 13, 20, 45, 324 }, StaticText { disabled, "Looking up \0xD2^0\0xD3\0xC9" }
    }
};

resource 'ALRT' (-4079, "Connect failed") {
    { 0, 0, 130, 400 }, -4079,
    { OK, visible, sound1; OK, visible, sound1;
      OK, visible, sound1; OK, visible, sound1 },
    alertPositionMainScreen
};

resource 'DITL' (-4079, "Connect failed") {
    {
        { 98, 318, 118, 386 }, Button { enabled, "OK" };
        { 10, 74, 62, 386 }, StaticText { disabled, "^0" };
        { 68, 74, 86, 386 }, StaticText { disabled, "^1" }
    }
};

#include VERS_FILE

/* Apple Public Source License 2.0, section 2.3: a binary that contains
   APSL code carries a notice, in the code itself, of where its source is.
   The bridge PEF in the data fork carries the same notice (bridge.c). */
data 'TEXT' (-4070, "Source notice") {
    "AFP Browser contains mDNSResponder code by Apple Computer, Inc., "
    "available under the Apple Public Source License 2.0. Its source code "
    "is available under that license at "
    "https://github.com/Netatalk/mDNSResponder, commit " MDNS_COMMIT ". "
    "AFP Browser's own source code is available under the BSD 3-Clause "
    "License at " SOURCE_URL "."
};

/* Finder bundle: owner 'AFBR', one FREF for the RDEV file type, and its
   black-and-white icons. scripts/build.sh sets the file's hasBundle flag. */
data 'AFBR' (0, "Owner resource") { $"0B" "AFP Browser" };
data 'BNDL' (128) {
    $"41464252 0000 0002"           /* 'AFBR' 0, three types */
    $"46524546 0000 0000 0080"      /* 'FREF' local 0 -> 128 */
    $"49434E23 0000 0000 0080"      /* 'ICN#' local 0 -> 128 */
    $"69637323 0000 0000 0080"      /* 'ics#' local 0 -> 128 */
};
resource 'FREF' (128) { 'RDEV', 0, "" };

#include ICONS_FILE
