/*
 * The resolve controller. See resolve.h and AFPBridgePollResolve in
 * afp_bridge.h.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * A resolve has two phases. It asks for the service's SRV record, and once
 * the cache holds one, it asks for the target's A records. Each poll reads
 * the cache, so an answer mDNS already holds, for example from the
 * additional records of a browse reply, completes the resolve at once.
 * Polls fail the resolve when the service leaves the browse table or when
 * AFP_BRIDGE_RESOLVE_TICKS pass: without an SRV record the service did not
 * answer (kAFPBridgeErrTimeout); with one, its target has no IPv4 address
 * this Mac can use (kAFPBridgeErrNoIPv4), as for an IPv6-only server.
 */
#include "resolve.h"

#include <string.h>

#include "browse.h" /* BrowsePlatformTicks */

typedef enum Phase {
    kIdle,      /* no resolve, or cancelled */
    kService,   /* waiting for the SRV record */
    kAddress,   /* waiting for an A record of the SRV target */
    kFinished   /* status and result are final */
} Phase;

static struct {
    Phase phase;
    uint32_t service_id;
    uint32_t started;
    int32_t status;
    AFPBridgeResolveResult result;
} resolve;

static void stop(void)
{
    if (resolve.phase == kService || resolve.phase == kAddress)
        ResolvePlatformStop();
}

static int32_t finish(int32_t status)
{
    stop();
    resolve.phase = kFinished;
    resolve.status = status;
    return status;
}

static int octets(uint32_t address, uint8_t first, uint8_t second)
{
    const uint8_t *bytes = (const uint8_t *)&address;
    return bytes[0] == first && (second == 0 || bytes[1] == second);
}

uint32_t ResolveChooseAddress(const uint32_t *addresses, uint32_t count,
    uint32_t local_address, uint32_t netmask)
{
    uint32_t routable = 0, any = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t address = addresses[i];
        if (address == 0 || octets(address, 127, 0))
            continue;
        if (netmask && local_address
            && (address & netmask) == (local_address & netmask))
            return address;
        if (!routable && !octets(address, 169, 254))
            routable = address;
        if (!any)
            any = address;
    }
    return routable ? routable : any;
}

int32_t ResolveStart(const AFPBridgeService *service)
{
    ResolveCancel();
    if (!service)
        return kAFPBridgeErrNoSuchService;
    int32_t status = ResolvePlatformStartService(service);
    if (status != 0) {
        ResolvePlatformStop();
        return status;
    }
    memset(&resolve.result, 0, sizeof(resolve.result));
    resolve.result.service_id = service->service_id;
    resolve.service_id = service->service_id;
    resolve.started = BrowsePlatformTicks();
    resolve.phase = kService;
    return kAFPBridgeNoErr;
}

uint32_t ResolveServiceId(void)
{
    return resolve.phase == kIdle ? 0 : resolve.service_id;
}

static int32_t advance(void)
{
    if (resolve.phase == kService) {
        if (!ResolvePlatformFindService(resolve.result.host, &resolve.result.port))
            return kAFPBridgePending;
        int32_t status = ResolvePlatformStartAddress();
        if (status != 0)
            return finish(status);
        resolve.phase = kAddress;
    }

    uint32_t addresses[RESOLVE_MAX_ADDRESSES];
    uint32_t count = ResolvePlatformFindAddresses(addresses, RESOLVE_MAX_ADDRESSES);
    uint32_t local_address = 0, netmask = 0;
    if (ResolvePlatformNetwork(&local_address, &netmask) != 0)
        local_address = netmask = 0;
    uint32_t chosen = ResolveChooseAddress(addresses, count, local_address, netmask);
    if (!chosen)
        return kAFPBridgePending;
    resolve.result.ipv4_address = chosen;
    return finish(kAFPBridgeNoErr);
}

int32_t ResolvePoll(const AFPBridgeService *current, AFPBridgeResolveResult *result)
{
    switch (resolve.phase) {
    case kIdle:
        return kAFPBridgeErrState;
    case kFinished:
        break;
    default:
        if (!current || current->service_id != resolve.service_id) {
            finish(kAFPBridgeErrNoSuchService);
        } else if (advance() == kAFPBridgePending) {
            if (BrowsePlatformTicks() - resolve.started < AFP_BRIDGE_RESOLVE_TICKS)
                return kAFPBridgePending;
            finish(resolve.phase == kService ? kAFPBridgeErrTimeout : kAFPBridgeErrNoIPv4);
        }
        break;
    }
    if (resolve.status == kAFPBridgeNoErr)
        *result = resolve.result;
    return resolve.status;
}

void ResolveCancel(void)
{
    stop();
    resolve.phase = kIdle;
    resolve.service_id = 0;
}
