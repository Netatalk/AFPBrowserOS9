/*
 * Reconfirmation of cached AFP browse results, for Refresh.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * A server that vanishes without sending an mDNS goodbye (crashed, cable
 * pulled, goodbye packet lost) stays in mDNS's cache until its PTR record's
 * TTL runs out, often 75 minutes. mDNS removes it sooner only when asked
 * to reconfirm it, and this version's DNSServiceReconfirmRecord does
 * nothing; mDNS_ReconfirmByValue waits at least 15 seconds.
 *
 * BrowsePlatformVerify does what mDNS_Reconfirm_internal (mDNS.c) does, with
 * a shorter window. It ages each cached AFP PTR record so that it expires
 * `window` ticks from now, with three quarters of its new lifetime already
 * gone. mDNS's cache maintenance then sends its four refresh queries, at
 * 80, 85, 90, and 95 percent of the lifetime. Past half its lifetime the
 * record is no longer a known answer in those queries, so a server that
 * is still present answers and mDNS restores the record's full TTL. A
 * record nobody answers for expires, and the browse reports its removal.
 *
 * This file uses mDNS core structures, so it is built with mDNS's prefix
 * and compiled against the pinned mDNSResponder-108.6 source.
 */
#include "mDNSEmbeddedAPI.h"
#include "DNSCommon.h" /* mDNS_Lock, mDNS_Unlock */

#include "browse.h"

extern mDNS mDNSStorage;

/* As in mDNS.c. */
#define kMaxUnansweredQueries 4
#define TicksTTL(RR) ((mDNSs32)(RR)->resrec.rroriginalttl * mDNSPlatformOneSecond)
#define RRExpireTime(RR) ((RR)->TimeRcvd + TicksTTL(RR))

static domainname browse_name; /* _afpovertcp._tcp.local. */

static mDNSBool is_browse_answer(const CacheRecord *rr)
{
    return rr->resrec.rrtype == kDNSType_PTR
        && rr->resrec.rrclass == kDNSClass_IN
        && rr->CRActiveQuestion != mDNSNULL
        && SameDomainName(rr->resrec.name, &browse_name);
}

static void make_browse_name(void)
{
    if (!browse_name.c[0])
        MakeDomainNameFromDNSNameString(&browse_name,
            AFP_BRIDGE_SERVICE_TYPE "." AFP_BRIDGE_DOMAIN);
}

uint32_t BrowsePlatformVerify(uint32_t window)
{
    mDNS *const m = &mDNSStorage;
    mDNSu32 slot;
    CacheGroup *cg;
    CacheRecord *rr;
    uint32_t count = 0;
    /* A lifetime of four windows, rounded up to whole seconds. */
    mDNSu32 ttl = (4 * window + mDNSPlatformOneSecond - 1) / mDNSPlatformOneSecond;

    make_browse_name();
    mDNS_Lock(m);
    FORALL_CACHERECORDS(slot, cg, rr) {
        if (!is_browse_answer(rr) || RRExpireTime(rr) - m->timenow <= (mDNSs32)window)
            continue;
        rr->resrec.rroriginalttl = ttl;
        rr->TimeRcvd = m->timenow + (mDNSs32)window - TicksTTL(rr);
        rr->UnansweredQueries = 0;
        /* SetNextCacheCheckTime, without its random spread. */
        rr->NextRequiredQuery = RRExpireTime(rr) - TicksTTL(rr) / 20 * kMaxUnansweredQueries;
        if (m->NextCacheCheck - rr->NextRequiredQuery > 0)
            m->NextCacheCheck = rr->NextRequiredQuery;
        ++count;
    }
    mDNS_Unlock(m); /* reschedules mDNS's timer for the first query */
    return count;
}

uint32_t BrowsePlatformVerifying(uint32_t window)
{
    mDNS *const m = &mDNSStorage;
    mDNSu32 slot;
    CacheGroup *cg;
    CacheRecord *rr;
    uint32_t count = 0;

    make_browse_name();
    mDNS_Lock(m);
    /* Answered records have their full TTL back; unanswered ones are
       removed when they expire. Those left are still waiting. */
    FORALL_CACHERECORDS(slot, cg, rr)
        if (is_browse_answer(rr) && RRExpireTime(rr) - m->timenow <= (mDNSs32)window)
            ++count;
    mDNS_Unlock(m);
    return count;
}
