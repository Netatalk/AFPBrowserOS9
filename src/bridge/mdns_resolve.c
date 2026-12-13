/*
 * The resolve controller's mDNS hooks (resolve.h).
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * mDNSResponder 108 offers two resolvers, DNSServiceResolve in the client
 * shim and mDNS_StartResolveService in the core. Both answer only once a
 * TXT record has arrived as well, both keep only the last address record
 * received, and both report from their question callbacks, which run at
 * Open Transport notifier time. The bridge needs neither TXT nor a callback.
 * It starts plain SRV and A questions so that mDNS sends queries, gives
 * them callbacks that do nothing, and reads the answers from mDNS's cache
 * under mDNS's lock at foreground time, as mdns_verify.c does.
 *
 * This file uses mDNS core structures, so it is built with mDNS's prefix
 * and compiled against the pinned mDNSResponder-108.6 source.
 */
#include "mDNSEmbeddedAPI.h"
#include "DNSCommon.h" /* mDNS_Lock, mDNS_Unlock */

#include "resolve.h"

extern mDNS mDNSStorage;

static DNSQuestion service_question, address_question;
static mDNSBool service_active, address_active;
static domainname service_name, target;
static char text[MAX_ESCAPED_DOMAIN_NAME];

static void ignore_answer(mDNS *const m, DNSQuestion *question,
    const ResourceRecord *const answer, mDNSBool add)
{
    (void)m;
    (void)question;
    (void)answer;
    (void)add;
}

static mStatus start_question(DNSQuestion *question, const domainname *name,
    mDNSu16 type)
{
    mDNSPlatformMemZero(question, sizeof(*question));
    question->InterfaceID = mDNSInterface_Any;
    question->Target = zeroAddr;
    AssignDomainName(&question->qname, name);
    question->qtype = type;
    question->qclass = kDNSClass_IN;
    question->LongLived = mDNSfalse;
    question->ExpectUnique = mDNStrue;
    question->ForceMCast = mDNSfalse;
    question->QuestionCallback = ignore_answer;
    question->QuestionContext = mDNSNULL;
    return mDNS_StartQuery(&mDNSStorage, question);
}

/* A goodbye leaves the record in the cache for a second with a TTL of 1. */
static mDNSBool is_answer(const CacheRecord *rr, const domainname *name, mDNSu16 type)
{
    return rr->resrec.rrtype == type
        && rr->resrec.rrclass == kDNSClass_IN
        && rr->resrec.rroriginalttl > 1
        && SameDomainName(rr->resrec.name, name);
}

/* Copies a C string into a Pascal string of size bytes, cutting it short. */
static void copy_pascal(uint8_t *out, unsigned size, const char *in)
{
    unsigned length = 0;
    while (in[length] && length < size - 1 && length < 255)
        ++length;
    out[0] = (uint8_t)length;
    mDNSPlatformMemCopy(in, out + 1, length);
}

int32_t ResolvePlatformStartService(const AFPBridgeService *service)
{
    domainlabel label;
    domainname type, domain;

    ResolvePlatformStop();
    /* The table keeps the unescaped instance name and the escaped domain,
       as DNS-SD reported them. */
    mDNSPlatformMemCopy(service->name + 1, text, service->name[0]);
    text[service->name[0]] = 0;
    if (!MakeDomainLabelFromLiteralString(&label, text))
        return kAFPBridgeErrParam;
    mDNSPlatformMemCopy(service->domain + 1, text, service->domain[0]);
    text[service->domain[0]] = 0;
    if (!MakeDomainNameFromDNSNameString(&type, AFP_BRIDGE_SERVICE_TYPE)
        || !MakeDomainNameFromDNSNameString(&domain, text)
        || !ConstructServiceName(&service_name, &label, &type, &domain))
        return kAFPBridgeErrParam;

    mStatus status = start_question(&service_question, &service_name, kDNSType_SRV);
    if (status == mStatus_NoError)
        service_active = mDNStrue;
    return status;
}

int ResolvePlatformFindService(uint8_t *host, uint16_t *port)
{
    mDNS *const m = &mDNSStorage;
    mDNSu32 slot;
    CacheGroup *cg;
    CacheRecord *rr;
    const CacheRecord *best = mDNSNULL;

    mDNS_Lock(m);
    /* RFC 2782: the lowest priority wins; weights do not matter for one
       connection. Port 0 means the service is not available there. */
    FORALL_CACHERECORDS(slot, cg, rr)
        if (is_answer(rr, &service_name, kDNSType_SRV)
            && mDNSVal16(rr->resrec.rdata->u.srv.port) != 0
            && (!best || rr->resrec.rdata->u.srv.priority
                         < best->resrec.rdata->u.srv.priority))
            best = rr;
    if (best) {
        AssignDomainName(&target, &best->resrec.rdata->u.srv.target);
        *port = mDNSVal16(best->resrec.rdata->u.srv.port);
    }
    mDNS_Unlock(m);

    if (!best)
        return 0;
    ConvertDomainNameToCString(&target, text);
    copy_pascal(host, AFP_BRIDGE_HOST_SIZE, text);
    return 1;
}

int32_t ResolvePlatformStartAddress(void)
{
    mStatus status = start_question(&address_question, &target, kDNSType_A);
    if (status == mStatus_NoError)
        address_active = mDNStrue;
    return status;
}

uint32_t ResolvePlatformFindAddresses(uint32_t *addresses, uint32_t capacity)
{
    mDNS *const m = &mDNSStorage;
    mDNSu32 slot;
    CacheGroup *cg;
    CacheRecord *rr;
    uint32_t count = 0;

    mDNS_Lock(m);
    FORALL_CACHERECORDS(slot, cg, rr)
        if (count < capacity && is_answer(rr, &target, kDNSType_A))
            mDNSPlatformMemCopy(rr->resrec.rdata->u.ipv4.b, &addresses[count++], 4);
    mDNS_Unlock(m);
    return count;
}

void ResolvePlatformStop(void)
{
    /* mDNS_StopQuery takes mDNS's lock, which holds off Open Transport
       notifiers, and unlinks the question. */
    if (address_active)
        mDNS_StopQuery(&mDNSStorage, &address_question);
    if (service_active)
        mDNS_StopQuery(&mDNSStorage, &service_question);
    address_active = service_active = mDNSfalse;
}
