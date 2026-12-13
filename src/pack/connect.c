/*
 * Connect: resolve the selected service and mount it with AppleShare.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * The bridge resolves the service at foreground time: this file only polls
 * it, from a Delay loop and then from a modal dialog's filter. The mount
 * is interactive (Apple TN1111): the AFPXVolMountInfo record names the
 * server and its IPv4 address and port, and leaves the volume, user, and
 * password empty, so AppleShare Client shows its own login dialog and
 * volume list. AFP Browser never sees or stores credentials.
 *
 * The step 1 mount probe established how AppleShare Client 3.7.2 behaves
 * when called from the Chooser package (docs/platform-contract.md):
 * it may leave another graphics port current, cancelling either dialog
 * returns userCanceledErr, and a volume that is already mounted returns
 * noErr with a vRefNum that PBGetVInfo rejects.
 */
#include "connect.h"

#include <string.h>

#include "afpx_record.h"

/* Multiversal does not declare PBVolumeMount; this is the HFSDispatch
   selector from Universal Interfaces 3.4. */
#pragma parameter __D0 AFPVolumeMount(__A0)
pascal OSErr AFPVolumeMount(ParmBlkPtr pb) M68K_INLINE(0x7041, 0xA260);

enum {
    kAppleShareGestalt = 0x61667073, /* 'afps' (gestaltAFPClient) */
    kAppleShareVersionMask = 0xFFFF,
    kAppleShare372 = 7,              /* gestaltAFPClient3_7_2 */

    /* AppleShare results (MacErrors.h). */
    kAFPBadUAM = -5002,
    kAFPBadVersNum = -5003,
    kAFPNoServer = -5016,
    kAFPAlreadyMounted = -5062,

    kQuietTicks = 20,   /* resolve this fast and no dialog appears */
    kPollTicks = 3,
    kCancelItem = 1,    /* progress dialog: Cancel button */
    kResolvedItem = -1, /* ModalDialog result: the bridge finished */
    kBackstopTicks = AFP_BRIDGE_RESOLVE_TICKS + 120
};

/* Indexes into 'STR#' kConnectStringsID. ^0 stands for the server's name. */
enum {
    kMsgNeedsAppleShare = 1,
    kMsgGone,
    kMsgNoAnswer,
    kMsgNoIPv4,
    kMsgBadVersion,
    kMsgBadUAM,
    kMsgFailed,
    kMsgErrorCode
};

static const unsigned char kEmpty[1] = { 0 };

#define BRIDGE_CALL(bridge, field, export) \
    ((__typeof__(&export))(bridge)->field)

static long start_resolve(const ConnectBridge *bridge, uint32_t service_id)
{
    return BRIDGE_CALL(bridge, start_resolve, AFPBridgeStartResolve)(service_id);
}

static long poll_resolve(const ConnectBridge *bridge, AFPBridgeResolveResult *result)
{
    return BRIDGE_CALL(bridge, poll_resolve, AFPBridgePollResolve)(result);
}

static void cancel_resolve(const ConnectBridge *bridge)
{
    BRIDGE_CALL(bridge, cancel_resolve, AFPBridgeCancelResolve)();
}

static Boolean has_appleshare(void)
{
    long response;
    return Gestalt(kAppleShareGestalt, &response) == noErr
        && (response & kAppleShareVersionMask) >= kAppleShare372;
}

/* The server name for AppleShare's dialogs: a Str31. Display names are
   Mac OS Roman, one byte per character, so cutting is safe. */
static void server_name(const AFPBridgeService *service, unsigned char *name)
{
    unsigned length = service->display_name[0];
    if (length > 31)
        length = 31;
    name[0] = (unsigned char)length;
    memcpy(name + 1, service->display_name + 1, length);
}

/* State shared with the progress dialog's filter. */
static struct {
    const ConnectBridge *bridge;
    AFPBridgeResolveResult *result;
    long status;
    unsigned long started;
    unsigned long polled;
    ProcPtr standard_filter;
} waiting;

