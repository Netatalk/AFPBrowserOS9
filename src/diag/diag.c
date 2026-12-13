/*
 * AFP Browser Diagnostics: a PowerPC application that loads the discovery
 * bridge from the AFP Browser RDEV's data fork, exercises every export,
 * loads and unloads the bridge repeatedly to look for leaks, and writes
 * "AFP Browser Diagnostics.log" at the root of its volume.
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <CodeFragments.h>
#include <Events.h>
#include <Files.h>
#include <Folders.h>
#include <Fonts.h>
#include <Gestalt.h>
#include <MacMemory.h>
#include <Menus.h>
#include <Processes.h>
#include <Quickdraw.h>
#include <TextEdit.h>
#include <Windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "afp_bridge.h"

AFP_BRIDGE_CHECK_LAYOUT();

QDGlobals qd;

static short log_file;
static short log_volume;
static int failures;

static struct {
    __typeof__(&AFPBridgeStartBrowse) start_browse;
    __typeof__(&AFPBridgeSnapshot) snapshot;
    __typeof__(&AFPBridgeStartResolve) start_resolve;
    __typeof__(&AFPBridgePollResolve) poll_resolve;
    __typeof__(&AFPBridgeCancelResolve) cancel_resolve;
    __typeof__(&AFPBridgeStopBrowse) stop_browse;
    __typeof__(&AFPBridgeVerify) verify;
} bridge;

static void log_line(const char *format, ...)
{
    char line[512];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    long length = strlen(line);
    FSWrite(log_file, &length, line);
    FlushVol(NULL, log_volume);
}

static void expect(const char *what, long status, long expected)
{
    if (status == expected) {
        log_line("ok   %s = %ld\r", what, status);
    } else {
        log_line("FAIL %s = %ld, expected %ld\r", what, status, expected);
        ++failures;
    }
}

static void idle(unsigned long ticks)
{
    unsigned long start = TickCount();
    EventRecord event;
    while (TickCount() - start < ticks)
        WaitNextEvent(everyEvent, &event, 1, NULL);
}

/* Prefer an RDEV next to this application, then the Extensions folder. */
static OSErr find_rdev(const FSSpec *app, FSSpec *rdev)
{
    static const unsigned char name[] = "\013AFP Browser";
    OSErr error = FSMakeFSSpec(app->vRefNum, app->parID, name, rdev);
    if (error == fnfErr) {
        short volume;
        long directory;
        error = FindFolder(kOnSystemDisk, kExtensionFolderType, kDontCreateFolder,
            &volume, &directory);
        if (error == noErr)
            error = FSMakeFSSpec(volume, directory, name, rdev);
    }
    return error;
}

static OSErr find_exports(CFragConnectionID connection, int quiet)
{
    static const struct { const char *name; void **slot; } exports[] = {
        { AFP_BRIDGE_EXPORT_START_BROWSE, (void **)&bridge.start_browse },
        { AFP_BRIDGE_EXPORT_SNAPSHOT, (void **)&bridge.snapshot },
        { AFP_BRIDGE_EXPORT_START_RESOLVE, (void **)&bridge.start_resolve },
        { AFP_BRIDGE_EXPORT_POLL_RESOLVE, (void **)&bridge.poll_resolve },
        { AFP_BRIDGE_EXPORT_CANCEL_RESOLVE, (void **)&bridge.cancel_resolve },
        { AFP_BRIDGE_EXPORT_STOP_BROWSE, (void **)&bridge.stop_browse },
        { AFP_BRIDGE_EXPORT_VERIFY, (void **)&bridge.verify },
    };
    for (size_t i = 0; i < sizeof(exports) / sizeof(exports[0]); ++i) {
        const unsigned char *name = (const unsigned char *)exports[i].name;
        Ptr symbol;
        CFragSymbolClass symbol_class;
        OSErr error = FindSymbol(connection, name, &symbol, &symbol_class);
        if (error == noErr && (symbol_class != kTVectorCFragSymbol || !symbol))
            error = cfragNoSymbolErr;
        if (error != noErr || !quiet)
            log_line("%s FindSymbol(%.*s) = %d\r", error ? "FAIL" : "ok  ",
                (int)name[0], name + 1, error);
        if (error != noErr) {
            ++failures;
            return error;
        }
        *exports[i].slot = symbol;
    }
    return noErr;
}

