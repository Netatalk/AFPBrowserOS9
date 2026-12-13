/*
 * The Chooser session: the bridge fragment, its browse, and the list rows.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * State lives in package globals. Retro68 keeps them while the Chooser
 * holds the locked PACK resource, from the first message after the device
 * is selected until terminateMsg.
 *
 * The list shows services[0..service_rows-1], sorted, one per row. The
 * selection is a copy of the selected service, so a refill that reorders
 * or drops rows cannot turn it into another server.
 *
 * The Chooser enables Connect from its own record of the selection, which
 * it updates when the user clicks in the list; it does not see the
 * package's List Manager calls. So the package changes the list as little
 * as it can. A refill that finds the same services in the same order
 * leaves the list alone. A refill that changes the rows looks the
 * selection up by service id and highlights its new row, or forgets it.
 * The Chooser's fillListMsg starts over: it rewrites the list with nothing
 * selected, as the Chooser expects of a list it has just asked for.
 */
#include "session.h"

#include <string.h>

#include "afp_bridge.h"
#include "connect.h"

AFP_BRIDGE_CHECK_LAYOUT();

enum {
    kTransitionVectorSymbol = 2, /* kTVectorCFragSymbol */
    kPollTicks = 6,              /* between snapshots while waiting */
    kSettleTicks = 20,           /* no change for this long: replies are in */
    kFirstFillMaxTicks = 90      /* from the browse start */
};

typedef struct Export {
    ConstStr255Param name;
    unsigned parameters;
} Export;

/* Indexes into kExports and Session.procs. */
enum { kStartBrowse, kSnapshot, kStartResolve, kPollResolve, kCancelResolve,
       kStopBrowse, kVerify, kExportCount };

static const Export kExports[kExportCount] = {
    { (ConstStr255Param)AFP_BRIDGE_EXPORT_START_BROWSE, 1 },
    { (ConstStr255Param)AFP_BRIDGE_EXPORT_SNAPSHOT, 3 },
    { (ConstStr255Param)AFP_BRIDGE_EXPORT_START_RESOLVE, 1 },
    { (ConstStr255Param)AFP_BRIDGE_EXPORT_POLL_RESOLVE, 1 },
    { (ConstStr255Param)AFP_BRIDGE_EXPORT_CANCEL_RESOLVE, 0 },
    { (ConstStr255Param)AFP_BRIDGE_EXPORT_STOP_BROWSE, 0 },
    { (ConstStr255Param)AFP_BRIDGE_EXPORT_VERIFY, 0 },
};

/* What a fill does before it reads the table. */
typedef enum FillMode {
    kFillNow,         /* take the current snapshot */
    kFillFirst,       /* wait for the first replies to settle */
    kFillVerified     /* ask the listed services to answer, then wait */
} FillMode;

static const char kNoNetworkRow[] = "TCP/IP is not available";

/* Status rows for a failure; the error number follows. */
static const char kDamagedRow[] = "AFP Browser is damaged";
static const char kNoMemoryRow[] = "Not enough memory";
static const char kNoOpenTransportRow[] = "Open Transport is not installed";
static const char kSearchFailedRow[] = "Could not search the network";
static const char kNotFoundRow[] = "Cannot find the AFP Browser file";

enum {
    kCFragNoLibraryErr = -2804,    /* an imported library is missing */
    kCFragNoPrivateMemErr = -2809,
    kCFragNoClientMemErr = -2810,
    kCFragInitFunctionErr = -2821  /* mDNS_CFMInit failed */
};

static struct {
    Boolean open;      /* SessionOpen ran (successfully or not) */
    Boolean loaded;    /* connection is valid */
    Boolean browsing;
    Boolean filled;    /* the list has been filled since SessionOpen */
    const char *failure; /* step that failed, or NULL */
    long error;
    ConnectionID connection;
    UniversalProcPtr procs[kExportCount];
    unsigned long browse_started;
    ListHandle list;
    short service_rows;  /* rows that show services; 0 with a status row */
    Boolean selected;
    AFPBridgeService selection;
    uint32_t row_ids[AFP_BRIDGE_MAX_SERVICES]; /* service_id of each row */
} session;

