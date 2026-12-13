/*
 * AFP Browser discovery bridge ABI.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * The bridge is a PowerPC CFM fragment, stored in the data fork of the
 * AFP Browser RDEV file. The classic 68K Chooser PACK loads it with
 * GetDiskFragment and calls these exports through Mixed Mode routine
 * descriptors; a PowerPC diagnostic application calls them directly.
 *
 * Rules shared by both sides:
 *
 *  - Every export returns an int32_t status and takes only 32-bit
 *    parameters (uint32_t values or pointers). The 68K side describes each
 *    one with AFP_BRIDGE_PROCINFO(n) (kPascalStackBased, n four-byte
 *    parameters, a four-byte result).
 *  - Structures contain only fixed-width fields at naturally aligned
 *    offsets and have sizes that are a multiple of four, so 68K (two-byte
 *    alignment) and PowerPC compilers lay them out identically.
 *    AFP_BRIDGE_CHECK_LAYOUT() enforces this at compile time on each side.
 *  - The caller owns every buffer. The bridge reads or writes a buffer only
 *    during the call that receives it and never keeps the pointer.
 *  - Call the exports only at foreground (system task) time, one at a
 *    time. They are not reentrant and must not be called from interrupt
 *    or Open Transport notifier context.
 *  - Strings are Pascal strings: a length byte followed by at most
 *    AFP_BRIDGE_STRING_SIZE - 1 bytes, with no terminator.
 *
 * Change AFP_BRIDGE_ABI_VERSION whenever an export, structure, or the
 * meaning of a field or status changes.
 */
#ifndef AFP_BRIDGE_H
#define AFP_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

#define AFP_BRIDGE_ABI_VERSION 1u

/* Browsed service type and domain. Interface 0 browses all interfaces. */
#define AFP_BRIDGE_SERVICE_TYPE "_afpovertcp._tcp"
#define AFP_BRIDGE_DOMAIN "local."

/* Bounds: the bridge's service table and a Pascal string buffer. */
#define AFP_BRIDGE_MAX_SERVICES 32u
#define AFP_BRIDGE_STRING_SIZE 64u
#define AFP_BRIDGE_HOST_SIZE 256u

/* How long, in ticks, entries stay listed after a browse restart without
   being reported again. */
#define AFP_BRIDGE_RESYNC_TICKS 120u

/* How long, in ticks, a listed service has to answer AFPBridgeVerify, and
   the most the verification takes. */
#define AFP_BRIDGE_VERIFY_TICKS 150u
#define AFP_BRIDGE_VERIFY_MAX_TICKS (AFP_BRIDGE_VERIFY_TICKS + 30u)

/* The most, in ticks, a resolve takes before it fails with
   kAFPBridgeErrTimeout (no SRV answer) or kAFPBridgeErrNoIPv4 (an SRV
   answer, but no IPv4 address for its target). */
#define AFP_BRIDGE_RESOLVE_TICKS 360u

/* Status values. Other negative values are Mac OS (OSErr/OSStatus) or
   DNS-SD (kDNSServiceErr_*, -65537 and below) errors passed through. */
enum {
    kAFPBridgeNoErr = 0,
    kAFPBridgePending = 1,              /* AFPBridgePollResolve: not done */
    kAFPBridgeErrVersion = -66001,      /* ABI version mismatch */
    kAFPBridgeErrState = -66002,        /* call not valid in this state */
    kAFPBridgeErrParam = -66003,        /* bad pointer, capacity, or id */
    kAFPBridgeErrNoSuchService = -66004,/* id no longer in the table */
    kAFPBridgeErrUnimplemented = -66005,/* unused since ABI 4 */
    kAFPBridgeErrNoIPv4 = -66006,       /* SRV target has no IPv4 address */
    kAFPBridgeErrTimeout = -66007       /* the service did not answer */
};

/* AFPBridgeSnapshotInfo.flags. The low byte records what has happened
   since the browse started; those bits stay set until AFPBridgeStopBrowse.
   The bridge recovers from each of them on its own (see AFPBridgeSnapshot);
   they are for diagnostics. The second byte describes the current state. */
enum {
    kAFPBridgeTableFull = 1u << 0,   /* a service was refused: table full */
    kAFPBridgeEventsLost = 1u << 1,  /* notifier queue overflowed */
    kAFPBridgeBrowseError = 1u << 2, /* DNS-SD reported or returned an error */
    kAFPBridgeNameTooLong = 1u << 3, /* a name did not fit a string field */
    kAFPBridgeHistoryFlags = 0xFFu,

