/*
 * The browse controller. See browse.h and AFPBridgeSnapshot in afp_bridge.h.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * The table can fall out of step with DNS-SD in four ways, and each has
 * the same remedy, a resync: stop the browse, mark every entry stale,
 * start the browse again, and drop the entries DNS-SD has not reported
 * again within AFP_BRIDGE_RESYNC_TICKS. mDNS answers a new browse from its
 * cache at once, so a service that is still present keeps its entry and id.
 *
 *  - The notifier queue overflowed, so adds or removes were lost.
 *  - The full table refused a service, and an entry has since gone.
 *  - The IPv4 address changed: the Mac may be on another network.
 *  - TCP/IP had no address and now has one.
 *
 * BrowseVerify is separate: it asks mDNS to reconfirm its cached answers
 * (mdns_verify.c), and mDNS reports a removal for each one that no server
 * answers.
 *
 * While TCP/IP has no address the table stays empty: the Mac cannot reach
 * any server, and mDNS removes its cached records only once it reopens its
 * endpoint. The browse keeps running meanwhile.
 */
#include "browse.h"

#include <stddef.h>

static ServiceTable table;

static struct {
    int active;        /* between BrowseStart and BrowseStop */
    int running;       /* the platform browse is running */
    int network_up;
    uint32_t address;
    int resyncing;
    uint32_t resync_started;
    uint32_t restarts;
    int verifying;
    uint32_t verify_started;
} state;

void BrowsePost(uint32_t kind, uint32_t interface_index, const char *name,
    const char *domain)
{
    ServiceTablePost(&table, kind, interface_index, name, domain);
}

void BrowsePostError(void)
{
    ServiceTablePostError(&table);
}

static int read_network(uint32_t *address)
{
    *address = 0;
    return BrowsePlatformAddress(address) == 0 && *address != 0;
}

static void start_platform(void)
{
    if (BrowsePlatformStart() == 0)
        state.running = 1;
    else
        table.flags |= kAFPBridgeBrowseError;
}

static void stop_platform(void)
{
    if (state.running) {
        BrowsePlatformStop();
        state.running = 0;
    }
}

static void resync(void)
{
    stop_platform();
    ServiceTableBeginResync(&table); /* no producer until start_platform */
    state.resyncing = 1;
    state.resync_started = BrowsePlatformTicks();
    ++state.restarts;
    start_platform();
}

int32_t BrowseStart(void)
{
    if (state.active)
        return kAFPBridgeErrState;
    ServiceTableReset(&table);
    state.restarts = 0;
    state.resyncing = 0;
    state.network_up = read_network(&state.address);
    int32_t status = BrowsePlatformStart();
    if (status != 0)
        return status;
    state.running = 1;
    state.active = 1;
    return kAFPBridgeNoErr;
}

int32_t BrowseUpdate(void)
{
    if (!state.active)
        return kAFPBridgeErrState;
    /* Check for the end of a verification before draining. mDNS posts a
       removal in the same notifier pass that drops the record from its
       cache, so the drain below sees every removal that ended it. */
    int verified = state.verifying
        && (BrowsePlatformTicks() - state.verify_started >= AFP_BRIDGE_VERIFY_MAX_TICKS
            || BrowsePlatformVerifying(AFP_BRIDGE_VERIFY_TICKS) == 0);
    ServiceTableDrain(&table);
    if (verified)
        state.verifying = 0;

    uint32_t address;
    if (!read_network(&address)) {
        state.network_up = 0;
        state.address = 0;
        state.resyncing = 0;
        state.verifying = 0;
        ServiceTableClear(&table);
        if (!state.running)
            start_platform();
        return kAFPBridgeNoErr;
    }
    if (!state.network_up || address != state.address) {
        state.network_up = 1;
        state.address = address;
        resync();
        return kAFPBridgeNoErr;
    }
    if (!state.running)
        start_platform(); /* a restart failed: retry */
    if (state.resyncing
        && BrowsePlatformTicks() - state.resync_started >= AFP_BRIDGE_RESYNC_TICKS) {
        state.resyncing = 0;
        ServiceTableEndResync(&table);
    }
    if (!state.resyncing && state.running && ServiceTableIncomplete(&table))
        resync();
    return kAFPBridgeNoErr;
}

int32_t BrowseVerify(void)
{
    int32_t status = BrowseUpdate();
    if (status != kAFPBridgeNoErr)
        return status;
    if (state.network_up && state.running
        && BrowsePlatformVerify(AFP_BRIDGE_VERIFY_TICKS)) {
        state.verifying = 1;
        state.verify_started = BrowsePlatformTicks();
    }
    return kAFPBridgeNoErr;
}

void BrowseSnapshot(AFPBridgeSnapshotInfo *info, AFPBridgeService *services,
    uint32_t capacity)
{
    ServiceTableSnapshot(&table, info, services, capacity);
    if (!state.network_up)
        info->flags |= kAFPBridgeNetworkDown;
    if (state.resyncing)
        info->flags |= kAFPBridgeResyncing;
    if (!state.running)
        info->flags |= kAFPBridgeNotBrowsing;
    if (state.verifying)
        info->flags |= kAFPBridgeVerifying;
    info->restarts = state.restarts;
    info->ipv4_address = state.network_up ? state.address : 0;
}

const AFPBridgeService *BrowseFind(uint32_t service_id)
{
    return state.active ? ServiceTableFind(&table, service_id) : NULL;
}

int32_t BrowseStop(void)
{
    if (!state.active)
        return kAFPBridgeErrState;
    stop_platform();
    ServiceTableReset(&table);
    state.active = 0;
    state.resyncing = 0;
    state.verifying = 0;
    return kAFPBridgeNoErr;
}