static OSErr load_bridge(const FSSpec *rdev, CFragConnectionID *connection, int quiet)
{
    Ptr main_address;
    Str255 error_name = {0};
    OSErr status = GetDiskFragment(rdev, 0, kCFragGoesToEOF,
        (ConstStr255Param)"\022AFP Browser bridge", kPrivateCFragCopy, connection,
        &main_address, error_name);
    if (status != noErr || !quiet)
        log_line("%s GetDiskFragment = %d %.*s\r", status ? "FAIL" : "ok  ", status,
            (int)error_name[0], error_name + 1);
    if (status != noErr) {
        ++failures;
        return status;
    }
    status = find_exports(*connection, quiet);
    if (status != noErr)
        CloseConnection(connection);
    return status;
}

static void log_snapshot(const AFPBridgeSnapshotInfo *info,
    const AFPBridgeService *services)
{
    static const struct { uint32_t flag; const char *name; } kFlags[] = {
        { kAFPBridgeTableFull, " table-full" },
        { kAFPBridgeEventsLost, " events-lost" },
        { kAFPBridgeBrowseError, " browse-error" },
        { kAFPBridgeNameTooLong, " name-too-long" },
        { kAFPBridgeNetworkDown, " network-down" },
        { kAFPBridgeResyncing, " resyncing" },
        { kAFPBridgeNotBrowsing, " not-browsing" },
        { kAFPBridgeVerifying, " verifying" },
    };
    char flags[128] = "";
    for (size_t i = 0; i < sizeof(kFlags) / sizeof(kFlags[0]); ++i)
        if (info->flags & kFlags[i].flag)
            strcat(flags, kFlags[i].name);
    const uint8_t *address = (const uint8_t *)&info->ipv4_address;
    log_line("     generation %lu: %lu of %lu services, address %u.%u.%u.%u, "
        "%lu restarts, flags 0x%lx%s\r",
        (unsigned long)info->generation, (unsigned long)info->count,
        (unsigned long)info->total, address[0], address[1], address[2], address[3],
        (unsigned long)info->restarts, (unsigned long)info->flags, flags);
    for (uint32_t i = 0; i < info->count; ++i) {
        const AFPBridgeService *service = &services[i];
        log_line("     id %lu if %lu \"%.*s\" in %.*s\r",
            (unsigned long)service->service_id,
            (unsigned long)service->interface_index,
            (int)service->display_name[0], service->display_name + 1,
            (int)service->domain[0], service->domain + 1);
        for (uint32_t j = 0; j < i; ++j) {
            if (services[j].display_name[0] == service->display_name[0]
                && memcmp(services[j].display_name + 1, service->display_name + 1,
                       service->display_name[0]) == 0) {
                log_line("FAIL display name of id %lu repeats id %lu\r",
                    (unsigned long)service->service_id,
                    (unsigned long)services[j].service_id);
                ++failures;
            }
        }
    }
}

/* Resolves one listed service, as the Chooser's Connect does. Every
   advertised server is alive during the test, so each should resolve; an
   IPv6-only server is the expected exception. */
static void resolve_service(const AFPBridgeService *service)
{
    AFPBridgeResolveResult result;
    unsigned long started = TickCount();
    long status = bridge.start_resolve(service->service_id);
    while (status == kAFPBridgeNoErr || status == kAFPBridgePending) {
        status = bridge.poll_resolve(&result);
        if (status != kAFPBridgePending
            || TickCount() - started >= 2 * AFP_BRIDGE_RESOLVE_TICKS)
            break;
        idle(3);
    }
    unsigned long ticks = TickCount() - started;
    if (status == kAFPBridgeNoErr) {
        const uint8_t *address = (const uint8_t *)&result.ipv4_address;
        int ok = result.service_id == service->service_id && result.ipv4_address
            && result.port && result.reserved == 0;
        log_line("%s resolved \"%.*s\" in %lu ticks: %.*s, %u.%u.%u.%u port %u\r",
            ok ? "ok  " : "FAIL",
            (int)service->display_name[0], service->display_name + 1, ticks,
            (int)result.host[0], result.host + 1,
            address[0], address[1], address[2], address[3], (unsigned)result.port);
        if (!ok)
            ++failures;
    } else if (status == kAFPBridgeErrNoIPv4) {
        log_line("note \"%.*s\" has no IPv4 address (%ld after %lu ticks); "
            "expected only for an IPv6-only server\r",
            (int)service->display_name[0], service->display_name + 1, status, ticks);
    } else {
        log_line("FAIL resolving \"%.*s\" = %ld after %lu ticks\r",
            (int)service->display_name[0], service->display_name + 1, status, ticks);
        ++failures;
    }
}

