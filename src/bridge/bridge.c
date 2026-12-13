/*
 * AFP Browser PowerPC discovery bridge: the AFPBridge* exports and the
 * Mac OS side of the browse controller.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * The browse is a DNSServiceBrowse for AFP servers. Its replies arrive at
 * Open Transport notifier time and are only queued here for the browse
 * controller. The BrowsePlatform* and ResolvePlatform* hooks give the
 * controllers the interface address and netmask and the tick count. mDNS
 * starts when CFM prepares the fragment (mDNS_CFMInit) and stops when the
 * fragment's connection closes (mDNS_CFMTerm).
 */
#include "afp_bridge.h"

#include <stddef.h>

#include <Events.h>
#include <OpenTransportProviders.h>

#include "browse.h"
#include "dns_sd.h"
#include "resolve.h"

AFP_BRIDGE_CHECK_LAYOUT();

/* The built fragment (AFPBridge.pef) contains mDNSResponder code,
   linked in from the submodule. As per Apple Public Source License 2.0,
   section 2.3, the fragment must say where that source is. */
__attribute__((used)) static const char source_notice[] =
    "AFP Browser contains mDNSResponder code by Apple Computer, Inc., "
    "available under the Apple Public Source License 2.0. Its source code "
    "is available under that license at "
    "https://github.com/Netatalk/mDNSResponder.";

static DNSServiceRef browse_ref;

static void DNSSD_API browse_reply(DNSServiceRef ref, DNSServiceFlags flags,
    uint32_t interface_index, DNSServiceErrorType error, const char *name,
    const char *type, const char *domain, void *context)
{
    /* Open Transport notifier time: queue the event and nothing else. */
    (void)ref;
    (void)type;
    (void)context;
    if (error != kDNSServiceErr_NoError) {
        BrowsePostError();
        return;
    }
    BrowsePost((flags & kDNSServiceFlagsAdd) ? kServiceEventAdd : kServiceEventRemove,
        interface_index, name, domain);
}

int32_t BrowsePlatformStart(void)
{
    DNSServiceErrorType error = DNSServiceBrowse(&browse_ref, 0, 0,
        AFP_BRIDGE_SERVICE_TYPE, AFP_BRIDGE_DOMAIN, browse_reply, NULL);
    if (error != kDNSServiceErr_NoError)
        browse_ref = NULL;
    return error;
}

void BrowsePlatformStop(void)
{
    /* mDNS_StopBrowse runs under mDNS's lock, which holds off Open
       Transport notifiers, and unlinks the question. */
    if (browse_ref)
        DNSServiceRefDeallocate(browse_ref);
    browse_ref = NULL;
}

int32_t BrowsePlatformAddress(uint32_t *address)
{
    /* The interface mDNS uses (mDNSMacOS9.c). This fails while Open
       Transport has TCP/IP closed, for example during reconfiguration. */
    InetInterfaceInfo info;
    OSStatus error = OTInetGetInterfaceInfo(&info, kDefaultInetInterface);
    if (error == noErr)
        *address = info.fAddress;
    return error;
}

int32_t ResolvePlatformNetwork(uint32_t *address, uint32_t *netmask)
{
    InetInterfaceInfo info;
    OSStatus error = OTInetGetInterfaceInfo(&info, kDefaultInetInterface);
    if (error == noErr) {
        *address = info.fAddress;
        *netmask = info.fNetmask;
    }
    return error;
}

uint32_t BrowsePlatformTicks(void)
{
    return TickCount();
}

AFP_BRIDGE_PASCAL int32_t AFPBridgeStartBrowse(uint32_t abi_version)
{
    if (abi_version != AFP_BRIDGE_ABI_VERSION)
        return kAFPBridgeErrVersion;
    return BrowseStart();
}

AFP_BRIDGE_PASCAL int32_t AFPBridgeSnapshot(AFPBridgeSnapshotInfo *info,
    AFPBridgeService *services, uint32_t capacity)
{
    if (!info || (capacity && !services))
        return kAFPBridgeErrParam;
    int32_t status = BrowseUpdate();
    if (status == kAFPBridgeNoErr)
        BrowseSnapshot(info, services, capacity);
    return status;
}

AFP_BRIDGE_PASCAL int32_t AFPBridgeVerify(void)
{
    return BrowseVerify();
}

AFP_BRIDGE_PASCAL int32_t AFPBridgeStartResolve(uint32_t service_id)
{
    int32_t status = BrowseUpdate();
    if (status != kAFPBridgeNoErr)
        return status;
    return ResolveStart(BrowseFind(service_id));
}

AFP_BRIDGE_PASCAL int32_t AFPBridgePollResolve(AFPBridgeResolveResult *result)
{
    if (!result)
        return kAFPBridgeErrParam;
    uint32_t service_id = ResolveServiceId();
    if (!service_id)
        return kAFPBridgeErrState;
    /* Keeps draining the browse queue during a long resolve, and catches a
       service that went away or a network that went down meanwhile. */
    int32_t status = BrowseUpdate();
    if (status != kAFPBridgeNoErr) {
        ResolveCancel();
        return status;
    }
    return ResolvePoll(BrowseFind(service_id), result);
}

AFP_BRIDGE_PASCAL int32_t AFPBridgeCancelResolve(void)
{
    ResolveCancel();
    return kAFPBridgeNoErr;
}

AFP_BRIDGE_PASCAL int32_t AFPBridgeStopBrowse(void)
{
    AFPBridgeCancelResolve();
    return BrowseStop();
}