static pascal Boolean progress_filter(DialogPtr dialog, EventRecord *event,
    INTEGER *item)
{
    unsigned long now = TickCount();
    if (now - waiting.polled >= kPollTicks) {
        waiting.polled = now;
        waiting.status = poll_resolve(waiting.bridge, waiting.result);
        if (waiting.status == kAFPBridgePending && now - waiting.started >= kBackstopTicks)
            waiting.status = kAFPBridgeErrTimeout; /* the bridge should not let this happen */
        if (waiting.status != kAFPBridgePending) {
            *item = kResolvedItem;
            return true;
        }
    }
    /* The only button is Cancel: keep Return and Enter from pressing it. */
    if (event->what == keyDown || event->what == autoKey) {
        char key = (char)(event->message & charCodeMask);
        if (key == '\r' || key == 0x03) {
            *item = 0;
            return true;
        }
    }
    /* Escape and Command-period, as SetDialogCancelItem set up. */
    if (waiting.standard_filter)
        return ((ModalFilterProcPtr)waiting.standard_filter)(dialog, event, item);
    return false;
}

static long wait_in_dialog(const ConnectBridge *bridge, const AFPBridgeService *service,
    AFPBridgeResolveResult *result, unsigned long started)
{
    unsigned char name[32];
    server_name(service, name);
    ParamText(name, kEmpty, kEmpty, kEmpty);
    waiting.bridge = bridge;
    waiting.result = result;
    waiting.status = kAFPBridgePending;
    waiting.started = started;
    waiting.polled = 0;
    waiting.standard_filter = NULL;

    DialogPtr dialog = GetNewDialog(kConnectProgressDialogID, NULL, (WindowPtr)-1);
    if (!dialog) {
        /* No dialog resource or memory: wait with the watch cursor. */
        EventRecord null_event = { .what = nullEvent };
        INTEGER item;
        long ticks;
        while (waiting.status == kAFPBridgePending) {
            Delay(kPollTicks, &ticks);
            progress_filter(NULL, &null_event, &item);
        }
        return waiting.status;
    }
    GrafPtr port;
    GetPort(&port);
    SetPort(dialog);
    SetDialogCancelItem(dialog, kCancelItem);
    if (GetStdFilterProc(&waiting.standard_filter) != noErr)
        waiting.standard_filter = NULL;
    InitCursor();

    INTEGER item;
    do {
        ModalDialog(progress_filter, &item);
    } while (item != kCancelItem && item != kResolvedItem);
    DisposeDialog(dialog);
    SetPort(port);

    if (item == kCancelItem) {
        cancel_resolve(bridge);
        return userCanceledErr;
    }
    if (waiting.status == kAFPBridgeErrTimeout)
        cancel_resolve(bridge); /* the backstop: harmless if already done */
    return waiting.status;
}

static long resolve(const ConnectBridge *bridge, const AFPBridgeService *service,
    AFPBridgeResolveResult *result)
{
    long status = start_resolve(bridge, service->service_id);
    if (status != kAFPBridgeNoErr)
        return status;

    /* Most answers are in mDNS's cache already: wait briefly before
       showing a dialog that would only flash. */
    CursHandle watch = GetCursor(watchCursor);
    if (watch)
        SetCursor(*watch);
    unsigned long started = TickCount();
    for (;;) {
        status = poll_resolve(bridge, result);
        if (status != kAFPBridgePending || TickCount() - started >= kQuietTicks)
            break;
        long ticks;
        Delay(kPollTicks, &ticks);
    }
    if (status == kAFPBridgePending)
        status = wait_in_dialog(bridge, service, result, started);
    InitCursor();
    return status;
}

static long current_a5(void)
{
    long a5;
    __asm__ volatile ("move.l %%a5,%0" : "=d"(a5) : : "memory");
    return a5;
}