static AFPBridgeService services[AFP_BRIDGE_MAX_SERVICES]; /* in row order */

/* Records a failure for the list's status row. */
static void fail(const char *row, long error)
{
    session.failure = row;
    session.error = error;
}

static const char *load_failure(long error)
{
    switch (error) {
    case kCFragNoLibraryErr: return kNoOpenTransportRow;
    case kCFragInitFunctionErr: return kNoNetworkRow;
    case kCFragNoPrivateMemErr:
    case kCFragNoClientMemErr:
    case memFullErr: return kNoMemoryRow;
    default: return kDamagedRow;
    }
}

/* Finds this extension's file from the current resource file, which the
   Chooser sets to the selected extension. Returns fnfErr if the current
   resource file is not an AFP Browser RDEV. */
static OSErr locate_rdev(FSSpec *rdev)
{
    Str255 name;
    FCBPBRec fcb = { .ioNamePtr = name, .ioRefNum = CurResFile() };
    OSErr error = PBGetFCBInfoSync(&fcb);
    if (error == noErr)
        error = FSMakeFSSpec(fcb.ioFCBVRefNum, fcb.ioFCBParID, name, rdev);
    FInfo info;
    if (error == noErr)
        error = FSpGetFInfo(rdev, &info);
    if (error == noErr && (info.fdType != 'RDEV' || info.fdCreator != 'AFBR'))
        error = fnfErr;
    return error;
}

static void load_bridge(const FSSpec *rdev)
{
    Ptr main_address;
    Str255 error_name;
    OSErr error = GetDiskFragment((FSSpec *)rdev, 0, kWholeFork, (ConstStr255Param)"\022AFP Browser bridge",
        kLoadNewCopy, &session.connection, &main_address, error_name);
    if (error != noErr) {
        fail(load_failure(error), error);
        return;
    }
    session.loaded = true;

    for (unsigned i = 0; i < kExportCount; ++i) {
        Ptr symbol;
        SymClass symbol_class;
        error = FindSymbol(session.connection, kExports[i].name, &symbol, &symbol_class);
        if (error == noErr && (symbol_class != kTransitionVectorSymbol || !symbol))
            error = paramErr;
        if (error == noErr) {
            session.procs[i] = NewRoutineDescriptor((ProcPtr)symbol,
                AFP_BRIDGE_PROCINFO(kExports[i].parameters), kPowerPCISA);
            if (!session.procs[i])
                error = memFullErr;
        }
        if (error != noErr) {
            fail(error == memFullErr ? kNoMemoryRow : kDamagedRow, error);
            return;
        }
    }
}

void SessionOpen(void)
{
    if (session.open)
        return;
    long architecture;
    if (Gestalt(gestaltSysArchitecture, &architecture) != noErr
        || architecture != gestaltPowerPC) {
        session.open = true;
        fail("Requires a PowerPC Mac", 0);
        return;
    }
    FSSpec rdev;
    OSErr error = locate_rdev(&rdev);
    if (error == fnfErr)
        return; /* not our file yet: try again at the next message */
    session.open = true;
    if (error != noErr) {
        fail(kNotFoundRow, error);
        return;
    }
    load_bridge(&rdev);
    if (session.failure)
        return;
    long status = ((__typeof__(&AFPBridgeStartBrowse))session.procs[kStartBrowse])(
        AFP_BRIDGE_ABI_VERSION);
    if (status != kAFPBridgeNoErr) {
        fail(status == kAFPBridgeErrVersion ? kDamagedRow : kSearchFailedRow, status);
        return;
    }
    session.browsing = true;
    session.browse_started = TickCount();
}

static long snapshot(AFPBridgeSnapshotInfo *info)
{
    return ((__typeof__(&AFPBridgeSnapshot))session.procs[kSnapshot])(
        info, services, AFP_BRIDGE_MAX_SERVICES);
}

/* Polls until the replies to the new browse have settled: some services
   are listed and none has changed for kSettleTicks, or kFirstFillMaxTicks
   have passed since the browse started, or the network is down. Open
   Transport delivers replies at deferred task time, so they arrive during
   Delay. */
static void show_watch_cursor(void)
{
    CursHandle watch = GetCursor(watchCursor);
    if (watch)
        SetCursor(*watch);
}

