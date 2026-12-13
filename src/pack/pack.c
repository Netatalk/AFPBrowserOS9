/*
 * AFP Browser Chooser package ('PACK' -4096), classic 68K.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Inside Macintosh: Devices, "Writing a Chooser-Compatible Device Driver".
 * The package must leave the current resource file, graphics port, and
 * default volume and directory as it found them; it restores all three
 * after every message.
 */
#include <Multiverse.h>
#include <Retro68Runtime.h>

#include "session.h"

enum {
    chooserInitMsg = 11,
    newSelMsg = 12,
    fillListMsg = 13,
    getSelMsg = 14,
    selectMsg = 15,
    deselectMsg = 16,
    terminateMsg = 17,
    buttonMsg = 19,
    leftButton = 1,  /* Connect */
    rightButton = 2  /* Refresh */
};

typedef struct Context {
    short resource_file;
    GrafPtr port;
    WDPBRec directory;
    OSErr directory_error;
} Context;

static void save_context(Context *context)
{
    context->resource_file = CurResFile();
    GetPort(&context->port);
    context->directory = (WDPBRec){ 0 };
    context->directory_error = PBHGetVolSync(&context->directory);
}

static void restore_context(const Context *context)
{
    if (CurResFile() != context->resource_file)
        UseResFile(context->resource_file);
    GrafPtr port;
    GetPort(&port);
    if (port != context->port)
        SetPort(context->port);
    if (context->directory_error == noErr) {
        WDPBRec directory = { .ioVRefNum = context->directory.ioWDVRefNum,
            .ioWDDirID = context->directory.ioWDDirID };
        PBHSetVolSync(&directory);
    }
}

pascal OSErr AFPChooserPackage(short message, short caller,
                               StringPtr objName, StringPtr zoneName,
                               long p1, long p2)
{
    RETRO68_RELOCATE();
    (void)caller;
    (void)objName;
    (void)zoneName;

    Context context;
    save_context(&context);
    OSErr result = noErr;

    switch (message) {
    case chooserInitMsg:
        SessionOpen();
        break;
    case fillListMsg:
        if (p1) {
            SessionOpen();
            SessionFillList((ListHandle)p1);
        }
        break;
    case selectMsg:
        /* A nonzero result keeps the row unselected (IM IV-218). */
        result = SessionSelectRow(p2);
        break;
    case deselectMsg:
        SessionDeselectRow(p2);
        break;
    case buttonMsg:
        /* Inside Macintosh V-430: the low byte of p2 names the button. */
        if ((p2 & 0xff) == rightButton)
            SessionRefresh();
        else if ((p2 & 0xff) == leftButton)
            SessionConnect();
        break;
    case terminateMsg:
        SessionClose();
        break;
    default:
        /* newSelMsg and getSelMsg need no work; ignore unknown messages. */
        break;
    }

    restore_context(&context);
    if (message == terminateMsg)
        Retro68FreeGlobals();
    return result;
}