static void exercise(void)
{
    static AFPBridgeService services[AFP_BRIDGE_MAX_SERVICES];
    AFPBridgeSnapshotInfo info;
    AFPBridgeResolveResult result;

    expect("Snapshot before browse", bridge.snapshot(&info, services,
        AFP_BRIDGE_MAX_SERVICES), kAFPBridgeErrState);
    expect("Verify before browse", bridge.verify(), kAFPBridgeErrState);
    expect("StartBrowse(wrong ABI)", bridge.start_browse(AFP_BRIDGE_ABI_VERSION + 1),
        kAFPBridgeErrVersion);
    expect("StartBrowse", bridge.start_browse(AFP_BRIDGE_ABI_VERSION), kAFPBridgeNoErr);
    expect("StartBrowse again", bridge.start_browse(AFP_BRIDGE_ABI_VERSION),
        kAFPBridgeErrState);
    expect("Snapshot(NULL info)", bridge.snapshot(NULL, services, 1), kAFPBridgeErrParam);

    /* Browse for 15 seconds, logging each change to the table. */
    uint32_t generation = 0;
    for (int second = 0; second < 15; ++second) {
        idle(60);
        long status = bridge.snapshot(&info, services, AFP_BRIDGE_MAX_SERVICES);
        if (status != kAFPBridgeNoErr) {
            expect("Snapshot", status, kAFPBridgeNoErr);
            break;
        }
        if (info.generation != generation) {
            log_line("     after %d s:\r", second + 1);
            log_snapshot(&info, services);
            generation = info.generation;
        }
    }
    if (info.total == 0) {
        log_line("note no AFP service seen; is one advertised on this network?\r");
    } else {
        /* Every advertised server is alive here, so each should answer:
           a server dropped by verification points to a false removal. */
        uint32_t before = info.total;
        unsigned long started = TickCount();
        expect("Verify", bridge.verify(), kAFPBridgeNoErr);
        long status;
        do {
            idle(6);
            status = bridge.snapshot(&info, services, AFP_BRIDGE_MAX_SERVICES);
        } while (status == kAFPBridgeNoErr && (info.flags & kAFPBridgeVerifying)
                 && TickCount() - started < 2 * AFP_BRIDGE_VERIFY_MAX_TICKS);
        log_line("%s verification took %lu ticks; %lu of %lu services remain\r",
            info.total == before && !(info.flags & kAFPBridgeVerifying) ? "ok  " : "FAIL",
            TickCount() - started, (unsigned long)info.total, (unsigned long)before);
        if (info.total != before || (info.flags & kAFPBridgeVerifying))
            ++failures;
        log_snapshot(&info, services);

        for (uint32_t i = 0; i < info.count; ++i)
            resolve_service(&services[i]);
        /* Cancel a resolve straight after starting it. */
        expect("StartResolve(first service)", bridge.start_resolve(services[0].service_id),
            kAFPBridgeNoErr);
        expect("CancelResolve while resolving", bridge.cancel_resolve(), kAFPBridgeNoErr);
        expect("PollResolve after cancel", bridge.poll_resolve(&result), kAFPBridgeErrState);
    }
    expect("PollResolve(NULL)", bridge.poll_resolve(NULL), kAFPBridgeErrParam);
    expect("StartResolve(unknown id)", bridge.start_resolve(0xFFFFFFFFu),
        kAFPBridgeErrNoSuchService);
    expect("PollResolve", bridge.poll_resolve(&result), kAFPBridgeErrState);
    expect("CancelResolve", bridge.cancel_resolve(), kAFPBridgeNoErr);
    expect("StopBrowse", bridge.stop_browse(), kAFPBridgeNoErr);
    expect("StopBrowse again", bridge.stop_browse(), kAFPBridgeErrState);
    expect("Snapshot after stop", bridge.snapshot(&info, services, 1), kAFPBridgeErrState);

    /* Restart quickly a few times, as Chooser open/close cycles will. */
    for (int cycle = 1; cycle <= 3; ++cycle) {
        long started = bridge.start_browse(AFP_BRIDGE_ABI_VERSION);
        idle(30);
        long snapped = bridge.snapshot(&info, services, AFP_BRIDGE_MAX_SERVICES);
        long stopped = bridge.stop_browse();
        log_line("%s cycle %d: start %ld, snapshot %ld (%lu services), stop %ld\r",
            started || snapped || stopped ? "FAIL" : "ok  ", cycle, started, snapped,
            (unsigned long)info.total, stopped);
        if (started || snapped || stopped)
            ++failures;
    }
}