    kAFPBridgeNetworkDown = 1u << 8, /* no IPv4 address: the table is empty */
    kAFPBridgeResyncing = 1u << 9,   /* the browse restarted; entries it has
                                        not yet reported again may be stale */
    kAFPBridgeNotBrowsing = 1u << 10,/* restarting the browse failed; the
                                        bridge retries at each call */
    kAFPBridgeVerifying = 1u << 11   /* AFPBridgeVerify is waiting for
                                        answers */
};

/* One discovered service. Its identity is (name, type, domain,
   interface_index); the type is always AFP_BRIDGE_SERVICE_TYPE. The bridge
   assigns service_id when the identity is first added; it is nonzero and is
   not reused while the fragment stays loaded. A browse restart keeps the id
   of every identity that DNS-SD reports again. display_name is unique within
   the table: a name that would duplicate another entry's gets a " (2)"-style
   suffix, kept for the entry's lifetime. */
typedef struct AFPBridgeService {
    uint32_t service_id;
    uint32_t interface_index;
    uint8_t name[AFP_BRIDGE_STRING_SIZE];         /* UTF-8 instance name */
    uint8_t display_name[AFP_BRIDGE_STRING_SIZE]; /* Mac OS Roman, for lists */
    uint8_t domain[AFP_BRIDGE_STRING_SIZE];       /* UTF-8, e.g. "local." */
} AFPBridgeService;

typedef struct AFPBridgeSnapshotInfo {
    uint32_t generation;   /* changes whenever the service table changes */
    uint32_t count;        /* entries copied to the caller's array */
    uint32_t total;        /* entries in the bridge's table */
    uint32_t flags;        /* kAFPBridgeTableFull and friends */
    uint32_t restarts;     /* browse restarts since AFPBridgeStartBrowse */
    uint32_t ipv4_address; /* this Mac's address, network byte order; 0 when
                              kAFPBridgeNetworkDown is set */
} AFPBridgeSnapshotInfo;

/* A resolved service. When the target has several IPv4 addresses, the
   bridge prefers one on this Mac's subnet, then one outside the link-local
   range 169.254/16. */
typedef struct AFPBridgeResolveResult {
    uint32_t service_id;
    uint32_t ipv4_address;            /* network (big-endian) byte order */
    uint16_t port;                    /* host byte order, from the SRV record */
    uint16_t reserved;                /* zero */
    uint8_t host[AFP_BRIDGE_HOST_SIZE]; /* SRV target, Pascal string; may be
                                           cut short, for display only */
} AFPBridgeResolveResult;

#ifndef AFP_BRIDGE_PASCAL
#if defined(__m68k__) || defined(__powerpc__) || defined(__ppc__)
#define AFP_BRIDGE_PASCAL pascal
#else
#define AFP_BRIDGE_PASCAL /* host builds: unit tests and editors */
#endif
#endif

/* Starts browsing AFP_BRIDGE_SERVICE_TYPE in AFP_BRIDGE_DOMAIN on every
   interface (interface index 0). Pass AFP_BRIDGE_ABI_VERSION. Clears the
   service table. */
AFP_BRIDGE_PASCAL int32_t AFPBridgeStartBrowse(uint32_t abi_version);

/* Applies queued browse events to the service table, checks the network,
   then copies up to capacity entries to services and fills info. services
   may be NULL when capacity is 0. Entries are in arrival order.

   This call also keeps the table consistent. It restarts the browse, keeping
   the ids of the services DNS-SD reports again and dropping the others
   after AFP_BRIDGE_RESYNC_TICKS, when: events were lost; a full table
   refused a service and has room again; the IPv4 address changed; or the
   network came back. While this Mac has no IPv4 address the table is empty
   and kAFPBridgeNetworkDown is set. */
AFP_BRIDGE_PASCAL int32_t AFPBridgeSnapshot(AFPBridgeSnapshotInfo *info,
    AFPBridgeService *services, uint32_t capacity);

/* Asks every listed service to confirm that it is still present. mDNS
   queries for them again; a service that does not answer within
   AFP_BRIDGE_VERIFY_TICKS is removed. Snapshots set kAFPBridgeVerifying
   until every service has answered or been removed, at most
   AFP_BRIDGE_VERIFY_MAX_TICKS. Without this, a server that disappears
   without an mDNS goodbye stays listed until its record's TTL expires. */
