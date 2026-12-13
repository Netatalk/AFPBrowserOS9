/*
 * The resolve controller: one service's SRV target and port, then an IPv4
 * address for the target, within AFP_BRIDGE_RESOLVE_TICKS.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * Everything here runs at foreground time. The platform hooks start mDNS
 * questions and read their answers from mDNS's cache under its lock
 * (mdns_resolve.c), so no resolve code runs at Open Transport notifier
 * time. The host test supplies fakes. Ticks come from BrowsePlatformTicks.
 */
#ifndef AFP_RESOLVE_H
#define AFP_RESOLVE_H

#include "afp_bridge.h"

/* Most IPv4 addresses considered for one target. */
#define RESOLVE_MAX_ADDRESSES 8u

/* Starts asking for the service's SRV record. Returns 0 or a DNS-SD error. */
int32_t ResolvePlatformStartService(const AFPBridgeService *service);

/* Looks for the service's SRV record in the cache. If found, remembers its
   target for ResolvePlatformStartAddress, sets host (a Pascal string of
   AFP_BRIDGE_HOST_SIZE bytes, cut short if needed) and port (host byte
   order), and returns 1. Otherwise returns 0. */
int ResolvePlatformFindService(uint8_t *host, uint16_t *port);

/* Starts asking for the remembered target's A records. Returns 0 or a
   DNS-SD error. */
int32_t ResolvePlatformStartAddress(void);

/* Copies up to capacity cached IPv4 addresses of the target, in network
   byte order, and returns how many it copied. */
uint32_t ResolvePlatformFindAddresses(uint32_t *addresses, uint32_t capacity);

/* Stops every question the hooks above started. Safe when none runs. */
void ResolvePlatformStop(void);

/* Gets this Mac's IPv4 address and netmask, network byte order. Returns
   nonzero when TCP/IP has no address. */
int32_t ResolvePlatformNetwork(uint32_t *address, uint32_t *netmask);

/* Starts resolving service, cancelling any resolve already running.
   Returns kAFPBridgeErrNoSuchService when service is NULL. */
int32_t ResolveStart(const AFPBridgeService *service);

/* The id of the service being resolved, or 0 when there is none. */
uint32_t ResolveServiceId(void);

/* Advances the resolve. current is the table's entry for ResolveServiceId,
   or NULL if it has gone. Returns kAFPBridgePending, the final status, or
   kAFPBridgeErrState when no resolve was started. */
int32_t ResolvePoll(const AFPBridgeService *current, AFPBridgeResolveResult *result);

/* Stops a running resolve and forgets a finished one. */
void ResolveCancel(void);

/* Picks the address to connect to: one on this Mac's subnet, then one
   outside 169.254/16, then the first. Ignores 0.0.0.0 and 127/8. Returns 0
   when none is usable. Addresses are in network byte order. */
uint32_t ResolveChooseAddress(const uint32_t *addresses, uint32_t count,
    uint32_t local_address, uint32_t netmask);

#endif