/* Loads, browses with, and unloads the bridge as the Chooser does each
   time AFP Browser is selected, and compares free memory before and after.
   The first cycle is a warm-up: it may allocate memory the system keeps,
   such as master pointers and Open Transport's own state. */
static void lifetime(const FSSpec *rdev)
{
    enum { kCycles = 8, kAppLeakLimit = 2048, kSystemLeakLimit = 4096 };
    static AFPBridgeService services[AFP_BRIDGE_MAX_SERVICES];
    long app_before = 0, system_before = 0;
    int cycle_failures = 0;

    for (int cycle = 0; cycle <= kCycles; ++cycle) {
        if (cycle == 1) {
            app_before = FreeMem();
            system_before = FreeMemSys();
        }
        CFragConnectionID connection;
        if (load_bridge(rdev, &connection, 1) != noErr)
            return;
        AFPBridgeSnapshotInfo info = { 0 };
        long started = bridge.start_browse(AFP_BRIDGE_ABI_VERSION);
        idle(cycle % 2 ? 90 : 15); /* unload both before and after replies */
        long snapped = bridge.snapshot(&info, services, AFP_BRIDGE_MAX_SERVICES);
        /* In the cycles that wait for replies, leave a resolve running:
           stopping the browse must stop its mDNS questions before the
           fragment goes. */
        if (snapped == kAFPBridgeNoErr && info.count && cycle % 2)
            bridge.start_resolve(services[0].service_id);
        long stopped = bridge.stop_browse();
        OSErr closed = CloseConnection(&connection);
        if (started || snapped || stopped || closed) {
            log_line("FAIL load cycle %d: start %ld, snapshot %ld, stop %ld, close %d\r",
                cycle, started, snapped, stopped, closed);
            ++failures;
            ++cycle_failures;
        }
        /* Let any Open Transport notifier that was pending run now, with
           the fragment gone; a stale callback would crash here. */
        idle(30);
    }

    long app_lost = app_before - FreeMem();
    long system_lost = system_before - FreeMemSys();
    int leaked = app_lost > kAppLeakLimit || system_lost > kSystemLeakLimit;
    log_line("%s %d load/unload cycles: app heap %ld bytes lost, system heap %ld\r",
        leaked || cycle_failures ? "FAIL" : "ok  ", kCycles, app_lost, system_lost);
    if (leaked)
        ++failures;
}

int main(void)
{
    ProcessSerialNumber process;
    FSSpec app, log, rdev;
    ProcessInfoRec info = { .processInfoLength = sizeof(info), .processAppSpec = &app };
    if (GetCurrentProcess(&process) != noErr || GetProcessInformation(&process, &info) != noErr)
        return 1;

    log_volume = app.vRefNum;
    OSErr error = FSMakeFSSpec(log_volume, fsRtDirID, (ConstStr255Param)"\033AFP Browser Diagnostics.log", &log);
    if (error == fnfErr)
        error = FSpCreate(&log, 'ttxt', 'TEXT', smSystemScript);
    if (error != noErr || FSpOpenDF(&log, fsWrPerm, &log_file) != noErr)
        return 1;
    SetEOF(log_file, 0);

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    idle(1);

    long version = 0;
    Gestalt(gestaltSystemVersion, &version);
    log_line("AFP Browser Diagnostics, bridge ABI %u, Mac OS 0x%04lx\r",
        AFP_BRIDGE_ABI_VERSION, (unsigned long)version);

    error = find_rdev(&app, &rdev);
    if (error != noErr) {
        log_line("FAIL could not find \"AFP Browser\" here or in Extensions: %d\r", error);
        ++failures;
    } else {
        CFragConnectionID connection;
        if (load_bridge(&rdev, &connection, 0) == noErr) {
            exercise();
            expect("CloseConnection", CloseConnection(&connection), noErr);
            lifetime(&rdev);
        }
    }

    log_line("Diagnostics finished: %d failure%s\r", failures, failures == 1 ? "" : "s");
    FSClose(log_file);
    FlushVol(NULL, log_volume);
    return 0;
}