static long wait_for_replies(AFPBridgeSnapshotInfo *info)
{
    show_watch_cursor();
    uint32_t generation = 0;
    unsigned long changed = TickCount();
    long status;
    for (;;) {
        status = snapshot(info);
        if (status != kAFPBridgeNoErr)
            break;
        unsigned long now = TickCount();
        if (info->generation != generation) {
            generation = info->generation;
            changed = now;
        }
        if ((info->flags & kAFPBridgeNetworkDown)
            || now - session.browse_started >= kFirstFillMaxTicks
            || (info->total && now - changed >= kSettleTicks))
            break;
        long ticks;
        Delay(kPollTicks, &ticks);
    }
    InitCursor();
    return status;
}

/* Asks the bridge to verify the listed services, then polls until it has
   heard from each one or dropped it. Servers that vanished without an mDNS
   goodbye are gone when this returns. */
static long verify_services(AFPBridgeSnapshotInfo *info)
{
    long status = ((__typeof__(&AFPBridgeVerify))session.procs[kVerify])();
    if (status != kAFPBridgeNoErr)
        return status;
    show_watch_cursor();
    unsigned long started = TickCount();
    for (;;) {
        status = snapshot(info);
        if (status != kAFPBridgeNoErr || !(info->flags & kAFPBridgeVerifying)
            || TickCount() - started >= AFP_BRIDGE_VERIFY_MAX_TICKS + kPollTicks)
            break;
        long ticks;
        Delay(kPollTicks, &ticks);
    }
    InitCursor();
    return status;
}

/* Chooser order: the system script's sort order, from the International
   Utilities. It ranks case and diacritics below the letters themselves.
   Display names are unique, so the id only breaks ties the script's rules
   leave. */
static short compare_services(const AFPBridgeService *a, const AFPBridgeService *b)
{
    short order = IUMagString((Ptr)a->display_name + 1, (Ptr)b->display_name + 1,
        a->display_name[0], b->display_name[0]);
    if (!order)
        order = a->service_id < b->service_id ? -1 : a->service_id > b->service_id;
    return order;
}

static void sort_services(uint32_t count)
{
    for (uint32_t i = 1; i < count; ++i) {
        AFPBridgeService item = services[i];
        uint32_t j = i;
        for (; j > 0 && compare_services(&services[j - 1], &item) > 0; --j)
            services[j] = services[j - 1];
        services[j] = item;
    }
}

static short add_row(ListHandle list, const void *text, short length)
{
    Cell cell = { .h = 0 };
    cell.v = LAddRow(1, 0x7fff, list);
    LSetCell((Ptr)text, length, cell, list);
    return cell.v;
}

static void add_failure_row(ListHandle list)
{
    char row[64];
    size_t length = strlen(session.failure);
    memcpy(row, session.failure, length);
    if (session.error) {
        Str255 number;
        NumToString(session.error, number);
        row[length++] = ' ';
        memcpy(row + length, number + 1, number[0]);
        length += number[0];
    }
    add_row(list, row, (short)length);
}

/* Draws the list now instead of leaving it to the Chooser's next update
   event. After Connect, an alert follows the refill at once, and the
   alert's modal loop takes that update event without drawing the Chooser
   window: rows that were gone stayed on screen outside the alert. Erasing
   first clears rows past the new last one, which no cell covers. The list
   is then up to date, so its rectangle is validated. */
static void draw_list(ListHandle list)
{
    GrafPtr port = (**list).port;
    SetPort(port); /* the package entry restores the caller's port */
    EraseRect(&(**list).rView);
    LUpdate(port->visRgn, list);
    ValidRect(&(**list).rView);
}

/* Whether the list already shows exactly services[0..count-1]. */
static Boolean rows_unchanged(ListHandle list, uint32_t count)
{
    if (session.service_rows != (short)count || (**list).dataBounds.bottom != (short)count
        || count == 0)
        return false;
    for (uint32_t i = 0; i < count; ++i)
        if (services[i].service_id != session.row_ids[i])
            return false;
    return true;
}

/* Puts the snapshot in the list. With keep_selection, the selected service
   stays selected if it is still listed; otherwise the list ends up with
   nothing selected. */