AFP_BRIDGE_PASCAL int32_t AFPBridgeVerify(void);

/* Starts resolving one service from the current table: its SRV record's
   target and port, then an IPv4 address for the target. Cancels any
   resolve already running. Returns kAFPBridgeErrNoSuchService if the id is
   not in the table after queued browse events are applied. mDNS answers
   from its cache when it can, so the result may be ready at the first
   poll. */
AFP_BRIDGE_PASCAL int32_t AFPBridgeStartResolve(uint32_t service_id);

/* Applies queued browse events as AFPBridgeSnapshot does, then returns
   kAFPBridgePending while the resolve runs, or its final status:
   kAFPBridgeNoErr with result filled; kAFPBridgeErrNoSuchService if the
   service left the table meanwhile (including when the network went
   down); kAFPBridgeErrTimeout or kAFPBridgeErrNoIPv4 after
   AFP_BRIDGE_RESOLVE_TICKS; or a DNS-SD error. A finished resolve keeps
   returning its status until the next start or cancel. Returns
   kAFPBridgeErrState when no resolve was started. */
AFP_BRIDGE_PASCAL int32_t AFPBridgePollResolve(AFPBridgeResolveResult *result);

/* Cancels a running resolve and forgets a finished one. Returns noErr,
   also when there is none. */
AFP_BRIDGE_PASCAL int32_t AFPBridgeCancelResolve(void);

/* Cancels any resolve and stops the browse. After it returns, no DNS-SD
   callback for this browse runs again. */
AFP_BRIDGE_PASCAL int32_t AFPBridgeStopBrowse(void);

/* CFM export names, as Pascal strings for FindSymbol. */
#define AFP_BRIDGE_EXPORT_START_BROWSE   "\024AFPBridgeStartBrowse"
#define AFP_BRIDGE_EXPORT_SNAPSHOT       "\021AFPBridgeSnapshot"
#define AFP_BRIDGE_EXPORT_START_RESOLVE  "\025AFPBridgeStartResolve"
#define AFP_BRIDGE_EXPORT_POLL_RESOLVE   "\024AFPBridgePollResolve"
#define AFP_BRIDGE_EXPORT_CANCEL_RESOLVE "\026AFPBridgeCancelResolve"
#define AFP_BRIDGE_EXPORT_STOP_BROWSE    "\023AFPBridgeStopBrowse"
#define AFP_BRIDGE_EXPORT_VERIFY         "\017AFPBridgeVerify"

/* Mixed Mode procedure information for an export with n parameters
   (MixedMode.h: kPascalStackBased, kFourByteCode result and parameters). */
#define AFP_BRIDGE_PROCINFO_RESULT (3u << 4)
#define AFP_BRIDGE_PROCINFO_PARAM(i) (3u << (6 + 2 * ((i) - 1)))
#define AFP_BRIDGE_PROCINFO(n) (AFP_BRIDGE_PROCINFO_RESULT \
    | ((n) >= 1 ? AFP_BRIDGE_PROCINFO_PARAM(1) : 0) \
    | ((n) >= 2 ? AFP_BRIDGE_PROCINFO_PARAM(2) : 0) \
    | ((n) >= 3 ? AFP_BRIDGE_PROCINFO_PARAM(3) : 0))

#define AFP_BRIDGE_ASSERT(name, condition) \
    typedef char afp_bridge_assert_##name[(condition) ? 1 : -1]

#define AFP_BRIDGE_CHECK_LAYOUT() \
    AFP_BRIDGE_ASSERT(service_size, sizeof(AFPBridgeService) == 200); \
    AFP_BRIDGE_ASSERT(service_name, offsetof(AFPBridgeService, name) == 8); \
    AFP_BRIDGE_ASSERT(service_display, \
        offsetof(AFPBridgeService, display_name) == 72); \
    AFP_BRIDGE_ASSERT(service_domain, offsetof(AFPBridgeService, domain) == 136); \
    AFP_BRIDGE_ASSERT(info_size, sizeof(AFPBridgeSnapshotInfo) == 24); \
    AFP_BRIDGE_ASSERT(resolve_size, sizeof(AFPBridgeResolveResult) == 268); \
    AFP_BRIDGE_ASSERT(resolve_port, offsetof(AFPBridgeResolveResult, port) == 8); \
    AFP_BRIDGE_ASSERT(resolve_host, offsetof(AFPBridgeResolveResult, host) == 12)

#endif
