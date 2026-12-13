/*
 * The browse controller: the service table, the DNS-SD browse that feeds
 * it, and the foreground rules that keep the two consistent.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * The controller calls DNS-SD and Open Transport only through the platform
 * hooks below. bridge.c implements them on Mac OS; the host test supplies
 * fakes. Every function here except BrowsePost and BrowsePostError runs at
 * foreground time.
 */
#ifndef AFP_BROWSE_H
#define AFP_BROWSE_H

#include "afp_bridge.h"
#include "service_table.h"

/* Starts the DNS-SD browse, whose callbacks call BrowsePost and
   BrowsePostError. Returns 0 or a DNS-SD error. */
int32_t BrowsePlatformStart(void);

/* Stops the browse. No callback for it runs after this returns. */
void BrowsePlatformStop(void);

/* Gets this Mac's IPv4 address in network byte order. Returns nonzero, or
   sets 0, when TCP/IP has no usable address. */
int32_t BrowsePlatformAddress(uint32_t *address);

/* Ages the cached answers to the browse so that mDNS queries for them
   again and drops those that stay unanswered for window ticks. Returns how
   many it aged. */
uint32_t BrowsePlatformVerify(uint32_t window);

/* Returns how many aged answers are still waiting for a reply. */
uint32_t BrowsePlatformVerifying(uint32_t window);

/* A tick count (1/60 s) that wraps. */
uint32_t BrowsePlatformTicks(void);

/* Notifier-safe: called from the browse callback. */
void BrowsePost(uint32_t kind, uint32_t interface_index, const char *name,
    const char *domain);
void BrowsePostError(void);

/* Empties the table and starts browsing. Returns kAFPBridgeErrState if
   already browsing, or the platform's error. */
int32_t BrowseStart(void);

/* Applies queued events and enforces the consistency rules described for
   AFPBridgeSnapshot. Returns kAFPBridgeErrState when not browsing. */
int32_t BrowseUpdate(void);

/* Starts verifying the listed services (AFPBridgeVerify). Returns
   kAFPBridgeErrState when not browsing. */
int32_t BrowseVerify(void);

/* Copies the table, after BrowseUpdate. */
void BrowseSnapshot(AFPBridgeSnapshotInfo *info, AFPBridgeService *services,
    uint32_t capacity);

/* Returns the current service with this id, or NULL. */
const AFPBridgeService *BrowseFind(uint32_t service_id);

/* Stops browsing and empties the table. Returns kAFPBridgeErrState when
   not browsing. */
int32_t BrowseStop(void);

#endif