static void show(ListHandle list, const AFPBridgeSnapshotInfo *info, Boolean keep_selection)
{
    if (!keep_selection)
        session.selected = false;
    Boolean listing = !session.failure && !(info->flags & kAFPBridgeNetworkDown);
    if (listing) {
        sort_services(info->count);
        if (keep_selection && rows_unchanged(list, info->count)) {
            /* Leave the List Manager, and with it the Chooser's record of
               the selection, alone. Refresh the selection's copy. */
            for (uint32_t i = 0; session.selected && i < info->count; ++i)
                if (services[i].service_id == session.selection.service_id)
                    session.selection = services[i];
            return;
        }
    }

    LSetDrawingMode(false, list);
    LDelRow(0, 0, list);
    session.service_rows = 0;
    short selected_row = -1;

    if (session.failure) {
        add_failure_row(list);
    } else if (!listing) {
        add_row(list, kNoNetworkRow, sizeof(kNoNetworkRow) - 1);
    } else {
        for (uint32_t i = 0; i < info->count; ++i) {
            const AFPBridgeService *service = &services[i];
            short row = add_row(list, service->display_name + 1, service->display_name[0]);
            session.row_ids[i] = service->service_id;
            if (session.selected && service->service_id == session.selection.service_id)
                selected_row = row;
        }
        session.service_rows = (short)info->count;
    }

    if (selected_row >= 0) {
        Cell cell = { .v = selected_row, .h = 0 };
        LSetSelect(true, cell, list);
        session.selection = services[selected_row];
    } else {
        session.selected = false;
    }
    LSetDrawingMode(true, list);
    draw_list(list);
}

static void fill_list(ListHandle list, FillMode mode, Boolean keep_selection)
{
    if (!session.open) {
        /* SessionOpen did not find this extension's file even now. */
        session.open = true;
        fail(kNotFoundRow, fnfErr);
    }
    session.list = list;
    if (!session.filled)
        mode = kFillFirst;
    AFPBridgeSnapshotInfo info = { 0 };
    if (session.browsing && !session.failure) {
        long status;
        switch (mode) {
        case kFillFirst: status = wait_for_replies(&info); break;
        case kFillVerified: status = verify_services(&info); break;
        default: status = snapshot(&info); break;
        }
        if (status != kAFPBridgeNoErr)
            fail(kSearchFailedRow, status);
    }
    session.filled = true;
    show(list, &info, keep_selection);
}

void SessionFillList(ListHandle list)
{
    fill_list(list, kFillNow, false);
}

void SessionRefresh(void)
{
    if (session.list)
        fill_list(session.list, kFillVerified, true);
}

OSErr SessionSelectRow(long row)
{
    if (row < 0 || row >= session.service_rows) {
        session.selected = false;
        return paramErr;
    }
    session.selection = services[row];
    session.selected = true;
    return noErr;
}

void SessionDeselectRow(long row)
{
    /* When the user picks another row, the Chooser may report the new
       selection before the old row's deselection. */
    if (row < 0 || row >= session.service_rows
        || services[row].service_id == session.selection.service_id)
        session.selected = false;
}

void SessionConnect(void)
{
    if (!session.selected || !session.browsing || session.failure) {
        SysBeep(1);
        return;
    }
    /* The bridge checks that the service is still current; the list is
       refilled only if it is not. */
    AFPBridgeService service = session.selection;
    ConnectBridge bridge = {
        .start_resolve = session.procs[kStartResolve],
        .poll_resolve = session.procs[kPollResolve],
        .cancel_resolve = session.procs[kCancelResolve],
    };
    long status = ConnectService(&bridge, &service);
    if (status == kAFPBridgeErrNoSuchService && session.list)
        fill_list(session.list, kFillNow, true);
    ConnectReport(&service, status);
}

void SessionClose(void)
{
    if (session.browsing)
        ((__typeof__(&AFPBridgeStopBrowse))session.procs[kStopBrowse])();
    for (unsigned i = 0; i < kExportCount; ++i)
        if (session.procs[i])
            DisposeRoutineDescriptor(session.procs[i]);
    if (session.loaded)
        CloseConnection(&session.connection);
    memset(&session, 0, sizeof(session));
}