static long mount(const AFPBridgeService *service, const AFPBridgeResolveResult *result)
{
    unsigned char name[32];
    uint8_t address[4];
    /* Word-aligned for the record's 16-bit fields. */
    union { uint8_t bytes[kAFPXMaxRecordSize]; int16_t align; } record;

    server_name(service, name);
    memcpy(address, &result->ipv4_address, 4); /* network byte order */
    if (!afpx_build_interactive(record.bytes, name, address, result->port,
            kAFPXEncryptPassword))
        return paramErr;

    /* AppleShare may change any of these; the alerts that follow need
       them back. pack.c also restores the port and resource file after
       every message. */
    GrafPtr port;
    GetPort(&port);
    short resource_file = CurResFile();
    long a5 = current_a5();

    ParamBlockRec pb;
    memset(&pb, 0, sizeof(pb));
    pb.ioParam.ioBuffer = (Ptr)record.bytes;
    OSErr error = AFPVolumeMount(&pb);

    if (current_a5() != a5)
        SetA5(a5);
    UseResFile(resource_file);
    SetPort(port);

    /* After noErr the volume is on the desktop. AFP Browser does not use
       ioVRefNum: for a volume that was already mounted, AppleShare returns
       noErr with a vRefNum that PBGetVInfo rejects. */
    if (error == kAFPAlreadyMounted)
        error = noErr;
    return error;
}

long ConnectService(const ConnectBridge *bridge, const AFPBridgeService *service)
{
    if (!has_appleshare())
        return kConnectErrNoAppleShare;
    AFPBridgeResolveResult result;
    memset(&result, 0, sizeof(result));
    long status = resolve(bridge, service, &result);
    if (status != kAFPBridgeNoErr)
        return status;
    return mount(service, &result);
}

/* Copies a 'STR#' entry into out, replacing ^0 with name. */
static void message(short index, const unsigned char *name, Str255 out)
{
    Str255 text;
    GetIndString(text, kConnectStringsID, index);
    out[0] = 0;
    for (unsigned i = 1; i <= text[0]; ++i) {
        if (text[i] == '^' && i < text[0] && text[i + 1] == '0') {
            unsigned length = name[0];
            if (length > 255u - out[0])
                length = 255u - out[0];
            memcpy(out + 1 + out[0], name + 1, length);
            out[0] += length;
            ++i;
        } else if (out[0] < 255) {
            out[++out[0]] = text[i];
        }
    }
}

void ConnectReport(const AFPBridgeService *service, long error)
{
    short index;
    Boolean show_code = true;
    switch (error) {
    case noErr:
    case userCanceledErr:
        return;
    case kConnectErrNoAppleShare:
        index = kMsgNeedsAppleShare;
        show_code = false;
        break;
    case kAFPBridgeErrNoSuchService:
        index = kMsgGone;
        show_code = false;
        break;
    case kAFPBridgeErrTimeout:
        index = kMsgNoAnswer;
        show_code = false;
        break;
    case kAFPNoServer:
        index = kMsgNoAnswer;
        break;
    case kAFPBridgeErrNoIPv4:
        index = kMsgNoIPv4;
        show_code = false;
        break;
    case kAFPBadVersNum:
        index = kMsgBadVersion;
        break;
    case kAFPBadUAM:
        index = kMsgBadUAM;
        break;
    default:
        index = kMsgFailed;
        break;
    }

    unsigned char name[32];
    Str255 text, detail;
    server_name(service, name);
    message(index, name, text);
    detail[0] = 0;
    if (show_code) {
        Str255 number;
        message(kMsgErrorCode, name, detail);
        NumToString(error, number);
        if (number[0] <= 255u - detail[0]) {
            memcpy(detail + 1 + detail[0], number + 1, number[0]);
            detail[0] += number[0];
        }
    }
    ParamText(text, detail, kEmpty, kEmpty);
    InitCursor();
    StopAlert(kConnectErrorAlertID, NULL);
}
